#pragma once

#include "win_graphics.hpp"
#include <commctrl.h>
#include <functional>
#include <shlwapi.h>
#include <windowsx.h>

namespace native {
// Keep the application's own message queue alive during modal, keyboard-
// navigable dialogs, so a pending workspace save can never be lost.
class Dialog {
    HWND owner = nullptr, wnd = nullptr;
    HFONT ui = nullptr;
    HBRUSH bg = nullptr, soft = nullptr;
    int dpi;
    bool done = false;
    int result = 0, bodyWidth = 0, bodyHeight = 0;
    static constexpr int header = 58;
    Canvas graphics;
    std::function<void(int, int)> changed;
    int menuHover = -1;
    void trackRowButton(const MSG &msg) {
        if (!context || (msg.message != WM_MOUSEMOVE && msg.message != WM_MOUSELEAVE &&
                         msg.message != WM_MOUSEWHEEL && msg.message != WM_KEYDOWN))
            return;
        int next = -1;
        if (msg.message == WM_MOUSEMOVE && msg.hwnd == context) {
            auto row = SendMessageW(context, LB_ITEMFROMPOINT, 0, msg.lParam);
            RECT bounds{};
            POINT p{GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)};
            if (!HIWORD(row) &&
                SendMessageW(context, LB_GETITEMRECT, LOWORD(row), reinterpret_cast<LPARAM>(&bounds)) !=
                    LB_ERR &&
                PtInRect(&bounds, p) && p.x >= bounds.right - px(36))
                next = LOWORD(row);
        }
        if (next == menuHover)
            return;
        if (next >= 0) {
            TRACKMOUSEEVENT leave{sizeof(leave), TME_LEAVE, context, 0};
            TrackMouseEvent(&leave);
        }
        for (int row : {menuHover, next}) {
            RECT r{};
            if (row >= 0 &&
                SendMessageW(context, LB_GETITEMRECT, row, reinterpret_cast<LPARAM>(&r)) != LB_ERR)
                InvalidateRect(context, &r, FALSE);
        }
        menuHover = next;
    }
    void showRowMenu(LRESULT row) {
        if (!context || !openMenu || row < 0)
            return;
        RECT r{}, client{}, visible{};
        if (SendMessageW(context, LB_GETITEMRECT, row, reinterpret_cast<LPARAM>(&r)) == LB_ERR)
            return;
        GetClientRect(context, &client);
        if (!IntersectRect(&visible, &r, &client))
            return;
        visible.left = visible.right - px(36);
        auto index = SendMessageW(context, LB_GETITEMDATA, row, 0);
        if (index == LB_ERR)
            return;
        auto previous = SendMessageW(context, LB_GETCURSEL, 0, 0);
        SendMessageW(context, LB_SETCURSEL, row, 0);
        UpdateWindow(context);
        MapWindowPoints(context, HWND_DESKTOP, reinterpret_cast<POINT *>(&visible), 2);
        if (openMenu(wnd, visible, static_cast<size_t>(index)))
            end(IDCANCEL);
        else
            SendMessageW(context, LB_SETCURSEL, previous, 0);
    }
    std::map<HWND, int> pages;
    int adding = -1, shown = -1;
    void background(HDC dc) {
        RECT r{};
        GetClientRect(wnd, &r);
        graphics.begin(dc, r, static_cast<float>(dpi));
        graphics.target->Clear(D2D1::ColorF(theme.bg));
        graphics.label(value(wnd), rect(22, 0, bodyWidth - 86.f, header), theme.fg, 16, true);
        graphics.line({0, header - .5f}, {float(bodyWidth), header - .5f}, theme.line);
        if (shown >= 0) {
            graphics.fill(rect(0, header, 184, static_cast<float>(bodyHeight)), theme.panel);
            graphics.line({183.5f, header}, {183.5f, float(bodyHeight + header)}, theme.line);
            graphics.label(value(GetDlgItem(wnd, 400 + shown)),
                           rect(207, header + 8, bodyWidth - 232.f, 46), theme.fg, 20, true);
        }
        if (graphics.target->EndDraw() == D2DERR_RECREATE_TARGET)
            graphics.createTarget();
    }
    void draw(DRAWITEMSTRUCT &item) {
        const int id = static_cast<int>(item.CtlID);
        auto &g = graphics;
        auto &p = theme;
        float scale = 96.f / dpi;
        float w = (item.rcItem.right - item.rcItem.left) * scale,
              h = (item.rcItem.bottom - item.rcItem.top) * scale;
        if (w < 1 || h < 1)
            return;
        g.begin(item.hDC, item.rcItem, static_cast<float>(dpi));
        auto r = rect(.8f, .8f, w - 1.6f, h - 1.6f);
        bool nav = id >= 400 && id < 405;
        bool selected = item.itemState & ODS_SELECTED;
        auto ink = item.itemState & ODS_DISABLED ? p.muted : p.fg;
        auto title = item.CtlType == ODT_LISTBOX ? wstring{} : value(item.hwndItem);
        g.target->Clear(D2D1::ColorF(nav ? p.panel : p.bg));
        if (item.CtlType == ODT_LISTBOX) {
            if (item.itemID != UINT(-1)) {
                auto len = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);
                if (len >= 0) {
                    wstring name(len + 1, 0);
                    SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID,
                                 reinterpret_cast<LPARAM>(name.data()));
                    name.resize(len);
                    if (selected)
                        g.fill(r, p.tint, 6);
                    bool docs = item.hwndItem == context;
                    float left = docs ? 38.f : 12.f;
                    if (docs) {
                        g.icon("FileText", 19, h / 2, selected ? p.accent : p.fg, 17);
                        g.moreButton(w - 17, h / 2, p, menuHover == static_cast<int>(item.itemID),
                                     selected, 17);
                    }
                    auto split = name.find(L"     ");
                    auto textColor = selected ? p.accent : ink;
                    if (split != wstring::npos && docs) {
                        g.label(name.substr(0, split), rect(left, 2, w - 77, 23), textColor, 14, true);
                        g.label(name.substr(split + 5), rect(left, 24, w - 77, 20), p.muted, 12);
                    } else
                        g.label(name, rect(left, 0, w - left - 14, h), textColor, 14);
                }
            }
        } else if (id == 900) {
            g.icon("X", w / 2, h / 2, ink, 19);
        } else if (nav) {
            const char *icons[] = {"Palette", "Type", "PenLine", "HardDrive", "Settings"};
            bool on = shown == id - 400;
            if (on || selected)
                g.fill(r, p.tint, 7);
            g.icon(icons[id - 400], 18, h / 2, on ? p.accent : ink);
            g.label(title, rect(35, 0, w - 41, h), on ? p.accent : ink, 14, false);
        } else if (id >= 500 && id < 520) {
            int index = id - 500;
            Palette swatch;
            swatch.use(index);
            if (selected || light == index || dark == index)
                g.border(r, p.accent, 6);
            auto tile = rect(6, 6, w - 12, h - 31);
            g.fill(tile, swatch.bg, 5);
            g.border(tile, p.line, 5);
            g.label(L"Aa", rect(5, 5, w - 30, h - 30), swatch.fg, 18, false, true);
            g.fill(rect(w * .65f - 5, h * .5f - 16, 12, 12), swatch.accent, 6);
            g.label(title, rect(0, h - 26, w, 25), ink, 12, false, true);
        } else if (id >= 550 && id <= 553) {
            const char *icons[] = {"PanelsTopLeft", "Feather", "Notebook", "Files"};
            if (mark == id - 550)
                g.fill(r, p.tint, 6);
            g.icon(icons[id - 550], w / 2, h / 2, mark == id - 550 ? p.accent : p.fg, 23);
        } else {
            bool primary = id == IDOK && !(item.itemState & ODS_DISABLED);
            if (primary && p.aurora && !selected)
                g.gradient(r, {0, 0}, {w, h}, {0x9dffe3, 0x5bcdfa}, 7);
            else if (primary)
                g.fill(r, p.accent, 7);
            else {
                g.fill(r, selected ? p.tint : p.bg, 7);
                g.border(r, p.line, 7);
            }
            g.label(title, r, primary ? (p.aurora && selected ? p.bg : p.on) : ink, 14, primary, true);
        }
        if (item.itemState & ODS_FOCUS)
            g.border(r, p.accent, 6);
        if (g.target->EndDraw() == D2DERR_RECREATE_TARGET)
            g.createTarget();
    }
    static LRESULT CALLBACK handle(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ptr) {
        auto &d = *reinterpret_cast<Dialog *>(ptr);
        try {
            switch (msg) {
            case WM_NCHITTEST: {
                POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(w, &p);
                if (p.y >= 0 && p.y < d.px(header) && p.x < d.px(d.bodyWidth - 52))
                    return HTCAPTION;
                break;
            }
            case WM_HSCROLL:
                if (d.changed)
                    d.changed(0, 0);
                return 0;
            case WM_CLOSE:
                d.end(IDCANCEL);
                return 0;
            case WM_COMMAND: {
                int id = LOWORD(wp), event = HIWORD(wp);
                if (id == 900 || id == IDCANCEL) {
                    d.end(IDCANCEL);
                    return 0;
                }
                if (id == IDOK || id >= 1000) {
                    d.end(id);
                    return 0;
                }
                if (d.changed)
                    d.changed(id, event);
                return 0;
            }
            case WM_CONTEXTMENU:
                if (d.context && HWND(wp) == d.context) {
                    if (lp == -1)
                        d.showRowMenu(SendMessageW(d.context, LB_GETCURSEL, 0, 0));
                    else {
                        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                        ScreenToClient(d.context, &pt);
                        auto row = SendMessageW(d.context, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
                        RECT bounds{};
                        if (!HIWORD(row) &&
                            SendMessageW(d.context, LB_GETITEMRECT, LOWORD(row),
                                         reinterpret_cast<LPARAM>(&bounds)) != LB_ERR &&
                            PtInRect(&bounds, pt))
                            d.showRowMenu(LOWORD(row));
                    }
                    return 0;
                }
                break;
            case WM_MEASUREITEM:
                reinterpret_cast<MEASUREITEMSTRUCT *>(lp)->itemHeight = d.px(39);
                return TRUE;
            case WM_DRAWITEM:
                d.draw(*reinterpret_cast<DRAWITEMSTRUCT *>(lp));
                return TRUE;
            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORLISTBOX:
            case WM_CTLCOLORSTATIC: {
                auto dc = reinterpret_cast<HDC>(wp);
                bool readonly =
                    msg == WM_CTLCOLORSTATIC && GetDlgCtrlID(reinterpret_cast<HWND>(lp)) == 12;
                SetTextColor(dc, winColor(theme.fg));
                SetBkColor(dc, winColor(readonly ? theme.soft : theme.bg));
                return reinterpret_cast<LRESULT>(readonly ? d.soft : d.bg);
            }
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC dc = BeginPaint(w, &ps);
                try {
                    d.background(dc);
                } catch (...) {
                    EndPaint(w, &ps);
                    throw;
                }
                EndPaint(w, &ps);
                return 0;
            }
            }
        } catch (...) {
            d.end(IDCANCEL);
            return 0;
        }
        return DefSubclassProc(w, msg, wp, lp);
    }
    int px(int x) const { return MulDiv(x, dpi, 96); }

  public:
    HWND context = nullptr, clickList = nullptr, query = nullptr;
    std::function<bool(HWND, RECT, size_t)> openMenu;
    inline static Palette theme;
    int light = 0, dark = 10, mark = 0;
    Dialog(HWND parent, const wstring &title, int width, int height)
        : owner(parent), dpi(GetDpiForWindow(parent)), bodyWidth(width), bodyHeight(height) {
        graphics.initialize();
        RECT frame{}, area{};
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        GetMonitorInfoW(MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST), &monitor);
        area = monitor.rcWork;
        dpi = std::max(48, std::min({dpi, MulDiv(area.right - area.left - 20, 96, width),
                                     MulDiv(area.bottom - area.top - 16, 96, height + header)}));
        GetWindowRect(parent, &frame);
        int w = px(width), h = px(height + header);
        int x =
            std::max<int>(area.left, std::min<int>((frame.left + frame.right - w) / 2, area.right - w));
        int y =
            std::max<int>(area.top, std::min<int>((frame.top + frame.bottom - h) / 2, area.bottom - h));
        WNDCLASSW cls{};
        cls.lpfnWndProc = DefWindowProcW;
        cls.style = CS_DROPSHADOW;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = L"AuroraMarkdown.Dialog";
        RegisterClassW(&cls);
        wnd = CreateWindowExW(WS_EX_CONTROLPARENT, cls.lpszClassName, title.c_str(),
                              WS_POPUP | WS_CLIPCHILDREN, x, y, w, h, parent, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
        if (!wnd)
            throw std::runtime_error("dialog");
        HRGN clip = CreateRoundRectRgn(0, 0, w + 1, h + 1, px(26), px(26));
        if (!SetWindowRgn(wnd, clip, FALSE))
            DeleteObject(clip);
        ui = CreateFontW(-px(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                         CLEARTYPE_QUALITY, 0, L"Segoe UI");
        bg = CreateSolidBrush(winColor(theme.bg));
        soft = CreateSolidBrush(winColor(theme.soft));
        SetWindowSubclass(wnd, handle, 1, reinterpret_cast<DWORD_PTR>(this));
        button(L"×", 900, width - 52, 12 - header, 34, 34);
    }
    ~Dialog() {
        DestroyWindow(wnd);
        DeleteObject(ui);
        DeleteObject(bg);
        DeleteObject(soft);
    }
    void recolor() {
        DeleteObject(bg);
        DeleteObject(soft);
        bg = CreateSolidBrush(winColor(theme.bg));
        soft = CreateSolidBrush(winColor(theme.soft));
        invalidate();
    }
    void page(int page) { adding = page; }
    HWND item(int id) { return GetDlgItem(wnd, id); }
    void show(int page) {
        if (shown == page)
            return;
        // The first page is prepared before run() makes the dialog visible.
        // WM_SETREDRAW(TRUE) would inadvertently show a hidden window.
        const bool visible = IsWindowVisible(wnd);
        if (visible)
            SendMessageW(wnd, WM_SETREDRAW, FALSE, 0);
        for (const auto &[child, tab] : pages) {
            if (shown < 0 || tab == shown || tab == page)
                ShowWindow(child, tab == page ? SW_SHOWNA : SW_HIDE);
        }
        shown = page;
        if (visible) {
            SendMessageW(wnd, WM_SETREDRAW, TRUE, 0);
            RedrawWindow(wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        }
    }
    void invalidate() { RedrawWindow(wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN); }
    HWND add(LPCWSTR type, const wstring &text, int id, int x, int y, int w, int h, DWORD style = 0,
             DWORD ex = 0) {
        HWND c = CreateWindowExW(
            ex, type, text.c_str(), WS_CHILD | WS_VISIBLE | style, px(x), px(y + header), px(w), px(h),
            wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        if (adding >= 0)
            pages[c] = adding;
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(ui), TRUE);
        return c;
    }
    void label(const wstring &t, int x, int y, int w, int h = 28) {
        add(L"STATIC", t, 0, x, y, w, h, SS_NOPREFIX);
    }
    HWND button(const wstring &text, int id, int x, int y, int w, int h = 35) {
        return add(L"BUTTON", text, id, x, y, w, h, WS_TABSTOP | BS_OWNERDRAW);
    }
    HWND edit(const wstring &text, int id, int x, int y, int w, int h = 32,
              DWORD style = ES_AUTOHSCROLL) {
        auto c = add(L"EDIT", text, id, x, y, w, h, WS_TABSTOP | style, WS_EX_CLIENTEDGE);
        SendMessageW(c, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(6), px(6)));
        return c;
    }
    HWND combo(const vector<wstring> &values, int index, int id, int x, int y, int w,
               bool editable = false) {
        auto c = add(L"COMBOBOX", L"", id, x, y, w, 255,
                     WS_TABSTOP | WS_VSCROLL |
                         (editable ? CBS_DROPDOWN | CBS_AUTOHSCROLL : CBS_DROPDOWNLIST));
        for (auto &name : values)
            SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        SendMessageW(c, CB_SETCURSEL, index, 0);
        return c;
    }
    static wstring value(HWND c) {
        wstring s(GetWindowTextLengthW(c) + 1, 0);
        int n = GetWindowTextW(c, s.data(), static_cast<int>(s.size()));
        s.resize(n);
        return s;
    }
    static int index(HWND c) { return static_cast<int>(SendMessageW(c, CB_GETCURSEL, 0, 0)); }
    void end(int id) {
        done = true;
        result = id;
    }
    int run(HWND first, std::function<void(int, int)> callback = {}) {
        changed = std::move(callback);
        EnableWindow(owner, FALSE);
        ShowWindow(wnd, SW_SHOW);
        SetFocus(first);
        MSG msg{};
        while (!done) {
            auto ret = GetMessageW(&msg, nullptr, 0, 0);
            if (ret <= 0) {
                if (!ret)
                    PostQuitMessage(static_cast<int>(msg.wParam));
                break;
            }
            trackRowButton(msg);
            if (msg.message == WM_LBUTTONUP && msg.hwnd == clickList) {
                auto row = SendMessageW(clickList, LB_ITEMFROMPOINT, 0, msg.lParam);
                if (!HIWORD(row) && LOWORD(row) < SendMessageW(clickList, LB_GETCOUNT, 0, 0)) {
                    RECT r{};
                    SendMessageW(clickList, LB_GETITEMRECT, LOWORD(row), reinterpret_cast<LPARAM>(&r));
                    POINT p{GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)};
                    if (PtInRect(&r, p)) {
                        SendMessageW(clickList, LB_SETCURSEL, LOWORD(row), 0);
                        DispatchMessageW(&msg);
                        if (context && p.x >= r.right - px(36))
                            SendMessageW(wnd, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(context), -1);
                        else
                            end(IDOK);
                        continue;
                    }
                }
            }
            if (query && msg.hwnd == query && msg.message == WM_KEYDOWN &&
                (msg.wParam == VK_UP || msg.wParam == VK_DOWN)) {
                auto at = SendMessageW(clickList, LB_GETCURSEL, 0, 0) + (msg.wParam == VK_UP ? -1 : 1);
                if (at >= 0 && at < SendMessageW(clickList, LB_GETCOUNT, 0, 0))
                    SendMessageW(clickList, LB_SETCURSEL, at, 0);
                continue;
            }
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                end(IDCANCEL);
                continue;
            }
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
                wchar_t cls[32]{};
                GetClassNameW(GetFocus(), cls, 32);
                if (!_wcsicmp(cls, L"BUTTON"))
                    SendMessageW(GetFocus(), BM_CLICK, 0, 0);
                else if (!_wcsicmp(cls, L"COMBOBOX") &&
                         SendMessageW(GetFocus(), CB_GETDROPPEDSTATE, 0, 0))
                    SendMessageW(GetFocus(), CB_SHOWDROPDOWN, FALSE, 0);
                else
                    end(IDOK);
                continue;
            }
            if (!IsDialogMessageW(wnd, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
        ShowWindow(wnd, SW_HIDE);
        return result;
    }
};

