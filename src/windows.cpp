#include "library.hpp"
#include "win_dialog.hpp"
#include "win_document.hpp"
#include "win_media.hpp"
#include "win_menu.hpp"
#include <cctype>
#include <commdlg.h>
#include <cstdlib>
#include <ctime>
#include <cwctype>
#include <functional>
#include <memory>
#include <optional>
#include <richedit.h>
#include <set>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <tom.h>
#include <windows.h>
#include <wrl/client.h>

using namespace aurora;
using namespace native;
using std::wstring;
namespace {
HWND window;
std::unique_ptr<Library> library;
Path home, startup;
bool isZh = false, testing = false;
const wchar_t *tr(const wchar_t *cn, const wchar_t *en) { return isZh ? cn : en; }
string locale() {
    ULONG count = 0, n = 0;
    GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &n);
    std::vector<wchar_t> list(n + 2);
    if (n && GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, list.data(), &n) && count)
        return Path(list.data()).u8string();
    wchar_t tag[LOCALE_NAME_MAX_LENGTH]{};
    GetUserDefaultLocaleName(tag, LOCALE_NAME_MAX_LENGTH);
    return Path(tag).u8string();
}
void fail(const wchar_t *s) {
    if (testing)
        return;
    MessageBoxW(window, s, L"AuroraMarkdown", MB_OK | MB_ICONERROR);
}
bool confirmTrash(const Path &path) {
    wstring prompt = isZh ? L"将源文件移到回收站？" : L"Move the original file to the Recycle Bin?";
    prompt += L"\n\n" + path.wstring();
    return MessageBoxW(window, prompt.c_str(), L"AuroraMarkdown",
                       MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES;
}

// On some volumes the shell can propose a permanent delete even when recycling
// was requested. Veto that operation before the shell touches the file.
struct RecycleGuard final : IFileOperationProgressSink {
    LONG refs = 1;
    bool recycled = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != __uuidof(IFileOperationProgressSink))
            return E_NOINTERFACE;
        *out = static_cast<IFileOperationProgressSink *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG n = InterlockedDecrement(&refs);
        if (!n)
            delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem *) override {
        return flags & TSF_DELETE_RECYCLE_IF_POSSIBLE ? S_OK : E_ABORT;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem *, HRESULT result,
                                             IShellItem *item) override {
        recycled = SUCCEEDED(result) && item;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem *, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem *, LPCWSTR, HRESULT,
                                             IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT,
                                           IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT,
                                           IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem *, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem *, LPCWSTR, LPCWSTR, DWORD, HRESULT,
                                          IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
};
void moveToTrash(const Path &path) {
    ComPtr<IShellItem> item;
    ComPtr<IFileOperation> operation;
    ComPtr<RecycleGuard> guard;
    guard.Attach(new RecycleGuard);
    BOOL aborted = TRUE;
    const DWORD flags = FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO | FOF_NO_CONNECTED_ELEMENTS | FOF_NO_UI |
                        FOF_WANTNUKEWARNING | FOFX_EARLYFAILURE;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&operation))) ||
        FAILED(operation->SetOwnerWindow(window)) || FAILED(operation->SetOperationFlags(flags)) ||
        FAILED(operation->DeleteItem(item.Get(), guard.Get())) ||
        FAILED(operation->PerformOperations()) || FAILED(operation->GetAnyOperationsAborted(&aborted)) ||
        aborted || !guard.Get()->recycled)
        throw std::runtime_error("trash");
}
Path pick(const string &op, const Path &name) {
    bool save = op == "saveAs" || op == "export";
    ComPtr<IFileDialog> dialog;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return {};
    FILEOPENDIALOGOPTIONS opts{};
    if (FAILED(dialog->GetOptions(&opts)))
        return {};
    opts |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
    if (op == "folder")
        opts |= FOS_PICKFOLDERS;
    else if (save) {
        dialog->SetFileName(name.filename().c_str());
        if (name.has_parent_path()) {
            ComPtr<IShellItem> folder;
            if (SUCCEEDED(SHCreateItemFromParsingName(name.parent_path().c_str(), nullptr,
                                                      IID_PPV_ARGS(&folder))))
                dialog->SetFolder(folder.Get());
        }
        const auto ext = name.extension().wstring();
        if (ext.size() > 1)
            dialog->SetDefaultExtension(ext.c_str() + 1);
        opts |= FOS_OVERWRITEPROMPT;
    } else {
        COMDLG_FILTERSPEC filter[] = {{L"Markdown", L"*.md;*.markdown;*.mdown;*.mdx;*.txt"}};
        COMDLG_FILTERSPEC other[] = {
            {tr(L"转为 Markdown", L"Import as Markdown"), name.empty() ? L"*.*" : name.c_str()}};
        COMDLG_FILTERSPEC images[] = {{tr(L"图像", L"Images"), L"*.png;*.jpeg;*.jpg;*.webp;*.gif"}};
        COMDLG_FILTERSPEC fonts[] = {{tr(L"字体", L"Fonts"), L"*.otf;*.ttf;*.ttc;*.woff;*.woff2"}};
        COMDLG_FILTERSPEC backups[] = {{L"JSON", L"*.json"}};
        dialog->SetFileTypes(1, op == "open"      ? filter
                                : op == "image"   ? images
                                : op == "font"    ? fonts
                                : op == "recover" ? backups
                                                  : other);
        opts |= FOS_FILEMUSTEXIST;
    }
    dialog->SetOptions(opts);
    if (FAILED(dialog->Show(window)))
        return {};
    ComPtr<IShellItem> file;
    PWSTR out = nullptr;
    if (FAILED(dialog->GetResult(&file)) || FAILED(file->GetDisplayName(SIGDN_FILESYSPATH, &out)))
        return {};
    Path p = out;
    CoTaskMemFree(out);
    return p;
}

std::unique_ptr<Editor> editor;
HWND input, tooltip;
HFONT codeFont;
// This object is destroyed after all DirectWrite/WIC and private font
// handles. COM must outlive the interfaces released by those global owners.
struct Apartment {
    bool initialized = false;
    ~Apartment() {
        if (initialized)
            CoUninitialize();
    }
} apartment;
Fonts fonts;
Canvas canvas;
Palette palette;
Typography type;
Document paper(canvas, palette, type), inlinePreview(canvas, palette, type);
enum class Mode { Live, Split, Read };
Mode mode = Mode::Live;
struct Layout {
    float w = 0, h = 0, side = 0, top = 0, bottom = 0, split = 0, right = 0, margin = 0;
    Rect page{};
} ui;
float scale = 1, ratio = .47f, scroll = 0, shelfY = 0, outlineY = 0, editHeight = 0, shelfMax = 0,
      outlineMax = 0;
bool collapsed = false, focusMode = false, outline = false, typewriter = false, refreshing = false;
bool composing = false, storageOK = true, ready = false, quitting = false;
size_t active = none;
Selection before{}, part{}, lastSelection{};
string changedBy, pendingPrefix;
wstring fieldValue;
size_t characterCount = 0;
constexpr UINT_PTR SaveDraft = 11, UpdatePreview = 12, HideNotice = 13, ScrollFolders = 14;
constexpr UINT ShowCommands = WM_APP + 1;
wstring notice;
struct Control {
    Rect area;
    string key, arg;
    wstring tip;
    // The text column is set only for folders that the workspace can rename.
    float renameX = 0;
};
struct {
    HWND field = nullptr, previous = nullptr;
    HFONT font = nullptr;
    string path;
    bool ime = false;
} folderEdit;
constexpr float shelfStart = 113, shelfFooter = 48;
vector<Control> controls;
Point mouse{-1, -1}, press{};
DocHit pressed;
enum class Drag { Idle, Split, Select, Scroll, Menu, DocumentPress, Document };
Control pressedRow;
Drag drag = Drag::Idle;
float scrollOrigin = 0;
HICON logo;
wstring tipText;
int px(float units) { return static_cast<int>(std::round(units * scale)); }
float width(Rect r) { return r.right - r.left; }
float height(Rect r) { return r.bottom - r.top; }
string leaf(const string &s) { return s.substr(s.find_last_of('/') + 1); }
string parent(const string &s) { return s.substr(0, s.find_last_of('/') + 1); }
wstring currentFile() { return wide(leaf(editor->doc().at("path"))); }
void repaint() { InvalidateRect(window, nullptr, FALSE); }
void say(const wstring &text) {
    notice = text;
    SetTimer(window, HideNotice, 2600, nullptr);
    repaint();
}
void report(const std::exception &ex) {
    string error = ex.what();
    if (error == "changed")
        fail(tr(L"文件已在磁盘上更改，请另存为或从磁盘重新载入。",
                L"File changed on disk. Save as a copy or reload from disk."));
    else if (error == "too-large")
        fail(tr(L"文件过大，无法处理。", L"File too large."));
    else if (error == "trash")
        fail(tr(L"无法移到回收站，未永久删除源文件。",
                L"Could not recycle the file. Permanent deletion is disabled."));
    else if (error == "format" || error == "encoding")
        fail(tr(L"不支持的格式或编码。", L"Unsupported file format or encoding."));
    else if (error == "empty")
        fail(tr(L"没有可打开的文档。", L"No supported documents found."));
    else if (error == "duplicate" || error == "path")
        fail(tr(L"名称无效、重复或文件路径不可用。", L"Invalid name, duplicate or inaccessible path."));
    else if (error == "pdf")
        fail(tr(L"系统缺少 PDF 文本筛选器，或文档不含可提取的文字。",
                L"PDF text extraction is unavailable. Check the document and installed PDF filter."));
    else
        fail(tr(L"无法完成操作。请检查文件内容、位置和权限。",
                L"Could not complete the action. Check the file, location and permissions."));
}
bool confirm(const wstring &message) {
    return MessageBoxW(window, message.c_str(), L"AuroraMarkdown",
                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}
bool persist() {
    KillTimer(window, SaveDraft);
    try {
        editor->persist();
        storageOK = true;
    } catch (...) {
        storageOK = false;
    }
    repaint();
    return storageOK;
}
void schedule() {
    SetTimer(window, SaveDraft, 400, nullptr);
    repaint();
}
void action(string key, string arg = {});
void refresh(bool reset = false);
void layout(bool render);
bool editing() { return mode == Mode::Split || active != none; }
float activeHeight() {
    return editHeight + (fieldValue.empty() ? 0.f : inlinePreview.height + type.spacing);
}
float pageLimit() {
    float h = paper.height;
    if (active < paper.items.size())
        h += activeHeight() - paper.items[active].height;
    return std::max(0.f, h - height(ui.page) + ui.h * .2f);
}
void colors() {
    auto &s = editor->state;
    DWORD light = 1, len = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &len);
    string appearance = s.value("appearance", "system");
    bool dark = appearance == "dark" || (appearance == "system" && !light);
    palette.use(dark ? std::clamp(s.value("dark", 10), 10, 19) : std::clamp(s.value("light", 0), 0, 9));
    Dialog::theme = palette;
    type.refresh(s);
    isZh = editor->zh();
}
void countCharacters() {
    const auto &s = editor->text();
    characterCount = 0;
    for (unsigned char c : s)
        if ((c & 0xc0) != 0x80 && !std::isspace(c))
            ++characterCount;
}
void renderDocument(Document &target, const string &source) {
    Images images;
    if (source.find("![") != string::npos) {
        try {
            images = collectImages(*library, editor->doc().value("nativeId", ""), source);
        } catch (const std::exception &) {
            say(tr(L"部分图片无法载入", L"Some images could not be loaded"));
        }
    }
    target.layout(source, images, width(ui.page));
}
void render() {
    KillTimer(window, UpdatePreview);
    renderDocument(paper, editor->text());
}
void renderActive() {
    if (active != none)
        renderDocument(inlinePreview, editor->text().substr(part.start, part.end - part.start));
}
struct Suspend {
    bool previous;
    Suspend() : previous(refreshing) { refreshing = true; }
    ~Suspend() { refreshing = previous; }
};
// MSFTEDIT stores one CR for each paragraph. Do not use GetWindowText (CRLF),
// otherwise selections after the first newline shift during undo/redo.
wstring inputText() {
    GETTEXTLENGTHEX size{GTL_NUMCHARS | GTL_PRECISE, 1200};
    auto n = SendMessageW(input, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&size), 0);
    if (n < 0 || n > (32 << 20))
        throw std::runtime_error("too-large");
    wstring s(n + 1, L'\0');
    GETTEXTEX query{static_cast<DWORD>(s.size() * sizeof(wchar_t)), GT_DEFAULT, 1200, nullptr, nullptr};
    auto count = SendMessageW(input, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&query),
                              reinterpret_cast<LPARAM>(s.data()));
    if (count < 0)
        throw std::runtime_error("encoding");
    s.resize(count);
    std::replace(s.begin(), s.end(), L'\r', L'\n');
    return s;
}
Selection position(const wstring &s) {
    CHARRANGE range{};
    SendMessageW(input, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&range));
    auto offset = [&](LONG n) {
        size_t pos = std::min<size_t>(std::max(0L, n), s.size());
        if (pos < s.size() && pos && IS_LOW_SURROGATE(s[pos]))
            --pos;
        return part.start + utf(s.substr(0, pos)).size();
    };
    return {offset(range.cpMin), offset(range.cpMax)};
}
void setPosition(Selection selection) {
    auto offset = [&](size_t x) {
        x = std::clamp(x, part.start, part.end);
        return static_cast<LONG>(wide(editor->text().substr(part.start, x - part.start)).size());
    };
    CHARRANGE range{offset(selection.start), offset(selection.end)};
    SendMessageW(input, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
    SendMessageW(input, EM_SCROLLCARET, 0, 0);
    before = lastSelection = selection;
}
void setInputFont() {
    Suspend suspend;
    auto previous = codeFont;
    codeFont = CreateFontW(-px(type.size * .925f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, type.code.c_str());
    SendMessageW(input, WM_SETFONT, reinterpret_cast<WPARAM>(codeFont), TRUE);
    if (previous)
        DeleteObject(previous);
    SendMessageW(input, EM_SETBKGNDCOLOR, FALSE, winColor(palette.soft));
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = winColor(palette.fg);
    SendMessageW(input, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&cf));
    SendMessageW(input, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&cf));
    PARAFORMAT2 fmt{};
    fmt.cbSize = sizeof(fmt);
    fmt.dwMask = PFM_LINESPACING;
    fmt.bLineSpacingRule = 5;
    fmt.dyLineSpacing = 27;
    SendMessageW(input, EM_SETSEL, 0, -1);
    SendMessageW(input, EM_SETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&fmt));
}
// Apply syntax colours through independent TOM ranges. Moving the RichEdit
// selection to colour spans would discard composition and displace the caret.
void highlightInput() {
    if (mode != Mode::Split || composing || fieldValue.empty() || fieldValue.size() > 2u << 20)
        return;
    Suspend lock;
    ComPtr<IUnknown> ole;
    if (!SendMessageW(input, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(ole.GetAddressOf())) ||
        !ole)
        return;
    // ITextDocument is declared without a UUID by MinGW's tom.h.
    static constexpr GUID documentId{
        0x8cc497c0, 0xa1df, 0x11ce, {0x80, 0x98, 0x00, 0xaa, 0x00, 0x47, 0xbe, 0x5d}};
    ComPtr<ITextDocument> doc;
    if (FAILED(ole->QueryInterface(documentId, reinterpret_cast<void **>(doc.GetAddressOf()))))
        return;
    LONG frozen = 0;
    auto color = [&](size_t begin, size_t end, Color c) {
        if (begin >= end)
            return;
        ComPtr<ITextRange> range;
        ComPtr<ITextFont> font;
        if (SUCCEEDED(doc->Range(static_cast<LONG>(begin), static_cast<LONG>(end), &range)) &&
            SUCCEEDED(range->GetFont(&font)))
            font->SetForeColor(winColor(c));
    };
    auto &s = fieldValue;
    if (FAILED(doc->Freeze(&frozen)))
        return;
    color(0, s.size(), palette.fg);
    bool fence = false;
    size_t spans = 0;
    for (size_t a = 0; a < s.size() && spans < 12000;) {
        auto end = std::min(s.find(L'\n', a), s.size());
        size_t start = a;
        while (start < end && (s[start] == ' ' || s[start] == '\t'))
            ++start;
        size_t marks = start;
        while (marks < end && s[marks] == '#')
            ++marks;
        bool heading = marks > start && marks - start <= 6 && marks < end && s[marks] == ' ';
        bool tag = !s.compare(start, 3, L"\x60\x60\x60") || !s.compare(start, 3, L"~~~");
        if (tag || heading || fence || !s.compare(start, 2, L"$$")) {
            color(a, end, tag || heading ? palette.accent : fence ? palette.blue : palette.purple);
            ++spans;
            if (tag)
                fence = !fence;
        } else
            for (size_t i = a; i < end && spans < 12000; ++i) {
                const wchar_t *token = nullptr;
                size_t len = 2;
                if (!s.compare(i, 2, L"**"))
                    token = L"**";
                else if (!s.compare(i, 2, L"[["))
                    token = L"]]";
                else if (s[i] == 96) {
                    token = L"\x60";
                    len = 1;
                }
                if (!token)
                    continue;
                auto close = s.find(token, i + len);
                if (close >= end)
                    break;
                color(i, close + len, palette.purple);
                ++spans;
                i = close + len - 1;
            }
        a = end + 1;
    }
    doc->Unfreeze(&frozen);
}

