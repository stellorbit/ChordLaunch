#include "app_window_internal.hpp"
namespace clp {
// ---------------------------------------------------------------------------
// 全体描画ルーチン
// ---------------------------------------------------------------------------
void AppWindow::OnRender() {
    if (FAILED(CreateDeviceResources())) return;

    m_pRenderTarget->BeginDraw();
    m_pRenderTarget->Clear(Theme::WindowBackground);

    float w = m_width;
    float h = m_height;

    // 1. 上部2段ツールバー (高さ 74px)
    RenderToolbar(0, 0, w, m_toolbarHeight);

    float mainY = m_toolbarHeight;
    float mainH = h - mainY;

    // 2. 左ペイン (ツールバー直下から開始)
    RenderLeftPane(0, mainY, m_leftPaneWidth, mainH);

    // 3. 右ペイン (音楽理論パレット)
    float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
    float rightX = w - rightW;
    if (m_showRightPane) {
        RenderRightPane(rightX, mainY, rightW, mainH);
    }

    // 4. 中央ペイン (パートタブ、タイムライン、拡大ピアノロール、鍵盤＋インスペクター統合ドック)
    float centerX = m_leftPaneWidth;
    float centerW = rightX - centerX;
    RenderCenterPane(centerX, mainY, centerW, mainH);

    // パレットおよびタイムラインドラッグ中のドロップ先グリッドスナップ可視化（ゴーストカード描画）
    if ((m_dragMode == DragMode::PaletteCardDrag || m_dragMode == DragMode::CardTimelineDrag) && m_isPaletteDragging) {
        float dockH = m_showKeyboard ? m_bottomDockHeight : 28.0f;
        float dragTargetX = (m_dragMode == DragMode::CardTimelineDrag) ? (m_dragCurrentX - m_dragCardGrabOffsetX) : m_dragCurrentX;

        if (dragTargetX >= centerX - 20.0f && dragTargetX <= centerX + centerW + 20.0f &&
            m_dragCurrentY >= mainY && m_dragCurrentY <= h - dockH) {
            float barWidth = m_pixelsPerBeat * 4.0f;
            float relX = (dragTargetX - centerX) + m_timelineScrollX;
            if (relX < 0.0f) relX = 0.0f;

            int targetBarIdx = (barWidth > 0.0f) ? static_cast<int>(relX / barWidth) : 0;

            // 実際の挿入・移動処理と同じ位置（小節線で引き戻さない絶対tick）を表示する
            // パレットドラッグは入力グリッド、配置済みカード移動は表示グリッドでスナップ（実処理と一致）
            int gridTicks = std::max(1, (m_dragMode == DragMode::PaletteCardDrag) ? m_inputGridTicks : m_timelineGridTicks);
            int snappedTick = 0;
            int barTotalTicks = TICKS_PER_BAR_4_4;
            TimelineTickFromX(dragTargetX, gridTicks, &targetBarIdx, &snappedTick, &barTotalTicks);
            int fallbackTicks = std::max(1, m_inputGridTicks);
            int chordTicks = m_dragPaletteChord.durationTicks > 0 ? m_dragPaletteChord.durationTicks : (m_dragPaletteChord.durationBeats > 0 ? m_dragPaletteChord.durationBeats * TICKS_PER_BEAT : fallbackTicks);
            chordTicks = std::max(1, chordTicks);

            float barLeftX = centerX + targetBarIdx * barWidth - m_timelineScrollX;
            float slotX = barLeftX + (static_cast<float>(snappedTick) / static_cast<float>(barTotalTicks)) * barWidth;
            float slotW = (static_cast<float>(chordTicks) / static_cast<float>(barTotalTicks)) * barWidth - 4.0f;

            float cardTrackY = mainY + m_partTabHeight + kPartBandHeight + m_rulerHeight + 5.0f;
            float cardTrackH = m_cardTrackHeight - 10.0f;

            // 1. ピアノロール上のグリッド列ハイライト
            float rollYTop = cardTrackY + cardTrackH + 5.0f;
            float rollYBot = h - dockH - m_scrollBarHeight;
            if (rollYBot > rollYTop) {
                D2D1_RECT_F rollSlotRc = D2D1::RectF(slotX + 2.0f, rollYTop, slotX + 2.0f + slotW, rollYBot);
                D2D1_RECT_F clippedRollRc = D2D1::RectF(std::max(centerX, rollSlotRc.left), rollSlotRc.top, std::min(centerX + centerW, rollSlotRc.right), rollSlotRc.bottom);
                if (clippedRollRc.right > clippedRollRc.left) {
                    m_pRenderTarget->FillRectangle(clippedRollRc, m_pBrushCardActive);
                }
            }

            // 2. カードトラック上のドロップ先ゴーストカード枠 (半透明青背景＆アクセント枠線)
            D2D1_RECT_F slotCardRc = D2D1::RectF(slotX + 2.0f, cardTrackY, slotX + 2.0f + slotW, cardTrackY + cardTrackH);
            D2D1_RECT_F clippedSlotRc = D2D1::RectF(std::max(centerX, slotCardRc.left), slotCardRc.top, std::min(centerX + centerW, slotCardRc.right), slotCardRc.bottom);
            if (clippedSlotRc.right > clippedSlotRc.left) {
                m_pRenderTarget->PushAxisAlignedClip(D2D1::RectF(centerX, cardTrackY, centerX + centerW, cardTrackY + cardTrackH), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(slotCardRc, 6.0f, 6.0f), m_pBrushCardSelected);
                m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(slotCardRc, 6.0f, 6.0f), m_pBrushAccent, 2.0f);

                std::wstring gName = m_dragPaletteChord.isRest ? L"Rest" : ToWString(m_dragPaletteChord.rootName + m_dragPaletteChord.qualitySuffix);
                if (!m_dragPaletteChord.isRest && !m_dragPaletteChord.bassName.empty()) {
                    gName += L"/" + ToWString(m_dragPaletteChord.bassName);
                }

                int beatNum = (snappedTick / TICKS_PER_BEAT) + 1;
                int subBeat = ((snappedTick % TICKS_PER_BEAT) * 4) / TICKS_PER_BEAT;
                wchar_t slotHint[64];
                if (subBeat == 0) {
                    swprintf_s(slotHint, L"Bar %d : %d拍", targetBarIdx + 1, beatNum);
                } else {
                    swprintf_s(slotHint, L"Bar %d : %d.%d拍", targetBarIdx + 1, beatNum, subBeat);
                }

                D2D1_RECT_F tRc = D2D1::RectF(slotCardRc.left + 6.0f, slotCardRc.top + 4.0f, slotCardRc.right - 6.0f, slotCardRc.top + cardTrackH * 0.55f);
                DrawTextSafe(gName, m_pFontCardTitle, tRc, m_pBrushAccentText);

                D2D1_RECT_F dRc = D2D1::RectF(slotCardRc.left + 6.0f, slotCardRc.top + cardTrackH * 0.52f, slotCardRc.right - 6.0f, slotCardRc.bottom - 4.0f);
                DrawTextSafe(slotHint, m_pFontCardDegree, dRc, m_pBrushTextMuted);

                m_pRenderTarget->PopAxisAlignedClip();
            }
        }
    }

    // 5. モーダルダイアログ
    if (m_activeModal != ModalType::None) {
        RenderModal(w, h);
    }

    // 6. VST3 スキャン中の進捗表示 (全入力を遮断している間だけ)
    if (VstScanning()) {
        RenderVstScanOverlay(w, h);
    }

    HRESULT hr = m_pRenderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardDeviceResources();
    }
}

