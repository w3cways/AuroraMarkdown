#include "editor.hpp"
#include "theme.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace aurora;

namespace {

void verify(bool ok, int line) {
    if (!ok)
        throw std::runtime_error("Editor check failed at line " + std::to_string(line));
}
#define check(condition) verify((condition), __LINE__)

template <typename Callback> bool rejects(Callback run, const string &message) {
    try {
        run();
    } catch (const std::exception &e) {
        return e.what() == message;
    }
    return false;
}

void checkCurrentSchema(const Json &data) {
    check(!data.contains("groups") && !data.contains("groupsCollapsed"));
    for (const auto &doc : data.at("docs"))
        check(!doc.contains("group"));
}

void editing(const Path &dir) {
    Library library(dir, {});
    Editor e(library, "en-US");
    check(!e.zh() && e.doc().at("path") == "Engineering/Rendering.md");
    check(e.state.at("docs").size() == 5);
    checkCurrentSchema(e.state);
    check(e.findNote("Editor design") != "" && e.findNote("Missing").empty());
    e.setLocale("zh-Hant");
    check(e.zh());
    e.state["lang"] = "en";
    check(!e.zh() && e.doc().at("path") == "Engineering/Rendering.md");
    check(string(themes[0].accent) == "#007e79" && string(themes[10].en) == "Aurora");
    string original = "# AuroraMarkdown\n\n🙂正文";
    e.create("A", original);
    const string first = e.doc().at("id");
    checkCurrentSchema(Json::parse(readFile(dir / "workspace.json")));
    check(e.doc().at("path") == "A.md" && !e.canUndo() && !e.canRedo());
    auto titleEnd = original.find('\n');
    auto edited = original;
    edited.insert(titleEnd, "1");
    e.edit(edited, {titleEnd, titleEnd}, {titleEnd + 1, titleEnd + 1}, "insertText");
    check(e.doc().at("versions")[0].at("txt") == original);
    check(e.undo().start == titleEnd && e.text() == original && !e.doc().at("changed"));
    check(e.redo().start == titleEnd + 1 && e.text() == edited && e.doc().at("changed"));
    const auto a = edited.find("正文"), b = edited.size();
    auto selected = e.format("bold", {a, b});
    check(selected.start == a + 2 && selected.end == b + 2);
    check(e.text() == edited.substr(0, a) + "**正文**");
    auto old = e.undo();
    check(old.start == a && old.end == b && e.text() == edited);
    check(e.redo().end == b + 2);
    e.undo();
    e.format("italic", {a, b});
    check(e.text() == edited.substr(0, a) + "*正文*" && !e.canRedo());
    e.create("B.md", "B");
    const string second = e.doc().at("id");
    e.edit("Draft", {0, 1}, {5, 5});
    e.select(first);
    e.undo();
    check(e.text() == edited);
    e.select(second);
    check(e.text() == "Draft");
    e.undo();
    check(e.text() == "B");
    e.redo();
    e.edit("nDraft", {}, {1, 1}, "composition");
    e.edit("niDraft", {1, 1}, {2, 2}, "composition");
    e.edit("你Draft", {2, 2}, {3, 3}, "composition");
    e.endTyping();
    e.undo();
    check(e.text() == "Draft");
    e.redo();
    check(e.text() == "你Draft");
    e.edit("他Draft", {0, 3}, {3, 3});
    e.undo();
    check(e.text() == "你Draft");
    e.redo();
    check(e.text() == "他Draft");
    e.create("Typing");
    e.edit("pinyin", {}, {6, 6}, "composition");
    e.edit("", {6, 6}, {}, "composition");
    check(!e.canUndo() && !e.doc().at("changed"));
    e.edit("a", {}, {1, 1}, "insertText");
    e.edit("ab", {1, 1}, {2, 2}, "insertText");
    e.endTyping();
    e.edit("abc", {2, 2}, {3, 3}, "insertText");
    e.undo();
    check(e.text() == "ab");
    e.undo();
    check(e.text().empty() && !e.canUndo());
    e.create("C", "Original");
    auto last = e.format("bold", {}, true);
    check(e.text() == "Original\n\n**Text**" && last.start == 12 && last.end == 16);
    e.undo();
    check(e.text() == "Original" && !e.canUndo());
    e.edit("Edited", {}, {});
    e.restore(0);
    check(e.text() == "Original" && e.doc().at("versions")[0].at("txt") == "Edited");
    e.undo();
    check(e.text() == "Edited");
    e.redo();
    check(e.text() == "Original");
    for (int i = 1; i <= 110; ++i) {
        e.edit(std::to_string(i), {}, {});
        if (i <= 30)
            e.snapshot();
    }
    check(e.doc().at("versions").size() == 24);
    for (int i = 0; i < 100; ++i)
        e.undo();
    check(!e.canUndo() && e.text() == "10");
    e.persist();
    Editor reopened(library, "zh-CN");
    check(reopened.text() == "10" && !reopened.canRedo() && !reopened.zh());
}

void files(const Path &dir) {
    const auto home = dir / "data", books = dir / "Books", file = books / "A.md", other = books / "B.md";
    fs::create_directories(books);
    writeFile(file, "A\r\n");
    writeFile(other, "B");
    const auto moved = dir / "recycled.md";
    bool approve = false;
    Path destination, suggestion;
    Library library(home, [&](const string &action, const Path &name) {
        suggestion = name;
        if (action == "folder")
            return books;
        return destination;
    }, { [&](const Path &p) { check(p == fs::canonical(file)); return approve; },
         [&](const Path &p) { fs::rename(p, moved); } });
    Editor e(library, "zh");
    check(e.doc().at("path") == "技术笔记/渲染流程.md");
    e.browse(true);
    checkCurrentSchema(e.state);
    const string first = e.doc().at("id");
    check(e.state.at("members").size() == 2 && e.doc().at("eol") == "CRLF");
    check(e.text() == "A\n");
    const auto second = e.findNote("Books/B.md");
    check(!second.empty());
    e.edit("Fresh\n", {}, {});
    check(e.save() && readFile(file) == "Fresh\r\n" && !e.doc().at("changed"));
    e.undo();
    check(e.text() == "A\n" && e.doc().at("changed"));
    e.redo();
    check(!e.doc().at("changed"));
    e.edit("Draft", {}, {});
    writeFile(file, "External");
    e.open(file);
    check(e.text() == "Draft" && e.doc().at("base") == "Fresh\n");
    check(rejects([&] { e.save(); }, "changed") && readFile(file) == "External");
    check(rejects([&] { e.remove(first, true); }, "changed"));
    check(!e.save(true) && e.text() == "Draft");
    e.reload();
    check(e.text() == "External" && !e.canUndo() && e.doc().at("versions")[0].at("txt") == "Draft");
    check(!e.remove(first, true) && fs::exists(file));
    e.edit("Unsaved", {}, {});
    check(e.remove(second, false) && fs::exists(other));
    check(e.doc().at("id") == first && e.text() == "Unsaved");
    check(e.state.at("members").size() == 1);
    approve = true;
    check(e.remove(first, true) && !fs::exists(file) && readFile(moved) == "External");
    check(!e.state.contains("members") && e.state.at("workspace") == "");
    check(e.findNote("A.md").empty() && e.findNote("B.md").empty());
    check(Json::parse(readFile(home / "files.json")).empty());
    e.create("New", "Text");
    check(e.pasteImage("png bytes", ".png").empty());
    destination = books / "Saved.md";
    auto ref = e.pasteImage("png bytes", "image/png");
    check(ref.find("![图片](./images/") != string::npos && readFile(destination) == "Text");
    auto start = ref.find("images/");
    auto asset = ref.substr(start, ref.find(')', start) - start);
    check(readFile(books / fs::u8path(asset)) == "png bytes");
    check(rejects([&] { e.pasteImage("data", "../jpg"); }, "format"));
    check(e.save(true) && suggestion.filename() == fs::u8path("Saved.md"));
    e.edit("Do not overwrite", {}, {});
    auto original = e.doc().at("id").get<string>();
    e.create("New note", "Updated text");
    check(e.save(true));
    check(readFile(destination) == "Updated text");
    e.select(original);
    check(e.text() == "Do not overwrite" && !e.doc().contains("nativeId"));
    check(e.rename("Copy") && e.doc().at("path") == "Copy.md");
    check(!e.canRedo() && e.canUndo());
}

void sidebar(const Path &dir) {
    const auto root = dir / "Book";
    fs::create_directories(root / "Section" / "Chapter");
    writeFile(root / "Index.md", "Index");
    writeFile(root / "Section" / "Chapter" / "Note.md", "Nested");
    Library library(dir / "state", {});
    Editor first(library, "en");
    first.create("Bookcase/Note.md", "Outside");
    const string other = first.doc().at("id");
    first.state["workspaceCollapsed"] = true;
    first.persist();

    Editor e(library, "en");
    check(e.state.at("workspaceCollapsed") && e.sidebarRows().empty());
    e.open(root);
    check(!e.state.at("workspaceCollapsed"));

    // The section heading already displays Book. Subfolders still use full keys.
    auto rows = e.sidebarRows();
    check(rows.size() == 5 && rows[0].kind == SidebarRow::Folder);
    check(rows[0].depth == 0 && rows[0].title == "Section" && rows[0].id == "Book/Section");
    check(rows[1].depth == 1 && rows[1].id == "Book/Section/Chapter");
    check(rows[2].depth == 2 && rows[2].path == "Book/Section/Chapter/Note.md");
    check(rows[3].depth == 0 && rows[3].path == "Book/Index.md");
    check(rows[4].kind == SidebarRow::Other && rows[4].collapsed);
    const string nested = rows[2].id;
    e.state["closed"] = Json::array({rows[1].id});
    rows = e.sidebarRows();
    check(rows.size() == 4 && rows[1].collapsed && rows[2].title == "Index.md");

    e.edit("Current draft", {}, {});
    e.select(nested);
    check(e.text() == "Nested" && !e.sidebarRows()[1].collapsed);
    e.select(e.findNote("Book/Index.md"));
    check(e.text() == "Current draft");
    e.select(other);
    rows = e.sidebarRows();
    check(!rows[4].collapsed && rows.back().kind == SidebarRow::Document);
    check(rows.back().id == other && rows.back().title == "Note.md" && rows.back().path == "Bookcase/Note.md");

    // A local draft alongside a disk-backed subtree cannot make its parent movable.
    e.create("Book/Section/Draft.md");
    rows = e.sidebarRows();
    check(rows.size() >= 2 && !rows[0].canRename && !rows[1].canRename);
    for (string path : {"Book/Section", "Book/Section/Chapter"}) {
        check(rejects([&] { e.renameFolder(path, "Moved"); }, "bound"));
        check(rejects([&] { e.deleteFolder(path); }, "bound"));
    }

    // An explicit move changes the sidebar location, not the authorized disk path.
    const auto original = root / "Section" / "Chapter" / "Note.md";
    e.createFolder("", "Queue");
    const auto beforeMove = e.state;
    fs::rename(dir / "state", dir / "offline");
    check(rejects([&] { e.moveDocument(nested, "Book/Queue"); }, "write"));
    check(e.state == beforeMove);
    fs::rename(dir / "offline", dir / "state");
    e.moveDocument(nested, "Book/Queue");
    check(e.doc().at("path") == "Book/Section/Draft.md");
    e.renameFolder("Book/Queue", "Sorted");
    e.select(nested);
    check(e.doc().at("path") == "Book/Sorted/Note.md" && e.doc().at("id") == nested);
    check(!fs::exists(root / "Queue") && !fs::exists(root / "Sorted") && readFile(original) == "Nested");
    Editor reopened(library, "en");
    reopened.edit("Revised", {}, {});
    check(reopened.save() && readFile(original) == "Revised" && !fs::exists(root / "Sorted"));
    check(reopened.doc().at("path") == "Book/Sorted/Note.md");
    reopened.open(original);
    check(reopened.findNote("Book/Sorted/Note.md") == nested);
    writeFile(original, "Updated on disk");
    reopened.reload();
    check(reopened.doc().at("path") == "Book/Sorted/Note.md" && reopened.text() == "Updated on disk");
    reopened.open(root);
    check(reopened.findNote("Book/Sorted/Note.md") == nested);
    check(rejects([&] { reopened.deleteFolder("Book/Section/Chapter"); }, "bound"));
    reopened.deleteFolder("Book/Sorted");
    check(reopened.findNote("Book/Note.md") == nested && !fs::exists(root / "Note.md"));
    check(readFile(original) == "Updated on disk");
}

void renameFolders(const Path &dir) {
    const auto home = dir / "state";
    Library library(home, {});
    Editor e(library, "en");
    e.create("EngineeringExtra/Outside.md");
    e.create("Engineering/Plan/Child/Task.md", "Original");
    e.edit("Draft", {}, {});
    const auto rows = e.sidebarRows();
    check(rows.at(0).id == "Engineering" && rows[0].canRename);
    check(rows.at(1).id == "Engineering/Plan" && rows[1].canRename);

    auto expected = e.doc();
    expected["path"] = "Research/计划/Child/Task.md";
    e.state["closed"] =
        Json::array({"Engineering", "Engineering/Plan", "Engineering/Plan/Child", "EngineeringExtra"});
    e.renameFolder("Engineering", "Research");
    e.renameFolder("Research/Plan", "计划");
    check(e.doc() == expected && !e.findNote("Research/Rendering.md").empty());
    check(!e.findNote("EngineeringExtra/Outside.md").empty());
    check(e.state.at("closed") ==
          Json::array({"Research", "Research/计划", "Research/计划/Child", "EngineeringExtra"}));
    const auto saved = e.state;
    check(Editor(library, "en").state == saved);
    check(rejects([&] { e.renameFolder("Research", "Journal"); }, "duplicate"));
    check(rejects([&] { e.renameFolder("Research/计划", "Rendering.md"); }, "duplicate"));
    for (string name : {"", "   ", "a/b", "a\\b", ".."})
        check(rejects([&] { e.renameFolder("Research", name); }, "path"));
    check(rejects([&] { e.renameFolder("Absent", "Notes"); }, "missing"));
    check(e.state == saved);

    // Move the temporary profile away to force an atomic-write failure.
    fs::rename(home, dir / "offline");
    check(rejects([&] { e.renameFolder("Research", "Blocked"); }, "write"));
    check(e.state == saved && e.canUndo());
    e.undo();
    check(e.text() == "Original" && e.doc().at("path") == expected.at("path"));
}

bool hasFolder(const Editor &e, const string &path) {
    auto paths = e.folderPaths();
    return std::find(paths.begin(), paths.end(), path) != paths.end();
}

void manageFolders(const Path &dir) {
    const auto home = dir / "state";
    Library library(home, {});
    Editor e(library, "en");
    e.createFolder("", "Projects");
    e.createFolder("Projects", "Plan");
    e.createFolder("Projects/Plan", "空目录");
    e.state["closed"] = Json::array({"Projects"});
    check(hasFolder(e, "Projects/Plan/空目录") && !hasFolder(e, ""));
    e.renameFolder("Projects/Plan", "Notes");
    check(!hasFolder(e, "Projects/Plan") && hasFolder(e, "Projects/Notes/空目录"));
    check(hasFolder(Editor(library, "en"), "Projects/Notes/空目录"));
    const auto backup = e.backup();
    auto invalid = Json::parse(backup);
    invalid["folders"].push_back("../Outside");
    const auto beforeImport = e.state;
    check(rejects([&] { e.recover(invalid.dump()); }, "path") && e.state == beforeImport);
    e.recover(backup);
    const string restored = e.doc().at("path");
    check(hasFolder(e, restored.substr(0, restored.find('/')) + "/Projects/Notes/空目录"));
    check(rejects([&] { e.createFolder("Projects", "Notes"); }, "duplicate"));
    check(rejects([&] { e.createFolder("Engineering", "Rendering.md"); }, "duplicate"));
    check(rejects([&] { e.createFolder("", "../bad"); }, "path"));

    e.create("Inbox/Task", "Original");
    const string task = e.doc().at("id");
    e.edit("Edited", {}, {});
    const auto versions = e.doc().at("versions");
    e.state["closed"] = Json::array({"Projects", "Projects/Notes"});
    e.moveDocument(task, "Projects/Notes");
    check(hasFolder(e, "Inbox") && e.findNote("Projects/Notes/Task.md") == task);
    const auto rows = e.sidebarRows();
    check(std::any_of(rows.begin(), rows.end(),
                      [&](const SidebarRow &r) { return r.id == task && r.depth == 2; }));
    check(e.doc().at("id") == task && e.doc().at("versions") == versions);
    e.moveDocument(task, "");
    check(e.doc().at("path") == "Task.md" && e.canUndo());
    e.undo();
    check(e.text() == "Original");
    e.redo();
    check(e.text() == "Edited");

    e.createFolder("", "Reserved.md");
    check(rejects([&] { e.create("Reserved"); }, "duplicate"));
    check(rejects([&] { e.rename("Reserved"); }, "duplicate"));
    check(rejects([&] { e.create("Task.md/Child"); }, "duplicate"));
    check(e.doc().at("id") == task && e.doc().at("path") == "Task.md");

    e.create("Projects/Task", "Other");
    const string other = e.doc().at("id");
    e.create("Projects/Notes/Child", "Nested");
    const string child = e.doc().at("id");
    auto unchanged = e.state;
    check(rejects([&] { e.moveDocument(task, "Projects"); }, "duplicate"));
    check(rejects([&] { e.deleteFolder("Projects"); }, "duplicate"));
    check(e.state == unchanged);
    e.moveDocument(task, "Inbox");
    e.createFolder("", "Notes");
    check(rejects([&] { e.deleteFolder("Projects"); }, "duplicate"));
    check(e.findNote("Projects/Task.md") == other && hasFolder(e, "Projects/Notes/空目录"));
    e.deleteFolder("Notes");
    e.deleteFolder("Projects");
    check(!hasFolder(e, "Projects") && hasFolder(e, "Notes/空目录"));
    check(e.findNote("Task.md") == other && e.findNote("Notes/Child.md") == child);
    check(e.doc().at("id") == child && e.text() == "Nested");
    e.deleteFolder("Notes/空目录");
    check(!hasFolder(e, "Notes/空目录") && hasFolder(e, "Notes"));

    // A failed workspace write must roll back the whole tree and selection.
    unchanged = e.state;
    fs::rename(home, dir / "offline");
    check(rejects([&] { e.createFolder("", "Blocked"); }, "write"));
    check(rejects([&] { e.moveDocument(child, "Inbox"); }, "write"));
    check(rejects([&] { e.deleteFolder("Notes"); }, "write"));
    check(e.state == unchanged);
}

void backups(const Path &dir) {
    Library library(dir, {});
    Editor e(library, "en");
    e.create("Catalog/Notes", "a BC d");
    const string id = e.doc().at("id");
    check(e.search("bc").size() == 1 && e.search("CATALOG").front() == id);
    e.edit("Version 2", {}, {});
    auto data = Json::parse(e.backup());
    checkCurrentSchema(data);
    // Legacy backups may reference groups and omit explicit folders.
    data.erase("folders");
    data["groups"] = Json::array({{{"id", "blue"}, {"name", "Blue"}}});
    const auto initial = e.state;
    auto &entry = data.at("docs").back();
    check(!entry.contains("base") && !entry.contains("nativeId"));
    entry["group"] = "blue";
    entry["nativeId"] = "do-not-bind";
    entry["base"] = "ignore";
    entry["id"] = id;
    entry["path"] = "../bad";
    check(rejects([&] { e.recover(data.dump()); }, "path") && initial == e.state);
    check(rejects([&] { e.recover("not json"); }, "data"));
    entry["path"] = "Catalog/Notes.md";
    e.recover(data.dump());
    checkCurrentSchema(e.state);
    check(e.state.at("docs").size() == initial.at("docs").size() * 2);
    const auto &copy = e.state.at("docs").back();
    check(copy.at("id") != id && !copy.contains("nativeId") && !copy.contains("base"));
    check(copy.at("txt") == "Version 2" && copy.at("versions") == entry.at("versions"));
    check(copy.at("path").get<string>().find("Restored-") == 0);
    check(copy.at("path").get<string>().find("/Catalog/Notes.md") != string::npos);
    e.select(id);
    check(e.text() == "Version 2");
    e.undo();
    check(e.text() == "a BC d");
}

void legacy(const Path &dir) {
    fs::create_directories(dir);
    writeFile(dir / "workspace.json", R"({
        "docs":[{"id":"old","txt":"Local changes","path":"Archive/Note.md","changed":true,
                 "group":"blue","versions":[{"txt":"Initial","time":100}],"time":101}],
        "recent":["old"],"id":"old","lang":"zh","closed":[],"folders":["Archive/Empty"],
        "groups":[{"id":"blue","name":"Blue"}],"groupsCollapsed":true,
        "sync":false,"zoom":125,"typefaces":[{"key":"abc","name":"Demo"}],"custom":"preserve"
    })");
    Library library(dir, {});
    Editor e(library, "en");
    check(e.zh() && e.text() == "Local changes" && e.state.at("zoom") == 125);
    check(hasFolder(e, "Archive/Empty") && e.findNote("Archive/Note.md") == "old");
    const auto backup = Json::parse(e.backup());
    checkCurrentSchema(backup);
    check(backup.at("docs").front().at("versions").back().at("txt") == "Initial");
    check(backup.at("folders") == e.state.at("folders"));
    // Unknown fields belong to the existing profile only.
    const auto saved = Json::parse(readFile(dir / "workspace.json"));
    check(saved.at("custom") == "preserve" && saved.at("groupsCollapsed"));
    check(saved.at("groups").front().at("name") == "Blue" && saved.at("docs").front().at("group") == "blue");
    check(e.remove("old", false));
    check(!e.doc().contains("group"));
    check(e.state.at("docs").size() == 1 && e.text().empty() && e.doc().at("id") != "old");
    Editor reopened(library, "en");
    check(reopened.doc() == e.doc() && reopened.state.at("typefaces").size() == 1);
}

} // namespace

int main() {
    auto dir = fs::temp_directory_path() /
               ("aurora-editor-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directory(dir));
    editing(dir / "editor");
    files(dir / "files");
    sidebar(dir / "sidebar");
    renameFolders(dir / "folders");
    manageFolders(dir / "manage");
    backups(dir / "backups");
    legacy(dir / "legacy");
    fs::remove_all(dir);
    std::cout << "Editor tests passed\n";
}
