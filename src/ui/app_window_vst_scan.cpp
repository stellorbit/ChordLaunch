#include "app_window_internal.hpp"

namespace clp {

// VST3 のスキャン (別スレッド) と、音色メニューからの VST3 操作。
// スキャン中は UI スレッドを塞がず、進捗モーダルを描画して入力を遮断する。

void AppWindow::StartVstScan() {
    if (!m_license || !m_license->VstAllowed()) {
        OpenLicenseDialog();
        return;
    }
    if (m_vstScanState.load() != 0) return;

    std::vector<std::wstring> dirs = DefaultVst3Dirs();
    dirs.insert(dirs.end(), m_vstExtraDirs.begin(), m_vstExtraDirs.end());

    if (m_vstScanThread.joinable()) m_vstScanThread.join();
    m_vstScanCtl.cancel.store(false);
    m_vstScanCtl.done.store(0);
    m_vstScanCtl.total.store(0);
    m_vstScanResult.clear();
    m_vstScanState.store(1);

    HWND hwnd = m_hwnd;
    try {
        m_vstScanThread = std::thread([this, dirs, hwnd]() {
            m_vstScanResult = ScanVst3Instruments(dirs, &m_vstScanCtl);
            m_vstScanState.store(2);
            PostMessageW(hwnd, WM_APP_VST_SCAN_DONE, 0, 0);
        });
    } catch (const std::system_error&) {
        m_vstScanState.store(0);
        SetStatusMessage(TR(L"スキャンを開始できませんでした。", L"Could not start the scan."));
        return;
    }
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
}

void AppWindow::FinishVstScan() {
    if (m_vstScanState.load() != 2) return;
    if (m_vstScanThread.joinable()) m_vstScanThread.join();
    bool cancelled = m_vstScanCtl.cancel.load();
    if (!cancelled) {
        m_vstPlugins = std::move(m_vstScanResult);
        SaveVstSettings();   // 検出結果も保存する (次回起動後も音色メニューに並べる)
    }
    m_vstScanResult.clear();
    m_vstScanState.store(0);
    if (cancelled) {
        SetStatusMessage(TR(L"VST3 のスキャンを中断しました。", L"VST3 scan cancelled."));
    } else {
        SetStatusMessage(std::to_wstring(m_vstPlugins.size()) + TR(L" 件の VST3 音源を検出しました。", L" VST3 instrument(s) found."));
    }
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
}

void AppWindow::CancelVstScan() {
    m_vstScanCtl.cancel.store(true);
    if (m_vstScanThread.joinable()) m_vstScanThread.join();
    m_vstScanResult.clear();
    m_vstScanState.store(0);
}

bool AppWindow::HandleVstScanInput(UINT msg, LPARAM lParam) {
    switch (msg) {
    case WM_LBUTTONDOWN:
        if (PtInRectF(m_vstScanCancelRc, PxToDip(GET_X_LPARAM(lParam), m_dpi), PxToDip(GET_Y_LPARAM(lParam), m_dpi))) {
            m_vstScanCtl.cancel.store(true);   // 現在のプラグインの確認が終わり次第、中断する
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return true;
    case WM_KEYDOWN:
        // Esc で中断。他のキーは遮断する
        if ((GetKeyState(VK_ESCAPE) & 0x8000) != 0) {
            m_vstScanCtl.cancel.store(true);
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return true;
    case WM_KEYUP:
    case WM_CHAR:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_COMMAND:
        return true;
    default:
        return false;
    }
}

void AppWindow::RenderVstScanOverlay(float width, float height) {
    m_pRenderTarget->FillRectangle(D2D1::RectF(0, 0, width, height), m_pBrushModalBackdrop);

    const float cardW = std::min(440.0f, width - 40.0f);
    const float cardH = std::min(190.0f, height - 40.0f);
    const float cx = (width - cardW) * 0.5f;
    const float cy = (height - cardH) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cardW, cy + cardH);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(card, 8.0f, 8.0f);
    m_pRenderTarget->FillRoundedRectangle(rr, m_pBrushCardBg);
    m_pRenderTarget->DrawRoundedRectangle(rr, m_pBrushBorder, 1.5f);

    const bool cancelling = m_vstScanCtl.cancel.load();
    DrawTextSafe(cancelling ? TR(L"スキャンを中断しています…", L"Cancelling the scan...")
                            : TR(L"VST3 音源をスキャン中…", L"Scanning VST3 instruments..."),
                 m_pFontModalTitle, D2D1::RectF(cx + 16.0f, cy + 14.0f, cx + cardW - 16.0f, cy + 46.0f), m_pBrushText);

    // 進捗バー (対象数が確定するまでは往復する帯を表示)
    const int total = m_vstScanCtl.total.load();
    const int done = std::min(m_vstScanCtl.done.load(), std::max(total, 0));
    D2D1_RECT_F track = D2D1::RectF(cx + 24.0f, cy + 62.0f, cx + cardW - 24.0f, cy + 74.0f);
    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(track, 6.0f, 6.0f), m_pBrushBorderLight);
    const float trackW = track.right - track.left;
    float barL = track.left, barR = track.left;
    if (total > 0) {
        barR = track.left + trackW * static_cast<float>(done) / static_cast<float>(total);
    } else {
        const float phase = static_cast<float>(GetTickCount64() % 1200) / 1200.0f;
        const float segW = trackW * 0.3f;
        barL = track.left + (trackW - segW) * phase;
        barR = barL + segW;
    }
    if (barR > barL) {
        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barL, track.top, barR, track.bottom), 6.0f, 6.0f), m_pBrushAccent);
    }

    std::wstring progress = total > 0 ? std::to_wstring(done) + L" / " + std::to_wstring(total)
                                      : std::wstring(TR(L"プラグインを探しています…", L"Looking for plugins..."));
    DrawTextSafe(progress, m_pFontModalBody, D2D1::RectF(cx + 16.0f, cy + 82.0f, cx + cardW - 16.0f, cy + 106.0f), m_pBrushText);
    DrawTextSafe(TR(L"各プラグインを実際に読み込んで確認します。しばらくお待ちください。", L"Each plugin is loaded to check it. Please wait."),
                 m_pFontInspector, D2D1::RectF(cx + 16.0f, cy + 108.0f, cx + cardW - 16.0f, cy + 132.0f), m_pBrushTextMuted);

    m_vstScanCancelRc = D2D1::RectF(cx + cardW * 0.5f - 60.0f, cy + cardH - 44.0f, cx + cardW * 0.5f + 60.0f, cy + cardH - 14.0f);
    DrawButton(m_vstScanCancelRc, cancelling ? TR(L"中断中…", L"Cancelling...") : TR(L"中断 (Esc)", L"Cancel (Esc)"), IconType::None);
}