// ---------------------------------------------------------------------------
// 1. 上部2段ツールバー描画 (ウィンドウ幅縮小時の被りを完全根絶)
// ---------------------------------------------------------------------------
void AppWindow::RenderToolbar(float x, float y, float width, float height) {
    D2D1_RECT_F tbRect = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(tbRect, m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, y + height), D2D1::Point2F(x + width, y + height), m_pBrushBorder, 1.0f);

    // 描画とヒットテストで共通のレイアウト (x, y は 0 起点のため加算不要)
    const ToolbarLayout L = ComputeToolbarLayout(width);

    // ボタンの説明の領域は描画のたびに作り直す（このあとの各ペインの描画でも追加する）
    m_tipRegions.clear();

    // ---------------- 上段: 新規・開く・保存 / 再生系 ＆ 各種モーダル ----------------
    const bool wideLabels = (L.fileNew.right - L.fileNew.left) > 40.0f; // 配置側が幅を見て広げた場合だけ文字を出す
    DrawButton(L.fileNew, wideLabels ? TR(L"新規", L"New") : L"", IconType::New);
    DrawButton(L.fileOpen, wideLabels ? TR(L"開く", L"Open") : L"", IconType::Open);
    DrawButton(L.fileSave, wideLabels ? TR(L"保存", L"Save") : L"", IconType::SaveProject);
    if (m_isDirty) { // 未保存の変更がある印
        const D2D1_ELLIPSE dot = D2D1::Ellipse(D2D1::Point2F(L.fileSave.right - 5.0f, L.fileSave.top + 5.0f), 3.5f, 3.5f);
        m_pRenderTarget->FillEllipse(dot, m_pBrushStopText);
    }
    DrawButton(L.play, L"", m_isPlaying ? IconType::Pause : IconType::Play, false, false, true, m_isPlaying ? Theme::AccentStop : Theme::AccentPlay);
    DrawButton(L.stop, L"", IconType::Stop, false, false, false);
    // くり返しはオンのとき塗りと下線の両方で示す（色だけに頼らない）
    DrawButton(L.loop, L"", IconType::Loop, false, false, m_isLooping, Theme::AccentPlay);
    if (m_isLooping) {
        m_pRenderTarget->DrawLine(D2D1::Point2F(L.loop.left + 8.0f, L.loop.bottom - 3.0f),
                                  D2D1::Point2F(L.loop.right - 8.0f, L.loop.bottom - 3.0f), m_pBrushOnAccent, 2.0f);
    }

    // Tipsエリア: ファイルの群と再生の群の間（ホバー中の説明と保存結果）
    const std::wstring& topMessage = m_saveNotice.empty() ? m_tipText : m_saveNotice;
    if (!topMessage.empty()) {
        const float tipL = L.fileSave.right + 12.0f;
        const float tipR = L.stop.left - 12.0f;
        if (tipR - tipL > 40.0f) {
            D2D1_RECT_F rcTip = D2D1::RectF(tipL, L.counter.top, tipR, L.counter.bottom);
            m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rcTip, 4.0f, 4.0f), m_pBrushCardBg);
            m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(rcTip, 4.0f, 4.0f), m_pBrushBorderLight, 1.0f);
            // 枠からはみ出さないよう左寄せ・クリップで描画する
            DrawTextEllipsis(topMessage, m_pFontButton, rcTip, m_pBrushText, 6.0f);
        }
    }

    // 小節 / 拍カウンター (BAR 1 : 1) - ツールバー中央に配置して視認性を向上
    const D2D1_RECT_F& rcCounter = L.counter;
    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rcCounter, 4.0f, 4.0f), m_pBrushCardBg);
    m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(rcCounter, 4.0f, 4.0f), m_pBrushAccent, 1.2f);

    int curBar = static_cast<int>(m_playbackTick / TICKS_PER_BAR_4_4) + 1;
    int curBeat = static_cast<int>(std::fmod(m_playbackTick, static_cast<double>(TICKS_PER_BAR_4_4)) / TICKS_PER_BEAT) + 1;
    wchar_t counterBuf[32];
    swprintf_s(counterBuf, L"BAR %d : %d", curBar, curBeat);
    DrawTextSafe(counterBuf, m_pFontCardTitle, rcCounter, m_pBrushAccentText);

    // 右側: MIDI書き出し, DAWへドラッグ, テンプレート, ヘルプ, 設定
    DrawButton(L.settings, wideLabels ? TR(L"設定", L"Settings") : L"", IconType::Settings);
    DrawButton(L.help, TR(L"ヘルプ", L"Help"), IconType::Help);
    DrawButton(L.templates, TR(L"テンプレート", L"Templates"), IconType::Template);
    DrawButton(L.midiSave, TR(L"MIDI書き出し", L"Export MIDI"), IconType::SaveMidi);

    // DAWへドラッグ: 左端の6点のつまみで「押すのではなく運ぶ」ことを示す
    DrawButton(L.dawDrag, L"", IconType::None, false, false, true, Theme::AccentAction);
    const float gripY = (L.dawDrag.top + L.dawDrag.bottom) * 0.5f;
    for (int col = 0; col < 2; ++col) {
        for (int row = -1; row <= 1; ++row) {
            const D2D1_POINT_2F center = D2D1::Point2F(L.dawDrag.left + 6.0f + 4.0f * col, gripY + 5.0f * row);
            m_pRenderTarget->FillEllipse(D2D1::Ellipse(center, 1.4f, 1.4f), m_pBrushOnAccent);
        }
    }
    DrawIcon(IconType::DawDrag, D2D1::RectF(L.dawDrag.left + 13.0f, L.dawDrag.top + 4.0f, L.dawDrag.left + 33.0f, L.dawDrag.bottom - 4.0f), m_pBrushOnAccent);
    DrawTextSafe(TR(L"DAWへドラッグ", L"Drag to DAW"), m_pFontButton,
                 D2D1::RectF(L.dawDrag.left + 33.0f, L.dawDrag.top, L.dawDrag.right - 2.0f, L.dawDrag.bottom), m_pBrushOnAccent);

    AddTip(L.fileNew, TR(L"新しいプロジェクトを作る (Ctrl+N)", L"Create a new project (Ctrl+N)"));
    AddTip(L.fileOpen, TR(L"プロジェクトを開く (Ctrl+O)", L"Open a project (Ctrl+O)"));
    AddTip(L.fileSave, m_isDirty ? TR(L"プロジェクトを保存 (Ctrl+S) — 未保存の変更があります", L"Save the project (Ctrl+S) - unsaved changes")
                              : TR(L"プロジェクトを保存 (Ctrl+S)", L"Save the project (Ctrl+S)"));
    AddTip(L.stop, TR(L"停止して先頭へ (Esc)", L"Stop and rewind (Esc)"));
    AddTip(L.play, m_isPlaying ? TR(L"一時停止 (Space)", L"Pause (Space)") : TR(L"再生 (Space)", L"Play (Space)"));
    AddTip(L.loop, TR(L"最後まで再生したら先頭からくり返す (L)", L"Repeat from the start at the end (L)"));
    AddTip(L.midiSave, TR(L"MIDIファイルとして保存 (Ctrl+E)", L"Save as a MIDI file (Ctrl+E)"));
    AddTip(L.dawDrag, TR(L"押したまま DAW のトラックへ運ぶ", L"Hold and drag onto a DAW track"));
    AddTip(L.templates, TR(L"定番の進行を一覧から選ぶ (Ctrl+T)", L"Pick a common progression (Ctrl+T)"));
    AddTip(L.help, TR(L"書き方と操作の一覧 (Ctrl+H)", L"Notation and controls (Ctrl+H)"));
    AddTip(L.settings, TR(L"言語やフォルダなどの設定", L"Language, folders and more"));
    // 書き出しの群と補助の群の区切り
    const float sepX = L.dawDrag.right + 2.0f;
    m_pRenderTarget->DrawLine(D2D1::Point2F(sepX, L.dawDrag.top + 3.0f), D2D1::Point2F(sepX, L.dawDrag.bottom - 3.0f), m_pBrushBorder, 1.0f);
}

// パートタブ直下の帯: 表示中のパートのキー・スケール・BPM・TAP と、全パートへの反映
void AppWindow::RenderPartBand(float x, float y, float width) {
    const D2D1_RECT_F band = D2D1::RectF(x, y, x + width, y + kPartBandHeight);
    m_pRenderTarget->FillRectangle(band, m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, band.bottom), D2D1::Point2F(x + width, band.bottom), m_pBrushBorder, 1.0f);

    const PartBandLayout L = ComputePartBand(x, y, width);
    Part* pActive = m_partManager.GetActivePart();
    const bool isEn = (m_settingLanguage == 1);

    DrawTextSafe(TR(L"キー", L"Key"), m_pFontButton, L.keyLbl, m_pBrushTextMuted);
    DrawButton(L.key, ToWString(pActive ? pActive->keyRoot : "C"), IconType::None, false, false, false, D2D1_COLOR_F{0, 0, 0, 0}, true);

    const wchar_t* modeNamesJa[] = {
        L"メジャー", L"マイナー", L"ハーモニック", L"メロディック",
        L"ドリアン", L"フリジアン", L"リディアン", L"ミクソリディアン", L"ロクリアン"
    };
    const wchar_t* modeNamesEn[] = {
        L"Major", L"Minor", L"Harmonic", L"Melodic",
        L"Dorian", L"Phrygian", L"Lydian", L"Mixolydian", L"Locrian"
    };
    const int mIdx = std::clamp(pActive ? static_cast<int>(pActive->mode) : 0, 0, 8);
    DrawButton(L.scale, std::wstring(isEn ? modeNamesEn[mIdx] : modeNamesJa[mIdx]), IconType::None, false, false, false, D2D1_COLOR_F{0, 0, 0, 0}, true);

    m_pRenderTarget->DrawLine(D2D1::Point2F(L.sepX, y + 6.0f), D2D1::Point2F(L.sepX, band.bottom - 6.0f), m_pBrushBorderLight, 1.0f);

    DrawTextSafe(L"BPM", m_pFontButton, L.bpmLbl, m_pBrushTextMuted);
    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(L.bpmVal, 3.0f, 3.0f), m_pBrushCardBg);
    m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(L.bpmVal, 3.0f, 3.0f), m_pBrushBorder, 1.0f);
    DrawTextSafe(std::to_wstring(pActive ? pActive->bpm : 120), m_pFontButton, L.bpmVal, m_pBrushText);

    DrawButton(L.spinUp, L"", IconType::None);
    DrawChevronV(L.spinUp, m_pBrushText, true);
    DrawButton(L.spinDown, L"", IconType::None);
    DrawChevronV(L.spinDown, m_pBrushText, false);

    DrawButton(L.tap, L"TAP", IconType::None, false, false, m_tapBlinked, Theme::AccentWarm);

    // 全パートへの反映（オン時は強調色）。Ctrl 押下中は実効状態（反転後）を示す
    const bool linkActive = IsPartLinkActive();
    const bool shortLabel = L.link.right - L.link.left < 150.0f;
    const wchar_t* linkText = shortLabel ? (linkActive ? TR(L"反映：オン", L"All: On") : TR(L"反映：オフ", L"All: Off"))
                                         : (linkActive ? TR(L"全パートに反映：オン", L"All parts: On") : TR(L"全パートに反映：オフ", L"All parts: Off"));
    DrawButton(L.link, linkText, IconType::Link, false, false, linkActive, Theme::AccentAction);

    AddTip(L.spinUp, TR(L"BPMを上げる", L"Faster"));
    AddTip(L.spinDown, TR(L"BPMを下げる", L"Slower"));
    AddTip(L.tap, TR(L"拍に合わせて押してテンポを測る", L"Tap along to measure the tempo"));
    AddTip(L.link, TR(L"キー・BPMの変更を、同じ値のパートにも反映する (Ctrlで反転)", L"Apply key/BPM changes to parts with the same value (Ctrl inverts)"));
}

