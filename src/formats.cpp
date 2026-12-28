#include "formats.hpp"
#include "markdown.hpp"
#include <md4c/md4c-html.h>
#include <miniz/miniz.h>
#include <pugixml/pugixml.hpp>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstring>
#include <ctime>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string_view>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filter.h>
#include <filterr.h>
#include <ntquery.h>
#endif

namespace aurora {
namespace {
using std::runtime_error;
using std::string_view;
using std::to_string;
using Node = pugi::xml_node;
using Xml = pugi::xml_document;
using Row = std::vector<string>;
using Rows = std::vector<Row>;

constexpr size_t fileLimit = 16'000'000;
constexpr size_t noteLimit = 8u << 20;
constexpr size_t entryLimit = 16u << 20;
constexpr size_t expandedLimit = 48u << 20;
constexpr size_t bundleLimit = 128u << 20;
constexpr size_t cellLimit = 250'000;

void limit(size_t value, size_t maximum = noteLimit) {
    if (value > maximum)
        throw runtime_error("too-large");
}
void check(bool ok) {
    if (!ok)
        throw runtime_error("format");
}
string lower(string value) {
    for (char &ch : value)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}
string trimmed(string_view s) {
    const auto i = s.find_first_not_of(" \t\r\n");
    return i == string::npos ? "" : string(s.substr(i, s.find_last_not_of(" \t\r\n") - i + 1));
}
void paragraph(string &out, const string &text) {
    if (text.empty())
        return;
    limit(out.size() + text.size() + (out.empty() ? 0 : 2));
    if (!out.empty())
        out += "\n\n";
    out += text;
}
string extension(const string &name) {
    auto pos = name.rfind('.');
    return pos == string::npos ? "" : lower(name.substr(pos + 1));
}
string imageType(const string &name) {
    string ext = extension(name);
    if (ext == "jpg")
        return "jpeg";
    if (ext == "jpeg" || ext == "gif" || ext == "png" || ext == "webp")
        return ext;
    return "";
}
bool safePath(const string &name) {
    if (name.empty() || name.front() == '/' || name.find_first_of("\\:") != string::npos ||
        name.find('\0') != string::npos || name.size() > 1024)
        return false;
    for (size_t i = 0; i < name.size();) {
        auto end = name.find('/', i);
        const auto part = name.substr(i, end - i);
        if (part.empty() || part == ".." || part == "." || part.back() == ' ' || part.back() == '.')
            return false;
        if (end == string::npos)
            break;
        i = end + 1;
    }
    return name.back() != '/';
}
bool allowedLink(const string &href) {
    if (href.empty() || href.find_first_of("\\\t\r\n") != string::npos || href.front() == '/')
        return false;
    const auto colon = href.find(':');
    if (colon == string::npos)
        return true;
    auto scheme = lower(href.substr(0, colon));
    return scheme == "http" || scheme == "https" || scheme == "mailto";
}
string escapeXml(string_view value, const char *lineBreak = "\n") {
    string out;
    for (unsigned char c : value) {
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\n':
            out += lineBreak;
            break;
        default:
            if (c >= 32 || c == '\t')
                out += char(c);
            break;
        }
    }
    return out;
}
// MD4C provides the same named character references used in HTML.
string unescape(string_view text) {
    string result;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '&') {
            const auto entity = text.substr(i, 34);
            const auto end = entity.find(';');
            if (end != string_view::npos && end > 1 &&
                entity.substr(1, end - 1)
                        .find_first_not_of(
                            "#0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") ==
                    string_view::npos) {
                result += decodeEntity(entity.substr(0, end + 1));
                i += end;
                continue;
            }
        }
        result += text[i];
    }
    return result;
}

struct Zip {
    mz_zip_archive archive{};
    Zip(const Zip &) = delete;
    Zip &operator=(const Zip &) = delete;
    Zip() { check(mz_zip_writer_init_heap(&archive, 0, 0)); }
    ~Zip() { mz_zip_writer_end(&archive); }
    void add(const char *name, const string &bytes, unsigned level = 6) {
        // Some ebook readers identify the format from the first local header,
        // without looking up the size in the ZIP central directory.
        string_view view = bytes;
        auto read = [](void *data, mz_uint64 offset, void *buf, size_t n) -> size_t {
            const auto &v = *static_cast<string_view *>(data);
            if (offset >= v.size())
                return 0;
            n = std::min(n, v.size() - size_t(offset));
            std::memcpy(buf, v.data() + offset, n);
            return n;
        };
        check(mz_zip_writer_add_read_buf_callback(&archive, name, read, &view, view.size(), nullptr,
                                                  nullptr, 0, level | MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE,
                                                  nullptr, 0, nullptr, 0));
    }
    string finish() {
        void *memory = nullptr;
        size_t length = 0;
        check(mz_zip_writer_finalize_heap_archive(&archive, &memory, &length));
        std::unique_ptr<void, decltype(&mz_free)> hold(memory, mz_free);
        return string(static_cast<char *>(memory), length);
    }
};

