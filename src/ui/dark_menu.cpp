#include "dark_menu.hpp"
#include "theme.hpp"

#include <algorithm>
#include <cwctype>

namespace clp {

namespace {

COLORREF DmColor(const D2D1_COLOR_F& c) {
    return RGB(static_cast<int>(c.r * 255.0f + 0.5f), static_cast<int>(c.g * 255.0f + 0.5f), static_cast<int>(c.b * 255.0f + 0.5f));
}

int DmScale(int v, UINT dpi) { return MulDiv(v, static_cast<int>(dpi), 96); }

// Windows のメニューと同じフォント (呼び出し側で DeleteObject する)
HFONT DmMenuFont(UINT dpi) {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)) return nullptr;
    return CreateFontIndirectW(&metrics.lfMenuFont);
}

// "名前\tショートカット" を分ける
void DmSplit(const std::wstring& text, std::wstring& label, std::wstring& accel) {
    const size_t tab = text.find(L'\t');
    label = text.substr(0, tab);
    accel = (tab == std::wstring::npos) ? std::wstring() : text.substr(tab + 1);
}

SIZE DmMeasureText(HDC dc, const std::wstring& text) {
    RECT rc{};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rc, DT_CALCRECT | DT_SINGLELINE);
    return { rc.right - rc.left, rc.bottom - rc.top };
}

// 項目の記憶すべきキー。'&' の次の文字、無ければ先頭の文字 (Windows の標準メニューと同じ)
wchar_t DmMnemonic(const std::wstring& text, bool& explicitKey) {
    explicitKey = false;
    for (size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] != L'&') continue;
        if (text[i + 1] == L'&') { ++i; continue; }
        explicitKey = true;
        return static_cast<wchar_t>(std::towupper(text[i + 1]));
    }
    return text.empty() ? L'\0' : static_cast<wchar_t>(std::towupper(text[0]));
}

} // namespace

DarkMenu::~DarkMenu() {
    if (m_barBrush) DeleteObject(m_barBrush);
    if (m_popupBrush) DeleteObject(m_popupBrush);
}

void DarkMenu::Reset() {
    m_items.clear();
    if (m_barBrush) { DeleteObject(m_barBrush); m_barBrush = nullptr; }
    if (m_popupBrush) { DeleteObject(m_popupBrush); m_popupBrush = nullptr; }
}

void DarkMenu::Apply(HMENU menu, bool isBar) {
    if (!menu) return;
    if (!m_barBrush) m_barBrush = CreateSolidBrush(DmColor(Theme::WindowBackground));
    if (!m_popupBrush) m_popupBrush = CreateSolidBrush(DmColor(Theme::CardBackground));

    MENUINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = MIM_BACKGROUND;
    info.hbrBack = isBar ? m_barBrush : m_popupBrush;
    SetMenuInfo(menu, &info);

    const int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_FTYPE | MIIM_STRING | MIIM_SUBMENU;
        if (!GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &mii)) continue;

        auto item = std::make_unique<Item>();
        item->isBar = isBar;
        item->separator = (mii.fType & MFT_SEPARATOR) != 0;
        item->hasSubMenu = mii.hSubMenu != nullptr;
        if (!item->separator && mii.cch > 0) {
            std::wstring text(static_cast<size_t>(mii.cch) + 1, L'\0');
            MENUITEMINFOW get{};
            get.cbSize = sizeof(get);
            get.fMask = MIIM_STRING;
            get.dwTypeData = text.data();
            get.cch = static_cast<UINT>(text.size());
            if (GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &get)) {
                text.resize(get.cch);
                item->text = std::move(text);
            }
        }

        MENUITEMINFOW set{};
        set.cbSize = sizeof(set);
        set.fMask = MIIM_FTYPE | MIIM_DATA;
        set.fType = mii.fType | MFT_OWNERDRAW;
        set.dwItemData = reinterpret_cast<ULONG_PTR>(item.get());
        const HMENU sub = mii.hSubMenu;
        if (!SetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &set)) continue;
        m_items.push_back(std::move(item));
        if (sub) Apply(sub, false);
    }
}

const DarkMenu::Item* DarkMenu::Find(ULONG_PTR data) const {
    for (const auto& item : m_items) {
        if (reinterpret_cast<ULONG_PTR>(item.get()) == data) return item.get();
    }
    return nullptr;
}

bool DarkMenu::OnMeasure(MEASUREITEMSTRUCT& info, HWND owner) const {
    const Item* item = Find(info.itemData);
    if (!item) return false;
    const UINT dpi = GetDpiForWindow(owner);
    if (item->separator) {
        info.itemWidth = 0;
        info.itemHeight = static_cast<UINT>(DmScale(9, dpi));
        return true;
    }
    const HDC dc = GetDC(owner);
    const HFONT font = DmMenuFont(dpi);
    const HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    std::wstring label, accel;
    DmSplit(item->text, label, accel);
    const SIZE labelSize = DmMeasureText(dc, label);
    int width = labelSize.cx;
    int height = labelSize.cy + DmScale(8, dpi);
    if (item->isBar) {
        width += DmScale(2, dpi);
    } else {
        if (!accel.empty()) width += DmScale(28, dpi) + DmMeasureText(dc, accel).cx;
        width += DmScale(28 + 20, dpi); // 左の印と右の矢印の分
        height = std::max(height, DmScale(24, dpi));
    }
    if (old) SelectObject(dc, old);
    if (font) DeleteObject(font);
    ReleaseDC(owner, dc);
    info.itemWidth = static_cast<UINT>(width);
    info.itemHeight = static_cast<UINT>(height);
    return true;
}