// ---------------------------------------------------------------------------
// 2. 左ペイン描画 (入力欄・ダイアトニック・カスタムコードビルダー)
// ---------------------------------------------------------------------------
void AppWindow::RenderLeftPane(float x, float y, float width, float height) {
    D2D1_RECT_F paneRect = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(paneRect, m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x + width, y), D2D1::Point2F(x + width, y + height), m_pBrushBorder, 1.0f);

    // 最下部ステータスバーの上端より上に描画領域をクリップし、ボタンとの重複を完全防止
    float statusTopY = y + height - 22.0f;
    D2D1_RECT_F contentClip = D2D1::RectF(x, y, x + width, std::max(y, statusTopY));
    m_pRenderTarget->PushAxisAlignedClip(contentClip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // 描画とヒットテストで共通のレイアウト（上から: ダイアトニック → テキスト入力 → カスタムコードビルダー）
    const LeftPaneLayout L = ComputeLeftPaneLayout(y, width, m_accCustomBuilderOpen, y + height);
    const float pad = L.pad;
    const float innerW = L.innerW;
    const float left = x + pad;

    // セクション1: ダイアトニックコード
    D2D1_RECT_F rcTitle1 = D2D1::RectF(left, L.diaTitleY, x + width - pad, L.diaTitleY + 17.0f);
    DrawTextSafe(TR(L"ダイアトニックコード", L"Diatonic Chords"), m_pFontInspector, rcTitle1, m_pBrushText);

    // 3和音 / 7th / その他▼ (3列)
    const bool isVariantTab = (m_diatonicChordTypeTab >= 2);
    D2D1_RECT_F rcTab0 = GridCellRect(left, innerW, 3, 0, L.tabY, L.tabH, L.gap);
    D2D1_RECT_F rcTab1 = GridCellRect(left, innerW, 3, 1, L.tabY, L.tabH, L.gap);
    D2D1_RECT_F rcTab2 = GridCellRect(left, innerW, 3, 2, L.tabY, L.tabH, L.gap);
    DrawButton(rcTab0, TR(L"3和音", L"Triad"), IconType::None, false, false, m_diatonicChordTypeTab == 0);
    DrawButton(rcTab1, L"7th", IconType::None, false, false, m_diatonicChordTypeTab == 1);
    const wchar_t* variantNames[] = { L"sus4", L"add9", TR(L"分数", L"Slash"), L"sus2", L"6/m6", L"7sus4", L"add9/m" };
    std::wstring variantLabel = isVariantTab
        ? std::wstring(variantNames[std::clamp(m_diatonicChordTypeTab - 2, 0, 6)])
        : std::wstring(TR(L"その他", L"More"));
    DrawButton(rcTab2, variantLabel, IconType::None, false, false, isVariantTab, D2D1_COLOR_F{0, 0, 0, 0}, true);

    Part* pActive = m_partManager.GetActivePart();
    std::string keyRoot = pActive ? pActive->keyRoot : "C";
    MusicalMode mode = pActive ? pActive->mode : MusicalMode::Major;

    auto diatonicChords = MusicEngine::GetDiatonicChordsByTab(keyRoot, mode, m_diatonicChordTypeTab);

    for (size_t i = 0; i < 8; ++i) {
        float cy = L.cardY + static_cast<float>(i / 4) * (L.cardH + L.gap);
        D2D1_RECT_F cardRc = GridCellRect(left, innerW, 4, static_cast<int>(i % 4), cy, L.cardH, L.gap);

        if (i < 7 && i < diatonicChords.size()) {
            const auto& chord = diatonicChords[i];
            std::wstring cLabel = ToWString(chord.rootName + chord.qualitySuffix);
            if (!chord.bassName.empty()) cLabel += L"/" + ToWString(chord.bassName);
            DrawCard(cardRc, cLabel, ToWString(chord.degreeRoman), false, false);
        } else if (i == 7) {
            DrawCard(cardRc, L"Rest", L"N.C.", false, false, true);
        }
    }

    m_pRenderTarget->DrawLine(D2D1::Point2F(left, L.sep1Y), D2D1::Point2F(x + width - pad, L.sep1Y), m_pBrushBorderLight, 1.0f);

    // セクション2: コード進行テキスト入力（入力専用。EDIT コントロールは L.editY に配置）
    if (m_darkTheme && m_hwndEdit && IsWindowVisible(m_hwndEdit)) {
        const D2D1_RECT_F frame = D2D1::RectF(L.pad + 0.5f, L.editY + 0.5f, L.pad + L.innerW - 0.5f, L.editY + L.editH - 0.5f);
        m_pRenderTarget->FillRectangle(frame, m_pBrushCardBg);
        m_pRenderTarget->DrawRectangle(frame, m_pBrushBorderLight, 1.0f);
    }
    D2D1_RECT_F rcTitle2 = D2D1::RectF(left, L.textTitleY, x + width - pad, L.textTitleY + 17.0f);
    DrawTextSafe(TR(L"コード進行テキスト入力", L"Chord Progression Input"), m_pFontInspector, rcTitle2, m_pBrushText);

    DrawButton(AppendButtonRect(L, left), TR(L"末尾に追加 (Ctrl+Enter)", L"Append (Ctrl+Enter)"), IconType::None, false, false, true, Theme::AccentAction);
    const D2D1_RECT_F rcRecall = RecallButtonRect(L, left);
    DrawButton(rcRecall, L"", IconType::None);
    DrawTextSafe(TR(L"戻す", L"Recall"), m_pFontButton, rcRecall, m_lastAppliedText.empty() ? m_pBrushTextMuted : m_pBrushText);

    m_pRenderTarget->DrawLine(D2D1::Point2F(left, L.sep2Y), D2D1::Point2F(x + width - pad, L.sep2Y), m_pBrushBorderLight, 1.0f);

    // セクション3: カスタムコードビルダー (クリックで格納・展開可能)
    D2D1_RECT_F rcTitle3 = D2D1::RectF(left, L.builderHeaderY, x + width - pad, L.builderHeaderY + 19.0f);
    DrawSectionHeader(rcTitle3, TR(L"カスタムコードビルダー", L"Custom Chord Builder"), m_accCustomBuilderOpen);

    if (m_accCustomBuilderOpen) {
        // ルート音選択 (6列)
        const char* roots[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        for (int i = 0; i < 12; ++i) {
            float ry = L.rootsY + static_cast<float>(i / 6) * (L.btnH + L.rowGap);
            D2D1_RECT_F btnRc = GridCellRect(left, innerW, 6, i % 6, ry, L.btnH, L.gap);
            PitchClass pc = MusicEngine::NoteToPitch(roots[i]);
            DrawButton(btnRc, ToWString(roots[i]), IconType::None, false, false, pc == m_customRoot);
        }

        // サフィックス選択 (4列)
        const char* suffixes[] = { "", "m", "7", "Maj7", "m7", "m7b5", "dim7", "sus4" };
        const wchar_t* suffixLabels[] = { L"Maj", L"m", L"7", L"Maj7", L"m7", L"m7b5", L"dim7", L"sus4" };
        for (int i = 0; i < 8; ++i) {
            float sy = L.suffixY + static_cast<float>(i / 4) * (L.btnH + L.rowGap);
            D2D1_RECT_F btnRc = GridCellRect(left, innerW, 4, i % 4, sy, L.btnH, L.gap);
            DrawButton(btnRc, suffixLabels[i], IconType::None, false, false, m_customSuffix == suffixes[i]);
        }

        // テンション選択 (6列)
        const int8_t tensVals[] = { 0, 9, -9, 99, 11, 13 };
        const wchar_t* tensLabelsJa[] = { L"なし", L"9", L"b9", L"#9", L"11", L"13" };
        const wchar_t* tensLabelsEn[] = { L"None", L"9", L"b9", L"#9", L"11", L"13" };
        for (int i = 0; i < 6; ++i) {
            D2D1_RECT_F btnRc = GridCellRect(left, innerW, 6, i, L.tensionY, L.btnH, L.gap);
            DrawButton(btnRc, (m_settingLanguage == 1) ? tensLabelsEn[i] : tensLabelsJa[i], IconType::None, false, false, m_customTension == tensVals[i]);
        }

        // オンコードベース (4列)
        const char* bassNotes[] = { "", "C", "D", "E", "F", "G", "A", "B" };
        const wchar_t* bassLabelsJa[] = { L"ベース無", L"/C", L"/D", L"/E", L"/F", L"/G", L"/A", L"/B" };
        const wchar_t* bassLabelsEn[] = { L"No Bass", L"/C", L"/D", L"/E", L"/F", L"/G", L"/A", L"/B" };
        for (int i = 0; i < 8; ++i) {
            float by = L.bassY + static_cast<float>(i / 4) * (L.btnH + L.rowGap);
            D2D1_RECT_F btnRc = GridCellRect(left, innerW, 4, i % 4, by, L.btnH, L.gap);
            PitchClass bpc = (i == 0) ? PitchClass::Unknown : MusicEngine::NoteToPitch(bassNotes[i]);
            DrawButton(btnRc, (m_settingLanguage == 1) ? bassLabelsEn[i] : bassLabelsJa[i], IconType::None, false, false, m_customBass == bpc);
        }

        // プレビュー ＆ 追加ボタン
        std::string previewName = MusicEngine::PitchToNote(m_customRoot) + m_customSuffix;
        if (m_customTension != 0) {
            if (m_customTension == 9) previewName += "(9)";
            else if (m_customTension == -9) previewName += "(b9)";
            else if (m_customTension == 99) previewName += "(#9)";
            else if (m_customTension == 11) previewName += "(11)";
            else if (m_customTension == 13) previewName += "(13)";
        }
        if (m_customBass != PitchClass::Unknown) {
            previewName += "/" + MusicEngine::PitchToNote(m_customBass);
        }

        D2D1_RECT_F rcPreviewCard = D2D1::RectF(left, L.addY, left + 70.0f, L.addY + 26.0f);
        DrawCard(rcPreviewCard, ToWString(previewName), L"", false, false);

        D2D1_RECT_F rcAddBtn = D2D1::RectF(left + 70.0f + L.gap, L.addY, x + width - pad, L.addY + 26.0f);
        DrawButton(rcAddBtn, TR(L"このコードを追加", L"Add This Chord"), IconType::Plus, false, false, true, Theme::AccentAction);
    }

    m_pRenderTarget->PopAxisAlignedClip();

    // 最下部ステータスメッセージ表示 (不透明背景帯＋境界線でボタンとの重複を完全防止)
    D2D1_RECT_F rcStatusBg = D2D1::RectF(x, statusTopY, x + width - 1.0f, y + height);
    m_pRenderTarget->FillRectangle(rcStatusBg, m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x + pad, statusTopY), D2D1::Point2F(x + width - pad, statusTopY), m_pBrushBorderLight, 0.8f);
    D2D1_RECT_F rcStatus = D2D1::RectF(x + pad, statusTopY + 3.0f, x + width - pad, y + height - 2.0f);
    DrawTextSafe(m_statusMessage.empty() ? TR(L"準備完了", L"Ready") : m_statusMessage, m_pFontInspector, rcStatus, m_pBrushTextMuted);
}