using Entries = std::map<string, string>;
Entries readArchive(const string &bytes) {
    // Only materialize the text parts in memory. Neither entry names nor
    // document relationships are used to open files on the host.
    struct Reader {
        mz_zip_archive zip{};
        ~Reader() { mz_zip_reader_end(&zip); }
    } archive;
    auto &zip = archive.zip;
    check(mz_zip_reader_init_mem(&zip, bytes.data(), bytes.size(),
                                 MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY));
    limit(mz_zip_reader_get_num_files(&zip), 65536);
    Entries entries;
    size_t total = 0;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
        mz_zip_archive_file_stat info;
        check(mz_zip_reader_file_stat(&zip, i, &info));
        const string name(info.m_filename);
        const auto ext = extension(name);
        if (info.m_is_directory || (ext != "xml" && ext != "opf" && ext != "xhtml" && ext != "html" &&
                                    ext != "htm" && ext != "xhtm" && ext != "rels"))
            continue;
        check(safePath(name) && mz_zip_reader_get_filename(&zip, i, nullptr, 0) == name.size() + 1);
        limit(info.m_uncomp_size, entryLimit);
        total += size_t(info.m_uncomp_size);
        limit(total, expandedLimit);
        string part(size_t(info.m_uncomp_size), '\0');
        check(mz_zip_reader_extract_to_mem(&zip, i, part.data(), part.size(), 0));
        check(entries.emplace(name, std::move(part)).second);
    }
    return entries;
}
const string &part(const Entries &entries, const string &name) {
    auto it = entries.find(name);
    check(it != entries.end());
    return it->second;
}

string_view local(string_view name) {
    auto pos = name.find(':');
    return pos == string::npos ? name : name.substr(pos + 1);
}
string attr(Node node, string_view key) {
    for (auto a : node.attributes())
        if (local(a.name()) == key)
            return a.value();
    return "";
}
Node child(Node node, string_view tag) {
    for (auto c : node.children())
        if (local(c.name()) == tag)
            return c;
    return {};
}
template <class F> void walk(Node node, const F &fn, unsigned depth = 0) {
    limit(depth, 128);
    for (auto c : node.children()) {
        fn(c);
        if (c.first_child())
            walk(c, fn, depth + 1);
    }
}
Xml xml(const string &source) {
    Xml document;
    check(
        document.load_buffer(source.data(), source.size(),
                             pugi::parse_default | pugi::parse_ws_pcdata_single | pugi::parse_doctype));
    for (auto child : document.children())
        check(child.type() != pugi::node_doctype);
    return document;
}
string inner(Node node, string_view tag = {}) {
    string result;
    walk(node, [&](Node c) {
        if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata) {
            if (tag.empty() || local(c.parent().name()) == tag)
                result += c.value();
        } else if (local(c.name()) == "line-break" || local(c.name()) == "br")
            result += '\n';
        else if (local(c.name()) == "tab")
            result += '\t';
    });
    return result;
}
size_t number(const string &s, size_t fallback = 0) {
    size_t n;
    auto r = std::from_chars(s.data(), s.data() + s.size(), n);
    return (r.ec == std::errc() && r.ptr == s.data() + s.size()) ? n : fallback;
}
bool natural(string_view a, string_view b) {
    size_t i = 0;
    for (; i < std::min(a.size(), b.size()); ++i) {
        if (a[i] >= '0' && a[i] <= '9' && b[i] >= '0' && b[i] <= '9') {
            const auto da = std::min(a.find_first_not_of("0123456789", i), a.size()) - i;
            const auto db = std::min(b.find_first_not_of("0123456789", i), b.size()) - i;
            if (da != db)
                return da < db;
            if (auto cmp = a.substr(i, da).compare(b.substr(i, db)))
                return cmp < 0;
            i += da - 1;
        } else if (a[i] != b[i])
            return a[i] < b[i];
    }
    return a.size() < b.size();
}
Row numberedParts(const Entries &entries, const string &prefix) {
    Row paths;
    for (const auto &[name, data] : entries) {
        if (name.compare(0, prefix.size(), prefix) != 0 || extension(name) != "xml")
            continue;
        auto suffix = name.substr(prefix.size(), name.size() - prefix.size() - 4);
        if (!suffix.empty() && suffix.find_first_not_of("0123456789") == string::npos)
            paths.push_back(name);
    }
    std::sort(paths.begin(), paths.end(), natural);
    return paths;
}

class Table {
    Rows rows;
    size_t cols = 0, content = 0;