struct Option {
    string key;
    wstring name;
    string extra;
    Option(string k, wstring label, string search = {})
        : key(std::move(k)), name(std::move(label)), extra(std::move(search)) {}
};
inline int choose(HWND owner, const wstring &title, const vector<Option> &choices, bool zh,
                  bool searchable = false, std::function<bool(HWND, RECT, const string &)> context = {},
                  wstring action = {}, wstring second = {}) {
    Dialog dlg(owner, title, 550, 430);
    HWND query = nullptr;
    if (searchable) {
        query = dlg.edit(L"", 10, 18, 16, 514);
        SendMessageW(query, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(zh ? L"搜索…" : L"Search…"));
    }
    int y = searchable ? 60 : 18;
    HWND list = dlg.add(L"LISTBOX", L"", 11, 18, y, 514, 356 - y,
                        WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_HASSTRINGS |
                            LBS_OWNERDRAWFIXED,
                        0);
    dlg.query = query;
    dlg.clickList = list;
    if (context) {
        dlg.context = list;
        dlg.openMenu = [&](HWND parent, RECT button, size_t index) {
            return index < choices.size() && context(parent, button, choices[index].key);
        };
        SendMessageW(list, LB_SETITEMHEIGHT, 0, MulDiv(49, GetDpiForWindow(list), 96));
    }
    dlg.button(zh ? L"取消" : L"Cancel", IDCANCEL, 332, 378, 94);
    dlg.button(zh ? L"确定" : L"OK", IDOK, 438, 378, 94);
    if (!action.empty())
        dlg.button(action, 1000, 18, 378, 142);
    if (!second.empty())
        dlg.button(second, 1001, 170, 378, 142);
    auto filter = [&] {
        auto q = query ? Dialog::value(query) : L"";
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < choices.size(); ++i) {
            auto &v = choices[i];
            if (!q.empty() && !StrStrIW(v.name.c_str(), q.c_str()) &&
                !StrStrIW(wide(v.extra).c_str(), q.c_str()))
                continue;
            auto row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(v.name.c_str()));
            if (row >= 0)
                SendMessageW(list, LB_SETITEMDATA, row, i);
        }
        SendMessageW(list, LB_SETCURSEL, 0, 0);
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
    };
    filter();
    int result = dlg.run(query ? query : list, [&](int id, int code) {
        if (id == 10 && code == EN_CHANGE)
            filter();
        if (!context && id == 11 && code == LBN_DBLCLK)
            dlg.end(IDOK);
    });
    if (result == 1000 || result == 1001)
        return -result;
    auto row = SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (row == LB_ERR || result != IDOK)
        return -1;
    int index = static_cast<int>(SendMessageW(list, LB_GETITEMDATA, row, 0));
    return index;
}
inline string ask(HWND owner, const wstring &title, const wstring &label, const string &initial,
                  bool zh) {
    Dialog d(owner, title, 440, 150);
    d.label(label, 20, 16, 400);
    auto input = d.edit(wide(initial), 10, 20, 43, 400);
    SendMessageW(input, EM_SETSEL, 0, -1);
    d.button(zh ? L"取消" : L"Cancel", IDCANCEL, 215, 96, 95);
    d.button(zh ? L"确定" : L"OK", IDOK, 325, 96, 95);
    return d.run(input) == IDOK ? utf(Dialog::value(input)) : "";
}
} // namespace native