// ---------------------------------------------------------------------------
// 4. 中央ペイン描画 (パートタブ・ルーラー・コード・拡大ピアノロール・鍵盤インスペクター統合ドック)
// ---------------------------------------------------------------------------
void AppWindow::RenderCenterPane(float x, float y, float width, float height) {
    D2D1_RECT_F centerClip = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->PushAxisAlignedClip(centerClip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_pRenderTarget->FillRectangle(centerClip, m_pBrushBg);

    // パートタブバー (中央ペイン上部、幅 centerW)
    RenderPartTabs(x, y, width, m_partTabHeight);
    RenderPartBand(x, y + m_partTabHeight, width);
    float contentY = y + m_partTabHeight + kPartBandHeight;

    // 最下部: 鍵盤＋インスペクター統合ドック (鍵盤表示時 68px / 非表示時 28px)
    float curDockH = m_showKeyboard ? m_bottomDockHeight : 28.0f;
    float dockY = y + height - curDockH;
    RenderBottomDock(x, dockY, width, curDockH);

    // スクロールバー
    float scrollY = dockY - m_scrollBarHeight;
    RenderTimelineScrollBar(x, scrollY, width, m_scrollBarHeight);

    // ルーラー背景
    float rulerY = contentY;
    D2D1_RECT_F rulerRc = D2D1::RectF(x, rulerY, x + width, rulerY + m_rulerHeight);
    m_pRenderTarget->FillRectangle(rulerRc, m_pBrushCardBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, rulerY + m_rulerHeight), D2D1::Point2F(x + width, rulerY + m_rulerHeight), m_pBrushBorder, 1.0f);

    // ルーラー上の小節線・小節番号描画
    Part* pActive = m_partManager.GetActivePart();
    std::vector<Bar> bars = m_isMergedView ? m_partManager.GenerateMergedProgression() : (pActive ? pActive->bars : std::vector<Bar>{});
    float barWidth = m_pixelsPerBeat * 4.0f;
    size_t numBars = std::max<size_t>(bars.size() + 16, 64);

    // マーカー（自由位置）: パート表示は「先頭=パート名（淡色）＋自由位置マーカー」、
    // 全体表示は「各パート先頭=パート名＋自由位置マーカー」。tick から x 座標へ直接変換する。
    // ラベルの位置は小節番号の省略判定に使うため、小節線・番号の描画より先に確定する。
    struct RulerLabel { float markX; bool hasLabel; D2D1_RECT_F rc; std::string name; bool implicitName; };
    std::vector<RulerLabel> rulerLabels;
    {
        struct RulerMarker { int tick; std::string name; bool implicitName; };
        std::vector<RulerMarker> rulerMarkers;
        if (m_isMergedView) {
            int acc = 0;
            for (const auto& bar : bars) {
                if (!bar.sectionMarker.empty()) rulerMarkers.push_back({ acc, bar.sectionMarker, false });
                acc += bar.GetTotalTicks();
            }
            for (const auto& m : m_partManager.GenerateMergedMarkers()) rulerMarkers.push_back({ m.tick, m.name, false });
        } else if (pActive) {
            rulerMarkers.push_back({ 0, pActive->name, true });
            for (const auto& m : pActive->markers) rulerMarkers.push_back({ m.tick, m.name, false });
        }
        std::stable_sort(rulerMarkers.begin(), rulerMarkers.end(),
            [](const RulerMarker& a, const RulerMarker& b) { return a.tick < b.tick; });

        auto tickToX = [&](int tick) {
            return x + (static_cast<float>(tick) / static_cast<float>(TICKS_PER_BAR_4_4)) * barWidth - m_timelineScrollX;
        };

        // ラベル文字列の描画幅（DirectWrite 実測）。測れない場合は 0（= 利用可能幅いっぱいで描く）
        auto measureLabel = [&](const std::wstring& text) -> float {
            if (!m_pDWriteFactory || !m_pFontRuler || text.empty()) return 0.0f;
            IDWriteTextLayout* pLayout = nullptr;
            if (FAILED(m_pDWriteFactory->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), m_pFontRuler, 10000.0f, 100.0f, &pLayout)) || !pLayout) return 0.0f;
            DWRITE_TEXT_METRICS metrics{};
            pLayout->GetMetrics(&metrics);
            pLayout->Release();
            return metrics.widthIncludingTrailingWhitespace;
        };

        m_pFontRuler->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (size_t i = 0; i < rulerMarkers.size(); ++i) {
            const auto& rm = rulerMarkers[i];
            float mx = tickToX(rm.tick);
            float nextX = (i + 1 < rulerMarkers.size()) ? tickToX(rulerMarkers[i + 1].tick) : (x + width);
            if (nextX < x || mx > x + width) continue;

            // 小節番号と重ならないよう、小節先頭に近い場合はラベルを小節番号の右へずらす
            float barStartX = x + std::floor(static_cast<float>(rm.tick) / static_cast<float>(TICKS_PER_BAR_4_4)) * barWidth - m_timelineScrollX;
            float labelL = (mx - barStartX < 26.0f) ? (barStartX + 26.0f) : (mx + 3.0f);
            labelL = std::max(x + 2.0f, labelL);
            float labelR = std::min(x + width, nextX - 3.0f);
            if (labelR - labelL < 24.0f) {
                rulerLabels.push_back({ mx, false, D2D1::RectF(0, 0, 0, 0), rm.name, rm.implicitName }); // 線のみ
                continue;
            }

            // 文字の幅だけを占有する（次のマーカーまでの全域を塗らない）
            const float textW = measureLabel(ToWString(rm.name));
            if (textW > 0.0f) labelR = std::min(labelR, labelL + textW + 4.0f);

            rulerLabels.push_back({ mx, true, D2D1::RectF(labelL, rulerY + 2.0f, labelR, rulerY + m_rulerHeight - 10.0f), rm.name, rm.implicitName });
        }
    }

    for (size_t b = 0; b <= numBars; ++b) {
        float bx = x + b * barWidth - m_timelineScrollX;
        if (bx < x - barWidth || bx > x + width) continue;
        if (bx >= x) {
            m_pRenderTarget->DrawLine(D2D1::Point2F(bx, rulerY), D2D1::Point2F(bx, rulerY + m_rulerHeight), m_pBrushBorder, 1.5f);
        }
        if (b < numBars) {
            std::wstring bNum = std::to_wstring(b + 1);
            D2D1_RECT_F bNumRc = D2D1::RectF(std::max(x + 2.0f, bx + 4.0f), rulerY + 2.0f, bx + 40.0f, rulerY + m_rulerHeight);
            // ラベルと水平方向に重なる小節番号だけを省略する（小節線は常に全高で描く）
            const float numRight = std::min(bNumRc.right, bNumRc.left + 8.0f * static_cast<float>(bNum.size()) + 2.0f);
            bool hiddenByLabel = false;
            for (const auto& lb : rulerLabels) {
                if (lb.hasLabel && bNumRc.left < lb.rc.right && numRight > lb.rc.left) { hiddenByLabel = true; break; }
            }
            if (bNumRc.right > bNumRc.left && !hiddenByLabel) {
                DrawTextSafe(bNum, m_pFontRuler, bNumRc, m_pBrushText);
            }

            // 拍（2, 3, 4拍目）のサブ目盛りレーン
            float beatW = barWidth / 4.0f;
            for (int beat = 1; beat < 4; ++beat) {
                float beatX = bx + beat * beatW;
                if (beatX >= x && beatX <= x + width) {
                    m_pRenderTarget->DrawLine(
                        D2D1::Point2F(beatX, rulerY + m_rulerHeight - 6.0f),
                        D2D1::Point2F(beatX, rulerY + m_rulerHeight),
                        m_pBrushBorderLight, 1.0f
                    );
                    if (beatW >= 28.0f) {
                        D2D1_RECT_F beatRc = D2D1::RectF(beatX + 2.0f, rulerY + m_rulerHeight - 12.0f, beatX + 16.0f, rulerY + m_rulerHeight);
                        DrawTextSafe(std::to_wstring(beat + 1), m_pFontRuler, beatRc, m_pBrushTextMuted);
                    }
                }
            }
        }
    }

    // マーカーの線とラベル（位置は上で確定済み。背景は塗らず、小節線を隠さない）
    for (const auto& lb : rulerLabels) {
        if (lb.markX >= x) {
            m_pRenderTarget->DrawLine(D2D1::Point2F(lb.markX, rulerY), D2D1::Point2F(lb.markX, rulerY + m_rulerHeight),
                lb.implicitName ? m_pBrushBorder : m_pBrushAccent, 2.5f);
        }
        if (!lb.hasLabel) continue;
        // 小節番号と区別できるよう、名前の後ろに帯を敷く（マーカーはアクセント色の薄い帯）
        const D2D1_RECT_F band = D2D1::RectF(lb.rc.left - 2.0f, lb.rc.top - 1.0f, lb.rc.right, lb.rc.bottom + 2.0f);
        if (lb.implicitName) {
            m_pRenderTarget->FillRectangle(band, m_pBrushBorderLight);
        } else {
            m_pBrushAccent->SetOpacity(0.22f);
            m_pRenderTarget->FillRectangle(band, m_pBrushAccent);
            m_pBrushAccent->SetOpacity(1.0f);
        }
        m_pRenderTarget->PushAxisAlignedClip(band, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        DrawTextSafe(ToWString(lb.name), m_pFontRuler, lb.rc, m_pBrushText);
        m_pRenderTarget->PopAxisAlignedClip();
    }

    // コードカードレーン (グリッド線はカード背景側に描画し、文字への被りを完全解消)
    float cardY = rulerY + m_rulerHeight;
    float timelineAvailH = std::max(120.0f, scrollY - cardY);
    m_cardTrackHeight = ComputeCardTrackHeight(timelineAvailH, m_cardSplitRatio);
    RenderTimelineCards(x, cardY, width, m_cardTrackHeight);

    // ピアノロール (グリッド線はノートバーおよび左端音名ガイドの背面に描画)
    float prY = cardY + m_cardTrackHeight;
    float prH = scrollY - prY;
    m_prValid = false;
    if (prH > 20.0f) {
        RenderPianoRoll(x, prY, width, prH);

        // 分割バー（ホバー・ドラッグ中は強調。中央のつまみでドラッグ可能と示す）
        const bool splitActive = m_splitHover || (m_dragMode == DragMode::SplitDrag);
        m_pRenderTarget->DrawLine(D2D1::Point2F(x, prY), D2D1::Point2F(x + width, prY), splitActive ? m_pBrushAccent : m_pBrushBorder, splitActive ? 2.0f : 1.0f);
        const float gripX = x + width * 0.5f;
        D2D1_RECT_F gripRc = D2D1::RectF(gripX - 16.0f, prY - 2.5f, gripX + 16.0f, prY + 2.5f);
        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(gripRc, 2.5f, 2.5f), splitActive ? m_pBrushAccent : m_pBrushBorder);
    }

    // ピアノロール側の終端線
    const float songEndX = x + static_cast<float>(bars.size()) * barWidth - m_timelineScrollX;
    if (!bars.empty() && songEndX >= x + kTimelineGutter && songEndX <= x + width) {
        m_pRenderTarget->DrawLine(D2D1::Point2F(songEndX, prY), D2D1::Point2F(songEndX, scrollY), m_pBrushTextMuted, 2.0f);
    }

    // 再生ヘッド
    if (m_playbackTick >= 0.0) {
        float beats = static_cast<float>(m_playbackTick / TICKS_PER_BEAT);
        float playheadX = x + (beats / 4.0f) * barWidth - m_timelineScrollX;
        if (playheadX >= x && playheadX <= x + width) {
            m_pRenderTarget->DrawLine(
                D2D1::Point2F(playheadX, rulerY),
                D2D1::Point2F(playheadX, dockY),
                m_pBrushPlayhead, 2.0f
            );
        }
    }

    m_pRenderTarget->PopAxisAlignedClip();
}