bool DarkMenu::OnDraw(const DRAWITEMSTRUCT& info, HWND owner) const {
    const Item* item = Find(info.itemData);
    if (!item) return false;
    const UINT dpi = GetDpiForWindow(owner);
    const HDC dc = info.hDC;
    const RECT rc = info.rcItem;
    const bool disabled = (info.itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
    const bool hot = !disabled && (info.itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;

    const int saved = SaveDC(dc);
    const HBRUSH back = CreateSolidBrush(DmColor(hot ? Theme::CardActive : (item->isBar ? Theme::WindowBackground : Theme::CardBackground)));
    FillRect(dc, &rc, back);
    DeleteObject(back);

    if (item->separator) {
        const int y = (rc.top + rc.bottom) / 2;
        RECT line = { rc.left + DmScale(8, dpi), y, rc.right - DmScale(8, dpi), y + 1 };
        const HBRUSH brush = CreateSolidBrush(DmColor(Theme::PillBorder));
        FillRect(dc, &line, brush);
        DeleteObject(brush);
        RestoreDC(dc, saved);
        return true;
    }

    const HFONT font = DmMenuFont(dpi);
    if (font) SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    const bool muted = disabled || (item->isBar && (info.itemState & ODS_INACTIVE) != 0);
    SetTextColor(dc, DmColor(muted ? Theme::TextMuted : Theme::TextPrimary));
    const UINT prefix = (info.itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0;

    std::wstring label, accel;
    DmSplit(item->text, label, accel);
    if (item->isBar) {
        RECT text = rc;
        DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | prefix);
    } else {
        if (info.itemState & ODS_CHECKED) {
            RECT mark = { rc.left, rc.top, rc.left + DmScale(28, dpi), rc.bottom };
            DrawTextW(dc, L"\u2713", 1, &mark, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        RECT text = { rc.left + DmScale(28, dpi), rc.top, rc.right - DmScale(20, dpi), rc.bottom };
        DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | prefix);
        if (!accel.empty()) {
            SetTextColor(dc, DmColor(muted ? Theme::TextMuted : Theme::TextSecondary));
            DrawTextW(dc, accel.c_str(), static_cast<int>(accel.size()), &text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        if (item->hasSubMenu) {
            const int x = rc.right - DmScale(12, dpi);
            const int y = (rc.top + rc.bottom) / 2;
            const int s = DmScale(4, dpi);
            const POINT tri[3] = { { x, y - s }, { x + s, y }, { x, y + s } };
            const HBRUSH brush = CreateSolidBrush(DmColor(muted ? Theme::TextMuted : Theme::TextPrimary));
            SelectObject(dc, brush);
            SelectObject(dc, GetStockObject(NULL_PEN));
            Polygon(dc, tri, 3);
            RestoreDC(dc, saved);
            DeleteObject(brush);
            if (font) DeleteObject(font);
            // この後に Windows が黒い矢印を重ねて描くのを、項目の範囲を描画対象から外して防ぐ
            ExcludeClipRect(dc, rc.left, rc.top, rc.right, rc.bottom);
            return true;
        }
    }
    RestoreDC(dc, saved);
    if (font) DeleteObject(font);
    return true;
}

LRESULT DarkMenu::OnMenuChar(wchar_t ch, HMENU menu) const {
    const wchar_t key = static_cast<wchar_t>(std::towupper(ch));
    const int count = GetMenuItemCount(menu);
    int firstLetter = -1;
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_DATA | MIIM_STATE;
        if (!GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &mii)) continue;
        const Item* item = Find(mii.dwItemData);
        if (!item || item->separator || (mii.fState & MFS_DISABLED)) continue;
        bool explicitKey = false;
        if (DmMnemonic(item->text, explicitKey) != key) continue;
        if (explicitKey) return MAKELRESULT(i, MNC_EXECUTE);
        if (firstLetter < 0) firstLetter = i;
    }
    return firstLetter >= 0 ? MAKELRESULT(firstLetter, MNC_EXECUTE) : 0;
}

void PaintDarkMenuBarLine(HWND hwnd) {
    if (!GetMenu(hwnd) || IsIconic(hwnd)) return;
    RECT window{}, client{};
    GetWindowRect(hwnd, &window);
    GetClientRect(hwnd, &client);
    MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&client), 2);
    RECT line = { client.left - window.left, client.top - window.top - 1, client.right - window.left, client.top - window.top };
    const HDC dc = GetWindowDC(hwnd);
    if (!dc) return;
    const HBRUSH brush = CreateSolidBrush(DmColor(Theme::WindowBackground));
    FillRect(dc, &line, brush);
    DeleteObject(brush);
    ReleaseDC(hwnd, dc);
}

} // namespace clp
