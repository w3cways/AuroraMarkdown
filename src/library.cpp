#include "library.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif
namespace aurora {
using std::runtime_error;
static string lower(string v) {
    for (char &c : v)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return v;
}
bool chinese(string code) {
    code = lower(code.substr(0, code.find_first_of("-_.")));
    return code == "zh" || code == "yue" || code == "cmn" || code == "wuu" || code == "zho";
}
static string randomKey() {
    std::random_device random;
    std::ostringstream s;
    s << std::hex << random() << random() << random() << random();
    return s.str();
}
static const string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
string base64(const string &bytes) {
    string out;
    out.reserve(4 * ((bytes.size() + 2) / 3));
    unsigned acc = 0;
    int n = 0;
    for (unsigned char c : bytes) {
        acc = (acc << 8) | c;
        n += 8;
        while (n >= 6) {
            n -= 6;
            out.push_back(alphabet[(acc >> n) & 63]);
        }
    }
    if (n)
        out.push_back(alphabet[(acc << (6 - n)) & 63]);
    while (out.size() % 4)
        out += '=';
    return out;
}
string decode64(const string &encoded) {
    string out;
    out.reserve(encoded.size() * 3 / 4);
    unsigned acc = 0;
    int n = 0;
    for (char c : encoded) {
        if (c == '=')
            break;
        auto i = alphabet.find(c);
        if (i == string::npos)
            throw runtime_error("invalid-data");
        acc = (acc << 6) | unsigned(i);
        n += 6;
        if (n >= 8) {
            n -= 8;
            out.push_back(char(acc >> n));
        }
    }
    return out;
}
string readFile(const Path &p, size_t limit) {
    if (!fs::is_regular_file(p))
        throw runtime_error("missing");
    const auto size = fs::file_size(p);
    if (size > limit)
        throw runtime_error("too-large");
    std::ifstream f(p, std::ios::binary);
    string bytes(size, '\0');
    if (!f.read(bytes.data(), size))
        throw runtime_error("read");
    return bytes;
}
void writeFile(const Path &p, const string &data) {
    const Path tmp = p.parent_path() / (".aurora-" + randomKey() + ".tmp");
    if (fs::is_symlink(fs::symlink_status(p)))
        throw runtime_error("symlink");
    try {
#ifdef _WIN32
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(data.data(), data.size());
        f.close();
        if (!f ||
            !MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw runtime_error("write");
#else
        int fd = ::open(tmp.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd < 0)
            throw runtime_error("write");
        struct stat previous{};
        if (stat(p.c_str(), &previous) == 0)
            fchmod(fd, previous.st_mode & 0777);
        size_t done = 0;
        while (done < data.size()) {
            ssize_t n = ::write(fd, data.data() + done, data.size() - done);
            if (n <= 0)
                break;
            done += n;
        }
        bool failed = done != data.size() || fsync(fd) != 0;
        if (::close(fd) != 0 || failed)
            throw runtime_error("write");
        fs::rename(tmp, p);
#endif
    } catch (...) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        throw;
    }
}
static bool note(const Path &p) {
    auto s = lower(p.extension().u8string());
    return s == ".md" || s == ".markdown" || s == ".mdown" || s == ".txt" || s == ".mdx";
}
static string normal(string bytes) {
    if (bytes.find('\0') != string::npos)
        throw runtime_error("encoding");
    if (bytes.compare(0, 3, "\xef\xbb\xbf") == 0)
        bytes.erase(0, 3);
    string text;
    text.reserve(bytes.size());
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] == '\r') {
            if (i + 1 < bytes.size() && bytes[i + 1] == '\n')
                ++i;
            text += '\n';
        } else
            text += bytes[i];
    }
    try {
        (void)Json(text).dump();
    } catch (...) {
        throw runtime_error("encoding");
    }
    return text;
}
static Json loadObject(const Path &p) {
    if (!fs::exists(p))
        return Json::object();
    return Json::parse(readFile(p, 256u << 20));
}
Library::Library(Path home, Picker picker, Trash trash)
    : home_(std::move(home)), choose_(std::move(picker)), trash_(std::move(trash)) {
    fs::create_directories(home_);
    records_ = loadObject(home_ / "files.json");
}
void Library::commit() { writeFile(home_ / "files.json", records_.dump()); }
Path Library::resolve(const string &id) {
    if (!records_.contains(id))
        throw runtime_error("missing");
    return fs::u8path(records_.at(id).at("file").get<string>());
}
bool Library::trashFile(const string &id, const string &base) {
    const auto path = resolve(id);
    if (!trash_.confirm || !trash_.move || !path.is_absolute() || !note(path))
        throw runtime_error("trash");
    auto validate = [&]() {
        const auto status = fs::symlink_status(path);
        if (!fs::exists(status))
            throw runtime_error("missing");
        if (!fs::is_regular_file(status) || fs::canonical(path) != path || resolve(id) != path ||
            normal(readFile(path, 8u << 20)) != base)
            throw runtime_error("changed");
    };
    validate();
    if (!trash_.confirm(path))
        return false;
    // A modal confirmation can be open while another app modifies the file.
    validate();
    // Revoke the key on disk before touching the source. Roll back the registry
    // if the OS cannot recycle this file. Never fall back to permanent deletion.
    Json remaining = records_;
    remaining.erase(id);
    writeFile(home_ / "files.json", remaining.dump());
    try {
        trash_.move(path);
    } catch (...) {
        commit();
        throw;
    }
    records_.erase(id);
    return true;
}
Json Library::registerFile(const Path &p, const Path &root) {
    if (!note(p))
        throw runtime_error("format");
    auto path = fs::canonical(p);
    const string bytes = readFile(path, 8u << 20);
    const auto txt = normal(bytes);
    string id;
    for (auto it = records_.begin(); it != records_.end(); ++it) {
        if (it.value().at("file") == path.u8string()) {
            id = it.key();
            break;
        }
    }
    if (id.empty())
        id = randomKey();
    Path relative = root.empty() ? path.filename() : path.lexically_relative(root);
    records_[id] = {{"file", path.u8string()}, {"label", relative.generic_u8string()}};
    return {{"nativeId", id},
            {"path", relative.generic_u8string()},
            {"txt", txt},
            {"eol", bytes.find("\r\n") != string::npos ? "CRLF" : "LF"}};
}
Json Library::open(const Path &p) {
    auto path = fs::canonical(p);
    Json docs = Json::array();
    string workspace;
    int skipped = 0;
    if (fs::is_directory(path)) {
        workspace = path.filename().u8string();
        size_t total = 0;
        const auto opt = fs::directory_options::skip_permission_denied;
        for (auto it = fs::recursive_directory_iterator(path, opt);
             it != fs::recursive_directory_iterator(); ++it) {
            const auto &file = it->path();
            auto name = file.filename().u8string();
            if (name.empty() || name.front() == '.' || name == "node_modules" || it->is_symlink() ||
                it.depth() > 24) {
                it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file() || !note(file))
                continue;
            try {
                if (docs.size() >= 1500 || it->file_size() + total > (32u << 20)) {
                    ++skipped;
                    continue;
                }
                docs.push_back(registerFile(file, path.parent_path()));
                total += it->file_size();
            } catch (...) {
                ++skipped;
            }
        }
        std::sort(docs.begin(), docs.end(), [](auto &l, auto &r) { return l["path"] < r["path"]; });
    } else
        docs.push_back(registerFile(path));
    commit();
    return {{"docs", docs}, {"workspace", workspace}, {"skipped", skipped}};
}
static string imgType(const Path &file) {
    auto ext = lower(file.extension().u8string());
    if (ext == ".jpg" || ext == ".jpeg")
        return "jpeg";
    if (ext == ".png" || ext == ".gif" || ext == ".webp")
        return ext.substr(1);
    throw runtime_error("format");
}
static Path safeChild(const Path &dir, const string &name) {
    Path rel = fs::u8path(name);
    if (name.empty() || rel.has_root_path() || name.find(':') != string::npos ||
        name.find('\\') != string::npos || name.find('\0') != string::npos)
        throw runtime_error("path");
    Path p = dir;
    for (const auto &part : rel) {
        if (part == "..")
            throw runtime_error("path");
        p /= part;
        if (fs::is_symlink(fs::symlink_status(p)))
            throw runtime_error("path");
    }
    return p;
}
Json Library::execute(const Json &m, string locale) {
    string op = m.at("op"), id = m.value("key", "");
    if (op == "trash")
        return trashFile(id, m.at("base").get_ref<const string &>());
    if (op == "boot") {
        auto state = loadObject(home_ / "workspace.json");
        return {{"state", state}, {"language", chinese(locale) ? "zh" : "en"}};
    }
    if (op == "storeFont" || op == "readFont") {
        const auto dir = safeChild(home_, "fonts");
        if (op == "storeFont") {
            const auto data = decode64(m.at("data").get_ref<const string &>());
            if (data.empty() || data.size() > (40u << 20))
                throw runtime_error("too-large");
            const auto token = randomKey();
            fs::create_directories(dir);
            writeFile(dir / (token + ".font"), data);
            return token;
        }
        if (id.empty() || id.size() > 32 || id.find_first_not_of("0123456789abcdef") != string::npos)
            throw runtime_error("path");
        return base64(readFile(safeChild(dir, id + ".font"), 40u << 20));
    }
    if (op == "persist") {
        const auto &s = m.at("state");
        if (!s.is_object() || !s.at("docs").is_array() || s.at("docs").empty())
            throw runtime_error("data");
        auto bytes = s.dump();
        if (bytes.size() > (240u << 20))
            throw runtime_error("too-large");
        writeFile(home_ / "workspace.json", bytes);
        // Retire only the binding explicitly removed from this workspace.
        // Other keys may still be in transit from an open/save dialog.
        const string forgotten = m.value("forget", "");
        if (!forgotten.empty() && records_.contains(forgotten)) {
            for (const auto &doc : s.at("docs"))
                if (doc.value("nativeId", "") == forgotten)
                    return true;
            Json remaining = records_;
            remaining.erase(forgotten);
            writeFile(home_ / "files.json", remaining.dump());
            records_.swap(remaining);
        }
        return true;
    }
    if (op == "open" || op == "folder") {
        const auto p = choose_(op, {});
        if (p.empty())
            return nullptr;
        return open(p);
    }
    if (op == "reload") {
        auto p = resolve(id);
        auto label = records_[id]["label"];
        auto d = registerFile(p);
        records_[id]["label"] = d["path"] = label;
        return d;
    }
    if (op == "export") {
        auto name = fs::u8path(m.at("name").get<string>()).filename();
        auto p = choose_(op, name);
        if (p.empty())
            return nullptr;
        writeFile(p, decode64(m.at("data").get_ref<const string &>()));
        return true;
    }
    if (op == "save" || op == "saveAs") {
        string text = m.at("text");
        if (text.size() > (8u << 20))
            throw runtime_error("too-large");
        normal(text);
        Path p;
        string bytes;
        if (op == "save" && !id.empty()) {
            p = resolve(id);
            if (!fs::is_regular_file(p))
                throw runtime_error("changed");
            bytes = readFile(p, 8u << 20);
            if (normal(bytes) != m.at("base"))
                throw runtime_error("changed");
        } else {
            Path name = fs::u8path(m.at("name").get<string>()).filename();
            if (!note(name))
                name += ".md";
            const string sibling = m.value("sibling", "");
            if (records_.contains(sibling))
                name = resolve(sibling).parent_path() / name;
            p = choose_("saveAs", name);
            if (p.empty())
                return nullptr;
            if (!note(p))
                throw runtime_error("format");
        }
        string out = bytes.compare(0, 3, "\xef\xbb\xbf") == 0 ? "\xef\xbb\xbf" : "";
        bool crlf = bytes.find("\r\n") != string::npos;
        for (char c : text) {
            if (crlf && c == '\n')
                out += '\r';
            out += c;
        }
        if (out.size() > (8u << 20))
            throw runtime_error("too-large");
        writeFile(p, out);
        if (op == "save" && !id.empty())
            return {
                {"nativeId", id}, {"path", records_.at(id).at("label")}, {"eol", crlf ? "CRLF" : "LF"}};
        Json d = registerFile(p);
        auto sibling = m.value("sibling", "");
        if (records_.contains(sibling) &&
            resolve(sibling).parent_path() == fs::canonical(p).parent_path()) {
            auto label =
                fs::u8path(records_[sibling]["label"].get<string>()).parent_path() / p.filename();
            records_[d["nativeId"].get<string>()]["label"] = d["path"] = label.generic_u8string();
        }
        commit();
        return d;
    }
    if (op == "image" || op == "paste") {
        const auto dir = resolve(id).parent_path();
        const auto rel = m.at("name").get<string>();
        auto p = safeChild(dir, rel);
        auto type = imgType(p);
        if (op == "image")
            return "data:image/" + type + ";base64," + base64(readFile(p, 16u << 20));
        if (p.parent_path() != dir / "images" || fs::exists(p))
            throw runtime_error("path");
        auto data = decode64(m.at("data").get_ref<const string &>());
        if (data.size() > (16u << 20))
            throw runtime_error("too-large");
        fs::create_directories(p.parent_path());
        writeFile(p, data);
        return true;
    }
    throw runtime_error("unknown");
}
} // namespace aurora