// ---------------------------------------------------------------------------
// パートタブバー描画 (中央ペイン上部にフォルダタブ形式で配置)
// ---------------------------------------------------------------------------
void AppWindow::RenderPartTabs(float x, float y, float width, float height) {
    D2D1_RECT_F tabBarRc = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(tabBarRc, m_pBrushCardBg);
    float bottomY = y + height;
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, bottomY), D2D1::Point2F(x + width, bottomY), m_pBrushBorder, 1.0f);

    auto drawFolderTab = [&](const D2D1_RECT_F& rc, const std::wstring& label, bool isActive, bool showPencil) {
        m_pRenderTarget->FillRectangle(rc, isActive ? m_pBrushBg : m_pBrushCardBg);
        m_pRenderTarget->DrawLine(D2D1::Point2F(rc.left, rc.top), D2D1::Point2F(rc.left, rc.bottom), m_pBrushBorder, 1.0f);
        m_pRenderTarget->DrawLine(D2D1::Point2F(rc.right, rc.top), D2D1::Point2F(rc.right, rc.bottom), m_pBrushBorder, 1.0f);
        if (isActive) {
            m_pRenderTarget->FillRectangle(D2D1::RectF(rc.left, rc.top, rc.right, rc.top + 3.0f), m_pBrushAccent);
            // 下辺境界線を背景色で上書きし、下のタイムライン領域と直結させる
            m_pRenderTarget->DrawLine(D2D1::Point2F(rc.left + 1.0f, bottomY), D2D1::Point2F(rc.right - 1.0f, bottomY), m_pBrushBg, 2.0f);
        } else {
            m_pRenderTarget->DrawLine(D2D1::Point2F(rc.left, rc.top), D2D1::Point2F(rc.right, rc.top), m_pBrushBorder, 1.0f);
        }
        D2D1_RECT_F labelRc = rc;
        if (showPencil) labelRc.right -= kTabPencilWidth;
        m_pRenderTarget->PushAxisAlignedClip(D2D1::RectF(labelRc.left + 2.0f, labelRc.top, labelRc.right - 2.0f, labelRc.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        DrawTextSafe(label, m_pFontTab, labelRc, isActive ? m_pBrushAccentText : m_pBrushTextMuted);
        m_pRenderTarget->PopAxisAlignedClip();

        if (showPencil) { // 名称変更の鉛筆
            const float l = rc.right - 17.0f;
            const float t = (rc.top + rc.bottom) * 0.5f - 5.0f;
            auto line = [&](float x1, float y1, float x2, float y2) {
                m_pRenderTarget->DrawLine(D2D1::Point2F(l + x1, t + y1), D2D1::Point2F(l + x2, t + y2), m_pBrushTextMuted, 1.2f);
            };
            line(0.0f, 10.0f, 1.0f, 7.0f);
            line(1.0f, 7.0f, 8.0f, 0.0f);
            line(8.0f, 0.0f, 10.0f, 2.0f);
            line(10.0f, 2.0f, 3.0f, 9.0f);
            line(3.0f, 9.0f, 0.0f, 10.0f);
            line(1.0f, 7.0f, 3.0f, 9.0f);
        }
    };

    const auto& parts = m_partManager.GetParts();
    int activeIdx = m_partManager.GetActiveIndex();

    // 文字列の描画幅を実測する（DirectWrite）。測れない場合は十分大きい値を返して短縮側へ倒す
    auto measureWidth = [&](const std::wstring& text) -> float {
        if (!m_pDWriteFactory || !m_pFontTab || text.empty()) return text.empty() ? 0.0f : 10000.0f;
        IDWriteTextLayout* pLayout = nullptr;
        HRESULT hr = m_pDWriteFactory->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), m_pFontTab, 10000.0f, 100.0f, &pLayout);
        if (FAILED(hr) || !pLayout) return 10000.0f;
        DWRITE_TEXT_METRICS metrics{};
        pLayout->GetMetrics(&metrics);
        pLayout->Release();
        return metrics.widthIncludingTrailingWhitespace;
    };

    // タブ幅に収まる最も詳しい表記を選ぶ: 「名前 (D min)」→「名前 (Dm)」→「名前」→「名前…」
    auto fitTabLabel = [&](const Part& part, float maxW) -> std::wstring {
        std::wstring name = ToWString(part.name);
        const bool minor = (part.mode == MusicalMode::NaturalMinor || part.mode == MusicalMode::HarmonicMinor ||
                            part.mode == MusicalMode::MelodicMinor);
        std::wstring full = name + L" (" + ToWString(MusicEngine::KeyModeLabel(part.keyRoot, part.mode)) + L")";
        std::wstring compact = name + L" (" + ToWString(part.keyRoot) + (minor ? L"m" : L"") + L")";
        if (measureWidth(full) <= maxW) return full;
        if (measureWidth(compact) <= maxW) return compact;
        if (measureWidth(name) <= maxW) return name;
        // 名前だけでも収まらない場合は、末尾を省略記号に置き換えて収める
        std::wstring cut = name;
        while (!cut.empty() && measureWidth(cut + L"…") > maxW) cut.pop_back();
        return cut.empty() ? std::wstring(L"…") : cut + L"…";
    };

    const PartTabLayout layout = ComputePartTabLayout(x, width, y, height, parts.size(), m_showRightPane);
    const float pTabW = layout.tabW;
    float curX = layout.startX;
    float tabY = y + 3.0f;

    for (size_t i = 0; i < parts.size(); ++i) {
        bool isActive = (!m_isMergedView && static_cast<int>(i) == activeIdx);
        const bool showPencil = isActive && pTabW >= kTabPencilMinWidth;
        std::wstring pName = fitTabLabel(parts[i], pTabW - 12.0f - (showPencil ? kTabPencilWidth : 0.0f));
        D2D1_RECT_F rcPart = D2D1::RectF(curX, tabY, curX + pTabW, bottomY);
        drawFolderTab(rcPart, pName, isActive, showPencil);
        if (showPencil) {
            AddTip(D2D1::RectF(rcPart.right - kTabPencilWidth, rcPart.top, rcPart.right, rcPart.bottom),
                   TR(L"パート名を変更", L"Rename the part"));
        }
        curX += pTabW + 3.0f;
    }

    DrawButton(layout.add, layout.compact ? L"" : TR(L"パート", L"Part"), IconType::Plus);
    AddTip(layout.add, TR(L"新しいパートを追加", L"Add a part"));

    // 全パート結合 (結合した内容を新しいパートへ複製する)。暗色の塗りは白文字が読める暖色にする
    DrawButton(layout.merge, layout.compact ? L"" : TR(L"結合（複製）", L"Merge (copy)"), IconType::Merge, false, false, true,
               m_darkTheme ? Theme::AccentWarm : Theme::IconMaterial);
    AddTip(layout.merge, TR(L"全パートをつないだ複製を作る（元のパートとは連動しない）", L"Make a joined copy of all parts (not linked to them)"));

    // 全パートを順に聴く（結合も複製もしない）
    DrawButton(layout.playAll, layout.compact ? L"" : TR(L"通し再生", L"Play all"), IconType::Play, false, false, m_playAll, Theme::AccentAction);
    AddTip(layout.playAll, TR(L"先頭のパートから順に再生する", L"Play every part in order"));

    // 右ペインを閉じているときは右端に開くボタンを出す
    if (!m_showRightPane) {
        DrawButton(layout.expand, TR(L"« 音と提案", L"« Sound/Ideas"), IconType::None, false, false, true, Theme::AccentAction);
    }
}

// ---------------------------------------------------------------------------
// タイムラインコードカード描画 (グリッド線を背景に描画し、カードを前面に不透明描画)
// ---------------------------------------------------------------------------
void AppWindow::RenderTimelineCards(float x, float y, float width, float height) {
    D2D1_RECT_F bgRc = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(bgRc, m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, y + height), D2D1::Point2F(x + width, y + height), m_pBrushBorder, 1.0f);

    Part* pActive = m_partManager.GetActivePart();
    std::vector<Bar> bars = m_isMergedView ? m_partManager.GenerateMergedProgression() : (pActive ? pActive->bars : std::vector<Bar>{});
    float barWidth = m_pixelsPerBeat * 4.0f;
    size_t numBars = std::max<size_t>(bars.size() + 16, 64);
    const int gridDivisions = VisibleGridDivisions(std::clamp(TICKS_PER_BAR_4_4 / std::max(120, m_timelineGridTicks), 1, 16), barWidth);

    // 1. 背景グリッド線 (カードの下層に描画するため、コード文字の上に線が被らない)
    for (size_t b = 0; b <= numBars; ++b) {
        float bx = x + b * barWidth - m_timelineScrollX;
        if (bx < x - barWidth || bx > x + width) continue;
        if (bx >= x) {
            m_pRenderTarget->DrawLine(D2D1::Point2F(bx, y), D2D1::Point2F(bx, y + height), m_pBrushBorder, 1.5f);
        }
        if (b < numBars) {
            for (int div = 1; div < gridDivisions; ++div) {
                float subX = bx + (static_cast<float>(div) / gridDivisions) * barWidth;
                if (subX >= x && subX <= x + width) {
                    bool isQuarterBeat = ((div * 4) % gridDivisions == 0);
                    m_pRenderTarget->DrawLine(
                        D2D1::Point2F(subX, y),
                        D2D1::Point2F(subX, y + height),
                        isQuarterBeat ? m_pBrushBorder : m_pBrushBorderLight,
                        isQuarterBeat ? 0.75f : 0.40f
                    );
                }
            }
        }
    }

    // 2. コードカード本体 (不透明塗りつぶしによりカード内部のテキスト視認性を完全保護)
    float cardH = height - 10.0f;
    float cardY = y + 5.0f;

    for (size_t b = 0; b < bars.size(); ++b) {
        const auto& bar = bars[b];
        float bx = x + b * barWidth - m_timelineScrollX;
        int barTicks = bar.GetTotalTicks();
        if (barTicks <= 0) barTicks = TICKS_PER_BAR_4_4;

        float chordOffsetTicks = 0.0f;
        const int multiBarStart = m_multiSelTicks.empty() ? 0 : TimelineEdit::BarStartTick(bars, static_cast<int>(b));

        for (size_t ci = 0; ci < bar.chords.size(); ++ci) {
            const auto& chord = bar.chords[ci];
            int cTicks = chord.durationTicks > 0 ? chord.durationTicks : (chord.durationBeats * TICKS_PER_BEAT);

            float cx = bx + (chordOffsetTicks / barTicks) * barWidth;
            float cw = (static_cast<float>(cTicks) / barTicks) * barWidth;
            int chordStartTick = multiBarStart + static_cast<int>(chordOffsetTicks);
            chordOffsetTicks += cTicks;

            if (cx + cw < x || cx > x + width) continue;

            D2D1_RECT_F cardRc = D2D1::RectF(cx + 2.0f, cardY, cx + cw - 2.0f, cardY + cardH);

            bool isSel = (static_cast<int>(b) == m_selectedBarIndex && static_cast<int>(ci) == m_selectedChordIndex);
            if (!m_isMergedView && !m_multiSelTicks.empty()) {
                // 複数選択中は選択集合に含まれるカードだけを強調する（主選択が外れていれば強調しない）
                isSel = std::find(m_multiSelTicks.begin(), m_multiSelTicks.end(), chordStartTick) != m_multiSelTicks.end();
            }
            if (chord.isRest) {
                // 休符・空白区間はカードを描画せず、背景グリッドを透過させてDAWライクな空白を表現
                if (isSel) {
                    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(cardRc, 6.0f, 6.0f);
                    m_pRenderTarget->DrawRoundedRectangle(rr, m_pBrushAccent, 1.5f);
                }
                continue;
            }

            // ルート音を解釈できないコードは入力した文字のまま表示し、警告枠を付ける（音は出ない）
            const bool isUnknown = chord.rootPitch == PitchClass::Unknown;
            std::wstring cName = ToWString(isUnknown ? chord.rawText : chord.rootName + chord.qualitySuffix);
            if (!isUnknown && !chord.bassName.empty()) cName += L"/" + ToWString(chord.bassName);

            std::wstring degree = ToWString(chord.degreeRoman);
            if (chord.octaveOffset != 0) {
                degree += (chord.octaveOffset > 0) ? L" +" : L" ";
                degree += std::to_wstring(chord.octaveOffset);
                degree += L"oct";
            }

            // × は誤って押さないよう、選択中かマウスが乗っているカードだけに出す
            const bool showClose = cardRc.right - cardRc.left >= kCardCloseMinWidth &&
                                   (isSel || PtInRectF(cardRc, m_hoverX, m_hoverY));
            DrawCard(cardRc, cName, degree, false, isSel, false, true, false, showClose);
            if (showClose && !m_isMergedView) {
                AddTip(D2D1::RectF(cardRc.right - 16.0f, cardRc.top + 2.0f, cardRc.right - 2.0f, cardRc.top + 16.0f),
                       TR(L"このコードを削除", L"Delete this chord"));
            }
            if (isUnknown) {
                m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(cardRc, 6.0f, 6.0f), m_pBrushStopText, 2.0f);
                DrawTextInBox(TR(L"読めません", L"Unreadable"), m_pFontCardDegree,
                              D2D1::RectF(cardRc.left, cardRc.bottom - 18.0f, cardRc.right, cardRc.bottom - 2.0f), m_pBrushStopText, 2.0f);
            }
        }
    }

    // 進行の終わり
    const float endX = x + static_cast<float>(bars.size()) * barWidth - m_timelineScrollX;
    if (!bars.empty() && endX >= x + kTimelineGutter && endX <= x + width) {
        m_pRenderTarget->DrawLine(D2D1::Point2F(endX, y), D2D1::Point2F(endX, y + height), m_pBrushTextMuted, 2.0f);
        DrawTextSafe(TR(L"ここで終わり", L"End"), m_pFontRuler,
                     D2D1::RectF(endX + 5.0f, y + 6.0f, endX + 90.0f, y + 22.0f), m_pBrushTextMuted);
    }

    // コードがまだ無いパートには入力方法を出す（描くだけで、クリックやドロップは妨げない）
    bool hasChord = false;
    for (const auto& bar : bars) {
        for (const auto& chord : bar.chords) {
            if (!chord.isRest) { hasChord = true; break; }
        }
        if (hasChord) break;
    }
    if (!hasChord && !m_isMergedView) {
        const float boxW = std::min(540.0f, width - 24.0f);
        const float boxH = std::min(44.0f, cardH);
        const D2D1_RECT_F box = D2D1::RectF(x + 12.0f, cardY + (cardH - boxH) * 0.5f, x + 12.0f + boxW, cardY + (cardH + boxH) * 0.5f);
        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(box, 6.0f, 6.0f), m_pBrushCardBg);
        m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(box, 6.0f, 6.0f), m_pBrushBorderLight, 1.0f);
        m_pRenderTarget->PushAxisAlignedClip(box, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        DrawTextSafe(TR(L"左のテキスト欄に入力して Ctrl+Enter、または\n左のコードをクリックかドラッグすると追加できます。",
                        L"Type in the box on the left and press Ctrl+Enter,\nor click or drag a chord from the left."),
                     m_pFontInspector, D2D1::RectF(box.left + 10.0f, box.top + 5.0f, box.right - 10.0f, box.bottom - 3.0f), m_pBrushTextMuted);
        m_pRenderTarget->PopAxisAlignedClip();
    }
}