void setInput(Selection bounds, Selection where) {
    Suspend suspend;
    part = bounds;
    fieldValue = wide(editor->text().substr(part.start, part.end - part.start));
    auto copy = fieldValue;
    std::replace(copy.begin(), copy.end(), L'\n', L'\r');
    // EM_REPLACESEL takes literal Unicode, even if the Markdown starts with
    // the signature of an RTF file. Never parse a document as RichEdit markup.
    SendMessageW(input, EM_SETSEL, 0, -1);
    SendMessageW(input, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(copy.c_str()));
    setInputFont();
    setPosition(where);
    highlightInput();
}
void syncInput(bool fromSource) {
    if (refreshing || mode != Mode::Split || !editor->state.value("sync", true))
        return;
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    if (!GetScrollInfo(input, SB_VERT, &si))
        return;
    float limit = std::max(1.f, static_cast<float>(si.nMax - si.nMin + 1) - si.nPage);
    if (fromSource)
        scroll = std::clamp((si.nPos - si.nMin) / limit, 0.f, 1.f) * pageLimit();
    else {
        Suspend lock;
        POINT p{0, static_cast<LONG>(scroll / std::max(1.f, pageLimit()) * limit)};
        SendMessageW(input, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&p));
    }
}
void positionInput() {
    if (!editing()) {
        ShowWindow(input, SW_HIDE);
        return;
    }
    Suspend lock;
    bool split = mode == Mode::Split;
    float x = split ? ui.side + 50 : ui.page.left;
    float y = split ? ui.top : ui.page.top + paper.items.at(active).y - scroll;
    float w = split ? ui.split - x - 2 : width(ui.page);
    float h = split ? ui.bottom - y : editHeight;
    if (y + h <= ui.top || y >= ui.bottom) {
        ShowWindow(input, SW_HIDE);
        return;
    }
    int tw = std::max(1, px(w)), th = std::max(1, px(h));
    SetWindowPos(input, HWND_TOP, px(x), px(y), tw, th, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    int offset = px(split ? 24 : 10);
    RECT bounds{px(6), offset,
                tw - px(12) - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(window)), th - px(5)};
    SendMessageW(input, EM_SETRECT, 0, reinterpret_cast<LPARAM>(&bounds));
    HRGN region = CreateRectRgn(0, std::max(0, px(ui.top - y)), tw, std::min(th, px(ui.bottom - y)));
    if (!split) {
        auto rounded = CreateRoundRectRgn(0, 0, tw + 1, th + 1, px(12), px(12));
        CombineRgn(region, region, rounded, RGN_AND);
        DeleteObject(rounded);
    }
    if (!SetWindowRgn(input, region, TRUE))
        DeleteObject(region);
}
void measureInput() {
    if (active == none)
        return;
    auto lines = std::max<LRESULT>(1, SendMessageW(input, EM_GETLINECOUNT, 0, 0));
    editHeight =
        std::clamp(24 + type.size * 1.65f * lines, 55.f, std::max(65.f, ui.bottom - ui.top - 32));
}
void layout(bool rebuild) {
    RECT r{};
    GetClientRect(window, &r);
    if (!r.right || !r.bottom)
        return;
    ui.w = r.right / scale;
    ui.h = r.bottom / scale;
    ui.side = collapsed || focusMode ? 0 : std::clamp(ui.w * .21f, 236.f, 300.f);
    ui.top = mode == Mode::Read || focusMode ? 60 : 106;
    ui.bottom = ui.h - 35;
    ui.right = ui.w - (outline && !focusMode ? std::min(210.f, (ui.w - ui.side) * .25f) : 0);
    bool split = mode == Mode::Split;
    ui.split = split ? ui.side + (ui.right - ui.side) * ratio : ui.side;
    float available = ui.right - ui.split;
    ui.margin = std::max((available - type.width) * .5f, split ? std::clamp(ui.w * .03f, 22.f, 55.f)
                                                               : std::clamp(ui.w * .05f, 32.f, 90.f));
    ui.page = {ui.split + ui.margin, ui.top + (split ? 27 : 38), ui.right - ui.margin, ui.bottom};
    if (rebuild)
        render();
    if (active >= paper.items.size())
        active = none;
    scroll = std::clamp(scroll, 0.f, pageLimit());
    positionInput();
    if (active != none) {
        measureInput();
        positionInput();
    }
    repaint();
}
void closePart() {
    editor->endTyping();
    if (active == none)
        return;
    active = none;
    pendingPrefix.clear();
    ShowWindow(input, SW_HIDE);
    layout(true);
}
void openPart(size_t index, Selection where) {
    if (mode != Mode::Live || index >= paper.blocks.size())
        return;
    auto &b = paper.blocks[index];
    active = index;
    editHeight = std::clamp(paper.items[index].height + 20, 55.f, std::max(65.f, height(ui.page)));
    scroll = std::min(paper.items[index].y,
                      std::max(scroll, paper.items[index].y + editHeight - height(ui.page) + 12));
    positionInput();
    setInput({b.start, b.end}, where);
    renderActive();
    measureInput();
    positionInput();
    SetFocus(input);
    repaint();
}
void showSelection(Selection range, bool reopen = true) {
    lastSelection = range;
    active = none;
    pendingPrefix.clear();
    countCharacters();
    layout(true);
    if (mode == Mode::Live && reopen) {
        size_t i = 0;
        while (i + 1 < paper.blocks.size() && paper.blocks[i + 1].start <= range.start)
            ++i;
        openPart(i, range);
    } else if (mode == Mode::Split) {
        setInput({0, editor->text().size()}, range);
        SetFocus(input);
        syncInput(true);
    }
    schedule();
}
void refresh(bool reset) {
    active = none;
    pendingPrefix.clear();
    editor->endTyping();
    if (reset) {
        scroll = outlineY = 0;
        lastSelection = {};
    }
    lastSelection.start = std::min(lastSelection.start, editor->text().size());
    lastSelection.end = std::min(lastSelection.end, editor->text().size());
    colors();
    countCharacters();
    layout(true);
    if (mode == Mode::Split) {
        setInput({0, editor->text().size()}, lastSelection);
        SetFocus(input);
    } else
        SetFocus(window);
    SetWindowTextW(window, (currentFile() + L" · AuroraMarkdown").c_str());
}
void updatedInput() {
    if (refreshing || !editing())
        return;
    auto value = inputText();
    // Windows delivers surrogate pairs in two WM_CHAR messages.
    if (!value.empty()) {
        CHARRANGE cursor{};
        SendMessageW(input, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cursor));
        if (cursor.cpMin > 0 && size_t(cursor.cpMin) <= value.size() &&
            IS_HIGH_SURROGATE(value[cursor.cpMin - 1]))
            return;
    }
    if (value == fieldValue)
        return;
    auto body = utf(value);
    auto after = position(value);
    string full = editor->text();
    if (!pendingPrefix.empty()) {
        body = pendingPrefix + body;
        after.start += pendingPrefix.size();
        after.end += pendingPrefix.size();
    }
    full.replace(part.start, part.end - part.start, body);
    editor->edit(std::move(full), before, after, composing ? "composition" : changedBy);
    changedBy.clear();
    before = lastSelection = after;
    part.end = part.start + body.size();
    part.start += pendingPrefix.size();
    pendingPrefix.clear();
    fieldValue = std::move(value);
    if (active != none) {
        SetTimer(window, UpdatePreview, 80, nullptr);
        measureInput();
        if (typewriter)
            scroll = std::clamp(paper.items[active].y + editHeight / 2 - height(ui.page) / 2, 0.f,
                                pageLimit());
        positionInput();
    } else {
        if (typewriter && !composing) {
            Suspend lock;
            auto current = SendMessageW(input, EM_LINEFROMCHAR, -1, 0);
            auto first = SendMessageW(input, EM_GETFIRSTVISIBLELINE, 0, 0);
            auto half = static_cast<int>((ui.bottom - ui.top) / (type.size * 3.2f));
            SendMessageW(input, EM_LINESCROLL, 0, current - first - half);
        }
        SetTimer(window, UpdatePreview, 120, nullptr);
    }
    countCharacters();
    schedule();
}

