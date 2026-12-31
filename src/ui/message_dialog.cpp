#include "message_dialog.hpp"
#include "theme.hpp"

#include <dwmapi.h>

#include <algorithm>
#include <string>
#include <vector>

namespace clp {

namespace {

constexpr int kMsgTextId = 201, kMsgIconId = 202;

COLORREF MsgColor(const D2D1_COLOR_F& c) {
    return RGB(static_cast<int>(c.r * 255.0f + 0.5f), static_cast<int>(c.g * 255.0f + 0.5f), static_cast<int>(c.b * 255.0f + 0.5f));
}

struct MsgState {
    const wchar_t* text = L"";
    UINT type = MB_OK;
    bool english = false;
    HWND owner = nullptr;
    HFONT font = nullptr;
    HBRUSH back = nullptr;
    std::vector<int> buttons;   // 左から順の ID
};

void MsgInit(HWND h, MsgState& s) {
    const int dpi = std::max(96, static_cast<int>(GetDpiForWindow(h)));
    auto S = [dpi](int v) { return MulDiv(v, dpi, 96); };
    s.font = CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, Theme::FontName);
    s.back = CreateSolidBrush(DarkDialogBack());
    ApplyDarkTitleBar(h);

    const UINT kind = s.type & MB_TYPEMASK;
    if (kind == MB_YESNO) s.buttons = { IDYES, IDNO };
    else if (kind == MB_YESNOCANCEL) s.buttons = { IDYES, IDNO, IDCANCEL };
    else s.buttons = { IDOK };
    // 標準の画面と同じく、はい/いいえ だけの画面は閉じるボタンを使えなくする
    if (kind == MB_YESNO) EnableMenuItem(GetSystemMenu(h, FALSE), SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);

    LPCWSTR iconName = nullptr;
    switch (s.type & MB_ICONMASK) {
    case MB_ICONERROR: iconName = IDI_ERROR; break;
    case MB_ICONWARNING: iconName = IDI_WARNING; break;
    case MB_ICONQUESTION: iconName = IDI_QUESTION; break;
    case MB_ICONINFORMATION: iconName = IDI_INFORMATION; break;
    default: break;
    }
    const int margin = S(16);
    const int iconSpace = iconName ? S(44) : 0;

    RECT calc = { 0, 0, S(400), 0 };
    const HDC dc = GetDC(h);
    const HGDIOBJ old = SelectObject(dc, s.font);
    DrawTextW(dc, s.text, -1, &calc, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(h, dc);
    const int textW = std::max(static_cast<int>(calc.right), S(220));
    const int textH = static_cast<int>(calc.bottom);

    const int buttonW = S(104), buttonH = S(30), gap = S(8);
    const int rowW = static_cast<int>(s.buttons.size()) * (buttonW + gap) - gap;
    const int clientW = std::max(margin + iconSpace + textW + margin, rowW + margin * 2);
    const int bodyH = std::max(textH, iconName ? S(32) : 0);
    const int clientH = margin + bodyH + margin + buttonH + margin;

    RECT win = { 0, 0, clientW, clientH };
    AdjustWindowRectExForDpi(&win, static_cast<DWORD>(GetWindowLongPtrW(h, GWL_STYLE)), FALSE,
                             static_cast<DWORD>(GetWindowLongPtrW(h, GWL_EXSTYLE)), static_cast<UINT>(dpi));
    const int w = win.right - win.left, height = win.bottom - win.top;
    RECT base{};
    if (!s.owner || !GetWindowRect(s.owner, &base)) base = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    SetWindowPos(h, nullptr, std::max(0, static_cast<int>((base.left + base.right - w) / 2)),
                 std::max(0, static_cast<int>((base.top + base.bottom - height) / 2)), w, height, SWP_NOZORDER);

    const HINSTANCE inst = GetModuleHandleW(nullptr);
    if (iconName) {
        const HWND icon = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_ICON,
                                          margin, margin, S(32), S(32), h, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kMsgIconId)), inst, nullptr);
        SendMessageW(icon, STM_SETICON, reinterpret_cast<WPARAM>(LoadIconW(nullptr, iconName)), 0);
    }
    const HWND text = CreateWindowExW(0, L"STATIC", s.text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_EDITCONTROL,
                                      margin + iconSpace, margin, textW, textH, h,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(kMsgTextId)), inst, nullptr);
    SendMessageW(text, WM_SETFONT, reinterpret_cast<WPARAM>(s.font), TRUE);

    int x = clientW - margin - rowW;
    HWND first = nullptr;
    for (const int id : s.buttons) {
        const wchar_t* label = L"OK";
        if (id == IDYES) label = s.english ? L"&Yes" : L"はい(&Y)";
        else if (id == IDNO) label = s.english ? L"&No" : L"いいえ(&N)";
        else if (id == IDCANCEL) label = s.english ? L"Cancel" : L"キャンセル";
        const HWND button = CreateWindowExW(0, L"BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                            x, clientH - margin - buttonH, buttonW, buttonH, h,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
        SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(s.font), TRUE);
        if (!first) first = button;
        x += buttonW + gap;
    }
    MessageBeep(s.type & MB_ICONMASK);
    SetFocus(first);
}