  public:
    void add(Row row, size_t times = 1) {
        limit(times, cellLimit);
        cols = std::max(cols, row.size());
        limit((rows.size() + times) * std::max<size_t>(1, cols), cellLimit);
        for (const auto &item : row)
            content += times * item.size();
        limit(content);
        if (times == 1)
            rows.push_back(std::move(row));
        else
            rows.insert(rows.end(), times, row);
    }
    string render() const {
        if (!cols)
            return "";
        string result;
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto &row = rows[i];
            if (i)
                result += '\n';
            result += '|';
            for (size_t j = 0; j < cols; ++j) {
                result += ' ';
                if (j < row.size()) {
                    for (char ch : row[j]) {
                        if (ch == '|')
                            result += '\\';
                        result += ch == '\n' || ch == '\r' ? ' ' : ch;
                    }
                }
                result += " |";
            }
            if (i == 0) {
                result += "\n|";
                for (size_t j = 0; j < cols; ++j)
                    result += " --- |";
            }
            limit(result.size());
        }
        return result;
    }
};
string csv(const string &text, char sep) {
    Table table;
    Row row(1);
    bool quoted = false;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c == '"') {
            if (quoted && i + 1 < text.size() && text[i + 1] == '"') {
                row.back() += '"';
                ++i;
            } else
                quoted = !quoted;
        } else if (!quoted && c == sep) {
            limit(row.size() + 1, cellLimit);
            row.emplace_back();
        } else if (!quoted && c == '\n') {
            table.add(std::move(row));
            row = Row(1);
        } else
            row.back() += c;
    }
    check(!quoted);
    if (!text.empty() && text.back() != '\n')
        table.add(std::move(row));
    return table.render();
}
string xlsx(const Entries &entries) {
    Row shared, names;
    if (entries.count("xl/sharedStrings.xml"))
        walk(xml(part(entries, "xl/sharedStrings.xml")), [&](Node n) {
            if (local(n.name()) == "si")
                shared.push_back(inner(n, "t"));
        });
    if (entries.count("xl/workbook.xml"))
        walk(xml(part(entries, "xl/workbook.xml")), [&](Node n) {
            if (local(n.name()) == "sheet")
                names.push_back(attr(n, "name"));
        });
    string result;
    size_t sheet = 0;
    for (const auto &name : numberedParts(entries, "xl/worksheets/sheet")) {
        Table table;
        walk(xml(part(entries, name)), [&](Node n) {
            if (local(n.name()) != "row")
                return;
            Row row;
            size_t bytes = 0;
            for (Node c : n.children()) {
                if (local(c.name()) != "c")
                    continue;
                size_t col = 0;
                for (char letter : attr(c, "r")) {
                    if (letter < 'A' || letter > 'Z')
                        break;
                    col = col * 26 + letter - 'A' + 1;
                    limit(col, 16384);
                }
                if (!col)
                    col = row.size() + 1;
                limit(col, 16384);
                const auto kind = attr(c, "t");
                auto value = inner(c, kind == "inlineStr" ? "t" : "v");
                if (kind == "s") {
                    auto index = number(value, shared.size());
                    value = index < shared.size() ? shared[index] : "";
                }
                bytes += value.size();
                limit(bytes);
                if (row.size() < col)
                    row.resize(col);
                row[col - 1] = std::move(value);
            }
            if (!row.empty())
                table.add(std::move(row));
        });
        paragraph(result, "## " + (sheet < names.size() && !names[sheet].empty()
                                       ? names[sheet]
                                       : "Sheet " + to_string(sheet + 1)));
        paragraph(result, table.render());
        ++sheet;
    }
    return result;
}
string ods(const Xml &document) {
    string result;
    size_t sheet = 0;
    walk(document, [&](Node n) {
        if (local(n.name()) != "table")
            return;
        ++sheet;
        const string name = attr(n, "name");
        paragraph(result, "## " + (name.empty() ? "Sheet " + to_string(sheet) : name));
        Table table;
        walk(n, [&](Node r) {
            if (local(r.name()) != "table-row")
                return;
            Row row;
            // Calc pads trailing blank cells and rows with very large repeat counts.
            size_t pending = 0, bytes = 0;
            for (Node c : r.children()) {
                if (local(c.name()) != "table-cell" && local(c.name()) != "covered-table-cell")
                    continue;
                const auto value = inner(c);
                const auto count = number(attr(c, "number-columns-repeated"), 1);
                if (value.empty()) {
                    pending += std::min(count, cellLimit + 1);
                    continue;
                }
                limit(count, cellLimit);
                limit(row.size() + pending + count, cellLimit);
                bytes += count * value.size();
                limit(bytes);
                row.resize(row.size() + pending);
                row.insert(row.end(), count, value);
                pending = 0;
            }
            if (!row.empty())
                table.add(std::move(row), number(attr(r, "number-rows-repeated"), 1));
        });
        paragraph(result, table.render());
    });
    return result;
}
string office(const Entries &entries, const string &ext) {
    string out;
    if (ext == "xlsx")
        return xlsx(entries);
    if (ext == "pptx") {
        size_t slide = 0;
        for (const auto &name : numberedParts(entries, "ppt/slides/slide")) {
            bool first = true;
            ++slide;
            walk(xml(part(entries, name)), [&](Node n) {
                if (local(n.name()) != "p")
                    return;
                const auto text = trimmed(inner(n, "t"));
                if (text.empty())
                    return;
                paragraph(out, first ? "## " + text : text);
                first = false;
            });
            if (first)
                paragraph(out, "## Slide " + to_string(slide));
        }
        return out;
    }
    const bool word = ext == "docx";
    auto document = xml(part(entries, word ? "word/document.xml" : "content.xml"));
    if (ext == "ods")
        return ods(document);
    walk(document, [&](Node n) {
        auto tag = local(n.name());
        if (tag != "p" && tag != "h")
            return;
        const auto value = inner(n, word ? "t" : "");
        if (value.empty())
            return;
        size_t level = 0;
        if (word) {
            auto props = child(n, "pPr");
            auto style = lower(attr(child(props, "pStyle"), "val"));
            if (style.compare(0, 7, "heading") == 0)
                level = number(trimmed(style.substr(7)), 1);
            else if (style == "title")
                level = 1;
            else if (auto outline = child(props, "outlineLvl"))
                level = number(attr(outline, "val")) + 1;
        } else if (tag == "h")
            level = number(attr(n, "outline-level"), 1);
        paragraph(out, level ? string(std::min<size_t>(6, level), '#') + ' ' + value : value);
    });
    return out;
}

