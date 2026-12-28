#include "library.hpp"
#include <iostream>
#include <chrono>
using namespace aurora;
static void check(bool test) {
    if (!test)
        throw std::runtime_error("Unexpected result");
}
static void checkTrash(const Path &dir) {
    const auto file = dir / "note.md", recycled = dir / "recycled.md", home = dir / "registry";
    writeFile(file, "\xef\xbb\xbf# Title\r\nBody");
    const auto path = fs::canonical(file);
    int prompts = 0, moves = 0;
    bool approved = false, editOnPrompt = false, unavailable = false;
    Library io(home, {}, Trash{
        [&](const Path &p) {
            check(p == path);
            ++prompts;
            if (editOnPrompt)
                writeFile(p, "External edit");
            return approved;
        },
        [&](const Path &p) {
            check(p == path);
            ++moves;
            if (unavailable)
                throw std::runtime_error("trash");
            fs::rename(p, recycled); // Mock the OS entirely inside the temporary directory.
        }});
    const auto doc = io.open(file)["docs"][0];
    const Json request = {{"op", "trash"}, {"key", doc["nativeId"]}, {"base", "# Title\nBody"}};
    auto fails = [](Library &library, const Json &message, const string &error) {
        try {
            library.execute(message, "en");
        } catch (const std::exception &e) {
            return error == e.what();
        }
        return false;
    };
    check(fails(io, {{"op","trash"}, {"key", path.u8string()}, {"base", "# Title\nBody"}}, "missing"));
    check(fails(io, {{"op","trash"}, {"key", doc["nativeId"]}, {"base", "stale"}}, "changed"));
    check(prompts == 0 && moves == 0);
    check(io.execute(request, "en") == false && prompts == 1 && moves == 0 && fs::exists(file));
    approved = true;
    editOnPrompt = true;
    check(fails(io, request, "changed") && moves == 0 && readFile(file) == "External edit");
    editOnPrompt = false;
    fs::rename(file, recycled);
    check(fails(io, request, "missing"));
    writeFile(recycled, "# Title\nBody");
    std::error_code ec;
    fs::create_symlink(recycled, file, ec);
    if (!ec) {
        check(fails(io, request, "changed") && moves == 0);
        fs::remove(file);
    }
    fs::rename(recycled, file);
    const Json reload = {{"op","reload"}, {"key", doc["nativeId"]}};
    unavailable = true;
    check(fails(io, request, "trash") && fs::exists(file));
    Library afterFailure(home, {});
    check(afterFailure.execute(reload, "en")["txt"] == request["base"]);
    unavailable = false;
    check(io.execute(request, "en") == true && !fs::exists(file) && readFile(recycled) == request["base"]);
    writeFile(file, "# Title\nBody");
    Library afterSuccess(home, {});
    check(fails(io, request, "missing") && fails(afterSuccess, reload, "missing") && moves == 2);
    const auto reopened = afterSuccess.open(file).at("docs");
    const auto newKey = reopened.at(0).at("nativeId");
    const Json lookup = {{"op", "reload"}, {"key", newKey}};
    Json persist = {{"op", "persist"}, {"state", {{"docs", reopened}}}, {"forget", newKey}};
    afterSuccess.execute(persist, "en");
    check(afterSuccess.execute(lookup, "en")["txt"] == "# Title\nBody");
    persist["state"]["docs"] = Json::array({{{"path", "untitled.md"}, {"txt", ""}}});
    afterSuccess.execute(persist, "en");
    Library afterRemoval(home, {});
    check(fails(afterRemoval, lookup, "missing") && readFile(file) == "# Title\nBody");
}
int main() {
    check(chinese("zh-Hant-TW") && chinese("zh_CN") && chinese("zh-HK") && chinese("zh") &&
          chinese("yue-Hant"));
    check(!chinese("en-US") && !chinese("ja-JP") && !chinese("") && !chinese("az"));
    auto dir =
        fs::temp_directory_path() /
        ("aurora-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir / "books");
    checkTrash(dir);
    auto p = dir / "books" / fs::u8path("笔记.md");
    writeFile(p, "\xef\xbb\xbf# Start\r\nLetter");
    Library io(dir / "state", [&](auto, auto) { return dir / "new.md"; });
    auto batch = io.open(dir / "books");
    auto doc = batch["docs"].at(0);
    check(doc["txt"] == "# Start\nLetter");
    Json save = {
        {"op", "save"}, {"key", doc["nativeId"]}, {"base", doc["txt"]}, {"text", "你好\nAurora"}};
    io.execute(save, "en");
    check(readFile(p) == "\xef\xbb\xbf你好\r\nAurora");
    bool rejected = false;
    try {
        io.execute(save, "en");
    } catch (std::exception &e) {
        rejected = string(e.what()) == "changed";
    }
    check(rejected);
    io.execute({{"op", "saveAs"}, {"name", "draft.md"}, {"text", "ok"}}, "en");
    check(readFile(dir / "new.md") == "ok");
    string bytes("\0\xff"
                 "A",
                 3);
    check(decode64(base64(bytes)) == bytes);
    Json img = {
        {"op", "paste"}, {"name", "images/a.png"}, {"key", doc["nativeId"]}, {"data", base64(bytes)}};
    io.execute(img, "zh");
    check(readFile(p.parent_path() / "images/a.png") == bytes);
    img["op"] = "image";
    img["name"] = "../a.png";
    rejected = false;
    try {
        io.execute(img, "en");
    } catch (...) {
        rejected = true;
    }
    check(rejected);
    io.execute({{"op", "persist"}, {"state", {{"docs", batch["docs"]}, {"lang", "zh"}}}}, "en");
    const auto key = io.execute({{"op", "storeFont"}, {"data", base64(bytes)}}, "zh");
    Library restored(dir / "state", {});
    check(restored.execute({{"op", "readFont"}, {"key", key}}, "en") == base64(bytes));
    rejected = false;
    try {
        restored.execute({{"op", "readFont"}, {"key", "../files"}}, "zh");
    } catch (...) {
        rejected = true;
    }
    check(rejected);
    check(restored.execute({{"op", "boot"}}, "fr").at("state").at("lang") == "zh");
    fs::remove_all(dir);
    std::cout << "OK\n";
}