// ---------------------------------------------------------------------------
// ピアノロール描画 (グリッド線をノートバー背面に配置し、ノート音名・左端ガイドへの被りを解消)
// ---------------------------------------------------------------------------
void AppWindow::RenderPianoRoll(float x, float y, float width, float height) {
    D2D1_RECT_F prRc = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(prRc, m_pBrushCardBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x + width, y), m_pBrushBorder, 1.0f);

    Part* pActive = m_partManager.GetActivePart();
    std::vector<Bar> bars = m_isMergedView ? m_partManager.GenerateMergedProgression() : (pActive ? pActive->bars : std::vector<Bar>{});
    std::string keyRoot = pActive ? pActive->keyRoot : "C";
    MusicalMode mode = pActive ? pActive->mode : MusicalMode::Major;

    float barWidth = m_pixelsPerBeat * 4.0f;
    float guideW = kTimelineGutter;

    // 現在のコード群の構成音レンジを計測し、無駄な上下音域を削って1行高を最大化する
    int actualMin = 127;
    int actualMax = 0;
    for (const auto& bar : bars) {
        for (const auto& chord : bar.chords) {
            if (!chord.isRest && chord.rootPitch != PitchClass::Unknown) {
                auto notes = MusicEngine::GetChordMidiNotes(chord, m_baseOctave, m_selectedVoicing, chord.inversion, m_bassOctaveMode);
                for (int n : notes) {
                    actualMin = std::min(actualMin, n);
                    actualMax = std::max(actualMax, n);
                }
            }
        }
    }

    int minMidi = 55; // G3
    int maxMidi = 72; // C5
    if (actualMin <= actualMax) {
        minMidi = actualMin - 1;
        maxMidi = actualMax + 1;
        int span = maxMidi - minMidi + 1;
        if (span < 15) {
            int padLow = (15 - span) / 2;
            int padHigh = 15 - span - padLow;
            minMidi -= padLow;
            maxMidi += padHigh;
        } else if (span > 22) {
            minMidi = actualMax - 21;
        }
    }
    if (m_dragMode == DragMode::PianoNoteDrag) {
        minMidi = m_prDragMin;
        maxMidi = m_prDragMax;
    } else {
        // 縦ズーム: 表示行数を倍率で絞り、縦スクロール量の分だけ表示窓をずらす
        const PianoRollWindow win = ComputePianoRollWindow(minMidi, maxMidi, m_prZoomV, m_prScrollRows);
        minMidi = win.minMidi;
        maxMidi = win.maxMidi;
        m_prScrollRows = win.scrollRows; // 範囲外のスクロール量は丸めて保持する
    }
    float noteRowH = height / static_cast<float>(maxMidi - minMidi + 1);

    // ドラッグ操作用にレイアウトを保持する
    m_prRect = prRc;
    m_prMinMidi = minMidi;
    m_prNoteRowH = noteRowH;
    m_prValid = true;

    // 1. 水平の黒鍵/白鍵背景帯
    for (int p = minMidi; p <= maxMidi; ++p) {
        float py = y + height - (p - minMidi + 1) * noteRowH;
        int noteInOctave = p % 12;
        bool isBlackKey = (noteInOctave == 1 || noteInOctave == 3 || noteInOctave == 6 || noteInOctave == 8 || noteInOctave == 10);
        if (isBlackKey) {
            m_pRenderTarget->FillRectangle(D2D1::RectF(x + guideW, py, x + width, py + noteRowH), m_pBrushBorderLight);
        }
        if (noteInOctave == 0) {
            m_pRenderTarget->DrawLine(D2D1::Point2F(x + guideW, py + noteRowH), D2D1::Point2F(x + width, py + noteRowH), m_pBrushBorder, 0.8f);
        }
    }

    // 2. 垂直グリッド線 (ノートバーの背面に描画し、左端ガイド列 x+guideW より右側のみに制限)
    size_t numBars = std::max<size_t>(bars.size() + 16, 64);
    const int gridDivisions = VisibleGridDivisions(std::clamp(TICKS_PER_BAR_4_4 / std::max(120, m_timelineGridTicks), 1, 16), barWidth);
    for (size_t b = 0; b <= numBars; ++b) {
        float bx = x + b * barWidth - m_timelineScrollX;
        if (bx < x - barWidth || bx > x + width) continue;

        if (bx >= x + guideW) {
            m_pRenderTarget->DrawLine(D2D1::Point2F(bx, y), D2D1::Point2F(bx, y + height), m_pBrushBorder, 1.4f);
        }

        if (b < numBars) {
            for (int div = 1; div < gridDivisions; ++div) {
                float subX = bx + (static_cast<float>(div) / gridDivisions) * barWidth;
                if (subX >= x + guideW && subX <= x + width) {
                    bool isQuarterBeat = ((div * 4) % gridDivisions == 0);
                    m_pRenderTarget->DrawLine(
                        D2D1::Point2F(subX, y),
                        D2D1::Point2F(subX, y + height),
                        isQuarterBeat ? m_pBrushBorder : m_pBrushBorderLight,
                        isQuarterBeat ? 0.75f : 0.40f
                    );
                }
            }
        }
    }

    if (m_pFontCardDegree) {
        m_pFontCardDegree->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // 3. ノートバー ＆ 音名ラベル (グリッド線の前面に描画)
    for (size_t b = 0; b < bars.size(); ++b) {
        const auto& bar = bars[b];
        float bx = x + b * barWidth - m_timelineScrollX;
        int barTicks = bar.GetTotalTicks();
        if (barTicks <= 0) barTicks = TICKS_PER_BAR_4_4;

        float offsetTicks = 0.0f;

        for (size_t chordIdx = 0; chordIdx < bar.chords.size(); ++chordIdx) {
            const auto& chord = bar.chords[chordIdx];
            int cTicks = chord.durationTicks > 0 ? chord.durationTicks : (chord.durationBeats * TICKS_PER_BEAT);
            float cx = bx + (offsetTicks / barTicks) * barWidth;
            float cw = (static_cast<float>(cTicks) / barTicks) * barWidth;
            offsetTicks += cTicks;

            if (cx + cw < x + guideW || cx > x + width) continue;

            // クリックでフォーカスされたノート（選択中コードの該当音名）を強調する
            const bool noteFocusChord = !m_isMergedView && m_selNotePc >= 0 &&
                static_cast<int>(b) == m_selectedBarIndex && static_cast<int>(chordIdx) == m_selectedChordIndex;

            if (!chord.isRest && chord.rootPitch != PitchClass::Unknown) {
                auto notes = MusicEngine::GetChordMidiNotes(chord, m_baseOctave, m_selectedVoicing, chord.inversion, m_bassOctaveMode);
                for (int n : notes) {
                    if (n >= minMidi && n <= maxMidi) {
                        float ny = y + height - (n - minMidi + 1) * noteRowH;
                        D2D1_RECT_F noteRc = D2D1::RectF(std::max(x + guideW + 1.0f, cx + 1.5f), ny + 0.5f, cx + cw - 1.5f, ny + noteRowH - 0.5f);
                        if (noteRc.right > noteRc.left) {
                            m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(noteRc, 2.5f, 2.5f), m_pBrushPianoRollNote);
                            if (noteFocusChord && ((n % 12) + 12) % 12 == m_selNotePc) {
                                m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(noteRc, 2.5f, 2.5f), m_pBrushText, 2.0f);
                            }

                            if ((noteRc.right - noteRc.left) >= 22.0f && noteRowH >= 9.0f) {
                                m_pRenderTarget->PushAxisAlignedClip(noteRc, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                                std::string nName = MusicEngine::PitchToNoteForKey(static_cast<PitchClass>(n % 12), keyRoot, mode) + std::to_string(n / 12 - 1);
                                D2D1_RECT_F lblRc = D2D1::RectF(noteRc.left + 4.0f, ny - 2.0f, noteRc.right - 2.0f, ny + noteRowH + 2.0f);
                                DrawTextSafe(ToWString(nName), m_pFontCardDegree, lblRc, m_pBrushOnAccent);
                                m_pRenderTarget->PopAxisAlignedClip();
                            }
                        }
                    }
                }
            }
        }
    }

    // 4. 左端の音程ガイド列 (最前面に不透明描画し、スクロール時の重なりを完全防止)
    m_pRenderTarget->FillRectangle(D2D1::RectF(x, y, x + guideW, y + height), m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x + guideW, y), D2D1::Point2F(x + guideW, y + height), m_pBrushBorderLight, 1.0f);
    for (int p = minMidi; p <= maxMidi; ++p) {
        int noteInOctave = p % 12;
        if (noteInOctave == 0 || noteInOctave == 5 || noteInOctave == 7) {
            float py = y + height - (p - minMidi + 1) * noteRowH;
            const wchar_t* nChar = (noteInOctave == 0) ? L"C" : ((noteInOctave == 5) ? L"F" : L"G");
            std::wstring octLbl = std::wstring(nChar) + std::to_wstring(p / 12 - 1);
            D2D1_RECT_F gRc = D2D1::RectF(x + 3.0f, py - 2.0f, x + guideW - 1.0f, py + noteRowH + 2.0f);
            DrawTextSafe(octLbl, m_pFontCardDegree, gRc, noteInOctave == 0 ? m_pBrushText : m_pBrushTextMuted);
        }
    }

    if (m_pFontCardDegree) {
        m_pFontCardDegree->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

// ---------------------------------------------------------------------------
// 鍵盤 ＆ インスペクター統合ドック (鍵盤表示切替対応)
// ---------------------------------------------------------------------------
void AppWindow::RenderBottomDock(float x, float y, float width, float height) {
    D2D1_RECT_F dockRc = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(dockRc, m_pBrushCardBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x + width, y), m_pBrushBorder, 1.0f);

    Part* pActive = m_partManager.GetActivePart();
    std::vector<Bar> dockBars = m_isMergedView ? m_partManager.GenerateMergedProgression() : (pActive ? pActive->bars : std::vector<Bar>{});

    float inspX = x + 12.0f;

    if (m_showKeyboard) {
        // 左側: コンパクト鍵盤プレビュー (幅は最大 360px)
        float kbWidth = DockKeyboardWidth(width);
        float kbX = x + 12.0f;
        float kbY = y + 6.0f;
        float kbH = height - 12.0f;

        std::vector<int> activeNotes;
        if (m_selectedBarIndex >= 0 && m_selectedBarIndex < static_cast<int>(dockBars.size())) {
            const auto& bar = dockBars[m_selectedBarIndex];
            if (m_selectedChordIndex >= 0 && m_selectedChordIndex < static_cast<int>(bar.chords.size())) {
                const auto& selChord = bar.chords[m_selectedChordIndex];
                activeNotes = MusicEngine::GetChordMidiNotes(selChord, m_baseOctave, m_selectedVoicing, selChord.inversion, m_bassOctaveMode);
            }
        }

        int startNote = 48; // C3
        int numWhiteKeys = 21;
        float whiteKeyW = (kbWidth - 24.0f) / numWhiteKeys;
        float whiteKeyH = kbH;

        int curWhite = 0;
        for (int n = startNote; curWhite < numWhiteKeys; ++n) {
            int ni = n % 12;
            bool isBlack = (ni == 1 || ni == 3 || ni == 6 || ni == 8 || ni == 10);
            if (!isBlack) {
                float wx = kbX + curWhite * whiteKeyW;
                D2D1_RECT_F wRc = D2D1::RectF(wx, kbY, wx + whiteKeyW - 1.0f, kbY + whiteKeyH);
                bool isHighlighted = (std::find(activeNotes.begin(), activeNotes.end(), n) != activeNotes.end());
                m_pRenderTarget->FillRectangle(wRc, isHighlighted ? m_pBrushAccent : m_pBrushWhiteKey);
                m_pRenderTarget->DrawRectangle(wRc, m_pBrushBorder, 1.0f);
                curWhite++;
            }
        }

        curWhite = 0;
        float blackKeyW = whiteKeyW * 0.65f;
        float blackKeyH = whiteKeyH * 0.60f;

        for (int n = startNote; curWhite < numWhiteKeys; ++n) {
            int ni = n % 12;
            bool isBlack = (ni == 1 || ni == 3 || ni == 6 || ni == 8 || ni == 10);
            if (isBlack) {
                float bx = kbX + curWhite * whiteKeyW - blackKeyW * 0.5f;
                D2D1_RECT_F bRc = D2D1::RectF(bx, kbY, bx + blackKeyW, kbY + blackKeyH);
                bool isHighlighted = (std::find(activeNotes.begin(), activeNotes.end(), n) != activeNotes.end());
                m_pRenderTarget->FillRectangle(bRc, isHighlighted ? m_pBrushAccent : m_pBrushBlackKey);
                m_pRenderTarget->DrawRectangle(bRc, m_pBrushBorder, 1.0f);
            } else {
                curWhite++;
            }
        }

        float sepX = kbX + kbWidth;
        m_pRenderTarget->DrawLine(D2D1::Point2F(sepX, y + 8.0f), D2D1::Point2F(sepX, y + height - 8.0f), m_pBrushBorderLight, 1.0f);
        inspX = sepX + 16.0f;
    }

    // インスペクター情報
    std::wstring mainChordText = TR(L"コード: 選択なし", L"Chord: None");
    std::wstring detailsText = L"";

    if (m_selectedBarIndex >= 0 && m_selectedBarIndex < static_cast<int>(dockBars.size())) {
        const auto& bar = dockBars[m_selectedBarIndex];
        if (m_selectedChordIndex >= 0 && m_selectedChordIndex < static_cast<int>(bar.chords.size())) {
            const auto& chord = bar.chords[m_selectedChordIndex];
            mainChordText = std::wstring(TR(L"コード: ", L"Chord: ")) + ToWString(chord.rootName + chord.qualitySuffix);
            if (!chord.bassName.empty()) mainChordText += L"/" + ToWString(chord.bassName);
            if (!chord.degreeRoman.empty()) mainChordText += L" (" + ToWString(chord.degreeRoman) + L")";

            if (m_settingLanguage == 1) {
                detailsText = L"Length: " + std::to_wstring(chord.durationBeats) + (chord.durationBeats == 1 ? L" beat" : L" beats");
            } else {
                detailsText = L"長さ: " + std::to_wstring(chord.durationBeats) + L"拍";
            }

            auto notes = MusicEngine::GetChordMidiNotes(chord, m_baseOctave, m_selectedVoicing, chord.inversion, m_bassOctaveMode);
            if (!notes.empty()) {
                detailsText += TR(L" | 構成音: ", L" | Notes: ");
                for (size_t ni = 0; ni < notes.size(); ++ni) {
                    detailsText += ToWString(MusicEngine::PitchToNote(static_cast<PitchClass>(notes[ni] % 12)));
                    detailsText += std::to_wstring(notes[ni] / 12 - 1) + L" ";
                }
            }
        }
    }

    const DockControlRects dock = ComputeDockControls(x, y, width, height, m_showKeyboard);
    const float rightControlsW = m_showKeyboard ? 144.0f : 240.0f;
    if (m_showKeyboard) {
        D2D1_RECT_F rcMainText = D2D1::RectF(inspX, y + 10.0f, x + width - rightControlsW, y + 32.0f);
        DrawTextEllipsis(mainChordText, m_pFontInspector, rcMainText, m_pBrushText, 0.0f);

        // 2段目の右側は「先頭」「全体」だけなので、その手前まで使う
        D2D1_RECT_F rcDetails = D2D1::RectF(inspX, y + 34.0f, x + width - 108.0f, y + 60.0f);
        DrawTextEllipsis(detailsText, m_pFontInspector, rcDetails, m_pBrushTextMuted, 0.0f);
    } else {
        std::wstring combined = mainChordText + (detailsText.empty() ? L"" : (L"   |   " + detailsText));
        D2D1_RECT_F rcSingle = D2D1::RectF(inspX, y + 5.0f, x + width - rightControlsW, y + height - 3.0f);
        DrawTextEllipsis(combined, m_pFontInspector, rcSingle, m_pBrushText, 0.0f);
    }

    // 鍵盤切替・横幅・表示位置の操作
    DrawButton(dock.keyboard, L"", IconType::Keyboard, false, false, m_showKeyboard);
    DrawTextSafe(TR(L"横幅", L"Zoom"), m_pFontButton, dock.zoomLabel, m_pBrushTextMuted);
    DrawButton(dock.minus, L"-", IconType::None);
    DrawButton(dock.plus, L"+", IconType::None);
    DrawButton(dock.home, TR(L"先頭", L"Top"), IconType::None);
    DrawButton(dock.fit, TR(L"全体", L"Fit"), IconType::None);
    AddTip(dock.home, TR(L"先頭へ戻る", L"Go to the beginning"));
    AddTip(dock.fit, TR(L"全体が入る横幅にする", L"Fit everything in view"));
    AddTip(dock.keyboard, TR(L"鍵盤の表示を切り替える", L"Show or hide the keyboard"));
    AddTip(dock.minus, TR(L"タイムラインの横幅を縮める", L"Narrow the timeline"));
    AddTip(dock.plus, TR(L"タイムラインの横幅を広げる", L"Widen the timeline"));
}