// The frame is drawn independently of the edit control. Button geometry is
// shared by rendering, mouse dispatch and keyboard-accessible command lists.
void control(Rect r, string key, const wstring &tip = {}, string value = {}) {
    controls.push_back({r, std::move(key), std::move(value), tip});
}
void button(Rect r, const string &key, const string &icon, const wstring &caption = {}, wstring tip = {},
            bool selected = false, bool disabled = false) {
    if (!disabled)
        control(r, key, tip.empty() ? caption : tip);
    auto &p = palette;
    float mid = (r.top + r.bottom) / 2;
    if (selected || (!disabled && has(r, mouse)))
        canvas.fill(r, selected ? p.tint : p.hover, 6);
    auto ink = disabled ? mix(p.bg, p.fg, .4f) : selected ? p.accent : p.fg;
    if (!icon.empty())
        canvas.icon(icon, caption.empty() ? (r.left + r.right) / 2 : r.left + 17, mid, ink);
    if (!caption.empty())
        canvas.label(caption, {r.left + (icon.empty() ? 0.f : 35.f), r.top, r.right, r.bottom}, ink, 13,
                     true, icon.empty());
}
void sidebar() {
    float w = ui.side;
    if (w == 0)
        return;
    auto &p = palette;
    auto &s = editor->state;
    auto panel = rect(0, 0, w, ui.h);
    if (p.aurora)
        canvas.gradient(panel, {w * .1f, 0}, {w * .85f, ui.h},
                        p.dark ? vector<Color>{0x19233d, 0x111b2d, 0x0c2033, 0x161a34}
                               : vector<Color>{0xf2f9ff, 0xf1f5ff, 0xdcfcfa, 0xe1e8ff});
    else
        canvas.fill(panel, p.panel);
    canvas.line({w - .5f, 0}, {w - .5f, ui.h}, p.line);
    canvas.line({0, 59.5f}, {w, 59.5f}, p.line);
    int mark = s.value("mark", 0);
    if (mark >= 1 && mark <= 3)
        canvas.icon(mark == 1 ? "Feather" : mark == 2 ? "Notebook" : "Files", 35, 30, p.accent, 27);
    canvas.label(L"AuroraMarkdown", rect(60, 0, w - 67, 60), p.fg, w > 252 ? 20 : 18, true);
    const bool dragging = drag == Drag::Document;
    auto create = rect(14, 70, w - 140, 32);
    if (p.aurora)
        canvas.gradient(create, {14, 70}, {create.right, 102}, {0x9dffe3, 0x5bcdfa}, 7);
    else
        canvas.fill(create, p.accent, 7);
    float center = (create.left + create.right) / 2;
    canvas.icon("Plus", center - 18, 86, p.on, 16);
    canvas.label(tr(L"新建", L"New"), rect(create.left + 24, 70, width(create) - 24, 32), p.on, 14, true,
                 true);
    control(create, "new", tr(L"新建文档    Ctrl+N", L"New note    Ctrl+N"));
    auto nav = [&](float x, const string &key, const string &icon, const wstring &tip) {
        auto box = rect(x, 70, 32, 32);
        if (!dragging && has(box, mouse))
            canvas.fill(box, p.hover, 6);
        canvas.icon(icon, x + 16, 86, p.fg, 17);
        control(box, key, tip);
    };
    nav(w - 118, "folder", "FolderOpen", tr(L"打开文件夹", L"Open folder"));
    nav(w - 82, "recent", "History", tr(L"最近打开    Ctrl+Shift+O", L"Recent files    Ctrl+Shift+O"));
    nav(w - 46, "search", "Search",
        tr(L"全文搜索    Ctrl+Shift+F", L"Search all files    Ctrl+Shift+F"));
    canvas.line({14, 112}, {w - 14, 112}, p.line);
    float footer = ui.h - shelfFooter;
    canvas.fill(rect(0, footer, w - 1, shelfFooter), mix(p.panel, p.tint, .22f));
    canvas.line({0, footer}, {w, footer}, p.line);
    wstring destination;
    if (!dragging) {
        float space = (w - 12) / 3;
        auto tool = [&](int i, const string &key, const string &icon, const wstring &tip) {
            auto box = rect(8 + i * space, footer + (shelfFooter - 32) / 2, space - 4, 32);
            button(box, key, icon, L"", tip);
        };
        tool(0, "local", "HardDrive", tr(L"备份", L"Backup"));
        tool(1, "convert", "ArrowDownUp", tr(L"转换", L"Convert"));
        tool(2, "prefs", "Settings", tr(L"设置    Ctrl+,", L"Settings    Ctrl+,"));
    }
    constexpr float first = shelfStart;
    canvas.clip({0, first, w - 1, footer});
    float y = first + 6 - shelfY;
    auto next = [&](float h = 32) {
        Rect r = rect(12, y, w - 24, h);
        y += h;
        return r;
    };
    auto inside = [&](Rect r) { return r.bottom > first && r.top < footer; };
    auto hovered = [&](Rect r) { return has(r, mouse) && mouse.y >= first && mouse.y < footer; };
    auto highlight = [&](Rect r, const wstring &label) {
        destination = label;
        canvas.fill(r, p.tint, 6);
        canvas.border(r, p.accent, 6);
    };
    auto row = [&](Rect r, const string &k, const string &v, const wstring &title = L"",
                   float renameX = 0) {
        r.top = std::max(r.top, first);
        r.bottom = std::min(r.bottom, footer);
        if (r.top < r.bottom)
            controls.push_back({r, k, v, title, renameX});
    };
    const bool closed = s.value("workspaceCollapsed", false);
    auto heading = next(36);
    if (inside(heading)) {
        auto workspace = s.value("workspace", "");
        auto title = workspace.empty() ? wstring(tr(L"工作区", L"Workspace")) : wide(workspace);
        auto toggle = rect(heading.left, heading.top, w - 92, 36);
        if (dragging && hovered(heading))
            highlight(heading, tr(L"根目录", L"Root"));
        else if (!dragging && hovered(toggle))
            canvas.fill(toggle, p.hover, 6);
        canvas.icon(closed ? "ChevronRight" : "ChevronDown", 25, heading.top + 18, p.muted, 14);
        canvas.label(title, rect(39, heading.top, w - 124, 36), p.muted, 12, true);
        row(heading, "workspace", "", title);
        auto headingButton = [&](float x, const string &key, const string &icon, const wstring &tip) {
            auto box = rect(x - 15, heading.top + 3, 30, 30);
            if (!dragging && hovered(box))
                canvas.fill(box, p.hover, 6);
            canvas.icon(icon, x, heading.top + 18, p.muted, 17);
            row(box, key, "", tip);
        };
        headingButton(w - 61, "newFolder", "FolderPlus", tr(L"新建目录", L"New folder"));
        headingButton(w - 29, "open", "FilePlus2", tr(L"打开文件", L"Open file"));
    }
    if (!closed) {
        for (const auto &entry : editor->sidebarRows()) {
            auto r = next();
            if (!inside(r))
                continue;
            const float x = std::min(entry.depth, 6) * 16.f + 15.f;
            const bool over = hovered(r);
            const bool doc = entry.kind == SidebarRow::Document;
            const bool selected = doc && s.at("id") == entry.id;
            const bool target = dragging && over && entry.kind == SidebarRow::Folder;
            if (target)
                highlight(r, wide(entry.title));
            else if ((!dragging && over) || selected)
                canvas.fill(r, selected ? p.tint : p.hover, 6);
            auto ink = selected || target ? p.accent : p.fg;
            if (dragging && doc && entry.id == pressedRow.arg)
                ink = p.muted;
            if (!doc)
                canvas.icon(entry.collapsed ? "ChevronRight" : "ChevronDown", x + 10, r.top + 16, ink,
                            14);
            if (entry.kind == SidebarRow::Other) {
                canvas.label(tr(L"其他文档", L"Other notes"), rect(39, r.top, w - 60, 32), ink);
                row(r, "other", "");
                continue;
            }
            const bool editable = entry.kind == SidebarRow::Folder && entry.canRename;
            const float renameX = editable ? x + 44 : 0;
            bool more = !dragging && (selected || over);
            canvas.icon(doc ? "FileText" : "Folder", x + 28, r.top + 16, ink, doc ? 16 : 17);
            row(r, doc ? "select" : "tree", entry.id, wide(doc ? entry.path : entry.title), renameX);
            if (editable && folderEdit.path == entry.id) {
                auto field = rect(renameX - 5, r.top + 2, w - renameX - 10, 28);
                canvas.fill(field, p.bg, 5);
                canvas.border(field, p.accent, 5);
                continue;
            }
            canvas.label(wide(entry.title), rect(x + 44, r.top, w - x - (more ? 91 : 61), 32), ink);
            if (more) {
                auto button = rect(w - 46, r.top, 34, 32);
                canvas.moreButton(w - 29, r.top + 16, p, has(button, mouse), selected);
                row(button, doc ? "docMenu" : "folderMenu", entry.id,
                    doc ? tr(L"文档操作", L"Document actions") : tr(L"目录操作", L"Folder actions"),
                    renameX);
            }
        }
    }
    canvas.unclip();
    if (dragging) {
        auto hint = destination.empty()
                        ? wstring(tr(L"拖到目录或工作区标题", L"Drop on a folder or workspace"))
                        : tr(L"移动到 ", L"Move to ") + destination;
        canvas.label(hint, rect(10, footer + 3, w - 20, 22), p.accent, 13, true, true);
        canvas.label(tr(L"磁盘文件保持不变 · Esc 取消", L"Workspace only · Esc to cancel"),
                     rect(10, footer + 25, w - 20, 20), p.muted, 12, false, true);
    }
    shelfMax = std::max(0.f, y + shelfY + 15 - footer);
    if (shelfY > shelfMax) {
        shelfY = shelfMax;
        repaint();
    }
}
void header() {
    auto &p = palette;
    float x = ui.side, w = ui.w;
    if (p.aurora)
        canvas.gradient(rect(x, 0, w - x, 60), {x, 0}, {w, 130},
                        p.dark ? vector<Color>{0x101b2e, 0x0c1627, 0x19364d, 0x10243d, 0x10172e}
                               : vector<Color>{0xe9f2ff, 0xfafbff, 0xd7f8ff, 0xe6edff, 0xf6fbff});
    canvas.line({x, 59.5f}, {w, 59.5f}, p.line);
    button(rect(x + 18, 13, 36, 34), "sidebar", "PanelLeft", L"", tr(L"侧栏", L"Sidebar"));
    float right = w - 17;
    auto item = [&](string key, string icon, wstring tip, bool active = false) {
        right -= 40;
        button(rect(right, 13, 36, 34), key, icon, L"", tip, active);
    };
    item("more", "Ellipsis", tr(L"更多", L"More"));
    item("language", "Languages", L"界面语言 / Language");
    if (w - x > 610)
        item("theme", p.dark ? "Sun" : "Moon", tr(L"切换主题", L"Switch theme"));
    item("versions", "History", tr(L"版本历史", L"Version history"));
    if (mode == Mode::Split)
        item("sync", "Link", tr(L"同步滚动", L"Scroll sync"), editor->state.value("sync", true));
    if (focusMode)
        item("focus", "Focus", tr(L"退出专注", L"Exit focus"), true);
    float tabs = right - 215;
    auto segment = rect(tabs, 12, 204, 36);
    canvas.fill(segment, mix(p.bg, p.soft, .5f), 9);
    canvas.border(segment, p.line, 9);
    button(rect(tabs + 4, 15, 80, 30), "live", "", tr(L"即时渲染", L"Live"), L"", mode == Mode::Live);
    button(rect(tabs + 86, 15, 56, 30), "split", "", tr(L"分栏", L"Split"), L"", mode == Mode::Split);
    button(rect(tabs + 144, 15, 56, 30), "read", "", tr(L"阅读", L"Read"), L"", mode == Mode::Read);
    auto folder = parent(editor->doc().at("path"));
    float start = x + 67;
    if (tabs - start > 235) {
        canvas.label((folder.empty() ? wstring(tr(L"工作区", L"Workspace"))
                                     : wide(folder.substr(0, folder.size() - 1))) +
                         L"　/",
                     rect(start, 0, 95, 60), p.muted);
        start += 99;
    }
    canvas.label(currentFile(), rect(start, 0, tabs - start - 8, 60), p.fg, 14, true);
    if (ui.top < 100)
        return;
    canvas.fill(rect(x, 60, w - x, 46), mix(p.bg, p.panel, .33f));
    canvas.line({x, 105.5f}, {w, 105.5f}, p.line);
    float step = std::min(39.f, (w - x - 106) / 13);
    float dx = x + 16;
    auto tool = [&](string k, string icon, const wchar_t *cn, const wchar_t *en, bool off = false) {
        button(rect(dx, 66, step - 1, 34), k, icon, L"", tr(cn, en), false, off);
        dx += step;
    };
    auto sep = [&]() {
        canvas.line({dx + 4, 75}, {dx + 4, 91}, p.line);
        dx += 9;
    };
    tool("undo", "Undo2", L"撤销", L"Undo", !editor->canUndo());
    tool("redo", "Redo2", L"重做", L"Redo", !editor->canRedo());
    sep();
    tool("heading", "Pilcrow", L"标题", L"Heading");
    tool("bold", "Bold", L"粗体", L"Bold");
    tool("italic", "Italic", L"斜体", L"Italic");
    tool("strike", "Strikethrough", L"删除线", L"Strike");
    sep();
    tool("link", "Link", L"链接", L"Link");
    tool("image", "Image", L"图片", L"Image");
    tool("code", "CodeXml", L"代码", L"Code");
    tool("math", "Sigma", L"公式", L"Math");
    sep();
    tool("list", "List", L"列表", L"List");
    tool("quote", "Quote", L"引用", L"Quote");
    button(rect(w - 101, 66, 91, 34), "outline", "ListTree", tr(L"大纲", L"Outline"), L"", outline);
}
void footer() {
    float y = ui.bottom, w = ui.w;
    auto &p = palette;
    canvas.line({ui.side, y + .5f}, {w, y + .5f}, p.line);
    bool changed = editor->doc().value("changed", false);
    button(rect(ui.side + 14, y + 3, 155, 29), "save",
           changed     ? "Save"
           : storageOK ? "Check"
                       : "Info",
           !storageOK                           ? tr(L"草稿写入失败", L"Draft not saved")
           : changed                            ? tr(L"待保存", L"Save changes")
           : editor->doc().contains("nativeId") ? tr(L"已保存", L"Saved")
                                                : tr(L"本地草稿", L"Local draft"));
    canvas.label(std::to_wstring(characterCount) + tr(L" 字符　 UTF-8　 ", L" chars   UTF-8   ") +
                     wide(editor->doc().value("eol", "LF")),
                 rect(w - 330, y, 192, 35), p.muted, 12, false, true);
    button(rect(w - 136, y + 3, 32, 29), "minus", "Minus", L"", L"−");
    button(rect(w - 104, y + 3, 54, 29), "reset", "",
           std::to_wstring(editor->state.value("zoom", 100)) + L"%");
    button(rect(w - 50, y + 3, 32, 29), "plus", "Plus", L"", L"+");
    if (!notice.empty()) {
        auto r = rect((ui.side + w) / 2 - 177, y - 62, 354, 40);
        canvas.fill(r, p.fg, 10);
        canvas.label(notice, r, p.bg, 14, false, true);
    }
}
void drawOutline() {
    if (ui.right == ui.w)
        return;
    float x = ui.right + 8, w = ui.w - x - 8, y = ui.top + 14 - outlineY;
    canvas.line({ui.right, ui.top}, {ui.right, ui.bottom}, palette.line);
    canvas.clip({ui.right, ui.top, ui.w, ui.bottom});
    for (size_t i = 0; i < paper.blocks.size(); i++) {
        auto &b = paper.blocks[i];
        if (b.type != "heading")
            continue;
        if (y + 34 > ui.top && y < ui.bottom) {
            auto r = rect(x, y, w, 34);
            if (has(r, mouse))
                canvas.fill(r, palette.hover, 6);
            canvas.label(wide(b.plain()), rect(x + b.level * 8, y, w - b.level * 8, 34), palette.fg, 13,
                         b.level == 1);
            r.top = std::max(r.top, ui.top);
            r.bottom = std::min(r.bottom, ui.bottom);
            control(r, "jump", wide(b.plain()), std::to_string(i));
        }
        y += 34;
    }
    canvas.unclip();
    outlineMax = std::max(0.f, y + outlineY - ui.bottom);
}
void drawSource() {
    if (mode != Mode::Split)
        return;
    canvas.fill({ui.side, ui.top, ui.split, ui.bottom}, palette.soft);
    canvas.line({ui.split, ui.top}, {ui.split, ui.bottom}, palette.line);
    canvas.fill(rect(ui.split - 2, (ui.top + ui.bottom) / 2 - 14, 4, 28),
                std::abs(mouse.x - ui.split) < 6 ? palette.accent : palette.line, 2);
    canvas.clip({ui.side, ui.top, ui.side + 49, ui.bottom});
    LONG first = static_cast<LONG>(SendMessageW(input, EM_GETFIRSTVISIBLELINE, 0, 0));
    auto pos = static_cast<size_t>(SendMessageW(input, EM_LINEINDEX, first, 0));
    if (pos <= fieldValue.size()) {
        size_t number = 1 + std::count(fieldValue.begin(), fieldValue.begin() + pos, L'\n');
        while (pos <= fieldValue.size()) {
            POINTL point{};
            SendMessageW(input, EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&point), pos);
            float y = ui.top + point.y / scale;
            if (y > ui.bottom)
                break;
            if (pos == 0 || fieldValue[pos - 1] == L'\n') {
                canvas.label(std::to_wstring(number), rect(ui.side + 4, y, 42, type.size * 1.3f),
                             palette.muted, type.size * .78f, false, true, type.code);
            }
            pos = fieldValue.find(L'\n', pos);
            if (pos == string::npos)
                break;
            ++number;
            ++pos;
        }
    }
    canvas.unclip();
}
Rect thumb() {
    float h = ui.bottom - ui.top;
    float length = std::max(24.f, h * h / (pageLimit() + h));
    return rect(ui.right - 8, ui.top + (h - length) * scroll / std::max(1.f, pageLimit()), 6, length);
}
void paint() {
    PAINTSTRUCT ps{};
    auto dc = BeginPaint(window, &ps);
    RECT bounds{};
    GetClientRect(window, &bounds);
    if (ready && bounds.right && bounds.bottom) {
        try {
            controls.clear();
            canvas.begin(dc, bounds, scale * 96);
            canvas.target->Clear(D2D1::ColorF(palette.bg));
            sidebar();
            header();
            drawSource();
            drawOutline();
            auto area = ui.page;
            area.top = ui.top;
            float offset = scroll - (ui.page.top - ui.top);
            paper.draw(area, offset, active, activeHeight());
            if (active < paper.items.size()) {
                const float top = paper.items[active].y;
                if (!fieldValue.empty())
                    inlinePreview.draw(area, offset - top - editHeight - type.spacing);
                canvas.clip({ui.split, ui.top, ui.right, ui.bottom});
                canvas.border(rect(ui.page.left - .75f, ui.page.top + top - scroll - .75f,
                                   width(ui.page) + 1.5f, editHeight + 1.5f),
                              mix(palette.bg, palette.accent, .52f), 7);
                canvas.unclip();
            }
            if (pageLimit() > 0)
                canvas.fill(thumb(), palette.line, 3);
            footer();
            HRESULT result = canvas.target->EndDraw();
            if (result == D2DERR_RECREATE_TARGET) {
                canvas.createTarget();
                refresh();
            }
            if (ui.side && editor->state.value("mark", 0) == 0)
                DrawIconEx(dc, px(18), px(13), logo, px(34), px(34), 0, nullptr, DI_NORMAL);
        } catch (...) {
            EndPaint(window, &ps);
            throw;
        }
    }
    EndPaint(window, &ps);
}

