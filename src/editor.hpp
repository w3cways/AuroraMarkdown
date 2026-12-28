#pragma once

#include "library.hpp"
#include <chrono>
#include <vector>

namespace aurora {

// Half-open UTF-8 byte offsets in the whole Markdown document, in LF form.
struct Selection {
    size_t start = 0, end = 0;
};

// Visible workspace rows. Folder IDs remain relative to the original root,
// even when the sidebar uses the root name as the section heading.
struct SidebarRow {
    enum Kind { Folder, Document, Other };
    Kind kind;
    int depth;
    string id, title, path;
    bool collapsed = false;
    bool canRename = false;
};

class Editor {
  public:
    Editor(Library &, string locale);

    // Retain unknown fields when opening older workspaces. The shell can set
    // preferences directly, then persist. Document references are invalidated
    // when adding, removing or opening notes.
    Json state;
    Json &doc();
    const Json &doc() const;
    const string &text() const;
    bool zh() const;
    void setLocale(string locale);
    void persist();

    void open(const Path &);
    void browse(bool folder);
    void integrate(const Json &batch);
    void create(string name = "", string body = "");
    bool save(bool as = false, string name = "");
    bool rename(string name);
    // Logical workspace paths. An empty parent/target means the current root.
    // None of these operations move or remove files on disk.
    std::vector<string> folderPaths() const;
    void createFolder(string parent, string name);
    void renameFolder(string path, string name);
    void deleteFolder(string path);
    void moveDocument(string id, string targetFolder);
    void reload();
    // The shell confirms removal of the draft. Library separately confirms
    // the canonical source path before moving it to the OS trash.
    bool remove(string id, bool trash);
    void select(string id);
    std::vector<SidebarRow> sidebarRows() const;
    string findNote(const string &title) const;
    std::vector<string> search(const string &query) const;

    bool canUndo() const;
    bool canRedo() const;
    // Pass "insertText", "deleteContentBackward", "deleteContentForward"
    // or "composition" to coalesce typing. Call endTyping() on focus/IME end.
    void edit(string text, Selection before, Selection after, string kind = "");
    Selection undo();
    Selection redo();
    // With no active Live block, append a new paragraph as one undoable edit.
    Selection format(string action, Selection range, bool appendBlock = false);
    void endTyping();
    void snapshot();
    void restore(size_t index);
    string backup();
    void recover(string data);
    // Writes the image and returns Markdown to insert, or "" on cancelled Save.
    string pasteImage(string bytes, string ext);

  private:
    struct Step {
        size_t start;
        string removed, added;
        Selection before, after;
        bool changed;
    };
    struct History {
        std::vector<Step> steps;
        size_t index = 0;
    };

    Library &library_;
    string locale_;
    std::map<string, History> histories_;
    string typing_;
    std::chrono::steady_clock::time_point typedAt_;
    bool dirty_ = false;
    const History *history() const;
    Selection travel(bool forward);
    void update(string value, bool changed);
    void activate(const string &id);
    void flush(const string &forget);
    static string apply(const string &value, const Step &, bool forward);
};

} // namespace aurora