void AppWindow::AddVstFolder() {
    if (!m_license || !m_license->VstAllowed()) {
        OpenLicenseDialog();
        return;
    }
    std::wstring dir;
    ChooseDirectory(dir, TR(L"VST3 プラグインのフォルダを選択", L"Select a VST3 plugin folder"));
    if (dir.empty()) return;
    if (std::find(m_vstExtraDirs.begin(), m_vstExtraDirs.end(), dir) == m_vstExtraDirs.end()) m_vstExtraDirs.push_back(dir);
    SaveVstSettings();
    StartVstScan();
}

void AppWindow::ActivateVstIndex(int index) {
    if (index < 0 || static_cast<size_t>(index) >= m_vstPlugins.size()) return;
    HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::wstring err;
    bool ok = ActivateVst(m_vstPlugins[static_cast<size_t>(index)], err);
    SetCursor(old);
    if (!ok) {
        ShowMessage(err.c_str(), TR(L"VST3 音源を読み込めません", L"Cannot load VST3 instrument"), MB_OK | MB_ICONWARNING);
    }
}

void AppWindow::OpenVstEditor() {
    if (!m_useVst || !m_vst.HasEditor()) return;
    std::wstring err;
    if (!m_vst.OpenEditor(m_hwnd, err)) {
        ShowMessage(err.c_str(), TR(L"VST3 の画面", L"VST3 Editor"), MB_OK | MB_ICONINFORMATION);
    }
}

} // namespace clp