// Tolerate ordinary HTML (including unclosed <p> and <br>), as well as EPUB
// XHTML. Convert only text and a small set of formatting tags. Never request an
// embedded image, execute a script, resolve a DTD or open an external link.
string htmlText(const string &source) {
    string out, closingLink;
    bool pre = false, pendingSpace = false;
    std::vector<unsigned> lists;
    auto separator = [&](size_t lines = 2) {
        pendingSpace = false;
        if (out.empty())
            return;
        while (!out.empty() && out.back() == ' ')
            out.pop_back();
        size_t n = 0;
        while (n < out.size() && out[out.size() - 1 - n] == '\n')
            ++n;
        if (n < lines)
            out.append(lines - n, '\n');
    };
    auto emit = [&](const string &s) {
        if (pendingSpace && !out.empty() && out.back() != '\n' && out.back() != ' ')
            out += ' ';
        pendingSpace = false;
        out += s;
        limit(out.size());
    };
    auto text = [&](string_view v) {
        auto s = unescape(v);
        if (pre) {
            emit(s);
            return;
        }
        size_t i = 0;
        while (i < s.size()) {
            const auto end = s.find_first_of(" \t\r\n", i);
            if (end != i)
                emit(s.substr(i, end - i));
            if (end == string::npos)
                break;
            pendingSpace = true;
            i = end + 1;
        }
    };
    auto folded = lower(source);
    for (size_t pos = 0; pos < source.size();) {
        size_t left = source.find('<', pos);
        text(string_view(source).substr(pos, left - pos));
        if (left == string::npos)
            break;
        if (source.compare(left, 4, "<!--") == 0) {
            auto end = source.find("-->", left + 4);
            if (end == string::npos)
                break;
            pos = end + 3;
            continue;
        }
        bool close = left + 1 < source.size() && source[left + 1] == '/';
        const size_t start = left + (close ? 2 : 1);
        size_t at = start;
        while (at < source.size() && std::isalnum(static_cast<unsigned char>(source[at])))
            ++at;
        if (at == start && folded[start] != '!' && folded[start] != '?') {
            emit("<");
            pos = left + 1;
            continue;
        }
        auto tag = folded.substr(start, at - start);
        char quote = 0;
        size_t right = at;
        for (; right < source.size(); ++right) {
            const auto ch = source[right];
            if (quote) {
                if (ch == quote)
                    quote = 0;
            } else if (ch == '"' || ch == '\'')
                quote = ch;
            else if (ch == '>')
                break;
        }
        if (right == source.size())
            break;
        pos = right + 1;
        if (!close && (tag == "script" || tag == "style" || tag == "head" || tag == "svg" ||
                       tag == "iframe" || tag == "object" || tag == "form" || tag == "video" ||
                       tag == "audio" || tag == "picture" || tag == "template")) {
            if (source[right - 1] == '/')
                continue;
            auto end = folded.find("</" + tag, pos);
            if (end == string::npos)
                break;
            pos = end;
        } else if (tag == "pre") {
            if (!close) {
                separator();
                emit("~~~\n");
                pre = true;
            } else {
                pre = false;
                separator(1);
                emit("~~~");
                separator();
            }
        } else if (tag == "br" && !close)
            separator(1);
        else if (pre)
            continue;
        else if (tag == "p" || tag == "div" || tag == "section" || tag == "article" || tag == "hr") {
            separator(lists.empty() ? 2 : 1);
            if (tag == "hr") {
                emit("---");
                separator();
            }
        } else if (tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6') {
            separator();
            if (!close)
                emit(string(tag[1] - '0', '#') + " ");
        } else if (tag == "ol" || tag == "ul") {
            if (!close)
                lists.push_back(tag == "ol" ? 1 : 0);
            else if (!lists.empty())
                lists.pop_back();
            separator(lists.empty() ? 2 : 1);
        } else if (tag == "li" && !close) {
            separator(1);
            if (!lists.empty() && lists.back())
                emit(to_string(lists.back()++) + ". ");
            else
                emit("- ");
        } else if (tag == "tr")
            separator(1);
        else if ((tag == "td" || tag == "th") && close)
            emit("\t");
        else if (tag == "blockquote" && !close) {
            separator();
            emit("> ");
        } else if (tag == "em" || tag == "i")
            emit("*");
        else if (tag == "b" || tag == "strong")
            emit("**");
        else if (tag == "del" || tag == "s")
            emit("~~");
        else if (tag == "code")
            emit(string(1, char(96)));
        else if (tag == "a" && !close) {
            string_view attrs = string_view(folded).substr(at, right - at);
            size_t key = attrs.find("href");
            if (key == string::npos)
                continue;
            key = attrs.find_first_not_of(" \t\r\n", key + 4);
            if (key == string::npos || attrs[key] != '=')
                continue;
            auto p = attrs.find_first_not_of(" \t\r\n", key + 1);
            if (p == string::npos)
                continue;
            const char q = attrs[p];
            bool quoted = q == '"' || q == '\'';
            p += quoted;
            const auto end = quoted ? attrs.find(q, p) : attrs.find_first_of(" \t\r\n", p);
            auto url = unescape(string_view(source).substr(at, right - at).substr(p, end - p));
            if (allowedLink(url) && url.find_first_of("<>") == string::npos) {
                emit("[");
                closingLink = "](<" + url + ">)";
            }
        } else if (tag == "a" && close && !closingLink.empty()) {
            emit(closingLink);
            closingLink.clear();
        }
    }
    return trimmed(out);
}

