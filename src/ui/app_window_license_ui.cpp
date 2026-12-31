#include "app_window_internal.hpp"
#include "message_dialog.hpp"
#include <functional>

namespace clp {

namespace {

// ダイアログ共通: 空のテンプレートで作成し、コントロールは WM_INITDIALOG で生成する。
// ハンドラは AppWindow のメンバ関数内のラムダなので、非公開メンバにも触れる。
using LicDlgHandler = std::function<INT_PTR(HWND, UINT, WPARAM, LPARAM)>;

INT_PTR CALLBACK LicDlgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) SetWindowLongPtrW(h, GWLP_USERDATA, l);
    auto* fn = reinterpret_cast<LicDlgHandler*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!fn) return FALSE;
    return (*fn)(h, m, w, l);
}

void LicRunDialog(HWND owner, const std::wstring& title, LicDlgHandler& handler) {
    std::vector<BYTE> buf(sizeof(DLGTEMPLATE) + 4 + (title.size() + 1) * sizeof(wchar_t) + 8, 0);
    auto* t = reinterpret_cast<DLGTEMPLATE*>(buf.data());
    t->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
    t->cdit = 0;
    t->cx = 300;
    t->cy = 200;
    // メニューなし (WORD 0)、クラス既定 (WORD 0) の後にタイトル
    wchar_t* p = reinterpret_cast<wchar_t*>(buf.data() + sizeof(DLGTEMPLATE) + 4);
    memcpy(p, title.c_str(), (title.size() + 1) * sizeof(wchar_t));
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), t, owner, LicDlgProc, reinterpret_cast<LPARAM>(&handler));
}

struct LicDlgGdi {
    HFONT font = nullptr;
    HBRUSH bg = nullptr;
    HBRUSH field = nullptr;   // 暗色時の入力欄
    bool dark = false;
    int dpi = 96;
    int S(int v) const { return MulDiv(v, dpi, 96); }
    void Init(HWND h) {
        dpi = static_cast<int>(GetDpiForWindow(h));
        if (dpi < 96) dpi = 96;
        font = CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, Theme::FontName);
        bg = CreateSolidBrush(dark ? DarkDialogBack() : RGB(253, 249, 242));   // 明色は暖色系
        if (dark) field = CreateSolidBrush(DarkDialogField());
    }
    void Free() {
        if (font) DeleteObject(font);
        if (bg) DeleteObject(bg);
        if (field) DeleteObject(field);
        field = nullptr;
        font = nullptr;
        bg = nullptr;
    }
    // クライアント領域を (w,h) px(96dpi 基準) にして所有者の中央へ配置する
    void Fit(HWND h, HWND owner, int w, int hgt) const {
        RECT rc = { 0, 0, S(w), S(hgt) };
        AdjustWindowRectEx(&rc, static_cast<DWORD>(GetWindowLongPtrW(h, GWL_STYLE)), FALSE, static_cast<DWORD>(GetWindowLongPtrW(h, GWL_EXSTYLE)));
        int ww = rc.right - rc.left, hh = rc.bottom - rc.top;
        RECT or_{};
        if (!owner || !GetWindowRect(owner, &or_)) or_ = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        int x = or_.left + ((or_.right - or_.left) - ww) / 2;
        int y = or_.top + ((or_.bottom - or_.top) - hh) / 2;
        SetWindowPos(h, nullptr, std::max(0, x), std::max(0, y), ww, hh, SWP_NOZORDER);
    }
    HWND Make(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int hgt, int id, DWORD ex = 0) const {
        HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(hgt), parent,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    }
};

constexpr int kIdStatus = 101, kIdTrial = 102, kIdKeyLbl = 103, kIdKey = 104, kIdReg = 105, kIdMsg = 106;

} // namespace