// ---------------------------------------------------------------------------
// タイムラインスクロールバー描画
// ---------------------------------------------------------------------------
void AppWindow::RenderTimelineScrollBar(float x, float y, float width, float height) {
    D2D1_RECT_F sbRc = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(sbRc, m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x + width, y), m_pBrushBorder, 1.0f);

    Part* pActive = m_partManager.GetActivePart();
    size_t actualBars = m_isMergedView ? m_partManager.GenerateMergedProgression().size() : (pActive ? pActive->bars.size() : 0);
    size_t numBars = std::max<size_t>(actualBars + 16, 64);

    float totalContentWidth = numBars * (m_pixelsPerBeat * 4.0f);
    float viewWidth = width;

    if (totalContentWidth <= viewWidth) return;

    float thumbWidth = std::max(30.0f, (viewWidth / totalContentWidth) * width);
    float maxScroll = totalContentWidth - viewWidth;
    float scrollRatio = std::clamp((m_timelineScrollX + kTimelineGutter) / (maxScroll + kTimelineGutter), 0.0f, 1.0f);
    float thumbX = x + scrollRatio * (width - thumbWidth);

    D2D1_ROUNDED_RECT thumbRc = D2D1::RoundedRect(D2D1::RectF(thumbX, y + 2.0f, thumbX + thumbWidth, y + height - 2.0f), 3.0f, 3.0f);
    m_pRenderTarget->FillRoundedRectangle(thumbRc, m_pBrushBorder);
}

// ---------------------------------------------------------------------------
// 5. 右ペイン描画 (音楽理論・提案パレット)
// ---------------------------------------------------------------------------
void AppWindow::RenderRightPane(float x, float y, float width, float height) {
    D2D1_RECT_F paneRect = D2D1::RectF(x, y, x + width, y + height);
    m_pRenderTarget->FillRectangle(paneRect, m_pBrushBg);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(x, y + height), m_pBrushBorder, 1.0f);

    RenderInspector(x, y, width);

    const RightTabsLayout tabs = ComputeRightTabs(x, y, width);
    m_pRenderTarget->DrawLine(D2D1::Point2F(x + 12.0f, tabs.ideas.top - 3.0f), D2D1::Point2F(x + width - 12.0f, tabs.ideas.top - 3.0f), m_pBrushBorder, 1.0f);
    DrawButton(tabs.ideas, TR(L"提案", L"Ideas"), IconType::None, false, false, m_rightTab == 0, Theme::AccentAction);
    DrawButton(tabs.sound, TR(L"音と入力", L"Sound/Input"), IconType::None, false, false, m_rightTab == 1, Theme::AccentAction);

    if (m_rightTab == 1) {
        RenderSoundPanel(x, width, tabs.contentTop);
        return;
    }

    const bool use7th = MusicEngine::IsSeventhDiatonicTab(m_diatonicChordTypeTab);
    DrawButton(tabs.triad, TR(L"3和音", L"Triad"), IconType::None, false, false, !use7th);
    DrawButton(tabs.seventh, L"7th", IconType::None, false, false, use7th);

    const float paneBottom = y + height - 4.0f;
    const bool open[4] = { m_accSuggestionsOpen, m_accBorrowOpen, m_accSecondaryOpen, m_accTemplatesOpen };
    const IdeaLayout L = ComputeScrolledIdeas(x, width, tabs.contentTop, paneBottom, open, m_ideaScroll);

    m_pRenderTarget->PushAxisAlignedClip(D2D1::RectF(x, tabs.contentTop, x + width, paneBottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // 1. 次のコード候補
    DrawSectionHeader(L.head[0], TR(L"次のコード候補", L"Next Chord Suggestions"), m_accSuggestionsOpen);
    if (m_accSuggestionsOpen) {
        const auto suggestions = BuildSuggestionList(use7th);
        for (size_t i = 0; i < std::min<size_t>(suggestions.size(), 4); ++i) {
            const auto& chord = suggestions[i];
            DrawCard(L.suggestion[i], ToWString(chord.rootName + chord.qualitySuffix), ToWString(chord.degreeRoman), false, false);
        }
    }

    // 2. 借用コード
    DrawSectionHeader(L.head[1], TR(L"借用コード (エモ・転調感)", L"Borrowed Chords (Modal)"), m_accBorrowOpen);
    if (m_accBorrowOpen) {
        const auto borrowChords = BuildBorrowedList(use7th);
        for (size_t i = 0; i < std::min<size_t>(borrowChords.size(), 6); ++i) {
            const auto& chord = borrowChords[i];
            DrawCard(L.borrowed[i], ToWString(chord.rootName + chord.qualitySuffix), ToWString(chord.degreeRoman), false, false);
        }
    }

    // 3. 繋ぎコード
    DrawSectionHeader(L.head[2], TR(L"繋ぎコード (セカンダリー)", L"Secondary Dominants"), m_accSecondaryOpen);
    if (m_accSecondaryOpen) {
        const auto secChords = BuildSecondaryList();
        for (size_t i = 0; i < std::min<size_t>(secChords.size(), 5); ++i) {
            const auto& chord = secChords[i];
            DrawCard(L.secondary[i], ToWString(chord.rootName + chord.qualitySuffix), ToWString(chord.degreeRoman), false, false);
        }
    }

    // 4. 定番テンプレート
    DrawSectionHeader(L.head[3], TR(L"定番テンプレート", L"Quick Templates"), m_accTemplatesOpen);
    if (m_accTemplatesOpen) {
        const auto& templates = MusicEngine::GetAllGenreTemplates();
        for (size_t i = 0; i < std::min<size_t>(templates.size(), 6); ++i) {
            const D2D1_RECT_F tplRc = L.templates[i];
            // 行のクリックは試聴、「挿入」で末尾に追加
            const D2D1_RECT_F insertRc = TemplateInsertRect(tplRc);
            DrawButton(tplRc, L"", IconType::None);
            DrawTextInBox(GetLocalizedTemplateName(templates[i], m_settingLanguage == 1), m_pFontButton,
                          D2D1::RectF(tplRc.left, tplRc.top, insertRc.left - 2.0f, tplRc.bottom), m_pBrushText, 4.0f);
            DrawButton(insertRc, TR(L"挿入", L"Add"), IconType::None);
        }
    }
    m_pRenderTarget->PopAxisAlignedClip();

    // 続きがあるときのスクロール位置
    if (L.maxScroll > 0.0f) {
        const float viewH = paneBottom - tabs.contentTop;
        const float thumbH = std::max(20.0f, viewH * viewH / (viewH + L.maxScroll));
        const float thumbY = tabs.contentTop + (viewH - thumbH) * (m_ideaScroll / L.maxScroll);
        m_pRenderTarget->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x + width - 6.0f, thumbY, x + width - 2.0f, thumbY + thumbH), 2.0f, 2.0f), m_pBrushBorder);
    }
}