string epubText(const Entries &entries) {
    Row chapters;
    if (entries.count("META-INF/container.xml")) {
        const auto container = xml(part(entries, "META-INF/container.xml"));
        const auto opf =
            attr(child(child(container.document_element(), "rootfiles"), "rootfile"), "full-path");
        if (entries.count(opf)) {
            const auto manifest = xml(part(entries, opf));
            std::map<string, string> items;
            const auto base = fs::u8path(opf).parent_path();
            for (auto item : child(manifest.document_element(), "manifest").children()) {
                auto href = attr(item, "href");
                if (auto fragment = href.find('#'); fragment != string::npos)
                    href.resize(fragment);
                if (href.empty() || href.find(':') != string::npos || href.front() == '/')
                    continue;
                const string name =
                    (base / fs::u8path(decodeURL(href))).lexically_normal().generic_u8string();
                if (entries.count(name))
                    items.emplace(attr(item, "id"), name);
            }
            std::set<string> used;
            for (auto n : child(manifest.document_element(), "spine").children()) {
                auto item = items.find(attr(n, "idref"));
                if (item != items.end() && used.insert(item->second).second)
                    chapters.push_back(item->second);
            }
        }
    }
    if (chapters.empty()) {
        for (const auto &[name, body] : entries) {
            auto ext = extension(name);
            if (ext == "xhtml" || ext == "html" || ext == "htm" || ext == "xhtm")
                chapters.push_back(name);
        }
        std::sort(chapters.begin(), chapters.end(), natural);
    }
    string out;
    for (const auto &name : chapters)
        paragraph(out, htmlText(part(entries, name)));
    return out;
}

#ifdef _WIN32
string pdfText(const Path &path) {
    // Windows Search IFilter is optional. Do not make Query.dll a startup
    // dependency on systems which do not have the search component installed.
    struct Module {
        HMODULE library = LoadLibraryExW(L"Query.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        ~Module() {
            if (library)
                FreeLibrary(library);
        }
    } module;
    auto load =
        module.library
            ? reinterpret_cast<decltype(&LoadIFilter)>(GetProcAddress(module.library, "LoadIFilter"))
            : nullptr;
    IFilter *raw = nullptr;
    if (!load || FAILED(load(path.c_str(), nullptr, reinterpret_cast<void **>(&raw))) || !raw)
        throw runtime_error("pdf");
    auto release = [](IFilter *p) { p->Release(); };
    std::unique_ptr<IFilter, decltype(release)> filter(raw, release);
    ULONG flags = 0;
    if (FAILED(filter->Init(IFILTER_INIT_CANON_SPACES | IFILTER_INIT_CANON_HYPHENS |
                                IFILTER_INIT_HARD_LINE_BREAKS | IFILTER_INIT_DISABLE_EMBEDDED,
                            0, nullptr, &flags)))
        throw runtime_error("pdf");
    std::wstring text;
    for (size_t chunks = 0;; ++chunks) {
        limit(chunks, cellLimit);
        STAT_CHUNK chunk{};
        auto hr = filter->GetChunk(&chunk);
        if (hr == FILTER_E_END_OF_CHUNKS)
            break;
        if (FAILED(hr))
            throw runtime_error("pdf");
        if (!(chunk.flags & CHUNK_TEXT))
            continue;
        if (!text.empty() && chunk.breakType != CHUNK_NO_BREAK)
            text += chunk.breakType >= CHUNK_EOP ? L'\n' : L' ';
        for (;;) {
            wchar_t buf[4096];
            ULONG n = 4096;
            hr = filter->GetText(&n, buf);
            if (hr == FILTER_E_NO_MORE_TEXT)
                break;
            if (FAILED(hr) || n > 4096)
                throw runtime_error("pdf");
            text.append(buf, n);
            limit(text.size());
            if (!n || hr == FILTER_S_LAST_TEXT)
                break;
        }
    }
    auto result = trimmed(pugi::as_utf8(text));
    if (result.empty() || result.compare(0, 5, "%PDF-") == 0)
        throw runtime_error("pdf");
    return result;
}
#endif