void AppWindow::OpenLicenseDialog() {
    if (!m_license) return;
    HWND owner = GetActiveWindow();   // 手前にあるウィンドウを所有者にする (取得できなければメインウィンドウ)
    if (!owner) owner = m_hwnd;
    LicDlgGdi g;
    g.dark = m_darkTheme;
    bool en = (m_settingLanguage == 1);
    auto tr = [en](const wchar_t* ja, const wchar_t* e) { return en ? e : ja; };

    auto statusText = [&]() -> std::wstring {
        std::wstring s;
        switch (m_license->GetEdition()) {
        case lic::Edition::Paid:
            s = std::wstring(tr(L"エディション: Paid（買い切り）\r\nシリアル: ", L"Edition: Paid (one-time purchase)\r\nSerial: ")) +
                std::to_wstring(m_license->PaidSerial()) +
                tr(L"\r\n\r\nVST3 インストゥルメントを制限なく利用できます。", L"\r\n\r\nVST3 instruments are fully unlocked.");
            break;
        case lic::Edition::Trial:
            s = std::wstring(tr(L"エディション: Trial（残り ", L"Edition: Trial (")) + std::to_wstring(m_license->TrialDaysLeft()) +
                tr(L" 日）\r\n\r\nトライアル期間中は VST3 インストゥルメントを利用できます。期間が終了すると Free に戻ります。",
                   L" days left)\r\n\r\nVST3 instruments are available during the trial. After it ends the app returns to Free.");
            break;
        case lic::Edition::Promo:
            s = std::wstring(tr(L"エディション: Promo（残り ", L"Edition: Promo (")) + std::to_wstring(m_license->PromoDaysLeft()) +
                tr(L" 日）\r\n\r\nプロモーション期間中は VST3 インストゥルメントを利用できます。期間が終了すると Free に戻ります。",
                   L" days left)\r\n\r\nVST3 instruments are available during the promotion. After it ends the app returns to Free.");
            break;
        default:
            s = tr(L"エディション: Free（無料）\r\n\r\n内蔵シンセは無制限に使えます。VST3 インストゥルメントは有料版（買い切り）、30日トライアル、プロモーションコードで利用できます。\r\n",
                   L"Edition: Free\r\n\r\nThe built-in synth is unlimited. VST3 instruments require the paid license (one-time purchase), the 30-day trial, or a promo code.\r\n");
            s += m_license->TrialAvailable() ? tr(L"トライアルは1回限り・30日間です。", L"The trial is one-time and lasts 30 days.")
                                            : tr(L"トライアルは使用済みです。", L"The trial has already been used.");
            break;
        }
        if (!lic::ProductKeyConfigured()) {
            s += tr(L"\r\n注意: このビルドにはライセンス検証用の公開鍵が設定されていないため、ライセンスキーを登録できません。",
                    L"\r\nNote: this build has no license public key configured, so keys cannot be registered.");
        }
        return s;
    };

    // プロモーション期間中にトライアルを始めると日数が無駄になるため、Free のときだけ押せる
    auto canStartTrial = [&]() { return m_license->TrialAvailable() && m_license->GetEdition() == lic::Edition::Free; };

    LicDlgHandler handler = [&](HWND h, UINT msg, WPARAM wp, LPARAM lp) -> INT_PTR {
        switch (msg) {
        case WM_INITDIALOG: {
            g.Init(h);
            if (g.dark) ApplyDarkTitleBar(h);
            const DWORD push = g.dark ? BS_OWNERDRAW : BS_PUSHBUTTON;
            g.Fit(h, owner, 560, 420);
            g.Make(h, L"STATIC", L"", SS_LEFT, 16, 14, 528, 130, kIdStatus);
            g.Make(h, L"BUTTON", tr(L"30日間トライアルを開始", L"Start 30-day trial"), push | WS_TABSTOP, 16, 150, 240, 32, kIdTrial);
            g.Make(h, L"STATIC", tr(L"ライセンスキー／プロモーションコード（ハイフンや改行は無視されます）", L"License key or promo code (hyphens and line breaks are ignored)"), SS_LEFT, 16, 196, 528, 20, kIdKeyLbl);
            HWND key = g.Make(h, L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | (g.dark ? 0 : WS_VSCROLL) | WS_TABSTOP, 16, 218, 528, 72, kIdKey, g.dark ? 0 : WS_EX_CLIENTEDGE);
            SendMessageW(key, EM_SETLIMITTEXT, 400, 0);
            g.Make(h, L"BUTTON", tr(L"登録", L"Register"), push | WS_TABSTOP, 16, 298, 140, 32, kIdReg);
            g.Make(h, L"STATIC", L"", SS_LEFT, 16, 340, 528, 40, kIdMsg);
            g.Make(h, L"BUTTON", tr(L"閉じる", L"Close"), push | WS_TABSTOP, 424, 380, 120, 32, IDCANCEL);
            SetDlgItemTextW(h, kIdStatus, statusText().c_str());
            EnableWindow(GetDlgItem(h, kIdTrial), canStartTrial());
            return TRUE;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
            SetBkColor(reinterpret_cast<HDC>(wp), g.dark ? DarkDialogBack() : RGB(253, 249, 242));
            SetTextColor(reinterpret_cast<HDC>(wp), g.dark ? DarkDialogText() : RGB(60, 50, 40));
            return reinterpret_cast<INT_PTR>(g.bg);
        case WM_CTLCOLOREDIT:
            if (!g.dark) return FALSE;
            SetBkColor(reinterpret_cast<HDC>(wp), DarkDialogField());
            SetTextColor(reinterpret_cast<HDC>(wp), DarkDialogText());
            return reinterpret_cast<INT_PTR>(g.field);
        case WM_PAINT: {
            // 暗色では標準の枠を外すため、キー入力欄の輪郭を描く
            if (!g.dark) return FALSE;
            PAINTSTRUCT ps{};
            const HDC dc = BeginPaint(h, &ps);
            RECT field{};
            GetWindowRect(GetDlgItem(h, kIdKey), &field);
            MapWindowPoints(nullptr, h, reinterpret_cast<POINT*>(&field), 2);
            InflateRect(&field, 1, 1);
            const HBRUSH frame = CreateSolidBrush(DarkDialogFrame());
            FrameRect(dc, &field, frame);
            DeleteObject(frame);
            EndPaint(h, &ps);
            return TRUE;
        }
        case WM_DRAWITEM:
            DrawDarkButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
            return TRUE;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDCANCEL) { EndDialog(h, 0); return TRUE; }
            if (id == IDOK && g.dark) {
                // 独自描画のボタンは Enter で押されないため、フォーカスのあるボタンを押す
                const HWND focus = GetFocus();
                const int focusId = (focus && GetParent(focus) == h) ? GetDlgCtrlID(focus) : 0;
                if (focusId == kIdTrial || focusId == kIdReg) SendMessageW(h, WM_COMMAND, MAKEWPARAM(focusId, BN_CLICKED), reinterpret_cast<LPARAM>(focus));
                else if (focusId == IDCANCEL) EndDialog(h, 0);
                return TRUE;
            }
            if (id == kIdTrial && HIWORD(wp) == BN_CLICKED) {
                if (m_license->StartTrial()) {
                    SetDlgItemTextW(h, kIdMsg, tr(L"トライアルを開始しました。", L"The trial has started."));
                }
                SetDlgItemTextW(h, kIdStatus, statusText().c_str());
                EnableWindow(GetDlgItem(h, kIdTrial), canStartTrial());
                return TRUE;
            }
            if (id == kIdReg && HIWORD(wp) == BN_CLICKED) {
                int len = GetWindowTextLengthW(GetDlgItem(h, kIdKey));
                std::wstring wkey(static_cast<size_t>(len) + 1, L'\0');
                GetWindowTextW(GetDlgItem(h, kIdKey), wkey.data(), len + 1);
                wkey.resize(static_cast<size_t>(len));
                std::string key;
                for (wchar_t c : wkey) {
                    // 日本語入力のままの全角英数字と長音・ダッシュは半角として扱う
                    if (c >= 0xFF01 && c <= 0xFF5E) c = static_cast<wchar_t>(c - 0xFEE0);
                    else if (c == 0x3000) c = L' ';
                    else if (c == 0x30FC || c == 0x2212 || (c >= 0x2010 && c <= 0x2015)) c = L'-';
                    key.push_back(c < 128 ? static_cast<char>(c) : '?');
                }
                const wchar_t* msgText = L"";
                if (!lic::NormalizePromoCode(key).empty()) {
                    switch (m_license->RedeemPromo(key)) {
                    case lic::PromoResult::Ok:
                        msgText = tr(L"コードを適用しました。VST3 インストゥルメントを利用できます。", L"Code applied. VST3 instruments are now available.");
                        SetDlgItemTextW(h, kIdKey, L"");
                        break;
                    case lic::PromoResult::BadFormat:
                    case lic::PromoResult::Unknown: msgText = tr(L"コードが正しくありません。", L"The code is not valid."); break;
                    case lic::PromoResult::Expired: msgText = tr(L"このコードは受付期限が過ぎています。", L"This code has expired."); break;
                    case lic::PromoResult::AlreadyUsed: msgText = tr(L"このコードはこの PC で使用済みです。", L"This code has already been used on this PC."); break;
                    case lic::PromoResult::AlreadyPaid: msgText = tr(L"有料版のため、コードは必要ありません。", L"You already have the paid license."); break;
                    }
                } else switch (m_license->RegisterKey(key)) {
                case lic::RegisterResult::Ok:
                    msgText = tr(L"登録しました。VST3 インストゥルメントを利用できます。", L"Registered. VST3 instruments are now available.");
                    SetDlgItemTextW(h, kIdKey, L"");
                    break;
                case lic::RegisterResult::BadFormat: msgText = tr(L"キーの形式が正しくありません。", L"The key format is invalid."); break;
                case lic::RegisterResult::BadSignature: msgText = tr(L"キーが正しくありません。", L"The key is not valid."); break;
                case lic::RegisterResult::Revoked: msgText = tr(L"このキーは無効化されています。", L"This key has been revoked."); break;
                case lic::RegisterResult::NotConfigured: msgText = tr(L"このビルドではキーを検証できません。", L"This build cannot verify keys."); break;
                }
                SetDlgItemTextW(h, kIdMsg, msgText);
                SetDlgItemTextW(h, kIdStatus, statusText().c_str());
                EnableWindow(GetDlgItem(h, kIdTrial), canStartTrial());
                return TRUE;
            }
            return FALSE;
        }
        case WM_DESTROY:
            g.Free();
            return FALSE;
        }
        return FALSE;
    };
    LicRunDialog(owner, tr(L"ライセンス", L"License"), handler);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

} // namespace clp