void AppWindow::RenderInspector(float left, float top, float paneW) {
    const InspectorLayout L = ComputeInspector(left, top, paneW);
    const ChordToken* chord = InspectorChord();
    const bool hasChord = chord != nullptr;
    const bool sounding = hasChord && !chord->isRest;
    const bool pitched = sounding && chord->rootPitch != PitchClass::Unknown;

    std::wstring title;
    if (hasChord) {
        title = ToWString(pitched ? chord->rootName + chord->qualitySuffix : chord->rawText);
        if (pitched && !chord->bassName.empty()) title += L"/" + ToWString(chord->bassName);
        if (!chord->degreeRoman.empty()) title += L" (" + ToWString(chord->degreeRoman) + L")";
        if (chord->isRest) title = TR(L"休符", L"Rest");
        if (m_multiSelTicks.size() > 1) title += TR(L" ほか", L" +") + std::to_wstring(m_multiSelTicks.size() - 1) + TR(L"件", L"");
    } else {
        title = m_isMergedView ? TR(L"全体表示中は編集できません", L"Not editable in merged view")
                               : TR(L"カードを選ぶと編集できます", L"Select a card to edit it");
    }
    DrawTextEllipsis(title, hasChord ? m_pFontCardTitle : m_pFontInspector, L.title, hasChord ? m_pBrushText : m_pBrushTextMuted, 0.0f);
    DrawButton(L.close, TR(L"閉じる", L"Close"), IconType::None);
    AddTip(L.close, TR(L"右の欄を閉じる", L"Close the right pane"));

    auto button = [&](const D2D1_RECT_F& rc, const std::wstring& label, bool enabled, bool active) {
        if (enabled) {
            DrawButton(rc, label, IconType::None, false, false, active);
            return;
        }
        m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(rc, 4.0f, 4.0f), m_pBrushBorderLight, 1.0f);
        DrawTextSafe(label, m_pFontButton, rc, m_pBrushTextMuted);
    };
    auto label = [&](const D2D1_RECT_F& rc, const wchar_t* text) {
        DrawTextSafe(text, m_pFontButton, rc, m_pBrushTextMuted);
    };

    button(L.split, TR(L"分割", L"Split"), sounding, false);
    button(L.duplicate, TR(L"複製", L"Duplicate"), sounding, false);
    button(L.remove, TR(L"削除", L"Delete"), hasChord, false);

    label(L.invLbl, TR(L"転回", L"Inv."));
    const wchar_t* inversions[] = { TR(L"基本", L"Root"), L"1", L"2", L"3" };
    for (int n = 0; n < 4; ++n) button(L.inv[n], inversions[n], sounding, sounding && chord->inversion == n);
    button(L.autoInv, TR(L"自動", L"Auto"), sounding, false);

    label(L.octLbl, TR(L"オクターブ", L"Octave"));
    button(L.octDown, L"-", pitched && chord->octaveOffset > -3, false);
    const int octave = hasChord ? chord->octaveOffset : 0;
    DrawTextSafe((octave > 0 ? L"+" : L"") + std::to_wstring(octave), m_pFontButton, L.octVal, hasChord ? m_pBrushText : m_pBrushTextMuted);
    button(L.octUp, L"+", pitched && chord->octaveOffset < 3, false);

    label(L.lenLbl, TR(L"長さ", L"Len"));
    std::wstring lengthText = L"-";
    if (hasChord) {
        const int ticks = chord->durationTicks > 0 ? chord->durationTicks : chord->durationBeats * TICKS_PER_BEAT;
        wchar_t buf[32];
        swprintf_s(buf, L"%g", static_cast<double>(ticks) / TICKS_PER_BEAT);
        lengthText = std::wstring(buf) + TR(L"拍", L" bt");
    }
    button(L.len, lengthText, sounding, false);

    label(L.bassLbl, TR(L"オンベース", L"Bass note"));
    const std::wstring bassText = (pitched && !chord->bassName.empty()) ? L"/" + ToWString(chord->bassName) : std::wstring(TR(L"なし", L"None"));
    button(L.bass, bassText, pitched, false);

    if (hasChord) {
        AddTip(L.split, TR(L"コードを2つに分ける (B)", L"Split the chord (B)"));
        AddTip(L.duplicate, TR(L"直後に複製する (Ctrl+D)", L"Duplicate after it (Ctrl+D)"));
        AddTip(L.remove, TR(L"削除する (Del)", L"Delete (Del)"));
        AddTip(L.autoInv, TR(L"選択中のコードの転回を、前のコードから滑らかにつながる形にする", L"Voice the selected chords so they connect smoothly"));
        if (pitched && chord->octaveOffset != 0) AddTip(L.octVal, TR(L"クリックで0に戻す", L"Click to reset"));
    }
}

void AppWindow::RenderSoundPanel(float left, float paneW, float top) {
    const SoundPanelLayout L = ComputeSoundPanel(left, paneW, top);
    const bool isEn = (m_settingLanguage == 1);
    const wchar_t* labels[5] = {
        TR(L"音色", L"Sound"), TR(L"ボイシング", L"Voicing"), TR(L"ベース", L"Bass"),
        TR(L"音符の長さ", L"Note length"), TR(L"吸着", L"Snap")
    };
    for (int n = 0; n < 5; ++n) DrawTextSafe(labels[n], m_pFontButton, L.label[n], m_pBrushTextMuted);

    const wchar_t* presetNamesJa[] = { L"グランドピアノ", L"ウォームパッド", L"エレピ", L"ストリングス" };
    const wchar_t* presetNamesEn[] = { L"Grand Piano", L"Warm Pad", L"E.Piano", L"Strings" };
    const int pIdx = std::clamp(static_cast<int>(m_synth.GetPreset()), 0, 3);
    const std::wstring soundText = m_useVst ? VstActiveName() : std::wstring(isEn ? presetNamesEn[pIdx] : presetNamesJa[pIdx]);
    {
        IDWriteInlineObject* pSign = nullptr;
        m_pDWriteFactory->CreateEllipsisTrimmingSign(m_pFontButton, &pSign);
        const DWRITE_TRIMMING trimming = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        if (pSign) m_pFontButton->SetTrimming(&trimming, pSign);
        DrawButton(L.value[0], soundText, IconType::None, false, false, false, D2D1_COLOR_F{0, 0, 0, 0}, true);
        const DWRITE_TRIMMING none = { DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0 };
        m_pFontButton->SetTrimming(&none, nullptr);
        if (pSign) pSign->Release();
    }
    AddTip(L.value[0], std::wstring(TR(L"音色: ", L"Sound: ")) + soundText);

    const wchar_t* voicingNamesJa[] = { L"基本形", L"Drop2", L"Drop3", L"OpenSpread", L"Closed" };
    const wchar_t* voicingNamesEn[] = { L"Root", L"Drop2", L"Drop3", L"OpenSpread", L"Closed" };
    const int vIdx = std::clamp(static_cast<int>(m_selectedVoicing), 0, 4);
    DrawButton(L.value[1], std::wstring(isEn ? voicingNamesEn[vIdx] : voicingNamesJa[vIdx]), IconType::None, false, false, false, D2D1_COLOR_F{0, 0, 0, 0}, true);

    const wchar_t* bassNamesJa[] = { L"なし", L"-1 Oct", L"-2 Oct", L"両方" };
    const wchar_t* bassNamesEn[] = { L"Off", L"-1 Oct", L"-2 Oct", L"Both" };
    const int bIdx = std::clamp(m_bassOctaveMode, 0, 3);
    DrawButton(L.value[2], std::wstring(isEn ? bassNamesEn[bIdx] : bassNamesJa[bIdx]), IconType::None, false, false, false, D2D1_COLOR_F{0, 0, 0, 0}, true);

    // 音符の長さ (追加するコードの音価) と吸着 (タイムラインの移動/伸縮の単位)
    auto gridValueText = [&](int ticks) -> std::wstring {
        if (ticks == TICKS_PER_BAR_4_4) return TR(L"1小節", L"1 Bar");
        if (ticks == TICKS_PER_BEAT * 2) return TR(L"2拍", L"2 Beats");
        if (ticks == TICKS_PER_BEAT / 2) return TR(L"1/2拍", L"1/2 Beat");
        if (ticks == TICKS_PER_BEAT / 4) return TR(L"1/4拍", L"1/4 Beat");
        return TR(L"1拍", L"1 Beat");
    };
    DrawButton(L.value[3], gridValueText(m_inputGridTicks), IconType::None, false, false, false, D2D1_COLOR_F{0, 0, 0, 0}, true);
    DrawButton(L.value[4], gridValueText(m_timelineGridTicks), IconType::None, false, false, false, D2D1_COLOR_F{0, 0, 0, 0}, true);
}
} // namespace clp