string plainImport(string data, const string &ext) {
    check(data.find('\0') == string::npos);
    if (data.compare(0, 3, "\xef\xbb\xbf") == 0)
        data.erase(0, 3);
    if (data.find('\r') != string::npos) {
        size_t out = 0;
        for (size_t i = 0; i < data.size(); ++i) {
            if (data[i] == '\r' && i + 1 < data.size() && data[i + 1] == '\n')
                ++i;
            data[out++] = data[i] == '\r' ? '\n' : data[i];
        }
        data.resize(out);
    }
    if (ext == "html" || ext == "htm")
        return htmlText(data);
    if (ext == "csv" || ext == "tsv")
        return csv(data, ext == "csv" ? ',' : '\t');
    if (ext == "xml" || ext == "json") {
        if (ext == "json") {
            size_t expanded = 0;
            auto value =
                nlohmann::ordered_json::parse(data, [&](int depth, Json::parse_event_t event, auto &) {
                    limit(size_t(depth), 128);
                    if (event != Json::parse_event_t::key)
                        expanded += 2 * depth + 1;
                    limit(expanded);
                    return true;
                });
            data = value.dump(2);
        }
        size_t maxFence = 2, run = 0;
        for (char ch : data) {
            run = ch == '~' ? run + 1 : 0;
            maxFence = std::max(maxFence, run);
        }
        const string fence(maxFence + 1, '~');
        return fence + ext + '\n' + data + '\n' + fence;
    }
    if (ext == "md" || ext == "markdown" || ext == "mdx" || ext == "mdown" || ext == "txt")
        return data;
    throw runtime_error("format");
}

using Blocks = std::vector<Block>;
string html(const string &title, const string &source, const Images &images, const string &lang) {
    string body = "<article>";
    auto append = [](const char *s, MD_SIZE n, void *dest) {
        static_cast<string *>(dest)->append(s, n);
    };
    check(md_html(source.data(), MD_SIZE(source.size()), append, &body,
                  MD_DIALECT_GITHUB | MD_FLAG_NOHTML, MD_HTML_FLAG_XHTML) == 0);
    body += "</article>";
    Xml document;
    check(document.load_buffer(body.data(), body.size(), pugi::parse_default | pugi::parse_ws_pcdata));
    size_t embedded = 0;
    walk(document, [&](Node node) {
        // <td/> is not an empty cell in HTML. Only emit self-closing void tags.
        const string_view tag = node.name();
        if (node.type() == pugi::node_element && !node.first_child() && tag != "br" && tag != "img" &&
            tag != "hr" && tag != "input")
            node.append_child(pugi::node_pcdata);
        if (auto href = node.attribute("href"); href && !allowedLink(href.value()))
            node.remove_attribute(href);
        if (auto src = node.attribute("src")) {
            string name = decodeURL(src.value());
            if (name.compare(0, 2, "./") == 0)
                name.erase(0, 2);
            auto entry = images.find(name);
            auto type = imageType(name);
            if (entry == images.end() || type.empty() || !safePath(name)) {
                node.remove_attribute(src);
                return;
            }
            embedded += entry->second.size();
            limit(embedded, bundleLimit);
            src.set_value(("data:image/" + type + ";base64," + base64(entry->second)).c_str());
        }
    });
    std::ostringstream out;
    out << "<!doctype html><html lang=\"" << lang << "\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src data:; "
           "style-src 'unsafe-inline'\">"
        << "<title>" << escapeXml(title) << "</title>"
        << "<style>body{max-width:825px;margin:3em auto;padding:0 1.5em;color:#172442;"
           "font:18px/1.76 system-ui,sans-serif}a{color:#008682}img{max-width:100%}"
           "pre,code{background:#f3f6fa;border-radius:.3em}pre{overflow:auto;padding:1em}"
           "table{border-collapse:collapse}th,td{border:1px solid #d9e0ea;padding:.3em .7em}"
           "blockquote{margin-left:0;border-left:3px solid "
           "#008682;padding-left:1em}</style></head><body>";
    document.document_element().print(out, "", pugi::format_raw);
    out << "</body></html>";
    return out.str();
}