wstring stamp(const Json &value) {
    std::time_t t = static_cast<std::time_t>(value.value("time", int64_t(0)) / 1000);
    std::tm local{};
    wchar_t result[32]{};
    if (!localtime_s(&local, &t))
        std::wcsftime(result, 32, L"%Y-%m-%d  %H:%M", &local);
    return result;
}
int selectOption(const wstring &title, const vector<Option> &options, bool search = false) {
    return choose(window, title, options, isZh, search);
}
void newNote(const string &proposed = {}) {
    Dialog d(window, tr(L"新建文档", L"New document"), 440, 274);
    d.label(tr(L"文档名称", L"Title"), 20, 16, 400);
    auto title = d.edit(wide(proposed), 10, 20, 43, 400);
    vector<wstring> dirs{tr(L"根目录", L"Root")};
    vector<string> names{""};
    string current = parent(editor->doc().at("path"));
    int dir = 0;
    for (const auto &path : editor->folderPaths()) {
        if (path + "/" == current)
            dir = static_cast<int>(dirs.size());
        dirs.push_back(wide(path));
        names.push_back(path + "/");
    }
    d.label(tr(L"保存在工作区", L"Workspace folder"), 20, 90, 400);
    auto folder = d.combo(dirs, dir, 11, 20, 117, 400);
    d.label(tr(L"文档先存为本地草稿，首次保存时选择文件位置。",
               L"Created as a local draft. Choose a file location when saving."),
            20, 166, 400, 42);
    d.button(tr(L"取消", L"Cancel"), IDCANCEL, 205, 219, 102);
    d.button(tr(L"创建", L"Create"), IDOK, 318, 219, 102);
    if (d.run(title) != IDOK)
        return;
    auto name = utf(Dialog::value(title));
    if (name.size() >= 3 && name.substr(name.size() - 3) == ".md")
        name.resize(name.size() - 3);
    if (name.empty() || name.find_first_of("/\\:*?\"<>|") != string::npos)
        throw std::runtime_error("path");
    editor->create(names.at(Dialog::index(folder)) + name, "# " + name + "\n\n");
    mode = Mode::Live;
    refresh(true);
    auto pos = editor->text().size();
    Block blank;
    blank.start = blank.end = pos;
    paper.blocks.push_back(blank);
    Element item;
    item.y = paper.height + type.spacing;
    item.height = 55;
    paper.items.push_back(item);
    paper.height = item.y + item.height;
    openPart(paper.items.size() - 1, {pos, pos});
}
// Keep folder editing separate from RichEdit. Hiding this control must never
// rebuild an active Markdown paragraph or replace its selection.
void cancelFolderRename(bool restoreFocus = true) {
    if (folderEdit.path.empty())
        return;
    folderEdit.path.clear();
    folderEdit.ime = false;
    SendMessageW(folderEdit.field, EM_HIDEBALLOONTIP, 0, 0);
    ShowWindow(folderEdit.field, SW_HIDE);
    if (restoreFocus)
        SetFocus(folderEdit.previous == input && editing() ? input : window);
    repaint();
}
void commitFolderRename() {
    if (folderEdit.path.empty())
        return;
    try {
        editor->renameFolder(folderEdit.path, utf(Dialog::value(folderEdit.field)));
    } catch (const std::exception &e) {
        const string error = e.what();
        const wchar_t *reason =
            error == "duplicate" ? tr(L"同名目录或文档已存在。", L"That name is already in use.")
            : error == "path"    ? tr(L"请输入有效的目录名称。", L"Enter a valid folder name.")
            : error == "bound"
                ? tr(L"不能修改磁盘上的目录。", L"Folders on disk cannot be renamed here.")
            : error == "missing" ? tr(L"找不到该目录。", L"Folder not found.")
                                 : tr(L"无法保存目录名称。", L"Could not save the folder name.");
        EDITBALLOONTIP message{sizeof(EDITBALLOONTIP), tr(L"重命名目录", L"Rename folder"), reason,
                               TTI_ERROR};
        if (!SendMessageW(folderEdit.field, EM_SHOWBALLOONTIP, 0, reinterpret_cast<LPARAM>(&message)))
            say(reason);
        return;
    }
    cancelFolderRename();
    SetWindowTextW(window, (currentFile() + L" · AuroraMarkdown").c_str());
    tipText.clear();
}
LRESULT CALLBACK folderProcedure(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_IME_STARTCOMPOSITION || msg == WM_IME_ENDCOMPOSITION)
        folderEdit.ime = msg == WM_IME_STARTCOMPOSITION;
    if (!folderEdit.ime && (msg == WM_KEYDOWN || msg == WM_CHAR)) {
        if (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB) {
            if (msg == WM_KEYDOWN) {
                if (wp == VK_RETURN)
                    commitFolderRename();
                else
                    cancelFolderRename();
            }
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == 'A' && GetKeyState(VK_CONTROL) < 0)
            return SendMessageW(w, EM_SETSEL, 0, -1);
    }
    return DefSubclassProc(w, msg, wp, lp);
}
void beginFolderRename(const Control &row) {
    if (!row.renameX || row.arg.empty())
        return;
    if (!folderEdit.field) {
        auto field = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
                                     reinterpret_cast<HMENU>(102), GetModuleHandleW(nullptr), nullptr);
        if (!field || !SetWindowSubclass(field, folderProcedure, 1, 0)) {
            if (field)
                DestroyWindow(field);
            say(tr(L"无法开始重命名。", L"Cannot start renaming."));
            return;
        }
        folderEdit.field = field;
    }
    SendMessageW(tooltip, TTM_POP, 0, 0);
    auto font = CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    SendMessageW(folderEdit.field, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    if (folderEdit.font)
        DeleteObject(folderEdit.font);
    folderEdit.font = font;
    folderEdit.path = row.arg;
    folderEdit.previous = GetFocus();
    // The first and last visible rows may be clipped by the fixed tools.
    float top = row.area.top;
    if (height(row.area) < 32) {
        float hidden = 32 - height(row.area);
        if (row.area.top == shelfStart)
            shelfY -= hidden;
        else {
            shelfY += hidden;
            top -= hidden;
        }
    }
    SetWindowTextW(folderEdit.field, wide(leaf(row.arg)).c_str());
    SendMessageW(folderEdit.field, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    SetWindowPos(folderEdit.field, HWND_TOP, px(row.renameX), px(top + 7),
                 px(ui.side - row.renameX - 20), px(20), SWP_SHOWWINDOW | SWP_NOACTIVATE);
    SetFocus(folderEdit.field);
    SendMessageW(folderEdit.field, EM_SETSEL, 0, -1);
    repaint();
}
// Folder operations update only the sidebar and title. In particular, a
// rejected drop must leave the active paragraph, selection and undo log intact.
bool workspaceChange(const std::function<void()> &change) {
    HWND previous = GetFocus();
    try {
        change();
    } catch (const std::exception &e) {
        string reason = e.what();
        if (reason == "duplicate")
            fail(tr(L"目标位置已有同名目录或文档。",
                    L"A folder or document with that name already exists."));
        else if (reason == "missing")
            fail(tr(L"找不到该目录或文档。", L"Folder or document not found."));
        else if (reason == "bound")
            fail(tr(L"不能重命名或删除磁盘目录。",
                    L"Folders on disk cannot be renamed or deleted here."));
        else
            report(e);
        if (previous == input && editing())
            SetFocus(input);
        return false;
    }
    tipText.clear();
    SetWindowTextW(window, (currentFile() + L" · AuroraMarkdown").c_str());
    repaint();
    return true;
}
void newFolder(const string &parentPath) {
    auto previous = GetFocus();
    auto title =
        parentPath.empty() ? tr(L"新建目录", L"New folder") : tr(L"新建子目录", L"New subfolder");
    auto name = ask(window, title, tr(L"目录名称（仅在工作区中创建）", L"Folder name (workspace only)"),
                    "", isZh);
    if (!name.empty())
        workspaceChange([&] { editor->createFolder(parentPath, name); });
    if (previous == input && editing())
        SetFocus(input);
}
struct FolderMenu {
    enum : UINT { Add = 1, Rename = 2, Remove = 3 };
    WorkspaceMenu root{palette, static_cast<int>(GetDpiForWindow(window))};
    explicit FolderMenu(bool editable) {
        root.add(Add, tr(L"新建子目录…", L"New subfolder…"));
        if (editable) {
            root.add(Rename, tr(L"重命名目录", L"Rename folder"));
            AppendMenuW(root.get(), MF_SEPARATOR, 0, nullptr);
            root.add(Remove, tr(L"删除目录", L"Delete folder"), true);
        }
    }
    void track(const Control &row, RECT button) const {
        UINT choice = root.track(window, button);
        if (choice == Add) {
            newFolder(row.arg);
        } else if (choice == Rename && row.renameX) {
            beginFolderRename(row);
        } else if (choice == Remove && row.renameX) {
            auto prompt = wide(row.arg) + L"\n\n" +
                          tr(L"删除该目录？其中的文档和子目录将移到上一级，磁盘文件保持不变。",
                             L"Delete this folder? Its documents and subfolders will move up one level. "
                             L"Files on disk will stay in place.");
            if (confirm(prompt))
                workspaceChange([&] { editor->deleteFolder(row.arg); });
        }
    }
};
// Keep the document ID with the command. List dialogs can close and re-enable
// their parent before opening a confirmation or changing the workspace.
struct NoteAction {
    string id, key;
    void apply() const {
        if (!key.empty())
            action(key, id);
    }
};
struct DocumentMenu {
    enum : UINT { Remove = 2, Trash = 3 };
    WorkspaceMenu root{palette, static_cast<int>(GetDpiForWindow(window))};
    string id;
    bool canTrash = false;
    explicit DocumentMenu(string note) : id(std::move(note)) {
        const auto &docs = editor->state.at("docs");
        auto entry =
            std::find_if(docs.begin(), docs.end(), [&](const Json &d) { return d.at("id") == id; });
        if (entry == docs.end())
            throw std::runtime_error("missing");
        canTrash = !entry->value("nativeId", "").empty() && entry->contains("base") &&
                   entry->at("base").is_string();
        root.add(Remove, tr(L"从工作区移除", L"Remove from workspace"));
        if (canTrash)
            root.add(Trash, tr(L"删除源文件", L"Move source file to Recycle Bin"), true);
    }
    NoteAction resolve(UINT command) const {
        if (command == Remove)
            return {id, "remove"};
        if (command == Trash && canTrash)
            return {id, "trash"};
        return {};
    }
    NoteAction track(HWND owner, RECT button) const { return resolve(root.track(owner, button)); }
};
void sidebarMenu(const Control &row) {
    RECT button{px(ui.side - 46), px(row.area.top), px(ui.side - 12), px(row.area.bottom)};
    MapWindowPoints(window, HWND_DESKTOP, reinterpret_cast<POINT *>(&button), 2);
    SendMessageW(tooltip, TTM_POP, 0, 0);
    if (row.key == "tree" || row.key == "folderMenu")
        FolderMenu(row.renameX != 0).track(row, button);
    else
        DocumentMenu(row.arg).track(window, button).apply();
}
void removeDoc(const string &id, bool trash) {
    for (const auto &d : editor->state["docs"])
        if (d.at("id") == id) {
            auto title = wide(d.at("path"));
            title += tr(L"\n\n将移除本地副本、所有未保存编辑及版本历史。",
                        L"\n\nThis removes the local copy, unsaved changes and version history.");
            title += trash ? tr(L"下一步请核对回收站中的源文件路径。",
                                L" Verify the full source path in the next dialog before recycling.")
                           : tr(L"磁盘源文件保持不变。继续吗？",
                                L" The file on disk stays in place. Continue?");
            if (confirm(title) && editor->remove(id, trash))
                refresh(true);
            return;
        }
}
void listNotes(bool recent) {
    vector<Option> notes;
    auto &s = editor->state;
    auto title = recent ? tr(L"最近打开", L"Recent files") : tr(L"全文搜索", L"Search all files");
    auto append = [&](const Json &d) {
        notes.emplace_back(d.at("id"), wide(d.at("path")) + L"     " + stamp(d),
                           recent ? "" : d.value("txt", ""));
    };
    if (recent) {
        for (const auto &id : s.at("recent"))
            for (const auto &d : s.at("docs"))
                if (d.at("id") == id)
                    append(d);
    } else
        for (const auto &d : s.at("docs"))
            append(d);
    NoteAction pending;
    auto menu = [&](HWND owner, RECT anchor, const string &id) {
        pending = DocumentMenu(id).track(owner, anchor);
        return !pending.key.empty();
    };
    int i = choose(window, title, notes, isZh, !recent, menu,
                   recent ? tr(L"清空记录", L"Clear history") : L"",
                   recent ? tr(L"打开文件", L"Open file") : L"");
    if (!pending.key.empty())
        pending.apply();
    else if (i >= 0)
        action("select", notes.at(i).key);
    else if (recent && i == -1001)
        action("open");
    else if (recent && i == -1000) {
        s["recent"] = Json::array();
        persist();
    }
}
void versions() {
    auto &v = editor->doc().at("versions");
    Dialog d(window, tr(L"版本历史", L"Version history"), 600, 451);
    d.label(currentFile(), 18, 19, 390);
    d.button(tr(L"保存当前版本", L"Snapshot"), 1000, 421, 12, 158);
    d.label(tr(L"最多保留最近 24 个版本。恢复前会保留当前内容。",
               L"Up to 24 snapshots. Current text is preserved before restore."),
            18, 61, 560);
    vector<wstring> names;
    for (auto &item : v)
        names.push_back(stamp(item) + L"    ·    " + std::to_wstring(wide(item.at("txt")).size()) +
                        tr(L" 字符", L" chars"));
    if (names.empty())
        names.push_back(tr(L"暂无版本", L"No snapshots"));
    auto combo = d.combo(names, 0, 11, 18, 94, 562);
    auto preview = d.edit(L"", 12, 18, 140, 562, 232, ES_READONLY | ES_MULTILINE | WS_VSCROLL);
    d.button(tr(L"取消", L"Cancel"), IDCANCEL, 304, 395, 112);
    auto restore = d.button(tr(L"恢复此版本", L"Restore"), IDOK, 428, 395, 152);
    EnableWindow(restore, !v.empty());
    auto update = [&] {
        int i = Dialog::index(combo);
        if (i >= 0 && size_t(i) < v.size()) {
            wstring text;
            for (wchar_t c : wide(v[i].at("txt"))) {
                if (c == L'\n')
                    text += L'\r';
                text += c;
            }
            SetWindowTextW(preview, text.c_str());
        }
    };
    update();
    int result = d.run(combo, [&](int id, int event) {
        if (id == 11 && event == CBN_SELCHANGE)
            update();
    });
    if (result == 1000) {
        editor->snapshot();
        say(tr(L"已保存快照", L"Snapshot saved"));
    } else if (result == IDOK && !v.empty()) {
        editor->restore(Dialog::index(combo));
        refresh(true);
    }
}
void backupAction(bool save) {
    if (save) {
        auto path = pick("export", L"AuroraMarkdown.json");
        if (!path.empty())
            writeFile(path, editor->backup());
    } else {
        auto path = pick("recover", {});
        if (!path.empty() &&
            confirm(tr(L"从备份中导入文档副本？", L"Import copies from this backup?"))) {
            editor->recover(readFile(path, 240u << 20));
            refresh(true);
        }
    }
}
size_t snapshotCount() {
    size_t total = 0;
    for (const auto &note : editor->state.at("docs"))
        total += note.at("versions").size();
    return total;
}
const wchar_t *backupDescription() {
    return tr(L"备份包含正文、目录与版本历史。图片和字体需单独保留。恢复时导入为新副本。",
              L"Backups include text, folders and snapshots. Keep images and fonts separately. "
              L"Restoring creates new copies.");
}
void backup() {
    Dialog d(window, tr(L"本地备份", L"Local backup"), 520, 240);
    d.label(tr(L"文档副本", L"Documents") + wstring(L"    ") +
                std::to_wstring(editor->state.at("docs").size()),
            20, 18, 460);
    d.label(tr(L"本地版本", L"Snapshots") + wstring(L"    ") + std::to_wstring(snapshotCount()), 20, 55,
            460);
    d.label(backupDescription(), 20, 99, 470, 70);
    d.button(tr(L"从备份恢复", L"Restore backup"), 1000, 20, 181, 214);
    auto save = d.button(tr(L"导出本地备份", L"Export backup"), IDOK, 251, 181, 245);
    int ret = d.run(save);
    if (ret == IDOK || ret == 1000)
        backupAction(ret == IDOK);
}
void output(const string &format) {
    auto name = Path(currentFile()).stem().u8string();
    Images images;
    if (format == "html" || format == "zip" || format == "pdf")
        images = collectImages(*library, editor->doc().value("nativeId", ""), editor->text());
    if (format == "pdf") {
        printDocument(window, currentFile(), editor->text(), images, type, canvas);
        repaint();
        return;
    }
    auto path = pick("export", fs::u8path(name + "." + format));
    if (path.empty())
        return;
    auto bytes = format == "zip"
                     ? bundleDocument(utf(currentFile()), editor->text(), images)
                     : exportDocument(format, name, editor->text(), images, isZh ? "zh" : "en");
    writeFile(path, bytes);
}
void convert() {
    struct Target {
        const wchar_t *label;
        const char *format;
        int width;
    };
    const Target incoming[] = {{L"Word .docx", "*.docx", 91},
                               {L"PowerPoint", "*.pptx", 94},
                               {L"Excel", "*.xlsx", 54},
                               {L"HTML", "*.html;*.htm", 58},
                               {L"EPUB", "*.epub", 60},
                               {L"PDF", "*.pdf", 49},
                               {L"OpenDocument", "*.odt;*.odp;*.ods", 119},
                               {L"CSV / TSV", "*.csv;*.tsv", 84},
                               {L"JSON / XML", "*.json;*.xml", 98}};
    const Target outgoing[] = {
        {L"Markdown", "md", 89},       {L"HTML", "html", 58}, {L"PDF", "pdf", 49},
        {L"Word .docx", "docx", 91},   {L"EPUB", "epub", 60}, {L"RTF", "rtf", 47},
        {L"OpenDocument", "odt", 119}, {L"LaTeX", "tex", 66}, {tr(L"纯文本", L"Plain text"), "txt", 87}};
    Dialog d(window, tr(L"格式转换", L"Convert"), 610, 384);
    auto row = [&](const auto &targets, int y, int start) {
        int x = 22;
        for (auto &item : targets) {
            if (x + item.width > 595) {
                x = 22;
                y += 42;
            }
            d.button(item.label, start++, x, y, item.width, 35);
            x += item.width + 6;
        }
    };
    d.label(tr(L"转为 Markdown", L"Import as Markdown"), 22, 35, 553);
    row(incoming, 68, 1000);
    d.label(tr(L"导出当前文档", L"Export current document"), 22, 159, 553);
    row(outgoing, 190, 1100);
    d.label(
        tr(L"仅处理本地文件。转换以文字和标题为主，复杂排版、图表和图片可能丢失。PDF "
           L"导入需要系统文本筛选器。导出时在打印窗口选择另存为 PDF。",
           L"Local files only. Conversions focus on text and headings. Complex layout, charts and "
           L"images may change. PDF import requires a text filter. To export PDF, choose Print to PDF."),
        22, 296, 565, 81);
    int result = d.run(d.item(1000));
    if (result >= 1100 && result < 1109)
        output(outgoing[result - 1100].format);
    else if (result >= 1000 && result < 1009) {
        auto path = pick("import", fs::u8path(incoming[result - 1000].format));
        if (!path.empty()) {
            editor->create(path.stem().u8string(), importDocument(path));
            refresh(true);
        }
    }
}
void language() {
    vector<Option> options{
        {"system", tr(L"跟随系统", L"System default")}, {"zh", L"简体中文"}, {"en", L"English"}};
    for (auto &item : options)
        if (editor->state.at("lang") == item.key)
            item.name = L"✓   " + item.name;
    int i = selectOption(L"界面语言 · Language", options);
    if (i >= 0) {
        editor->state["lang"] = options[i].key;
        persist();
        refresh();
    }
}
void preferences() {
    auto &s = editor->state;
    Dialog d(window, tr(L"设置", L"Settings"), 864, 596);
    const wchar_t *labels[] = {tr(L"外观与配色", L"Appearance"), tr(L"字体与排版", L"Typography"),
                               tr(L"编辑器", L"Editor"), tr(L"历史与备份", L"Backups"),
                               tr(L"通用", L"General")};
    for (int i = 0; i < 5; i++)
        d.button(labels[i], 400 + i, 11, 16 + i * 45, 162, 40);
    d.page(0);
    d.label(tr(L"应用外观", L"App theme"), 210, 84, 220);
    auto theme =
        d.combo({tr(L"跟随系统", L"System"), tr(L"浅色模式", L"Light"), tr(L"深色模式", L"Dark")},
                s.at("appearance") == "light"  ? 1
                : s.at("appearance") == "dark" ? 2
                                               : 0,
                10, 656, 80, 177);
    d.light = std::clamp(s.value("light", 0), 0, 9);
    d.dark = std::clamp(s.value("dark", 10), 10, 19);
    d.label(tr(L"浅色模式", L"Light theme"), 210, 132, 525);
    d.label(tr(L"深色模式", L"Dark theme"), 210, 343, 525);
    for (int i = 0; i < 20; i++) {
        int j = i % 10;
        d.button(wide(isZh ? themes[i].zh : themes[i].en), 500 + i, 210 + 126 * (j % 5),
                 162 + 84 * (j / 5) + 211 * (i / 10), 117, 76);
    }

    d.page(1);
    d.label(tr(L"山野手记      雾散之前，听风。      render()",
               L"Field notes      Listen to the wind.      render()"),
            210, 74, 606);
    vector<wstring> faces{L"",         L"Segoe UI", L"Microsoft YaHei", L"SimSun", L"Georgia",
                          L"Consolas", L"Arial"};
    for (auto &font : canvas.custom)
        faces.push_back(font.first);
    auto face = [&](const wchar_t *label, const string &key, int y, int id) {
        d.label(label, 210, y + 4, 180);
        auto c = d.combo(faces, 0, id, 514, y, 318, true);
        SetWindowTextW(c, wide(s.value(key, "")).c_str());
        return c;
    };
    auto body = face(tr(L"正文", L"Body"), "body", 119, 11);
    auto heading = face(tr(L"标题", L"Heading"), "heading", 167, 12);
    auto code = face(tr(L"代码", L"Code"), "code", 215, 13);
    struct Slider {
        const char *key;
        float unit;
        HWND bar, value;
        int initial;
    };
    vector<Slider> sliders;
    auto add = [&](const wchar_t *name, const char *key, int low, int high, float unit) {
        int i = static_cast<int>(sliders.size()), y = 271 + 49 * i;
        d.label(name, 210, y, 142);
        auto bar = d.add(TRACKBAR_CLASSW, L"", 20 + i, 407, y, 337, 34, WS_TABSTOP | TBS_NOTICKS);
        SendMessageW(bar, TBM_SETRANGE, TRUE, MAKELPARAM(low, high));
        int initial = static_cast<int>(std::round(s.value(key, 0.f) / unit));
        SendMessageW(bar, TBM_SETPOS, TRUE, initial);
        auto value = d.add(L"STATIC", L"", 30 + i, 759, y, 75, 29, SS_CENTER);
        sliders.push_back({key, unit, bar, value, initial});
    };
    add(tr(L"字号", L"Size"), "size", 13, 30, 1);
    add(tr(L"行高", L"Line height"), "leading", 24, 48, .05f);
    add(tr(L"行宽", L"Width"), "width", 44, 120, 10);
    add(tr(L"段落间距", L"Spacing"), "spacing", 0, 42, 1);
    add(tr(L"首行缩进", L"First line indent"), "indent", 0, 8, .5f);
    auto showValues = [&] {
        for (auto &sl : sliders) {
            int index = static_cast<int>(SendMessageW(sl.bar, TBM_GETPOS, 0, 0));
            double val =
                index == sl.initial ? s.value(sl.key, 0.) : std::round(index * sl.unit * 100.) / 100;
            wchar_t buffer[32]{};
            std::swprintf(buffer, 32, L"%.4g", val);
            SetWindowTextW(sl.value, buffer);
        }
    };
    showValues();
    d.button(tr(L"添加自定义字体", L"Import font"), 1000, 640, 531, 192, 38);

    d.page(2);
    bool focus = focusMode, center = typewriter, sync = s.value("sync", true);
    const wchar_t *names[] = {tr(L"专注模式", L"Focus mode"), tr(L"打字机滚动", L"Typewriter scrolling"),
                              tr(L"分栏同步滚动", L"Synchronize scrolling")};
    auto toggle = [](bool checked) { return checked ? tr(L"已开启", L"On") : tr(L"已关闭", L"Off"); };
    for (int i = 0; i < 3; i++) {
        d.label(names[i], 210, 87 + i * 66, 418);
        d.button(toggle(i == 0 ? focus : i == 1 ? center : sync), 560 + i, 714, 79 + i * 66, 117, 37);
    }
    d.label(tr(L"图片", L"Images"), 210, 289, 208);
    d.label(tr(L"粘贴图片会生成 ./images/ 相对路径。选择「下载含图片的 "
               L"ZIP」可保存文档和图片。图片存放在源文件旁边的 images 文件夹。",
               L"Pasted images use ./images/ paths relative to your document. Choose Download ZIP with "
               L"images to export a portable copy."),
            210, 329, 597, 111);

    d.page(3);
    d.label(tr(L"本地历史", L"Local history"), 210, 87, 418);
    d.button(tr(L"查看版本", L"Snapshots"), 1001, 684, 79, 149, 37);
    d.label(wstring(tr(L"文档副本", L"Documents")) + L"       " + std::to_wstring(s.at("docs").size()),
            210, 163, 550);
    d.label(wstring(tr(L"本地版本", L"Local versions")) + L"       " + std::to_wstring(snapshotCount()),
            210, 217, 550);
    d.label(backupDescription(), 210, 293, 589, 74);
    d.button(tr(L"从备份恢复", L"Restore backup"), 1002, 433, 411, 190, 37);
    d.button(tr(L"导出本地备份", L"Export backup"), 1003, 643, 411, 190, 37);

    d.page(4);
    d.label(tr(L"界面语言", L"Language"), 210, 87, 260);
    auto lang = d.combo({tr(L"跟随系统", L"System default"), L"简体中文", L"English"},
                        s.at("lang") == "zh"   ? 1
                        : s.at("lang") == "en" ? 2
                                               : 0,
                        15, 658, 82, 175);
    d.label(tr(L"应用图标", L"Workspace icon"), 210, 164, 260);
    d.mark = std::clamp(s.value("mark", 0), 0, 3);
    for (int i = 0; i < 4; ++i)
        d.button(std::to_wstring(i + 1), 550 + i, 616 + i * 55, 153, 48, 40);
    d.label(tr(L"命令面板        Ctrl+K", L"Command palette        Ctrl+K"), 210, 241, 384);
    d.button(tr(L"打开命令面板", L"Open palette"), 1004, 658, 233, 175, 37);
    d.label(tr(L"AuroraMarkdown     ·     图标设置用于工作区左上角。",
               L"AuroraMarkdown     ·     Choose the symbol shown in the workspace."),
            210, 322, 590, 60);
    d.show(0);
    int result = d.run(d.item(400), [&](int id, int event) {
        if (id >= 400 && id <= 404) {
            d.show(id - 400);
            return;
        }
        if (id >= 500 && id < 520) {
            (id < 510 ? d.light : d.dark) = id - 500;
            if (Dialog::index(theme) != 0)
                SendMessageW(theme, CB_SETCURSEL, id < 510 ? 1 : 2, 0);
            d.invalidate();
        }
        if ((id == 10 && event == CBN_SELCHANGE) || (id >= 500 && id < 520)) {
            s["appearance"] = Dialog::index(theme) == 1   ? "light"
                              : Dialog::index(theme) == 2 ? "dark"
                                                          : "system";
            s["light"] = d.light;
            s["dark"] = d.dark;
            colors();
            d.recolor();
            layout(true);
        } else if (id >= 550 && id < 554) {
            d.mark = id - 550;
            d.invalidate();
        } else if (id >= 560 && id < 563) {
            bool &value = id == 560 ? focus : id == 561 ? center : sync;
            value = !value;
            SetWindowTextW(d.item(id), toggle(value));
        } else if (id == 0)
            showValues();
    });
    s["body"] = utf(Dialog::value(body));
    s["heading"] = utf(Dialog::value(heading));
    s["code"] = utf(Dialog::value(code));
    for (auto &sl : sliders) {
        int index = static_cast<int>(SendMessageW(sl.bar, TBM_GETPOS, 0, 0));
        if (index == sl.initial)
            continue;
        if (sl.unit >= 1)
            s[sl.key] = static_cast<int>(sl.unit * index);
        else
            s[sl.key] = std::round(index * sl.unit * 100.) / 100;
    }
    s["mark"] = d.mark;
    s["lang"] = Dialog::index(lang) == 1 ? "zh" : Dialog::index(lang) == 2 ? "en" : "system";
    focusMode = focus;
    typewriter = center;
    s["sync"] = sync;
    persist();
    refresh();
    if (result == 1000) {
        auto path = pick("font", {});
        if (path.empty())
            return;
        string bytes = readFile(path, 40u << 20);
        auto family = fonts.add(canvas, bytes);
        auto key = library->execute({{"op", "storeFont"}, {"data", base64(bytes)}}, locale());
        if (!s["typefaces"].is_array())
            s["typefaces"] = Json::array();
        s["typefaces"].push_back({{"key", key}, {"name", family}});
        s["body"] = family;
        persist();
        refresh();
    } else if (result == 1001)
        versions();
    else if (result == 1002 || result == 1003)
        backupAction(result == 1003);
    else if (result == 1004)
        // Let Settings dispose its controls before the palette can reopen it.
        PostMessageW(window, ShowCommands, 0, 0);
}
void commands(bool more) {
    vector<Option> opts{
        {"new", tr(L"新建文档          Ctrl+N", L"New note          Ctrl+N")},
        {"open", tr(L"打开文件          Ctrl+O", L"Open file          Ctrl+O")},
        {"folder", tr(L"打开文件夹", L"Open folder")},
        {"recent", tr(L"最近打开          Ctrl+Shift+O", L"Recent          Ctrl+Shift+O")},
        {"save", tr(L"保存          Ctrl+S", L"Save          Ctrl+S")},
        {"saveAs", tr(L"另存为          Ctrl+Shift+S", L"Save as          Ctrl+Shift+S")},
        {"download", tr(L"下载 Markdown", L"Download Markdown")},
        {"zip", tr(L"下载含图片的 ZIP", L"Download ZIP with images")},
        {"language", tr(L"界面语言", L"Language")},
        {"rename", tr(L"重命名副本", L"Rename copy")},
        {"remove", tr(L"从工作区移除", L"Remove from workspace")},
        {"versions", tr(L"版本历史", L"Version history")},
        {"focus", focusMode ? tr(L"退出专注", L"Exit focus") : tr(L"专注模式", L"Focus mode")},
        {"typewriter",
         typewriter ? tr(L"关闭打字机滚动", L"Turn off typewriter") : tr(L"打字机滚动", L"Typewriter")},
        {"outline", tr(L"大纲", L"Outline")},
        {"search", tr(L"全文搜索          Ctrl+Shift+F", L"Search all files          Ctrl+Shift+F")},
        {"convert", tr(L"格式转换", L"Convert")},
        {"local", tr(L"本地备份", L"Local backup")},
        {"prefs", tr(L"设置          Ctrl+,", L"Settings          Ctrl+,")},
        {"theme", tr(L"切换主题", L"Switch theme")},
        {"print", tr(L"打印 / 保存为 PDF          Ctrl+P", L"Print / Save PDF          Ctrl+P")}};
    if (!editor->doc().value("nativeId", "").empty()) {
        opts.emplace_back("reload", tr(L"从磁盘重新载入", L"Reload from disk"));
        opts.emplace_back("trash", tr(L"删除源文件", L"Move source file to Recycle Bin"));
    }
    int i = selectOption(
        more ? tr(L"文档与工具", L"Document tools") : tr(L"命令面板", L"Command palette"), opts, true);
    if (i >= 0)
        action(opts.at(i).key);
}
void insertImage(string bytes, string ext) {
    if (mode == Mode::Read)
        return;
    auto where =
        editing() ? position(fieldValue) : Selection{editor->text().size(), editor->text().size()};
    auto ref = editor->pasteImage(std::move(bytes), std::move(ext));
    if (ref.empty())
        return;
    auto source = editor->text();
    source.replace(where.start, where.end - where.start, ref);
    Selection after{where.start + ref.size(), where.start + ref.size()};
    editor->edit(std::move(source), where, after);
    showSelection(after);
}
void action(string key, string arg) {
    auto &s = editor->state;
    if (key == "workspace") {
        s["workspaceCollapsed"] = !s.value("workspaceCollapsed", false);
        persist();
        return;
    }
    if (composing && (key == "undo" || key == "redo"))
        return;
    if (editing())
        lastSelection = position(fieldValue);
    if (key == "undo" || key == "redo") {
        if (mode == Mode::Read)
            return;
        if (key == "undo" && editor->canUndo())
            showSelection(editor->undo(), editing());
        if (key == "redo" && editor->canRedo())
            showSelection(editor->redo(), editing());
        return;
    }
    static const std::set<string> formatting = {"heading", "bold", "italic", "strike", "link",
                                                "code",    "math", "list",   "quote"};
    if (formatting.count(key)) {
        if (mode != Mode::Read)
            showSelection(editor->format(key, lastSelection,
                                         mode == Mode::Live && (!editing() || !pendingPrefix.empty())));
        return;
    }
    if (key == "image") {
        auto file = pick("image", {});
        if (!file.empty())
            insertImage(readFile(file, 16u << 20), file.extension().u8string());
        return;
    }
    if (key == "save" || key == "saveAs") {
        bool saved = false;
        try {
            saved = editor->save(key == "saveAs");
        } catch (const std::runtime_error &e) {
            if (key != "save" || string(e.what()) != "changed")
                throw;
            int i = selectOption(
                tr(L"磁盘文件已更改，已暂停覆盖", L"File changed on disk. Overwrite paused"),
                {{"saveAs", tr(L"另存当前草稿…", L"Save a copy of this draft…")},
                 {"reload", tr(L"保留快照并从磁盘重新载入", L"Take a snapshot and reload from disk")}});
            if (i == 0)
                action("saveAs");
            if (i == 1)
                action("reload");
            return;
        }
        if (saved) {
            SetWindowTextW(window, (currentFile() + L" · AuroraMarkdown").c_str());
            say(tr(L"已保存", L"Saved"));
        }
        return;
    }
    closePart();
    if (key == "new")
        newNote();
    else if (key == "live" || key == "read" || key == "split") {
        mode = key == "live" ? Mode::Live : key == "read" ? Mode::Read : Mode::Split;
        refresh();
        syncInput(false);
    } else if (key == "sidebar" || key == "focus" || key == "outline") {
        if (key == "sidebar")
            collapsed = !collapsed;
        if (key == "focus")
            focusMode = !focusMode;
        if (key == "outline")
            outline = !outline;
        layout(true);
    } else if (key == "sync") {
        s["sync"] = !s.value("sync", true);
        persist();
        syncInput(true);
    } else if (key == "jump") {
        auto i = std::stoul(arg);
        if (i < paper.items.size())
            scroll = std::min(pageLimit(), paper.items[i].y);
        syncInput(false);
        repaint();
    } else if (key == "typewriter") {
        typewriter = !typewriter;
        say(typewriter ? tr(L"打字机滚动已开启", L"Typewriter on")
                       : tr(L"打字机滚动已关闭", L"Typewriter off"));
    } else if (key == "theme") {
        s["appearance"] = palette.dark ? "light" : "dark";
        persist();
        refresh();
    } else if (key == "plus" || key == "minus" || key == "reset") {
        s["zoom"] = key == "reset"
                        ? 100
                        : std::clamp(s.value("zoom", 100) + (key == "plus" ? 10 : -10), 60, 180);
        persist();
        refresh();
    } else if (key == "tree") {
        auto &closed = s.at("closed");
        auto i = std::find(closed.begin(), closed.end(), arg);
        if (i != closed.end())
            closed.erase(i);
        else
            closed.push_back(arg);
        persist();
    } else if (key == "other") {
        s["showOther"] = !s.value("showOther", false);
        persist();
    } else if (key == "select") {
        editor->select(arg);
        refresh(true);
    } else if (key == "open" || key == "folder") {
        editor->browse(key == "folder");
        shelfY = 0;
        refresh(true);
    } else if (key == "search" || key == "recent")
        listNotes(key == "recent");
    else if (key == "remove" || key == "trash")
        removeDoc(arg.empty() ? s.value("id", "") : arg, key == "trash");
    else if (key == "rename") {
        auto name = ask(window, tr(L"重命名副本", L"Rename copy"), tr(L"文件名", L"File name"),
                        utf(currentFile()), isZh);
        if (!name.empty() && editor->rename(name))
            refresh();
    } else if (key == "reload") {
        if (confirm(tr(L"从磁盘重新载入？当前内容将保留在版本历史。",
                       L"Reload from disk? Current text will be preserved in history."))) {
            editor->reload();
            refresh(true);
        }
    } else if (key == "commands" || key == "more")
        commands(key == "more");
    else if (key == "prefs")
        preferences();
    else if (key == "language")
        language();
    else if (key == "versions")
        versions();
    else if (key == "local")
        backup();
    else if (key == "convert")
        convert();
    else if (key == "download" || key == "zip" || key == "print")
        output(key == "zip" ? "zip" : key == "print" ? "pdf" : "md");
}
void follow(const string &link) {
    if (link.empty())
        return;
    if (link.front() == '#') {
        auto wanted = wide(link.substr(1));
        for (size_t i = 0; i < paper.blocks.size(); ++i) {
            auto &b = paper.blocks[i];
            if (b.type != "heading")
                continue;
            auto text = wide(b.plain());
            if (!_wcsicmp(text.c_str(), wanted.c_str())) {
                action("jump", std::to_string(i));
                return;
            }
            std::replace(text.begin(), text.end(), L' ', L'-');
            if (!_wcsicmp(text.c_str(), wanted.c_str())) {
                action("jump", std::to_string(i));
                return;
            }
        }
        if (wanted == L"实时预览") {
            auto id = editor->findNote("快速入门");
            if (!id.empty()) {
                action("select", id);
                return;
            }
        }
        say(tr(L"未找到目标标题", L"Heading not found"));
        return;
    }
    if (link.size() >= 4 && link.substr(0, 2) == "[[" && link.substr(link.size() - 2) == "]]") {
        string title = link.substr(2, link.size() - 4), id = editor->findNote(title);
        if (!id.empty())
            action("select", id);
        else {
            closePart();
            newNote(title);
        }
        return;
    }
    // Keep links local to trusted workspace documents. No external executable,
    // protocol or unapproved path is opened on a Markdown link click.
    auto target =
        fs::u8path(parent(editor->doc().at("path")) + link).lexically_normal().generic_u8string();
    for (auto &d : editor->state.at("docs"))
        if (d.at("path") == target) {
            action("select", d.at("id"));
            return;
        }
    say(tr(L"本地模式，外部链接未打开", L"External link not opened in local mode"));
}
void appendPart() {
    const auto &text = editor->text();
    auto at = text.size();
    pendingPrefix.clear();
    if (at && text.back() != '\n')
        pendingPrefix = "\n\n";
    else if (at > 1 && text[at - 2] != '\n')
        pendingPrefix = "\n";
    Block blank;
    blank.start = blank.end = at;
    Element item;
    item.y = paper.height + type.spacing;
    item.height = 55;
    paper.blocks.push_back(blank);
    paper.items.push_back(item);
    paper.height = item.y + item.height;
    openPart(paper.items.size() - 1, {at, at});
}
DocHit hit(Point p) {
    Point local{p.x - ui.page.left, p.y - ui.page.top + scroll};
    if (active < paper.items.size() && local.y >= paper.items[active].y &&
        local.y < paper.items[active].y + activeHeight())
        return {active, none, "", false};
    return paper.hit(local, active, activeHeight());
}
Control controlAt(Point p) {
    for (auto i = controls.rbegin(); i != controls.rend(); ++i)
        if (has(i->area, p))
            return *i;
    return {};
}
bool onPage(Point p) { return p.x > ui.split && p.x < ui.right && p.y >= ui.top && p.y < ui.bottom; }
void readClick(DocHit hit) {
    if (hit.block == none) {
        if (mode == Mode::Live) {
            if (active != none)
                closePart();
            else
                appendPart();
        }
        return;
    }
    if (hit.block == active) {
        SetFocus(input);
        return;
    }
    auto b = paper.blocks.at(hit.block);
    if (hit.copy) {
        Clipboard(window).write(wide(b.plain()));
        say(tr(L"已复制", L"Copied"));
        return;
    }
    if (!hit.link.empty()) {
        follow(hit.link);
        return;
    }
    if (mode != Mode::Live)
        return;
    size_t pos = b.end;
    if (hit.character != none && !paper.items[hit.block].boxes.empty()) {
        auto offset = paper.items[hit.block].boxes.front().offset;
        if (hit.character >= offset) {
            auto count = hit.character - offset;
            auto source = wide(editor->text().substr(b.start, b.end - b.start));
            auto rendered = wide(b.plain());
            auto start = rendered.empty() ? 0 : source.find(rendered);
            if (start == wstring::npos)
                start = 0;
            size_t i = std::min(source.size(), start + count);
            if (i && i < source.size() && IS_LOW_SURROGATE(source[i]))
                --i;
            pos = b.start + utf(source.substr(0, i)).size();
        }
    }
    if (active != none) {
        auto old = paper.blocks[active];
        auto delta = static_cast<ptrdiff_t>(part.end) - static_cast<ptrdiff_t>(old.end);
        if (hit.block > active) {
            pos += delta;
            b.start += delta;
        }
        closePart();
        auto selected = std::find_if(paper.blocks.begin(), paper.blocks.end(),
                                     [&](auto &v) { return v.start == b.start; });
        if (selected == paper.blocks.end())
            return;
        hit.block = selected - paper.blocks.begin();
    }
    openPart(hit.block, {pos, pos});
}
bool documentDrag() { return drag == Drag::DocumentPress || drag == Drag::Document; }
bool pastDragThreshold(Point p) { return std::abs(p.x - press.x) >= 5 || std::abs(p.y - press.y) >= 5; }
// Read the full row under the pointer, including any button drawn above it.
// An empty string denotes the root. A disengaged optional cancels the drop.
std::optional<string> dropFolder(Point p) {
    for (const auto &target : controls) {
        if (!has(target.area, p))
            continue;
        if (target.key == "tree")
            return target.arg;
        if (target.key == "workspace")
            return string{};
    }
    return std::nullopt;
}
void cancelDocumentDrag() {
    if (!documentDrag())
        return;
    const bool moving = drag == Drag::Document;
    drag = Drag::Idle;
    if (GetCapture() == window)
        ReleaseCapture();
    if (moving) {
        KillTimer(window, ScrollFolders);
        SendMessageW(tooltip, TTM_ACTIVATE, TRUE, 0);
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        repaint();
    }
}
void updateDragCursor() { SetCursor(LoadCursorW(nullptr, dropFolder(mouse) ? IDC_SIZEALL : IDC_NO)); }
void scrollDrag(float delta) {
    float next = std::clamp(shelfY + delta, 0.f, shelfMax);
    if (next == shelfY)
        return;
    shelfY = next;
    repaint();
    // Update hit targets before a button-up at the same screen coordinate.
    UpdateWindow(window);
    updateDragCursor();
}
void scrollDragEdge() {
    if (drag != Drag::Document || mouse.x < 0 || mouse.x >= ui.side || mouse.y < 0 || mouse.y >= ui.h)
        return;
    if (mouse.y < shelfStart + 14)
        scrollDrag(-12);
    else if (mouse.y >= ui.h - shelfFooter - 14)
        scrollDrag(12);
}
void mouseDown(Point p) {
    cancelFolderRename();
    cancelDocumentDrag();
    auto ctrl = controlAt(p);
    // A fast press can arrive before the pending hover repaint added its button.
    if (ctrl.key == "newFolder" || ctrl.key == "docMenu" || ctrl.key == "folderMenu" ||
        ((ctrl.key == "select" || ctrl.key == "tree") && p.x >= ui.side - 46)) {
        pressedRow = ctrl;
        if (ctrl.key != "newFolder")
            pressedRow.area.left = ui.side - 46;
        drag = Drag::Menu;
        SetCapture(window);
        return;
    }
    if (ctrl.key == "select") {
        // Delay activation until release. A move must not select the source.
        pressedRow = ctrl;
        press = mouse = p;
        drag = Drag::DocumentPress;
        SetCapture(window);
        return;
    }
    if (!ctrl.key.empty()) {
        action(ctrl.key, ctrl.arg);
        return;
    }
    if (mode == Mode::Split && std::abs(p.x - ui.split) < 6 && p.y >= ui.top && p.y < ui.bottom)
        drag = Drag::Split;
    else if (has(thumb(), p) && pageLimit() > 0) {
        drag = Drag::Scroll;
        scrollOrigin = scroll;
    } else if (onPage(p)) {
        pressed = hit(p);
        if (pressed.character != none)
            paper.anchor = paper.caret = pressed.character;
        else
            paper.anchor = paper.caret = 0;
        drag = Drag::Select;
        SetFocus(window);
    } else {
        closePart();
        return;
    }
    press = p;
    SetCapture(window);
    repaint();
}
void mouseUp(Point p) {
    if (documentDrag()) {
        auto source = pressedRow;
        bool moving = drag == Drag::Document || pastDragThreshold(p);
        auto target = moving ? dropFolder(p) : std::nullopt;
        cancelDocumentDrag();
        if (target)
            workspaceChange([&] { editor->moveDocument(source.arg, *target); });
        else if (!moving && has(source.area, p))
            action("select", source.arg);
        return;
    }
    auto kind = drag;
    drag = Drag::Idle;
    if (GetCapture() == window)
        ReleaseCapture();
    if (kind == Drag::Menu && has(pressedRow.area, p)) {
        auto row = pressedRow;
        if (row.key == "newFolder")
            newFolder("");
        else
            sidebarMenu(row);
        return;
    }
    if (kind == Drag::Select && std::abs(p.x - press.x) < 4 && std::abs(p.y - press.y) < 4)
        readClick(pressed);
}
TOOLINFOW tipInfo() {
    TOOLINFOW info{};
    // The default and themed common controls both accept this structure size.
    info.cbSize = TTTOOLINFOW_V2_SIZE;
    info.uFlags = TTF_SUBCLASS;
    info.hwnd = window;
    info.uId = 1;
    return info;
}
void updateTip(const Control &ctrl, Point p) {
    // The frame is one HWND. Bind its native tooltip to the hovered button
    // rather than treating the entire editor as one continuous hover target.
    SendMessageW(tooltip, TTM_ACTIVATE, FALSE, 0);
    tipText = ctrl.tip;
    if (tipText.empty())
        return;
    auto info = tipInfo();
    info.rect = {px(ctrl.area.left), px(ctrl.area.top), px(ctrl.area.right), px(ctrl.area.bottom)};
    info.lpszText = tipText.data();
    SendMessageW(tooltip, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&info));
    SendMessageW(tooltip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&info));
    SendMessageW(tooltip, TTM_ACTIVATE, TRUE, 0);
    // The native subclass already saw the mouse enter while the old bounds
    // were registered. Start the hover timer even if the pointer stops here.
    MSG move{};
    move.hwnd = window;
    move.message = WM_MOUSEMOVE;
    move.lParam = MAKELPARAM(px(p.x), px(p.y));
    move.pt = {px(p.x), px(p.y)};
    ClientToScreen(window, &move.pt);
    move.time = GetMessageTime();
    SendMessageW(tooltip, TTM_RELAYEVENT, 0, reinterpret_cast<LPARAM>(&move));
}
void onMove(Point p) {
    auto prev = mouse;
    mouse = p;
    switch (drag) {
    case Drag::DocumentPress:
        if (!pastDragThreshold(p))
            return;
        drag = Drag::Document;
        SendMessageW(tooltip, TTM_ACTIVATE, FALSE, 0);
        SetTimer(window, ScrollFolders, 55, nullptr);
        [[fallthrough]];
    case Drag::Document:
        updateDragCursor();
        break;
    case Drag::Menu:
        break;
    case Drag::Split:
        ratio = std::clamp((p.x - ui.side) / (ui.right - ui.side), .25f, .75f);
        layout(true);
        break;
    case Drag::Scroll:
        scroll = std::clamp(scrollOrigin + (p.y - press.y) * pageLimit() /
                                               std::max(1.f, ui.bottom - ui.top - height(thumb())),
                            0.f, pageLimit());
        positionInput();
        syncInput(false);
        break;
    case Drag::Select: {
        auto h = hit(p);
        if (h.character != none)
            paper.caret = h.character;
        break;
    }
    case Drag::Idle: {
        auto ctrl = controlAt(p);
        if (has(ctrl.area, prev) && ctrl.tip == tipText)
            return;
        if (ctrl.key.empty() && controlAt(prev).key.empty() && onPage(prev) && onPage(p) &&
            std::abs(prev.x - ui.split) > 8 && std::abs(p.x - ui.split) > 8)
            return;
        if (!ctrl.tip.empty() || !tipText.empty())
            updateTip(ctrl, p);
        break;
    }
    }
    repaint();
}
void wheel(Point p, float delta) {
    if (documentDrag()) {
        if (drag == Drag::Document && p.x >= 0 && p.x < ui.side) {
            mouse = p;
            scrollDrag(-delta);
        }
        return;
    }
    if (p.x < ui.side) {
        cancelFolderRename();
        shelfY = std::clamp(shelfY - delta, 0.f, shelfMax);
    } else if (p.x >= ui.right)
        outlineY = std::clamp(outlineY - delta, 0.f, outlineMax);
    else {
        scroll = std::clamp(scroll - delta, 0.f, pageLimit());
        positionInput();
        syncInput(false);
    }
    repaint();
}
void dropped(HDROP drop) {
    struct Release {
        HDROP h;
        ~Release() { DragFinish(h); }
    } cleanup{drop};
    UINT count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
    string first;
    closePart();
    for (UINT i = 0; i < count && i < 1500; i++) {
        auto size = DragQueryFileW(drop, i, nullptr, 0);
        wstring path(size + 1, 0);
        if (!DragQueryFileW(drop, i, path.data(), size + 1))
            continue;
        path.resize(size);
        Path p(path);
        auto ext = p.extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return std::towlower(c); });
        if (ext != L".md" && ext != L".mdown" && ext != L".markdown" && ext != L".mdx" && ext != L".txt")
            continue;
        string text = readFile(p, 8u << 20);
        if (text.compare(0, 3, "\xef\xbb\xbf") == 0)
            text.erase(0, 3);
        if (text.find('\0') != string::npos ||
            (!text.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                                   static_cast<int>(text.size()), nullptr, 0)))
            throw std::runtime_error("encoding");
        string normal;
        for (size_t j = 0; j < text.size(); j++) {
            if (text[j] == '\r') {
                if (j + 1 < text.size() && text[j + 1] == '\n')
                    j++;
                normal += '\n';
            } else
                normal += text[j];
        }
        editor->create(p.filename().u8string(), normal);
        if (first.empty())
            first = editor->state.at("id").get<string>();
    }
    if (first.empty())
        throw std::runtime_error("empty");
    editor->select(first);
    refresh(true);
    say(tr(L"已导入本地副本，源文件不变", L"Imported copies. Originals unchanged."));
}
void paste() {
    if (mode == Mode::Read)
        return;
    string bytes;
    wstring plain;
    {
        Clipboard clipboard(window);
        bytes = clipboard.image(canvas);
        if (bytes.empty() && editing())
            plain = clipboard.text();
    }
    if (!bytes.empty())
        insertImage(std::move(bytes), "png");
    else if (editing() && !plain.empty()) {
        before = position(fieldValue);
        changedBy.clear();
        editor->endTyping();
        SendMessageW(input, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(plain.c_str()));
    }
}
void textMenu(HWND control, LPARAM lp) {
    POINT cursor{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (cursor.x == -1 && cursor.y == -1)
        GetCursorPos(&cursor);
    auto menu = CreatePopupMenu();
    bool source = control == input;
    if (source) {
        AppendMenuW(menu, MF_STRING | (editor->canUndo() ? 0 : MF_GRAYED), 1,
                    tr(L"撤销\tCtrl+Z", L"Undo\tCtrl+Z"));
        AppendMenuW(menu, MF_STRING | (editor->canRedo() ? 0 : MF_GRAYED), 2,
                    tr(L"重做\tCtrl+Y", L"Redo\tCtrl+Y"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 3, tr(L"剪切\tCtrl+X", L"Cut\tCtrl+X"));
    }
    AppendMenuW(menu, MF_STRING, 4, tr(L"复制\tCtrl+C", L"Copy\tCtrl+C"));
    if (source)
        AppendMenuW(menu, MF_STRING, 5, tr(L"粘贴\tCtrl+V", L"Paste\tCtrl+V"));
    AppendMenuW(menu, MF_STRING, 6, tr(L"全选\tCtrl+A", L"Select all\tCtrl+A"));
    int result =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, cursor.x, cursor.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (result == 1)
        action("undo");
    if (result == 2)
        action("redo");
    if (result == 3)
        SendMessageW(input, WM_CUT, 0, 0);
    if (result == 4) {
        if (source)
            SendMessageW(input, WM_COPY, 0, 0);
        else {
            auto limits = std::minmax(paper.anchor, paper.caret);
            Clipboard(window).write(paper.plain.substr(limits.first, limits.second - limits.first));
        }
    }
    if (result == 5)
        paste();
    if (result == 6) {
        if (source)
            SendMessageW(input, EM_SETSEL, 0, -1);
        else {
            paper.anchor = 0;
            paper.caret = paper.plain.size();
            repaint();
        }
    }
}
// Capture the UTF-8 selection before RichEdit notifies the parent. Formatting,
// typing, paste and deletion use one Editor undo log, including IME commits.
LRESULT CALLBACK inputProcedure(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (!ready || refreshing)
        return DefSubclassProc(w, msg, wp, lp);
    try {
        switch (msg) {
        case WM_CONTEXTMENU:
            textMenu(w, lp);
            return 0;
        case WM_UNDO:
        case EM_UNDO:
            action("undo");
            return 0;
        case EM_REDO:
            action("redo");
            return 0;
        case WM_PASTE:
            paste();
            return 0;
        case WM_IME_STARTCOMPOSITION:
            editor->endTyping();
            composing = true;
            before = position(fieldValue);
            break;
        case WM_IME_ENDCOMPOSITION: {
            auto r = DefSubclassProc(w, msg, wp, lp);
            composing = false;
            editor->endTyping();
            return r;
        }
        case WM_CHAR:
        case WM_UNICHAR:
        case WM_KEYDOWN:
        case WM_CUT:
        case WM_CLEAR:
        case EM_REPLACESEL:
            if (!composing) {
                before = position(fieldValue);
                if ((msg == WM_CHAR && wp == VK_BACK))
                    changedBy = "deleteContentBackward";
                else if (msg == WM_KEYDOWN && wp == VK_DELETE)
                    changedBy = "deleteContentForward";
                else if ((msg == WM_CHAR || msg == WM_UNICHAR) && wp >= 32)
                    changedBy = "insertText";
                else
                    changedBy.clear();
            }
            break;
        case WM_LBUTTONDOWN:
        case WM_KILLFOCUS:
            editor->endTyping();
            break;
        case WM_MOUSEWHEEL:
        case WM_VSCROLL: {
            if (msg == WM_MOUSEWHEEL &&
                (documentDrag() || (mode == Mode::Live && editHeight < height(ui.page) - 50)))
                return SendMessageW(window, msg, wp, lp);
            auto r = DefSubclassProc(w, msg, wp, lp);
            syncInput(true);
            repaint();
            return r;
        }
        }
    } catch (const std::exception &e) {
        report(e);
        return 0;
    }
    return DefSubclassProc(w, msg, wp, lp);
}
bool shortcut(WPARAM key) {
    if (documentDrag()) {
        if (key == VK_ESCAPE)
            cancelDocumentDrag();
        return true;
    }
    if (composing || GetKeyState(VK_MENU) < 0)
        return false;
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (!ctrl) {
        if (key == VK_ESCAPE) {
            if (active != none) {
                closePart();
                SetFocus(window);
                return true;
            }
            if (focusMode) {
                action("focus");
                return true;
            }
        }
        if (GetFocus() == window) {
            if (key == VK_NEXT || key == VK_PRIOR || key == VK_UP || key == VK_DOWN) {
                float amount = (key == VK_UP || key == VK_DOWN) ? 48 : height(ui.page) * .85f;
                wheel({ui.split + 10, ui.top + 8}, key == VK_UP || key == VK_PRIOR ? amount : -amount);
                return true;
            }
            if (key == VK_HOME || key == VK_END) {
                scroll = key == VK_HOME ? 0 : pageLimit();
                syncInput(false);
                repaint();
                return true;
            }
            if (mode == Mode::Live && key == VK_RETURN) {
                closePart();
                appendPart();
                return true;
            }
        }
        return false;
    }
    switch (key) {
    case VK_RETURN:
        if (active == none)
            return false;
        closePart();
        SetFocus(window);
        break;
    case '1':
        action("live");
        break;
    case '2':
        action("split");
        break;
    case '3':
        action("read");
        break;
    case 'N':
        action("new");
        break;
    case 'O':
        action(shift ? "recent" : "open");
        break;
    case 'F':
        if (!shift)
            return false;
        action("search");
        break;
    case 'S':
        action(shift ? "saveAs" : "save");
        break;
    case 'Z':
        action(shift ? "redo" : "undo");
        break;
    case 'Y':
        action("redo");
        break;
    case 'K':
        action("commands");
        break;
    case 'B':
        action("bold");
        break;
    case 'I':
        action("italic");
        break;
    case 'U':
    case 'E':
    case 'L':
    case 'R':
    case 'J':
    case VK_OEM_4:
    case VK_OEM_6:
        // Do not let RichEdit introduce styling outside the Markdown source.
        return GetFocus() == input;
    case 'P':
        action("print");
        break;
    case VK_OEM_COMMA:
        action("prefs");
        break;
    case VK_OEM_PLUS:
    case VK_ADD:
        action("plus");
        break;
    case VK_OEM_MINUS:
    case VK_SUBTRACT:
        action("minus");
        break;
    case '0':
        action("reset");
        break;
    case 'A':
        if (GetFocus() == input)
            SendMessageW(input, EM_SETSEL, 0, -1);
        else {
            paper.anchor = 0;
            paper.caret = paper.plain.size();
            repaint();
        }
        break;
    case 'C':
        if (GetFocus() == input)
            return false;
        if (paper.anchor != paper.caret) {
            auto bounds = std::minmax(paper.anchor, paper.caret);
            Clipboard(window).write(paper.plain.substr(bounds.first, bounds.second - bounds.first));
        }
        break;
    case 'V':
        paste();
        break;
    default:
        return false;
    }
    return true;
}
Point point(LPARAM lp) { return {GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale}; }
LRESULT CALLBACK procedure(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DESTROY) {
        ready = false;
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_GETMINMAXINFO) {
        reinterpret_cast<MINMAXINFO *>(lp)->ptMinTrackSize = {px(810), px(560)};
        return 0;
    }
    if (!ready)
        return DefWindowProcW(w, msg, wp, lp);
    try {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            paint();
            return 0;
        case ShowCommands:
            action("commands");
            return 0;
        case WM_SIZE:
            cancelDocumentDrag();
            cancelFolderRename();
            if (wp != SIZE_MINIMIZED) {
                closePart();
                layout(true);
            }
            return 0;
        case WM_DPICHANGED: {
            cancelDocumentDrag();
            cancelFolderRename();
            auto r = reinterpret_cast<RECT *>(lp);
            scale = HIWORD(wp) / 96.f;
            SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER);
            refresh();
            return 0;
        }
        case WM_SETTINGCHANGE:
            if (editor->state.value("appearance", "system") == "system")
                refresh();
            break;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                cancelDocumentDrag();
                cancelFolderRename(false);
            } else {
                editor->setLocale(locale());
                if (editor->zh() != isZh)
                    refresh();
            }
            break;
        case WM_TIMER:
            if (wp == ScrollFolders)
                scrollDragEdge();
            if (wp == SaveDraft)
                persist();
            if (wp == UpdatePreview) {
                KillTimer(window, UpdatePreview);
                if (active != none) {
                    renderActive();
                    positionInput();
                } else {
                    render();
                    highlightInput();
                    syncInput(true);
                }
                scroll = std::min(scroll, pageLimit());
                repaint();
            }
            if (wp == HideNotice) {
                notice.clear();
                KillTimer(window, HideNotice);
                repaint();
            }
            return 0;
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp) == folderEdit.field) {
                auto dc = reinterpret_cast<HDC>(wp);
                SetTextColor(dc, winColor(palette.fg));
                SetBkColor(dc, winColor(palette.bg));
                SetDCBrushColor(dc, winColor(palette.bg));
                return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
            }
            break;
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(lp) == folderEdit.field && HIWORD(wp) == EN_KILLFOCUS)
                cancelFolderRename(false);
            else if (reinterpret_cast<HWND>(lp) == input && !refreshing) {
                if (HIWORD(wp) == EN_CHANGE)
                    updatedInput();
                else if (HIWORD(wp) == EN_VSCROLL) {
                    syncInput(true);
                    repaint();
                }
            }
            return 0;
        case WM_DROPFILES:
            cancelDocumentDrag();
            cancelFolderRename();
            dropped(reinterpret_cast<HDROP>(wp));
            return 0;
        case WM_LBUTTONDOWN:
            mouseDown(point(lp));
            return 0;
        case WM_LBUTTONUP:
            mouseUp(point(lp));
            return 0;
        case WM_LBUTTONDBLCLK: {
            auto p = point(lp);
            if (mode == Mode::Split && std::abs(p.x - ui.split) < 6) {
                ratio = .47f;
                layout(true);
                return 0;
            }
            mouseDown(p);
            return 0;
        }
        case WM_CANCELMODE:
            cancelDocumentDrag();
            break;
        case WM_CAPTURECHANGED:
            cancelDocumentDrag();
            drag = Drag::Idle;
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT info{sizeof(info), TME_LEAVE, w, 0};
            TrackMouseEvent(&info);
            onMove(point(lp));
            return 0;
        }
        case WM_MOUSELEAVE:
            mouse = {-1, -1};
            if (!tipText.empty())
                updateTip({}, mouse);
            repaint();
            return 0;
        case WM_MOUSEWHEEL: {
            POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(w, &screen);
            wheel({screen.x / scale, screen.y / scale}, GET_WHEEL_DELTA_WPARAM(wp) * .7f);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                if (drag == Drag::Document) {
                    updateDragCursor();
                    return TRUE;
                }
                LPCWSTR cursor = IDC_ARROW;
                if (mode == Mode::Split && std::abs(mouse.x - ui.split) < 6 && mouse.y > ui.top)
                    cursor = IDC_SIZEWE;
                else if (!controlAt(mouse).key.empty())
                    cursor = IDC_HAND;
                else if (onPage(mouse)) {
                    auto h = hit(mouse);
                    cursor = h.copy || !h.link.empty() ? IDC_HAND : IDC_IBEAM;
                }
                SetCursor(LoadCursorW(nullptr, cursor));
                return TRUE;
            }
            break;
        case WM_CONTEXTMENU: {
            if (documentDrag()) {
                cancelDocumentDrag();
                return 0;
            }
            cancelFolderRename();
            POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(w, &screen);
            Point p{screen.x / scale, screen.y / scale};
            auto c = controlAt(p);
            if (lp == -1) {
                for (const auto &item : controls)
                    if (item.key == "docMenu" && item.arg == editor->state.at("id")) {
                        auto selected = item;
                        sidebarMenu(selected);
                        return 0;
                    }
            }
            if (c.key == "select" || c.key == "docMenu" || c.key == "tree" || c.key == "folderMenu")
                sidebarMenu(c);
            else if (onPage(p))
                textMenu(window, lp);
            return 0;
        }
        case WM_QUERYENDSESSION:
            return persist() ? TRUE : FALSE;
        case WM_CLOSE:
            if (quitting)
                return 0;
            quitting = true;
            if (persist() || confirm(tr(L"草稿未能保存，仍然退出？", L"Draft not saved. Quit anyway?")))
                DestroyWindow(w);
            quitting = false;
            return 0;
        }
    } catch (const std::exception &e) {
        report(e);
        try {
            refresh();
        } catch (...) {
        }
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

int selfTest() {
    int step = 0;
    auto check = [&](bool ok) {
        ++step;
        if (!ok)
            throw std::runtime_error("self-test check " + std::to_string(step));
    };
    check(!paper.blocks.empty() && !editor->text().empty());
    const string draft = editor->state.at("id");
    string initial = "# Native 原生\n\nA😀B\n\n| a | b |\n|---|---|\n| 1 | 2 |";
    auto path = home / L"测试.md";
    writeFile(path, initial);
    editor->open(path);
    refresh(true);
    check(paper.blocks.size() == 3 && paper.blocks.back().type == "table");
    auto index = initial.find("B");
    openPart(1, {index, index});
    check(position(fieldValue).start == index && inputText() == L"A😀B");
    SendMessageW(input, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"完"));
    if (editor->text() == initial)
        updatedInput();
    check(editor->text().find("A😀完B") != string::npos);
    action("split");
    check(utf(inputText()) == editor->text());
    action("undo");
    check(editor->text() == initial);
    action("redo");
    check(editor->text().find("A😀完B") != string::npos);
    action("read");
    check(!editing() && paper.plain.find(L"完") != wstring::npos);
    action("split");
    setPosition({2, 8});
    action("bold");
    check(editor->text().find("# **Native**") == 0);
    action("save");
    check(readFile(path) == editor->text());
    action("theme");
    action("outline");
    action("read");
    check(outline && ui.right < ui.w);
    const string current = editor->state.at("id");
    DocumentMenu source(current), local(draft);
    check(source.canTrash && !local.canTrash && local.resolve(DocumentMenu::Trash).key.empty());
    check(GetMenuItemCount(source.root.get()) == 2 && GetMenuItemCount(local.root.get()) == 1);
    check(GetMenuItemID(local.root.get(), 0) == DocumentMenu::Remove);
    check(GetMenuItemID(source.root.get(), 1) == DocumentMenu::Trash);
    check(local.resolve(DocumentMenu::Remove).key == "remove");
    check(source.resolve(DocumentMenu::Trash).key == "trash");
    auto menuEntry = [&](const WorkspaceMenu &menu, UINT command, const wstring &label) {
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_DATA | MIIM_FTYPE;
        check(GetMenuItemInfoW(menu.get(), command, FALSE, &info) && (info.fType & MFT_OWNERDRAW));
        auto name = reinterpret_cast<const MSAAMENUINFO *>(info.dwItemData);
        check(name && name->dwMSAASignature == MSAA_MENU_SIG && name->pszWText == label);
        return info.dwItemData;
    };
    menuEntry(local.root, DocumentMenu::Remove, tr(L"从工作区移除", L"Remove from workspace"));
    menuEntry(source.root, DocumentMenu::Trash, tr(L"删除源文件", L"Move source file to Recycle Bin"));
    local.resolve(0).apply();
    check(editor->state.at("id") == current);
    action("workspace");
    check(editor->sidebarRows().empty());
    action("workspace");
    check(!editor->sidebarRows().empty());
    check(persist() && fs::exists(home / L"workspace.json"));
    HDC dc = CreateCompatibleDC(nullptr);
    auto image = CreateBitmap(1000, 800, 1, 32, nullptr);
    auto old = SelectObject(dc, image);
    canvas.begin(dc, {0, 0, 1000, 800}, 96);
    canvas.target->Clear(D2D1::ColorF(0xffffff));
    controls.clear();
    sidebar();
    auto folder = std::find_if(controls.begin(), controls.end(),
                               [](const Control &c) { return c.key == "tree" && c.renameX > 0; });
    check(folder != controls.end());
    mouse = {ui.side - 29, folder->area.top + 16};
    controls.clear();
    sidebar();
    auto menu = controlAt(mouse);
    check(menu.key == "folderMenu" && menu.renameX > 0 && dropFolder(mouse) == menu.arg);
    auto create = std::find_if(controls.begin(), controls.end(),
                               [](const Control &c) { return c.key == "newFolder"; });
    check(create != controls.end());
    check(dropFolder({create->area.left + 2, create->area.top + 2}) == string{});
    FolderMenu virtualFolder(true), diskFolder(false);
    check(GetMenuItemCount(virtualFolder.root.get()) == 4 &&
          GetMenuItemCount(diskFolder.root.get()) == 1);
    menuEntry(virtualFolder.root, FolderMenu::Remove, tr(L"删除目录", L"Delete folder"));
    header();
    drawOutline();
    footer();
    paper.draw(rect(0, 0, 900, 800), 0);
    auto result = canvas.target->EndDraw();
    for (int index : {0, 4, 10, 17}) {
        Palette testTheme;
        testTheme.use(index);
        check(testTheme.hover == mix(testTheme.bg, testTheme.accent, index < 10 ? .10f : .15f));
        WorkspaceMenu menu(testTheme, 96);
        menu.add(1, L"Action");
        MEASUREITEMSTRUCT m{};
        m.CtlType = ODT_MENU;
        m.itemID = 1;
        m.itemData = menuEntry(menu, 1, L"Action");
        check(menu.measure(m) && m.itemHeight >= 32 && m.itemWidth > 50);
        DRAWITEMSTRUCT item{};
        item.CtlType = ODT_MENU;
        item.itemID = m.itemID;
        item.itemData = m.itemData;
        item.hDC = dc;
        item.rcItem = {0, 0, static_cast<LONG>(m.itemWidth), static_cast<LONG>(m.itemHeight)};
        check(menu.draw(item) && GetPixel(dc, 8, 16) == winColor(testTheme.bg));
        item.itemState = ODS_SELECTED;
        check(menu.draw(item) && GetPixel(dc, 8, 16) == winColor(testTheme.tint));
    }
    SelectObject(dc, old);
    DeleteObject(image);
    DeleteDC(dc);
    require(result);
    auto newButton = controlAt({14 + (ui.side - 140) / 2, 86});
    check(newButton.key == "new" && newButton.tip.find(L"Ctrl+N") != wstring::npos);
    check(controlAt({ui.side - 102, 86}).key == "folder");
    auto recent = controlAt({ui.side - 66, 86});
    auto search = controlAt({ui.side - 30, 86});
    check(recent.key == "recent" && recent.tip.find(L"Ctrl+Shift+O") != wstring::npos);
    check(search.key == "search" && search.tip.find(L"Ctrl+Shift+F") != wstring::npos);
    check(controlAt({65, shelfStart + 24}).key == "workspace");
    check(!dropFolder({ui.side - 102, 86}) && dropFolder({65, shelfStart + 24}) == string{});
    auto checkTool = [&](int i, const string &key, const wstring &tip) {
        Point center{6 + (i + .5f) * (ui.side - 12) / 3, ui.h - shelfFooter / 2};
        auto item = controlAt(center);
        check(item.key == key && item.tip == tip && !dropFolder(center));
        check(height(item.area) == 32 && item.area.top == ui.h - 40);
        onMove(center);
        auto info = tipInfo();
        wchar_t label[128]{};
        info.lpszText = label;
        check(SendMessageW(tooltip, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info)) != 0);
        check(tip == label && PtInRect(&info.rect, {px(center.x), px(center.y)}));
    };
    checkTool(0, "local", tr(L"备份", L"Backup"));
    checkTool(1, "convert", tr(L"转换", L"Convert"));
    checkTool(2, "prefs", tr(L"设置    Ctrl+,", L"Settings    Ctrl+,"));
    onMove({ui.side / 2, ui.h - 3});
    check(tipText.empty());
    check(std::none_of(controls.begin(), controls.end(),
                       [](const Control &c) { return c.key == "commands"; }));
    action("split");
    setPosition({2, 8});
    auto original = inputText();
    beginFolderRename(menu);
    check(folderEdit.path == menu.arg && Dialog::value(folderEdit.field) == wide(leaf(menu.arg)));
    SetWindowTextW(folderEdit.field, L"Cancelled");
    SendMessageW(folderEdit.field, WM_KEYDOWN, VK_ESCAPE, 0);
    check(folderEdit.path.empty());
    beginFolderRename(menu);
    SetWindowTextW(folderEdit.field, L"笔记 Notes");
    SendMessageW(folderEdit.field, WM_KEYDOWN, VK_RETURN, 0);
    auto rows = editor->sidebarRows();
    check(folderEdit.path.empty() && std::any_of(rows.begin(), rows.end(), [](const SidebarRow &r) {
              return r.canRename && r.title == "笔记 Notes";
          }));
    check(editor->state.at("id") == current && inputText() == original);
    check(position(fieldValue).start == 2 && position(fieldValue).end == 8);
    editor->createFolder("", "Projects");
    editor->createFolder("Projects", "Archive");
    auto paths = editor->folderPaths();
    check(std::find(paths.begin(), paths.end(), "Projects/Archive") != paths.end());
    // Fixed coordinates exercise the Win32 handlers independently of available
    // screen height, the number of sample notes and their localized names.
    const Point sourceRow{80, shelfStart + 90}, rootRow{80, shelfStart + 24},
        folderRow{80, shelfStart + 58};
    auto simulate = [&](const string &id, Point destination, bool escape = false) {
        controls.clear();
        control(rect(12, shelfStart + 6, 200, 36), "workspace");
        control(rect(12, shelfStart + 42, 200, 32), "tree", L"", "Projects");
        control(rect(12, shelfStart + 74, 200, 32), "select", L"", id);
        mouseDown(sourceRow);
        check(drag == Drag::DocumentPress && editor->state.at("id") == current);
        onMove(destination);
        if (escape)
            check(shortcut(VK_ESCAPE));
        mouseUp(destination);
        check(!documentDrag());
    };
    auto unchanged = editor->state;
    simulate(draft, folderRow, true);
    simulate(draft, {ui.side + 10, 230});
    check(editor->state == unchanged);
    simulate(draft, folderRow);
    check(editor->state.at("id") == current);
    rows = editor->sidebarRows();
    check(std::any_of(rows.begin(), rows.end(), [&](const SidebarRow &r) {
        return r.id == draft && parent(r.path) == "Projects/";
    }));
    auto filename = leaf(editor->doc().at("path"));
    auto nativeId = editor->doc().at("nativeId");
    simulate(current, folderRow);
    check(editor->doc().at("path") == "Projects/" + filename);
    simulate(current, rootRow);
    check(editor->doc().at("path") == filename && editor->doc().at("nativeId") == nativeId);
    check(readFile(path) == editor->text() && inputText() == original);
    check(position(fieldValue).start == 2 && position(fieldValue).end == 8);
    editor->deleteFolder("Projects");
    paths = editor->folderPaths();
    check(std::find(paths.begin(), paths.end(), "Archive") != paths.end());
    simulate(draft, sourceRow);
    check(editor->state.at("id") == draft);
    {
        Dialog settings(window, L"Settings", 440, 240);
        settings.page(0);
        auto field = settings.edit(L"kept", 10, 210, 76, 180);
        settings.page(1);
        auto other = settings.button(L"Second", 11, 210, 76, 180);
        settings.show(0);
        settings.show(1);
        settings.show(1);
        check(!(GetWindowLongW(field, GWL_STYLE) & WS_VISIBLE) &&
              (GetWindowLongW(other, GWL_STYLE) & WS_VISIBLE));
        settings.show(0);
        check((GetWindowLongW(field, GWL_STYLE) & WS_VISIBLE) && Dialog::value(field) == L"kept");
    }
    fprintf(stderr,
            "Win32 self-test passed: display, native editing, split, read, undo, redo, save, "
            "format, outline, document menus, sidebar, tooltips, folders, drag and drop, settings "
            "and persistence.\n");
    return 0;
}
int launch(HINSTANCE instance, int show) {
    int argc = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (args && argc > 1)
        startup = args[1];
    LocalFree(args);
    testing = startup == L"--aurora-self-test";
    struct Temporary {
        Path location;
        ~Temporary() {
            if (!location.empty()) {
                std::error_code ec;
                fs::remove_all(location, ec);
            }
        }
    } temp;
    if (testing) {
        GUID id{};
        require(CoCreateGuid(&id));
        wchar_t name[40]{};
        StringFromGUID2(id, name, 40);
        home = fs::temp_directory_path() / (wstring(L"AuroraMarkdown-") + name);
        if (!fs::create_directory(home))
            return 2;
        temp.location = home;
    } else {
        PWSTR root = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &root)))
            return 1;
        home = Path(root) / L"AuroraMarkdown";
        CoTaskMemFree(root);
        fs::create_directories(home);
    }
    isZh = chinese(locale());
    struct SessionLock {
        HANDLE handle;
        ~SessionLock() {
            if (handle != INVALID_HANDLE_VALUE)
                CloseHandle(handle);
        }
    } lock{CreateFileW((home / L"session.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (lock.handle == INVALID_HANDLE_VALUE) {
        auto previous = FindWindowW(L"AuroraMarkdown", nullptr);
        if (previous) {
            if (IsIconic(previous))
                ShowWindow(previous, SW_RESTORE);
            SetForegroundWindow(previous);
        }
        if (!previous || !startup.empty())
            fail(tr(L"请在已打开的 AuroraMarkdown 中使用 Ctrl+O 打开文件，或检查应用数据目录。",
                    L"Use Ctrl+O in the open AuroraMarkdown window or check the app data folder."));
        return 1;
    }
    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_WIN95_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&controls);
    if (!LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        throw std::runtime_error("edit");
    canvas.initialize();
    library = std::make_unique<Library>(home, pick, Trash{confirmTrash, moveToTrash});
    editor = std::make_unique<Editor>(*library, locale());
    isZh = editor->zh();
    if (editor->state.contains("typefaces") && editor->state["typefaces"].is_array()) {
        for (auto &entry : editor->state["typefaces"]) {
            try {
                auto encoded = library->execute({{"op", "readFont"}, {"key", entry.at("key")}}, locale())
                                   .get<string>();
                fonts.add(canvas, decode64(encoded));
            } catch (...) {
            }
        }
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = procedure;
    wc.hInstance = instance;
    wc.style = CS_DBLCLKS;
    wc.lpszClassName = testing ? L"AuroraMarkdown.Test" : L"AuroraMarkdown";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    logo = wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    if (!RegisterClassW(&wc))
        return 1;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    scale = GetDpiForSystem() / 96.f;
    int w = std::min<int>(work.right - work.left - 40, px(1340)),
        h = std::min<int>(work.bottom - work.top - 40, px(860));
    window = CreateWindowW(wc.lpszClassName, L"AuroraMarkdown", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                           (work.left + work.right - w) / 2, (work.top + work.bottom - h) / 2, w, h,
                           nullptr, nullptr, instance, nullptr);
    if (!window)
        return 1;
    scale = GetDpiForWindow(window) / 96.f;
    input = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
                            WS_CHILD | WS_VSCROLL | WS_TABSTOP | ES_MULTILINE | ES_WANTRETURN |
                                ES_AUTOVSCROLL | ES_NOHIDESEL | ES_NOOLEDRAGDROP,
                            0, 0, 1, 1, window, reinterpret_cast<HMENU>(101), instance, nullptr);
    if (!input || !SetWindowSubclass(input, inputProcedure, 1, 0))
        throw std::runtime_error("input");
    SendMessageW(input, EM_SETTEXTMODE, TM_RICHTEXT | TM_MULTILEVELUNDO | TM_MULTICODEPAGE, 0);
    SendMessageW(input, EM_SETUNDOLIMIT, 0, 0);
#if defined(EM_SETEDITSTYLEEX) && defined(SES_EX_NOTABLE)
    SendMessageW(input, EM_SETEDITSTYLEEX, SES_EX_NOTABLE, SES_EX_NOTABLE);
#endif
    SendMessageW(input, EM_EXLIMITTEXT, 0, 32u << 20);
    SendMessageW(input, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SCROLL);
    tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                              WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                              CW_USEDEFAULT, CW_USEDEFAULT, window, nullptr, instance, nullptr);
    auto tip = tipInfo();
    tip.lpszText = tipText.data();
    SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
    DragAcceptFiles(window, TRUE);
    if (!testing && !startup.empty()) {
        try {
            editor->open(startup);
        } catch (const std::exception &e) {
            report(e);
        }
    }
    refresh(true);
    ready = true;
    if (testing) {
        auto code = selfTest();
        DestroyWindow(window);
        return code;
    }
    ShowWindow(window, show);
    UpdateWindow(window);
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        try {
            if (m.message == WM_KEYDOWN && (m.hwnd == input || m.hwnd == window) && shortcut(m.wParam))
                continue;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        } catch (const std::exception &e) {
            report(e);
            refresh();
        }
    }
    return 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 1;
    apartment.initialized = true;
    int result = 1;
    try {
        result = launch(inst, show);
    } catch (const std::exception &e) {
        if (testing)
            fprintf(stderr, "Native self-test failed: %s\n", e.what());
        else
            fail(L"AuroraMarkdown: unable to initialize the native editor.");
    }
    if (codeFont)
        DeleteObject(codeFont);
    if (folderEdit.font)
        DeleteObject(folderEdit.font);
    return result;
}