INT_PTR CALLBACK MsgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) SetWindowLongPtrW(h, GWLP_USERDATA, lp);
    auto* s = reinterpret_cast<MsgState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!s) return FALSE;
    switch (msg) {
    case WM_INITDIALOG:
        MsgInit(h, *s);
        return FALSE; // フォーカスは設定済み
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
        SetBkColor(reinterpret_cast<HDC>(wp), DarkDialogBack());
        SetTextColor(reinterpret_cast<HDC>(wp), DarkDialogText());
        return reinterpret_cast<INT_PTR>(s->back);
    case WM_DRAWITEM:
        DrawDarkButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        return TRUE;
    case WM_COMMAND: {
        const int id = LOWORD(wp);
        const bool onlyOk = s->buttons.size() == 1;
        if (id == IDCANCEL) {
            // Esc と閉じるボタン。はい/いいえ の画面は標準と同じく閉じない
            if (onlyOk) EndDialog(h, IDOK);
            else if (s->buttons.size() == 3) EndDialog(h, IDCANCEL);
            return TRUE;
        }
        if (id == IDOK) {
            // Enter はフォーカスのあるボタンを押す
            const HWND focus = GetFocus();
            EndDialog(h, (focus && GetParent(focus) == h) ? GetDlgCtrlID(focus) : s->buttons.front());
            return TRUE;
        }
        if (id == IDYES || id == IDNO) {
            EndDialog(h, id);
            return TRUE;
        }
        return FALSE;
    }
    case WM_DESTROY:
        if (s->font) { DeleteObject(s->font); s->font = nullptr; }
        if (s->back) { DeleteObject(s->back); s->back = nullptr; }
        return FALSE;
    default:
        return FALSE;
    }
}

} // namespace

COLORREF DarkDialogBack() { return MsgColor(Theme::WindowBackground); }
COLORREF DarkDialogField() { return MsgColor(Theme::CardBackground); }
COLORREF DarkDialogText() { return MsgColor(Theme::TextPrimary); }
COLORREF DarkDialogFrame() { return MsgColor(Theme::CardBorderHover); }

void ApplyDarkTitleBar(HWND hwnd) {
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
}

void DrawDarkButton(const DRAWITEMSTRUCT& info) {
    const HDC dc = info.hDC;
    RECT rc = info.rcItem;
    const bool disabled = (info.itemState & ODS_DISABLED) != 0;
    const bool pressed = (info.itemState & ODS_SELECTED) != 0;
    const bool focused = (info.itemState & ODS_FOCUS) != 0;
    const int saved = SaveDC(dc);

    const HBRUSH fill = CreateSolidBrush(MsgColor(pressed ? Theme::CardActive : Theme::CardBackground));
    FillRect(dc, &rc, fill);
    DeleteObject(fill);
    const HBRUSH frame = CreateSolidBrush(MsgColor(focused ? Theme::CardBorderFocus : Theme::CardBorderHover));
    FrameRect(dc, &rc, frame);
    if (focused) {
        RECT inner = { rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1 };
        FrameRect(dc, &inner, frame);
    }
    DeleteObject(frame);

    wchar_t label[128] = {};
    GetWindowTextW(info.hwndItem, label, static_cast<int>(std::size(label)));
    const HFONT font = reinterpret_cast<HFONT>(SendMessageW(info.hwndItem, WM_GETFONT, 0, 0));
    if (font) SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, MsgColor(disabled ? Theme::TextMuted : Theme::TextPrimary));
    const UINT prefix = (info.itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0;
    DrawTextW(dc, label, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | prefix);
    RestoreDC(dc, saved);
}

int ShowDarkMessage(HWND owner, const wchar_t* text, const wchar_t* caption, UINT type, bool english) {
    MsgState state;
    state.text = text;
    state.type = type;
    state.english = english;
    state.owner = owner;

    const std::wstring title = caption ? caption : L"";
    std::vector<BYTE> buf(sizeof(DLGTEMPLATE) + 4 + (title.size() + 1) * sizeof(wchar_t) + 8, 0);
    auto* t = reinterpret_cast<DLGTEMPLATE*>(buf.data());
    t->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    t->cx = 200;
    t->cy = 100;
    wchar_t* p = reinterpret_cast<wchar_t*>(buf.data() + sizeof(DLGTEMPLATE) + 4);
    memcpy(p, title.c_str(), (title.size() + 1) * sizeof(wchar_t));
    const INT_PTR result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), t, owner, MsgProc, reinterpret_cast<LPARAM>(&state));
    if (result <= 0) return MessageBoxW(owner, text, caption, type); // 作成に失敗したら標準の画面で出す
    return static_cast<int>(result);
}

} // namespace clp