string docx(const Blocks &blocks, const string &title) {
    Zip zip;
    zip.add("[Content_Types].xml",
            R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="xml" ContentType="application/xml"/>
<Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
<Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/>
<Override PartName="/docProps/core.xml" ContentType="application/vnd.openxmlformats-package.core-properties+xml"/>
</Types>)");
    zip.add("_rels/.rels",
            R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="docProps/core.xml"/>
</Relationships>)");
    zip.add(
        "docProps/core.xml",
        R"(<cp:coreProperties xmlns:cp="http://schemas.openxmlformats.org/package/2006/metadata/core-properties" xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>)" +
            escapeXml(title) + "</dc:title></cp:coreProperties>");
    zip.add("word/_rels/document.xml.rels",
            R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>
</Relationships>)");
    static const string ns = "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
    string styles =
        "<w:styles xmlns:w=\"" + ns +
        "\">"
        R"(<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>)";
    for (int i = 1; i <= 6; ++i) {
        string level = to_string(i);
        styles += "<w:style w:type=\"paragraph\" w:styleId=\"Heading" + level +
                  "\"><w:name w:val=\"heading " + level +
                  "\"/><w:basedOn w:val=\"Normal\"/>"
                  "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:keepNext/><w:outlineLvl w:val=\"" +
                  to_string(i - 1) + "\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"" + to_string(44 - 4 * i) +
                  "\"/></w:rPr></w:style>";
    }
    zip.add("word/styles.xml", styles + "</w:styles>");
    string body = "<w:document xmlns:w=\"" + ns + "\"><w:body>";
    for (auto &block : blocks) {
        body += "<w:p>";
        if (block.type == "heading")
            body += "<w:pPr><w:pStyle w:val=\"Heading" + to_string(block.level) + "\"/></w:pPr>";
        body += "<w:r><w:t xml:space=\"preserve\">" +
                escapeXml(block.plain(), "</w:t><w:br/><w:t xml:space=\"preserve\">") +
                "</w:t></w:r></w:p>";
    }
    zip.add("word/document.xml", body + "<w:sectPr/></w:body></w:document>");
    return zip.finish();
}

string odt(const Blocks &blocks) {
    Zip zip;
    zip.add("mimetype", "application/vnd.oasis.opendocument.text", 0);
    zip.add(
        "META-INF/manifest.xml",
        R"(<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2">
<manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.text"/>
<manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
</manifest:manifest>)");
    string content =
        R"(<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" office:version="1.2"><office:body><office:text>)";
    for (const auto &block : blocks) {
        string line = escapeXml(block.plain(), "<text:line-break/>");
        if (block.type == "heading")
            content +=
                "<text:h text:outline-level=\"" + to_string(block.level) + "\">" + line + "</text:h>";
        else
            content += "<text:p>" + line + "</text:p>";
    }
    zip.add("content.xml", content + "</office:text></office:body></office:document-content>");
    return zip.finish();
}
string epub(const Blocks &blocks, const string &title, const string &lang) {
    Zip zip;
    zip.add("mimetype", "application/epub+zip", 0);
    zip.add("META-INF/container.xml",
            R"(<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
<rootfiles><rootfile full-path="content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>)");
    std::random_device random;
    string id = "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx";
    for (auto &ch : id) {
        if (ch == 'x')
            ch = "0123456789abcdef"[random() % 16];
        else if (ch == 'y')
            ch = "89ab"[random() % 4];
    }
    const auto now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char modified[22]{};
    std::strftime(modified, sizeof(modified), "%Y-%m-%dT%H:%M:%SZ", &utc);
    const auto name = escapeXml(title);
    zip.add("content.opf",
            R"(<package version="3.0" xmlns="http://www.idpf.org/2007/opf" unique-identifier="book">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="book">urn:uuid:)" +
                id + "</dc:identifier><dc:title>" + name + "</dc:title><dc:language>" + lang +
                "</dc:language><meta property=\"dcterms:modified\">" + modified + R"(</meta></metadata>
<manifest><item id="main" href="note.xhtml" media-type="application/xhtml+xml"/>
<item id="toc" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest>
<spine><itemref idref="main"/></spine></package>)");
    const string header =
        R"(<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops" xml:lang=")" +
        lang + "\"><head><title>" + name + "</title></head><body>";
    zip.add("nav.xhtml", header + "<nav epub:type=\"toc\"><ol><li><a href=\"note.xhtml\">" + name +
                             "</a></li></ol></nav></body></html>");
    string body;
    for (auto &block : blocks) {
        const string tag = block.type == "heading" ? "h" + to_string(block.level) : "p";
        body += "<" + tag + ">" + escapeXml(block.plain(), "<br/>") + "</" + tag + ">";
    }
    zip.add("note.xhtml", header + body + "</body></html>");
    return zip.finish();
}

