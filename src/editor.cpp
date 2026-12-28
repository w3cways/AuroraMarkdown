#include "editor.hpp"
#include <algorithm>
#include <cctype>
#include <random>
#include <set>
#include <stdexcept>
#include <string_view>

namespace aurora {
namespace {

using std::runtime_error;
using std::string_view;
using Clock = std::chrono::steady_clock;
constexpr size_t maxVersions = 24, maxActions = 100, maxBytes = 4u << 20;

int64_t now() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

string newId() {
    static thread_local std::mt19937_64 random(std::random_device{}());
    return std::to_string(random());
}

string trim(const string &s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

string lower(string s) {
    for (auto &c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return s;
}

string leaf(const string &path) { return path.substr(path.rfind('/') + 1); }
string folder(const string &path) { return path.substr(0, path.rfind('/') + 1); }
string parentOf(const string &path) {
    auto slash = path.rfind('/');
    return slash == string::npos ? string{} : path.substr(0, slash);
}
string join(const string &parent, const string &name) { return parent.empty() ? name : parent + "/" + name; }
bool below(const string &path, const string &dir) {
    return dir.empty() || (path.size() > dir.size() && path[dir.size()] == '/' &&
                           path.compare(0, dir.size(), dir) == 0);
}

string stem(const string &name) {
    auto dot = name.rfind('.');
    if (dot != string::npos) {
        auto ext = lower(name.substr(dot));
        if (ext == ".md" || ext == ".txt" || ext == ".mdown" || ext == ".markdown" || ext == ".mdx")
            return name.substr(0, dot);
    }
    return name;
}

void checkName(const string &path) {
    for (size_t start = 0;;) {
        auto slash = path.find('/', start);
        auto part = path.substr(start, slash - start);
        if (part.empty() || part == "." || part == ".." || part.find('\0') != string::npos)
            throw runtime_error("path");
        if (slash == string::npos)
            break;
        start = slash + 1;
    }
}

string noteName(string path) {
    path = trim(path);
    checkName(path);
    if (path.find_first_of("\\:*?\"<>|\r\n") != string::npos || stem(leaf(path)).empty())
        throw runtime_error("path");
    if (stem(path) == path)
        path += ".md";
    return path;
}

string folderName(string name) {
    name = trim(name);
    checkName(name);
    if (name.find_first_of("/\\:*?\"<>|") != string::npos ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }))
        throw runtime_error("path");
    return name;
}

string uniqueName(const Json &docs, string path) {
    const auto base = stem(path);
    int i = 1;
    while (std::any_of(docs.begin(), docs.end(), [&](const Json &d) { return d.at("path") == path; }))
        path = base + " (" + std::to_string(i++) + ").md";
    return path;
}

Json note(string path, string body = "") {
    return {{"id", newId()}, {"path", std::move(path)}, {"txt", std::move(body)},
            {"versions", Json::array()}, {"time", now()}};
}

Json defaults() {
    return {{"recent", Json::array()}, {"closed", Json::array()}, {"folders", Json::array()},
            {"workspace", ""}, {"workspaceCollapsed", false},
            {"light", 0}, {"dark", 10}, {"appearance", "system"},
            {"lang", "system"}, {"size", 18}, {"leading", 1.76}, {"width", 825},
            {"spacing", 14}, {"indent", 0}, {"body", ""}, {"heading", ""}, {"code", ""},
            {"mark", 0}, {"zoom", 100}, {"sync", true}};
}

void samples(Json &state, bool zh) {
    auto &docs = state["docs"] = Json::array();
    if (zh) {
        docs.push_back(note("技术笔记/渲染流程.md", R"md(# 渲染流程

从本地文件到[实时预览](#实时预览)，整个过程都能离线完成。

```mermaid
flowchart LR
  A(读取文档) --> B(解析语法) --> C(渲染页面)
```

## 时间复杂度

$$T(n) = a n + b$$

## 代码示例

```javascript
function render(text) {
  return parse(text);
}
```

另见 [[编辑器设计]])md"));
        docs.push_back(note("技术笔记/接口规范.md", R"md(# 接口规范

## 返回结构

| 字段 | 类型 | 说明 |
|---|---|---|
| title | string | 文档标题 |
| body | string | 正文 |

## 调用流程

详见 [[渲染流程]]。)md"));
        docs.push_back(note("技术笔记/快速入门.md", R"md(# 快速入门

点一下段落就能修改 Markdown，点击别处即可收起源码。选择 **分栏** 查看整篇源码，选择 **阅读** 隐藏工具栏。

## 文件与历史

用文件夹图标打开工作区。按 Ctrl / ⌘ + S 保存当前的本地版本，点击右上角的时钟回看。首次保存时选择磁盘位置，已有文档可以直接保存或另存。

## 导航

用 [[编辑器设计]] 跳转到另一篇文档。试试命令面板里的专注模式和打字机滚动。)md"));
        docs.push_back(note("技术笔记/编辑器设计.md", R"md(# 编辑器设计

> 让注意力回到正在写的那一行。

## 要点

- 即时排版
- 键盘操作
- 离线优先

返回 [[渲染流程]]。)md"));
        docs.push_back(note("读书笔记/山野手记.md", R"md(# 山野手记

九月的清晨，我们沿着 **山脊线** 向北走。

> 雾散之前，山谷里只听得见风声。

## 随身清单

- [x] 相机与备用电池
- [x] 地形图
- [ ] 保温杯

## 路线

松林入口 → 观景台 → 北坡营地)md"));
    } else {
        docs.push_back(note("Engineering/Rendering.md", R"md(# Rendering pipeline

From a local file to a **live preview**, everything works offline.

```mermaid
flowchart LR
  A(Read file) --> B(Parse text) --> C(Render page)
```

## Time complexity

$$T(n) = a n + b$$

## Code example

```javascript
function render(text) {
  return parse(text);
}
```

See also [[Editor design]])md"));
        docs.push_back(note("Engineering/API.md", R"md(# API

| Field | Description |
|---|---|
| title | Document title |
| body | Content |)md"));
        docs.push_back(note("Engineering/Quick start.md", R"md(# Quick start

Select a paragraph to edit it. Press Escape to close the input. Choose **Split** to edit all the source at once.

Save with Ctrl or ⌘ + S. Open the clock to explore local snapshots.)md"));
        docs.push_back(note("Engineering/Editor design.md", R"md(# Editor design

> Keep the focus on the sentence at hand.

Return to [[Rendering]].)md"));
        docs.push_back(note("Journal/Field notes.md", R"md(# Field notes

- [x] Map
- [ ] Camera)md"));
    }
    docs[0]["versions"].push_back({{"txt", zh ? "# 渲染流程\n\n从本地文件到实时预览。" : "# Rendering pipeline"},
                                     {"time", now() - 3600000}});
    state["id"] = docs[0]["id"];
    for (size_t i = 0; i < 3; ++i)
        state["recent"].push_back(docs[i]["id"]);
    state["closed"].push_back(zh ? "读书笔记" : "Journal");
}

template <typename Array> auto findId(Array &items, const string &id) {
    return std::find_if(items.begin(), items.end(),
                        [&](const Json &v) { return v.at("id").get_ref<const string &>() == id; });
}

template <typename Array> auto &byId(Array &items, const string &id) {
    auto it = findId(items, id);
    if (it == items.end())
        throw runtime_error("missing");
    return *it;
}

void eraseValue(Json &list, const string &value) {
    list.erase(std::remove(list.begin(), list.end(), value), list.end());
}

void expandParents(Json &closed, const string &path) {
    closed.erase(std::remove_if(closed.begin(), closed.end(), [&](const Json &entry) {
        const auto &dir = entry.get_ref<const string &>();
        return path == dir || below(path, dir);
    }), closed.end());
}

// Empty folders are explicit. Existing workspaces supply the remaining
// ancestors through document paths. Only a physical source locks its parents.
struct FolderTree {
    struct Directory {
        std::vector<string> children;
        std::vector<const Json *> files;
        bool bound = false;
    };
    string root;
    std::map<string, Directory> dirs;
    std::set<string> files;
    std::vector<const Json *> others;

    explicit FolderTree(const Json &state) : root(state.value("workspace", "")) {
        dirs[root].bound = true;
        for (const auto &f : state.at("folders"))
            add(f.get_ref<const string &>(), false);
        const auto members = state.value("members", std::set<string>{});
        for (const auto &d : state.at("docs")) {
            const auto &path = d.at("path").get_ref<const string &>();
            files.insert(path);
            if (!d.value("nativeId", "").empty())
                add(parentOf(d.value("sourcePath", path)), true);
            if (below(path, root)) {
                auto parent = parentOf(path);
                add(parent, false);
                dirs.at(parent).files.push_back(&d);
            } else if (members.count(d.at("id").get_ref<const string &>())) {
                dirs.at(root).files.push_back(&d);
            } else {
                others.push_back(&d);
            }
        }
        for (const auto &[path, dir] : dirs)
            if (path != root)
                dirs.at(parentOf(path)).children.push_back(path);
    }

    void add(string path, bool bound) {
        if (!below(path, root))
            return;
        while (path != root) {
            auto [it, inserted] = dirs.try_emplace(path);
            if (!inserted && (!bound || it->second.bound))
                break;
            it->second.bound = bound;
            path = parentOf(path);
        }
    }

    const Directory &require(const string &path) const {
        if (!path.empty())
            checkName(path);
        auto it = dirs.find(path);
        if (it == dirs.end())
            throw runtime_error("missing");
        return it->second;
    }

    void checkFree(const string &path) const {
        if (dirs.count(path) || files.count(path))
            throw runtime_error("duplicate");
    }
};

// Stage only path strings and sidebar settings. Large document bodies and
// undo stacks stay in place, including when the workspace write fails.
struct FolderEdit {
    Editor &editor;
    Json folders, closed, collapsed;
    std::vector<std::pair<string *, string>> paths;

    explicit FolderEdit(Editor &e)
        : editor(e), folders(e.state.at("folders")), closed(e.state.at("closed")),
          collapsed(e.state.at("workspaceCollapsed")) {}

    void keep(const string &path) {
        if (!path.empty() && path != editor.state.at("workspace") &&
            std::find(folders.begin(), folders.end(), path) == folders.end())
            folders.push_back(path);
    }

    void reveal(const string &path) {
        collapsed = false;
        expandParents(closed, path);
    }

    void swap() {
        folders.swap(editor.state.at("folders"));
        closed.swap(editor.state.at("closed"));
        collapsed.swap(editor.state.at("workspaceCollapsed"));
        for (auto &[original, replacement] : paths)
            original->swap(replacement);
    }

    void commit(Json *moved = nullptr) {
        const bool bind = moved && !moved->value("nativeId", "").empty() && !moved->contains("sourcePath");
        if (bind)
            (*moved)["sourcePath"] = moved->at("path");
        swap();
        try {
            editor.persist();
        } catch (...) {
            swap();
            if (bind)
                moved->erase("sourcePath");
            throw;
        }
    }
};

void keepFirst(Json &list, size_t n) {
    if (list.size() > n)
        list.erase(list.begin() + n, list.end());
}

void remember(Json &d) {
    auto &versions = d.at("versions");
    if (versions.empty() || versions.front().at("txt") != d.at("txt")) {
        versions.insert(versions.begin(), Json{{"txt", d.at("txt")}, {"time", now()}});
        keepFirst(versions, maxVersions);
    }
}

bool boundary(string_view s, size_t pos) {
    return pos == s.size() || (static_cast<unsigned char>(s[pos]) & 0xc0) != 0x80;
}

Selection clamp(string_view text, Selection r) {
    r.start = std::min(r.start, text.size());
    r.end = std::clamp(r.end, r.start, text.size());
    while (r.start && !boundary(text, r.start))
        --r.start;
    while (r.end && !boundary(text, r.end))
        --r.end;
    return r;
}

} // namespace

Editor::Editor(Library &library, string locale) : library_(library), locale_(std::move(locale)) {
    auto boot = library_.execute({{"op", "boot"}}, locale_);
    state = std::move(boot.at("state"));
    if (!state.is_object())
        throw runtime_error("data");
    auto settings = defaults();
    for (auto &[key, value] : settings.items())
        if (!state.contains(key))
            state[key] = value;
    if (!state.at("folders").is_array())
        throw runtime_error("data");
    for (const auto &dir : state.at("folders"))
        if (!dir.is_string())
            throw runtime_error("data");
    if (!state.contains("docs")) {
        samples(state, zh());
        return;
    }
    auto &docs = state.at("docs");
    if (!docs.is_array() || docs.empty())
        throw runtime_error("data");
    std::set<string> ids;
    for (auto &d : docs) {
        if (!d.is_object() || !d.at("id").is_string() || !d.at("path").is_string() ||
            (d.contains("sourcePath") && !d.at("sourcePath").is_string()) ||
            !d.at("txt").is_string() || !ids.insert(d.at("id").get<string>()).second)
            throw runtime_error("data");
        if (!d.contains("versions"))
            d["versions"] = Json::array();
        if (!d.at("versions").is_array())
            throw runtime_error("data");
        if (!d.contains("time"))
            d["time"] = now();
    }
    if (!ids.count(state.value("id", "")))
        state["id"] = docs.front().at("id");
}

Json &Editor::doc() { return byId(state.at("docs"), state.at("id")); }
const Json &Editor::doc() const { return byId(state.at("docs"), state.at("id")); }
const string &Editor::text() const { return doc().at("txt").get_ref<const string &>(); }

bool Editor::zh() const {
    const auto lang = state.value("lang", "system");
    return lang == "system" ? chinese(locale_) : lang == "zh";
}
void Editor::setLocale(string locale) { locale_ = std::move(locale); }

void Editor::flush(const string &forget) {
    // Persist is synchronous and opens no dialogs. Lend it the JSON tree so
    // autosave does not copy every document and its snapshots on each edit.
    Json request{{"op", "persist"}, {"forget", forget}};
    auto &payload = request["state"];
    state.swap(payload);
    try {
        library_.execute(request, locale_);
    } catch (...) {
        state.swap(payload);
        throw;
    }
    state.swap(payload);
}

void Editor::persist() { flush({}); }

void Editor::activate(const string &id) {
    endTyping();
    auto &next = byId(state.at("docs"), id);
    if (dirty_) {
        remember(doc());
        dirty_ = false;
    }
    state["id"] = id;
    auto &recent = state.at("recent");
    eraseValue(recent, id);
    recent.insert(recent.begin(), Json(id));
    keepFirst(recent, 30);
    auto path = next.at("path").get<string>();
    expandParents(state.at("closed"), parentOf(path));
    if (state.contains("members")) {
        auto &members = state.at("members");
        if (std::find(members.begin(), members.end(), id) == members.end() &&
            path.find(state.value("workspace", "") + "/") != 0)
            state["showOther"] = true;
    }
}

void Editor::select(string id) {
    activate(id);
    persist();
}

std::vector<string> Editor::folderPaths() const {
    const FolderTree tree(state);
    std::vector<string> result;
    for (const auto &[path, dir] : tree.dirs)
        if (path != tree.root)
            result.push_back(path);
    return result;
}

std::vector<SidebarRow> Editor::sidebarRows() const {
    std::vector<SidebarRow> rows;
    if (state.value("workspaceCollapsed", false))
        return rows;
    const FolderTree tree(state);
    const auto closed = state.at("closed").get<std::set<string>>();
    auto files = [&](const std::vector<const Json *> &docs, int depth) {
        for (auto d : docs) {
            const auto &path = d->at("path").get_ref<const string &>();
            rows.push_back({SidebarRow::Document, depth, d->at("id"), leaf(path), path});
        }
    };
    auto visit = [&](auto &&self, const FolderTree::Directory &dir, int depth) -> void {
        for (const auto &path : dir.children) {
            const auto &child = tree.dirs.at(path);
            bool shut = closed.count(path) != 0;
            rows.push_back({SidebarRow::Folder, depth, path, leaf(path), path, shut, !child.bound});
            if (!shut)
                self(self, child, depth + 1);
        }
        files(dir.files, depth);
    };
    visit(visit, tree.dirs.at(tree.root), 0);
    if (!tree.others.empty()) {
        bool shut = !state.value("showOther", false);
        rows.push_back({SidebarRow::Other, 0, {}, {}, {}, shut});
        if (!shut)
            files(tree.others, 0);
    }
    return rows;
}

void Editor::create(string name, string body) {
    if (name.empty())
        name = zh() ? "未命名.md" : "Untitled.md";
    auto &docs = state.at("docs");
    name = noteName(name);
    const FolderTree tree(state);
    if (folder(name).empty())
        name = join(tree.root, name);
    name = uniqueName(docs, name);
    if (tree.dirs.count(name))
        throw runtime_error("duplicate");
    for (auto dir = parentOf(name); !dir.empty(); dir = parentOf(dir))
        if (tree.files.count(dir))
            throw runtime_error("duplicate");
    docs.push_back(note(name, std::move(body)));
    select(docs.back().at("id"));
}

void Editor::open(const Path &p) { integrate(library_.open(p)); }
void Editor::browse(bool folder) {
    integrate(library_.execute({{"op", folder ? "folder" : "open"}}, locale_));
}

void Editor::integrate(const Json &batch) {
    if (batch.is_null())
        return;
    if (batch.at("docs").empty())
        throw runtime_error("empty");
    auto &docs = state.at("docs");
    std::map<string, size_t> indices;
    for (size_t i = 0; i < docs.size(); ++i)
        if (docs[i].contains("nativeId"))
            indices[docs[i].at("nativeId")] = i;
    Json members = Json::array();
    for (auto &entry : batch.at("docs")) {
        auto key = entry.at("nativeId").get<string>();
        auto [it, inserted] = indices.emplace(key, docs.size());
        if (inserted)
            docs.push_back(note(entry.at("path")));
        auto &d = docs[it->second];
        // Opening one file supplies just its basename. Keep any fuller
        // source label from a folder scan and the user's logical placement.
        const string source = entry.at("path");
        string path = d.at("path");
        if (!folder(source).empty()) {
            if (d.contains("sourcePath"))
                d["sourcePath"] = source;
            else
                path = source;
        }
        // An external change never supersedes an unsaved local draft. Keep its
        // old base too, so Save still detects the conflict.
        if (!d.value("changed", false) || d.at("txt") == entry.at("txt")) {
            if (d.at("txt") != entry.at("txt"))
                histories_.erase(d.at("id").get<string>());
            d.update(entry);
            d["base"] = entry.at("txt");
            d["changed"] = false;
        }
        d["path"] = std::move(path);
        members.push_back(d.at("id"));
    }
    if (!batch.value("workspace", "").empty()) {
        state["workspace"] = batch.at("workspace");
        state["members"] = members;
        state["workspaceCollapsed"] = false;
    }
    select(members.front());
}

bool Editor::save(bool as, string name) {
    const auto &active = doc();
    const string id = active.at("id"), key = active.value("nativeId", "");
    const string path = active.at("path"), content = text();
    if (name.empty())
        name = leaf(path);
    string sibling = key;
    if (sibling.empty()) {
        for (const auto &d : state.at("docs"))
            if (d.contains("nativeId") && folder(d.at("path")) == folder(path)) {
                sibling = d.at("nativeId");
                break;
            }
    }
    const auto saved = library_.execute({{"op", as ? "saveAs" : "save"}, {"key", key},
                                         {"sibling", sibling}, {"name", name}, {"text", content},
                                         {"base", active.value("base", "")}}, locale_);
    if (saved.is_null())
        return false;

    auto &docs = state.at("docs");
    const string newKey = saved.at("nativeId");
    if (newKey != key) {
        // Save As can target a file already represented in this workspace.
        // Preserve the previous draft and its undo stack as a detached copy.
        auto it = std::find_if(docs.begin(), docs.end(), [&](const Json &d) {
            return d.at("id") != id && d.value("nativeId", "") == newKey;
        });
        if (it != docs.end()) {
            const string previous = it->at("id");
            if (it->value("changed", false) || !it->at("versions").empty() || histories_.count(previous)) {
                it->erase("nativeId");
                it->erase("sourcePath");
                it->erase("base");
                it->erase("eol");
                it->at("path") = uniqueName(docs, stem(leaf(it->at("path"))) +
                                                    (zh() ? " (副本).md" : " (copy).md"));
            } else {
                docs.erase(it);
                eraseValue(state.at("recent"), previous);
                if (state.contains("members")) {
                    auto &members = state.at("members");
                    eraseValue(members, previous);
                    if (std::find(members.begin(), members.end(), id) == members.end())
                        members.push_back(id);
                }
            }
        }
    }
    auto &d = byId(docs, id);
    d["nativeId"] = newKey;
    if (newKey != key) {
        const string source = saved.at("path");
        const string logical = folder(path) + leaf(source);
        d["path"] = logical;
        if (logical == source)
            d.erase("sourcePath");
        else
            d["sourcePath"] = source;
    }
    d["eol"] = saved.at("eol");
    d["base"] = content;
    d["changed"] = d.at("txt") != content;
    remember(d);
    endTyping();
    if (state.at("id") == id)
        dirty_ = d.at("changed");
    flush(key == newKey ? "" : key);
    return true;
}

bool Editor::rename(string name) {
    auto &d = doc();
    name = noteName(name);
    if (name != leaf(name))
        throw runtime_error("path");
    if (!d.value("nativeId", "").empty())
        return save(true, name);
    auto path = folder(d.at("path")) + name;
    if (d.at("path") != path)
        FolderTree(state).checkFree(path);
    d["path"] = path;
    persist();
    return true;
}

void Editor::createFolder(string parent, string name) {
    const FolderTree tree(state);
    if (parent.empty())
        parent = tree.root;
    tree.require(parent);
    const string target = join(parent, folderName(name));
    tree.checkFree(target);
    FolderEdit edit(*this);
    edit.keep(target);
    edit.reveal(target);
    edit.commit();
}

void Editor::moveDocument(string id, string targetFolder) {
    auto &d = byId(state.at("docs"), id);
    auto &path = d.at("path").get_ref<string &>();
    const FolderTree tree(state);
    if (targetFolder.empty())
        targetFolder = tree.root;
    tree.require(targetFolder);
    const string target = join(targetFolder, leaf(path));
    FolderEdit edit(*this);
    edit.reveal(targetFolder);
    if (path == target) {
        edit.commit();
        return;
    }
    tree.checkFree(target);
    // Keep a vacated draft folder. Disk ancestors already remain in the tree
    // through the original source label retained on the moved document.
    const auto from = parentOf(path);
    const auto previous = tree.dirs.find(from);
    const bool logical = d.value("nativeId", "").empty() || d.contains("sourcePath");
    if (logical && (previous == tree.dirs.end() || !previous->second.bound))
        edit.keep(from);
    edit.paths.emplace_back(&path, target);
    edit.commit(&d);
}

static void rewriteFolder(Editor &editor, const string &path, const string &name) {
    checkName(path);
    const FolderTree tree(editor.state);
    const auto &dir = tree.require(path);
    if (dir.bound)
        throw runtime_error("bound");
    const bool promote = name.empty();
    const string parent = parentOf(path);
    const string target = promote ? parent : join(parent, name);
    if (target == path)
        return;
    if (promote) {
        // Only the immediate children gain new siblings. Check the entire
        // destination before promoting any file or subtree.
        auto checkChild = [&](const string &child) {
            auto dest = join(parent, leaf(child));
            if (dest != path)
                tree.checkFree(dest);
        };
        for (const auto &child : dir.children)
            checkChild(child);
        for (const auto *file : dir.files)
            checkChild(file->at("path"));
    } else {
        tree.checkFree(target);
    }

    FolderEdit edit(editor);
    auto replace = [&](const string &child) { return join(target, child.substr(path.size() + 1)); };
    for (auto &doc : editor.state.at("docs")) {
        auto &file = doc.at("path").get_ref<string &>();
        if (below(file, path))
            edit.paths.emplace_back(&file, replace(file));
    }
    for (Json *list : {&edit.folders, &edit.closed}) {
        if (promote)
            eraseValue(*list, path);
        for (auto &entry : *list) {
            auto &key = entry.get_ref<string &>();
            if (key == path)
                key = target;
            else if (below(key, path))
                key = replace(key);
        }
    }
    if (promote && !tree.dirs.at(parent).bound)
        edit.keep(parent);
    edit.commit();
}

void Editor::renameFolder(string path, string name) { rewriteFolder(*this, path, folderName(name)); }
void Editor::deleteFolder(string path) { rewriteFolder(*this, path, {}); }

void Editor::reload() {
    auto &d = doc();
    auto fresh = library_.execute({{"op", "reload"}, {"key", d.value("nativeId", "")}}, locale_);
    remember(d);
    histories_.erase(d.at("id").get<string>());
    dirty_ = false;
    fresh.erase("path");
    d.update(fresh);
    d["base"] = fresh.at("txt");
    d["changed"] = false;
    d["time"] = now();
    select(d.at("id"));
}

bool Editor::remove(string id, bool trash) {
    auto &docs = state.at("docs");
    const auto &d = byId(docs, id);
    const string key = d.value("nativeId", "");
    if (trash) {
        if (key.empty() || !d.contains("base") || !d.at("base").is_string())
            throw runtime_error("trash");
        if (!library_.execute({{"op", "trash"}, {"key", key}, {"base", d.at("base")}}, locale_))
            return false;
    }
    histories_.erase(id);
    docs.erase(findId(docs, id));
    auto &recent = state.at("recent");
    eraseValue(recent, id);
    if (state.contains("members")) {
        eraseValue(state.at("members"), id);
        if (state.at("members").empty()) {
            state.erase("members");
            state["workspace"] = "";
        }
    }
    if (state.at("id") == id) {
        dirty_ = false;
        if (docs.empty()) {
            state["closed"] = Json::array();
            state["workspace"] = "";
            docs.push_back(note(zh() ? "未命名.md" : "Untitled.md"));
        }
        string next = docs.front().at("id");
        for (const auto &candidate : recent)
            if (findId(docs, candidate) != docs.end()) {
                next = candidate;
                break;
            }
        activate(next);
    }
    flush(key);
    return true;
}

string Editor::findNote(const string &title) const {
    for (const auto &d : state.at("docs"))
        if (d.at("path") == title || stem(leaf(d.at("path"))) == title)
            return d.at("id");
    return {};
}

std::vector<string> Editor::search(const string &query) const {
    auto needle = lower(trim(query));
    std::vector<string> results;
    for (const auto &d : state.at("docs"))
        if (needle.empty() || lower(d.at("path")).find(needle) != string::npos ||
            lower(d.at("txt")).find(needle) != string::npos)
            results.push_back(d.at("id"));
    return results;
}

const Editor::History *Editor::history() const {
    auto found = histories_.find(state.at("id").get_ref<const string &>());
    return found == histories_.end() ? nullptr : &found->second;
}

bool Editor::canUndo() const {
    const auto *h = history();
    return h && h->index != 0;
}

bool Editor::canRedo() const {
    const auto *h = history();
    return h && h->index < h->steps.size();
}

void Editor::endTyping() { typing_.clear(); }

string Editor::apply(const string &value, const Step &s, bool forward) {
    string result = value;
    result.replace(s.start, forward ? s.removed.size() : s.added.size(), forward ? s.added : s.removed);
    return result;
}

void Editor::update(string value, bool changed) {
    auto &d = doc();
    dirty_ = d.value("nativeId", "").empty() ? changed : value != d.at("base");
    d["changed"] = dirty_;
    d["time"] = now();
    d["txt"] = std::move(value);
}

void Editor::edit(string value, Selection before, Selection after, string kind) {
    const string &current = text();
    if (value == current)
        return;
    before = clamp(current, before);
    after = clamp(value, after);
    auto &d = doc();
    if (!dirty_ && !current.empty())
        remember(d);
    auto &h = histories_[d.at("id").get_ref<const string &>()];
    h.steps.resize(h.index);
    auto time = Clock::now();
    const bool composing = kind == "composition";
    const bool typing = kind == "insertText" || kind == "deleteContentBackward" ||
                        kind == "deleteContentForward";
    bool changed = d.value("changed", false);
    // Store only the differing byte range. Joining keystrokes recomputes the
    // diff against the text just before the first keystroke.
    string original;
    string_view base = current;
    if (!h.steps.empty() && !typing_.empty() && typing_ == kind) {
        const auto &last = h.steps.back();
        const bool contiguous = time - typedAt_ < std::chrono::milliseconds(750) &&
                                before.start == before.end && before.start == last.after.start &&
                                before.end == last.after.end;
        if (composing || contiguous) {
            original = apply(current, last, false);
            base = original;
            before = last.before;
            changed = last.changed;
            h.steps.pop_back();
            --h.index;
        }
    }
    endTyping();
    if (base != value) {
        size_t start = 0, a = base.size(), b = value.size();
        while (start < a && start < b && base[start] == value[start])
            ++start;
        while (start && !boundary(base, start))
            --start;
        while (a > start && b > start && base[a - 1] == value[b - 1]) {
            --a;
            --b;
        }
        while (!boundary(base, a)) {
            ++a;
            ++b;
        }
        Step step{start, string(base.substr(start, a - start)), value.substr(start, b - start),
                  before, after, changed};
        if (composing || (typing && before.start == before.end && step.added.find('\n') == string::npos)) {
            typing_ = std::move(kind);
            typedAt_ = time;
        }
        h.steps.push_back(std::move(step));
        size_t bytes = 0;
        for (size_t i = h.steps.size(); i > 0; --i) {
            const auto &s = h.steps[i - 1];
            bytes += s.added.size() + s.removed.size();
            if (i < h.steps.size() && (bytes > maxBytes || h.steps.size() - i >= maxActions)) {
                h.steps.erase(h.steps.begin(), h.steps.begin() + i);
                break;
            }
        }
        h.index = h.steps.size();
    }
    // Cancelling an IME composition can restore exactly the previous value.
    bool edited = base != value || changed;
    update(std::move(value), edited);
}

Selection Editor::travel(bool forward) {
    endTyping();
    if (forward ? !canRedo() : !canUndo())
        return {};
    auto &h = histories_.at(state.at("id").get_ref<const string &>());
    const auto &step = h.steps[forward ? h.index++ : --h.index];
    update(apply(text(), step, forward), forward || step.changed);
    return forward ? step.after : step.before;
}

Selection Editor::undo() { return travel(false); }
Selection Editor::redo() { return travel(true); }

Selection Editor::format(string action, Selection range, bool appendBlock) {
    struct Mark {
        const char *action, *left, *right, *cn, *en;
    };
    static constexpr Mark marks[] = {
        {"heading", "## ", "", "标题", "Heading"},
        {"bold", "**", "**", "文字", "Text"},
        {"italic", "*", "*", "文字", "Text"},
        {"strike", "~~", "~~", "文字", "Text"},
        {"link", "[", "](#)", "链接", "Link"},
        {"code", "\x60", "\x60", "code", "code"},
        {"math", "$", "$", "a+b", "a+b"},
        {"list", "- ", "", "列表", "List"},
        {"quote", "> ", "", "引用", "Quote"},
    };
    const auto &source = text();
    string prefix;
    if (appendBlock) {
        range = {source.size(), source.size()};
        if (!source.empty() && (source.size() < 2 || source.compare(source.size() - 2, 2, "\n\n") != 0))
            prefix = "\n\n";
    } else {
        range = clamp(source, range);
    }
    for (const auto &mark : marks) {
        if (mark.action != action)
            continue;
        const string left = prefix + mark.left, right = mark.right;
        string mid = source.substr(range.start, range.end - range.start);
        if (mid.empty())
            mid = zh() ? mark.cn : mark.en;
        const size_t start = range.start + left.size();
        Selection after{start, start + mid.size()};
        edit(source.substr(0, range.start) + left + mid + right + source.substr(range.end), range, after);
        return after;
    }
    throw runtime_error("format");
}

void Editor::snapshot() {
    endTyping();
    remember(doc());
    dirty_ = false;
    persist();
}

void Editor::restore(size_t index) {
    string body = doc().at("versions").at(index).at("txt");
    remember(doc());
    endTyping();
    edit(std::move(body), {}, {});
    dirty_ = false;
    select(state.at("id"));
}

string Editor::backup() {
    snapshot();
    Json files = Json::array();
    for (const auto &d : state.at("docs")) {
        // A portable backup contains no file-authorization tokens or hidden
        // disk baseline. Restore always allocates independent draft IDs.
        files.push_back({{"path", d.at("path")}, {"txt", d.at("txt")}, {"versions", d.at("versions")}});
    }
    Json data{{"app", "AuroraMarkdown"}, {"version", 1}, {"folders", state.at("folders")}};
    data["docs"] = std::move(files);
    return data.dump();
}

void Editor::recover(string bytes) {
    if (bytes.size() > (240u << 20))
        throw runtime_error("too-large");
    const auto data = Json::parse(bytes, nullptr, false);
    if (!data.is_object() || !data.contains("app") || data.at("app") != "AuroraMarkdown" ||
        !data.contains("version") || data.at("version") != 1 || !data.contains("docs") ||
        !data.at("docs").is_array() || data.at("docs").empty())
        throw runtime_error("data");
    // Build the entire import before touching the workspace. A malformed
    // second file must not silently import the first file.
    const auto restored = string(zh() ? "恢复-" : "Restored-") + newId().substr(0, 8);
    const auto prefix = join(state.value("workspace", ""), restored) + "/";
    auto folders = state.at("folders");
    if (data.contains("folders")) {
        if (!data.at("folders").is_array())
            throw runtime_error("data");
        for (const auto &entry : data.at("folders")) {
            if (!entry.is_string())
                throw runtime_error("data");
            const auto &dir = entry.get_ref<const string &>();
            checkName(dir);
            folders.push_back(prefix + dir);
        }
    }
    Json copies = Json::array();
    for (const auto &file : data.at("docs")) {
        if (!file.contains("path") || !file.at("path").is_string() || !file.contains("txt") ||
            !file.at("txt").is_string() || !file.contains("versions") || !file.at("versions").is_array())
            throw runtime_error("data");
        const string path = file.at("path");
        checkName(path);
        auto d = note(uniqueName(copies, prefix + path), file.at("txt"));
        for (const auto &v : file.at("versions")) {
            if (v.contains("txt") && v.at("txt").is_string() && v.contains("time") && v.at("time").is_number())
                d["versions"].push_back({{"txt", v.at("txt")}, {"time", v.at("time")}});
            if (d.at("versions").size() == maxVersions)
                break;
        }
        copies.push_back(std::move(d));
    }
    auto &docs = state.at("docs");
    auto first = copies.front().at("id").get<string>();
    auto previous = docs.size();
    for (auto &d : copies)
        docs.push_back(std::move(d));
    folders.swap(state.at("folders"));
    try {
        persist();
    } catch (...) {
        docs.erase(docs.begin() + previous, docs.end());
        folders.swap(state.at("folders"));
        throw;
    }
    select(first);
}

string Editor::pasteImage(string bytes, string ext) {
    if (bytes.empty() || bytes.size() > (16u << 20))
        throw runtime_error("too-large");
    ext = lower(ext);
    if (ext.find("image/") == 0)
        ext.erase(0, 6);
    if (ext.size() && ext[0] == '.')
        ext.erase(0, 1);
    if (ext != "png" && ext != "jpg" && ext != "jpeg" && ext != "gif" && ext != "webp")
        throw runtime_error("format");
    if (doc().value("nativeId", "").empty() && !save())
        return {};
    string path = "images/" + newId() + "." + ext;
    library_.execute({{"op", "paste"}, {"key", doc().at("nativeId")}, {"name", path},
                      {"data", base64(bytes)}}, locale_);
    return string("\n\n![") + (zh() ? "图片" : "Image") + "](./" + path + ")\n\n";
}

} // namespace aurora
