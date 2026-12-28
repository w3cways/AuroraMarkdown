#pragma once

#include "win_graphics.hpp"
#include <commctrl.h>
#include <cwctype>
#include <oleacc.h>
#include <type_traits>

namespace native {
// Win32 still tracks the popup, keyboard selection, cancellation and position.
// Only the workspace commands use the application's palette.
class WorkspaceMenu {
    struct Item {
        wstring label;
        MSAAMENUINFO accessible{};
        int position = 0;
        bool destructive = false;
    };
    const Palette &theme;
    int dpi;
    // Keep owner-draw data and the background brush alive until DestroyMenu.
    std::map<UINT, Item> items;
    std::unique_ptr<std::remove_pointer_t<HFONT>, decltype(&DeleteObject)> font{nullptr, DeleteObject};
    std::unique_ptr<std::remove_pointer_t<HBRUSH>, decltype(&DeleteObject)> background;
    std::unique_ptr<std::remove_pointer_t<HMENU>, decltype(&DestroyMenu)> menu{CreatePopupMenu(),
                                                                               DestroyMenu};
    int px(int n) const { return MulDiv(n, dpi, 96); }
    HGDIOBJ menuFont() const { return font ? font.get() : GetStockObject(DEFAULT_GUI_FONT); }
    const Item *find(UINT id, ULONG_PTR data) const {
        auto it = items.find(id);
        return it != items.end() && data == reinterpret_cast<ULONG_PTR>(&it->second.accessible)
                   ? &it->second
                   : nullptr;
    }
    static LRESULT CALLBACK procedure(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ptr) {
        const auto &self = *reinterpret_cast<const WorkspaceMenu *>(ptr);
        if (msg == WM_MEASUREITEM && self.measure(*reinterpret_cast<MEASUREITEMSTRUCT *>(lp)))
            return TRUE;
        if (msg == WM_DRAWITEM && self.draw(*reinterpret_cast<DRAWITEMSTRUCT *>(lp)))
            return TRUE;
        if (msg == WM_MENUCHAR && reinterpret_cast<HMENU>(lp) == self.get()) {
            for (const auto &entry : self.items) {
                const auto &item = entry.second;
                if (std::towlower(item.label.front()) == std::towlower(LOWORD(wp)))
                    return MAKELRESULT(item.position, MNC_SELECT);
            }
        }
        return DefSubclassProc(w, msg, wp, lp);
    }

  public:
    WorkspaceMenu(const Palette &p, int resolution)
        : theme(p), dpi(resolution), background(CreateSolidBrush(winColor(p.bg)), DeleteObject) {
        MENUINFO info{};
        info.cbSize = sizeof(info);
        info.fMask = MIM_BACKGROUND | MIM_STYLE;
        info.dwStyle = MNS_NOCHECK;
        info.hbrBack = background.get();
        if (!menu || !background || !SetMenuInfo(menu.get(), &info))
            throw std::runtime_error("menu");
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
            font.reset(CreateFontIndirectW(&metrics.lfMenuFont));
    }
    HMENU get() const { return menu.get(); }
    void add(UINT id, LPCWSTR label, bool destructive = false) {
        auto &item = items[id];
        item.position = GetMenuItemCount(get());
        item.destructive = destructive;
        item.label = label;
        item.accessible = {MSAA_MENU_SIG, static_cast<DWORD>(item.label.size()), item.label.data()};
        if (!AppendMenuW(get(), MF_OWNERDRAW, id, reinterpret_cast<LPCWSTR>(&item.accessible)))
            throw std::runtime_error("menu");
    }
    bool measure(MEASUREITEMSTRUCT &m) const {
        const auto *item = m.CtlType == ODT_MENU ? find(m.itemID, m.itemData) : nullptr;
        if (!item)
            return false;
        HDC dc = GetDC(nullptr);
        auto old = SelectObject(dc, menuFont());
        SIZE size{};
        GetTextExtentPoint32W(dc, item->label.c_str(), static_cast<int>(item->label.size()), &size);
        SelectObject(dc, old);
        ReleaseDC(nullptr, dc);
        m.itemWidth = std::max<int>(px(122), size.cx + px(30));
        m.itemHeight = std::max<int>(px(32), size.cy + px(10));
        return true;
    }
    bool draw(const DRAWITEMSTRUCT &d) const {
        const auto *item = d.CtlType == ODT_MENU ? find(d.itemID, d.itemData) : nullptr;
        if (!item)
            return false;
        HDC dc = d.hDC;
        int saved = SaveDC(dc);
        const bool hot = d.itemState & (ODS_SELECTED | ODS_HOTLIGHT);
        RECT r = d.rcItem;
        FillRect(dc, &r, background.get());
        if (hot) {
            SelectObject(dc, GetStockObject(DC_BRUSH));
            SelectObject(dc, GetStockObject(NULL_PEN));
            SetDCBrushColor(dc, winColor(theme.tint));
            RoundRect(dc, r.left + px(3), r.top + px(1), r.right - px(3), r.bottom - px(1), px(10),
                      px(10));
        }
        SelectObject(dc, menuFont());
        SetBkMode(dc, TRANSPARENT);
        const auto danger = theme.dark ? 0xff9292u : 0xb42334u;
        SetTextColor(dc, winColor(item->destructive ? danger : hot ? theme.accent : theme.fg));
        InflateRect(&r, -px(13), 0);
        DrawTextW(dc, item->label.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        RestoreDC(dc, saved);
        return true;
    }
    UINT track(HWND owner, RECT button) const {
        // Scope the draw callbacks to this popup. The owner may be the main
        // window or a searchable list whose controls have their own draw code.
        auto id = reinterpret_cast<UINT_PTR>(this);
        if (!SetWindowSubclass(owner, procedure, id, id))
            throw std::runtime_error("menu");
        TPMPARAMS options{sizeof(TPMPARAMS), button};
        const UINT flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN;
        auto choice = TrackPopupMenuEx(get(), flags, button.right, button.top, owner, &options);
        RemoveWindowSubclass(owner, procedure, id);
        return static_cast<UINT>(choice);
    }
};
} // namespace native