string rtf(const Blocks &blocks) {
    string out = "{\\rtf1\\ansi\\uc1\n";
    auto unicode = [&](unsigned unit) {
        out += "\\u" + to_string(unit > 32767 ? int(unit) - 65536 : int(unit)) + '?';
    };
    for (const auto &block : blocks) {
        if (block.type == "heading")
            out += "{\\b ";
        for (unsigned cp : pugi::as_wide(block.plain())) {
            if (cp > 65535) {
                cp -= 65536;
                unicode(0xd800 + (cp >> 10));
                unicode(0xdc00 + (cp & 1023));
            } else if (cp > 127)
                unicode(cp);
            else if (cp == '\n')
                out += "\\line ";
            else if (cp == '\t')
                out += "\\tab ";
            else if (cp >= 32) {
                if (cp == '{' || cp == '}' || cp == '\\')
                    out += '\\';
                out += static_cast<char>(cp);
            }
        }
        if (block.type == "heading")
            out += '}';
        out += "\\par\n";
    }
    return out + '}';
}
string tex(const Blocks &blocks, const string &lang) {
    const char *headings[] = {"",          "section",      "subsection",  "subsubsection",
                              "paragraph", "subparagraph", "subparagraph"};
    string out = lang == "zh" ? "\\documentclass{ctexart}\n" : "\\documentclass{article}\n";
    out += "\\begin{document}\n";
    for (const auto &block : blocks) {
        const bool heading = block.type == "heading";
        if (heading)
            out += string("\\") + headings[std::clamp(block.level, 1, 6)] + "*{";
        for (char c : block.plain()) {
            switch (c) {
            case '\\':
                out += "\\textbackslash{}";
                break;
            case '~':
                out += "\\textasciitilde{}";
                break;
            case '^':
                out += "\\textasciicircum{}";
                break;
            default:
                if (string_view("{}%#$_&").find(c) != string_view::npos)
                    out += '\\';
                out += c;
            }
        }
        if (heading)
            out += '}';
        out += "\n\n";
    }
    return out + "\\end{document}\n";
}
} // namespace

string importDocument(const Path &path) {
    const auto ext = extension(path.filename().u8string());
    string result;
#ifdef _WIN32
    if (ext == "pdf") {
        limit(fs::file_size(path), fileLimit);
        result = pdfText(path);
    } else
#endif
    {
        auto bytes = readFile(path, fileLimit);
        if (ext == "epub")
            result = epubText(readArchive(bytes));
        else if (ext == "docx" || ext == "xlsx" || ext == "pptx" || ext == "ods" || ext == "odt" ||
                 ext == "odp")
            result = office(readArchive(bytes), ext);
        else
            result = plainImport(std::move(bytes), ext);
    }
    limit(result.size());
    if (result.find_first_not_of(" \r\n\t") == string::npos)
        throw runtime_error("empty");
    check(result.find('\0') == string::npos);
    (void)Json(result).dump(); // Reject malformed UTF-8 before adding a document to the workspace.
    return result;
}

string exportDocument(const string &format, const string &title, const string &source,
                      const Images &images, const string &language) {
    limit(source.size());
    if (format == "md")
        return source;
    const string lang = chinese(language) ? "zh" : "en";
    if (format == "html")
        return html(title, source, images, lang);
    const auto blocks = markdown(source);
    if (format == "docx")
        return docx(blocks, title);
    if (format == "odt")
        return odt(blocks);
    if (format == "epub")
        return epub(blocks, title, lang);
    if (format == "rtf")
        return rtf(blocks);
    if (format == "tex")
        return tex(blocks, lang);
    if (format == "txt") {
        string text;
        for (const auto &block : blocks)
            paragraph(text, block.plain());
        return text;
    }
    throw runtime_error("format");
}

Images collectImages(Library &library, const string &nativeId, const string &source) {
    Images images;
    if (nativeId.empty())
        return images;
    std::set<string> seen;
    size_t bytes = 0;
    for (const auto &block : markdown(source)) {
        for (const auto &run : block.runs) {
            const string &name = run.image;
            if (!safePath(name) || imageType(name).empty() || !seen.insert(name).second)
                continue;
            string url;
            try {
                url = library.execute({{"op", "image"}, {"name", name}, {"key", nativeId}}, "")
                          .get<string>();
            } catch (const runtime_error &) {
                continue; // A moved or unreadable picture does not prevent exporting the note.
            }
            auto comma = url.find(',');
            if (comma == string::npos)
                continue;
            auto data = decode64(url.substr(comma + 1));
            bytes += data.size();
            limit(bytes, bundleLimit);
            images.emplace(name, std::move(data));
        }
    }
    return images;
}

string bundleDocument(const string &filename, const string &source, const Images &images) {
    const string name = fs::u8path(filename).filename().u8string();
    check(safePath(name));
    limit(source.size());
    size_t bytes = source.size();
    Zip zip;
    zip.add(name.c_str(), source);
    for (const auto &[path, data] : images) {
        if (!safePath(path) || imageType(path).empty() || path == name)
            continue;
        bytes += data.size();
        limit(bytes, bundleLimit);
        zip.add(path.c_str(), data);
    }
    return zip.finish();
}

} // namespace aurora
