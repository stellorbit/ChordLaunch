#include "app_window_internal.hpp"
namespace clp {
void AppWindow::OnLButtonDown(float x, float y) {
    SetFocus(m_hwnd);

    if (OnModalClick(x, y)) return;

    // コードカード領域とピアノロールの境界（分割バー）のドラッグ開始
    if (HitTestSplitBar(x, y)) {
        m_dragMode = DragMode::SplitDrag;
        SetCapture(m_hwnd);
        return;
    }

    // ピアノロールのノートをドラッグ開始（構成音をオクターブ単位で移動）
    {
        int hitBar = -1, hitChord = -1, hitPitch = 0;
        if (HitTestPianoRollNote(x, y, hitBar, hitChord, hitPitch)) {
            const Part* pActive = m_partManager.GetActivePart();
            m_dragMode = DragMode::PianoNoteDrag;
            m_dragBarIndex = hitBar;
            m_dragChordIndex = hitChord;
            m_prDragPc = ((hitPitch % 12) + 12) % 12;
            m_prDragStartPitch = hitPitch;
            m_prDragStartShift = pActive->bars[hitBar].chords[hitChord].toneShift[m_prDragPc];
            m_prDragUndoPushed = false;
            m_prDragMin = m_prMinMidi;
            m_prDragMax = m_prMinMidi + static_cast<int>(std::lround((m_prRect.bottom - m_prRect.top) / m_prNoteRowH)) - 1;
            SelectChord(hitBar, hitChord);
            m_selNotePc = m_prDragPc; // コードカードに加え、クリックしたノートもフォーカスする
            SetCapture(m_hwnd);
            return;
        }
    }

    // ---------------- 1. 上部ツールバー (座標は描画と共通のレイアウト) ----------------
    if (y >= 0 && y <= m_toolbarHeight) {
        const ToolbarLayout L = ComputeToolbarLayout(m_width);

        if (PtInRectF(L.fileNew, x, y)) {
            DoFileNew();
        } else if (PtInRectF(L.fileOpen, x, y)) {
            DoFileOpen();
        } else if (PtInRectF(L.fileSave, x, y)) {
            DoFileSave();
        } else if (PtInRectF(L.play, x, y)) {
            TogglePlayback();
        } else if (PtInRectF(L.stop, x, y)) {
            StopPlayback();
        } else if (PtInRectF(L.loop, x, y)) {
            m_isLooping = !m_isLooping;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        } else if (PtInRectF(L.settings, x, y)) {
            OpenModal(ModalType::Settings);
        } else if (PtInRectF(L.help, x, y)) {
            OpenModal(ModalType::Help);
        } else if (PtInRectF(L.templates, x, y)) {
            OpenModal(ModalType::Templates);
        } else if (PtInRectF(L.dawDrag, x, y)) {
            StartDawDrag();
        } else if (PtInRectF(L.midiSave, x, y)) {
            DoMidiSaveAs();
        }
        return;
    }

    // ---------------- 2. 左ペイン ----------------
    float mainY = m_toolbarHeight;
    if (x >= 0 && x <= m_leftPaneWidth && y > mainY && y < m_height - 22.0f) {
        // 描画と共通のレイアウト（上から: ダイアトニック → テキスト入力 → カスタムコードビルダー）
        const LeftPaneLayout L = ComputeLeftPaneLayout(mainY, m_leftPaneWidth, m_accCustomBuilderOpen, m_height);
        const float pad = L.pad;
        const float innerW = L.innerW;

        // ダイアトニック タブ (3和音 / 7th / その他▼)
        for (int t = 0; t < 3; ++t) {
            D2D1_RECT_F rcTab = GridCellRect(pad, innerW, 3, t, L.tabY, L.tabH, L.gap);
            if (!PtInRectF(rcTab, x, y)) continue;
            if (t < 2) {
                m_diatonicChordTypeTab = t;
                InvalidateRect(m_hwnd, nullptr, FALSE);
            } else {
                const POINT btnPt = ClientDipToScreen(rcTab.left, rcTab.bottom);
                ShowDiatonicVariantMenu(static_cast<float>(btnPt.x), static_cast<float>(btnPt.y));
            }
            return;
        }

        // ダイアトニックカード
        Part* pActive = m_partManager.GetActivePart();
        std::string keyRoot = pActive ? pActive->keyRoot : "C";
        MusicalMode mode = pActive ? pActive->mode : MusicalMode::Major;
        auto diatonicChords = MusicEngine::GetDiatonicChordsByTab(keyRoot, mode, m_diatonicChordTypeTab);

        for (size_t i = 0; i < 8; ++i) {
            float cy = L.cardY + static_cast<float>(i / 4) * (L.cardH + L.gap);
            D2D1_RECT_F cardRc = GridCellRect(pad, innerW, 4, static_cast<int>(i % 4), cy, L.cardH, L.gap);
            if (PtInRectF(cardRc, x, y)) {
                ChordToken newChord;
                if (i < 7 && i < diatonicChords.size()) {
                    newChord = diatonicChords[i];
                } else {
                    newChord.isRest = true;
                    newChord.rootName = "R";
                    newChord.degreeRoman = "R";
                }
                newChord.durationTicks = m_inputGridTicks;
                newChord.durationBeats = std::max(1, (m_inputGridTicks + TICKS_PER_BEAT / 2) / TICKS_PER_BEAT);

                AuditionChord(newChord);
                m_dragMode = DragMode::PaletteCardDrag;
                m_dragPaletteChord = newChord;
                m_dragStartX = x;
                m_dragStartY = y;
                m_dragCurrentX = x;
                m_dragCurrentY = y;
                m_isPaletteDragging = false;
                SetCapture(m_hwnd);
                return;
            }
        }
        // 末尾に追加（テキスト入力 → タイムライン追記、追記後にテキストを消去）
        if (PtInRectF(AppendButtonRect(L, pad), x, y)) {
            SyncTextToTimeline();
            return;
        }
        // 直前に追記した入力を欄へ呼び戻す
        if (PtInRectF(RecallButtonRect(L, pad), x, y)) {
            if (m_hwndEdit && !m_lastAppliedText.empty()) {
                SetWindowTextW(m_hwndEdit, m_lastAppliedText.c_str());
                SetFocus(m_hwndEdit);
                const int end = GetWindowTextLengthW(m_hwndEdit);
                SendMessageW(m_hwndEdit, EM_SETSEL, static_cast<WPARAM>(end), static_cast<LPARAM>(end));
            }
            return;
        }

        // カスタムコードビルダー格納・展開ヘッダー
        if (PtInRectF(D2D1::RectF(pad, L.builderHeaderY, pad + innerW, L.builderHeaderY + 19.0f), x, y)) {
            m_accCustomBuilderOpen = !m_accCustomBuilderOpen;
            LayoutTextEdit(); // 閉じた分は入力欄を広げる
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }

        if (!m_accCustomBuilderOpen) return;

        // ルート音選択 (6列)
        const char* roots[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        for (int i = 0; i < 12; ++i) {
            float ry = L.rootsY + static_cast<float>(i / 6) * (L.btnH + L.rowGap);
            if (PtInRectF(GridCellRect(pad, innerW, 6, i % 6, ry, L.btnH, L.gap), x, y)) {
                m_customRoot = MusicEngine::NoteToPitch(roots[i]);
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
        }

        // サフィックス選択 (4列。選択中コードカードのクイック変換にも対応)
        const char* suffixes[] = { "", "m", "7", "Maj7", "m7", "m7b5", "dim7", "sus4" };
        for (int i = 0; i < 8; ++i) {
            float sy = L.suffixY + static_cast<float>(i / 4) * (L.btnH + L.rowGap);
            if (PtInRectF(GridCellRect(pad, innerW, 4, i % 4, sy, L.btnH, L.gap), x, y)) {
                m_customSuffix = suffixes[i];
                if (!m_isMergedView && !m_isPlaying && !m_selectionFromAdd && pActive && m_selectedBarIndex >= 0 && m_selectedBarIndex < static_cast<int>(pActive->bars.size())) {
                    auto& bar = pActive->bars[m_selectedBarIndex];
                    if (m_selectedChordIndex >= 0 && m_selectedChordIndex < static_cast<int>(bar.chords.size())) {
                        auto& selC = bar.chords[m_selectedChordIndex];
                        if (!selC.isRest && !selC.rootName.empty()) {
                            PushUndo();
                            std::string newSym = selC.rootName + m_customSuffix;
                            if (!selC.bassName.empty()) newSym += "/" + selC.bassName;
                            ChordToken updated = MusicEngine::ParseChordSymbol(newSym, keyRoot, mode);
                            updated.durationTicks = selC.durationTicks;
                            updated.durationBeats = selC.durationBeats;
                            updated.inversion = selC.inversion;
                            updated.toneShift = selC.toneShift;
                            selC = updated;
                            SyncTimelineToText();
                            AuditionChord(selC);
                        }
                    }
                }
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
        }

        // テンション選択 (6列)
        const int8_t tensVals[] = { 0, 9, -9, 99, 11, 13 };
        for (int i = 0; i < 6; ++i) {
            if (PtInRectF(GridCellRect(pad, innerW, 6, i, L.tensionY, L.btnH, L.gap), x, y)) {
                m_customTension = tensVals[i];
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
        }

        // ベース音選択 (4列。選択中コードカードのクイック分数コード変換にも対応)
        const char* bassNotes[] = { "", "C", "D", "E", "F", "G", "A", "B" };
        for (int i = 0; i < 8; ++i) {
            float by = L.bassY + static_cast<float>(i / 4) * (L.btnH + L.rowGap);
            if (PtInRectF(GridCellRect(pad, innerW, 4, i % 4, by, L.btnH, L.gap), x, y)) {
                m_customBass = (i == 0) ? PitchClass::Unknown : MusicEngine::NoteToPitch(bassNotes[i]);
                if (!m_isMergedView && !m_isPlaying && !m_selectionFromAdd && pActive && m_selectedBarIndex >= 0 && m_selectedBarIndex < static_cast<int>(pActive->bars.size())) {
                    auto& bar = pActive->bars[m_selectedBarIndex];
                    if (m_selectedChordIndex >= 0 && m_selectedChordIndex < static_cast<int>(bar.chords.size())) {
                        auto& selC = bar.chords[m_selectedChordIndex];
                        if (!selC.isRest && !selC.rootName.empty()) {
                            PushUndo();
                            std::string newSym = selC.rootName + selC.qualitySuffix;
                            if (m_customBass != PitchClass::Unknown && m_customBass != selC.rootPitch) {
                                newSym += "/" + std::string(bassNotes[i]);
                            }
                            ChordToken updated = MusicEngine::ParseChordSymbol(newSym, keyRoot, mode);
                            updated.durationTicks = selC.durationTicks;
                            updated.durationBeats = selC.durationBeats;
                            updated.inversion = selC.inversion;
                            updated.toneShift = selC.toneShift;
                            selC = updated;
                            SyncTimelineToText();
                            AuditionChord(selC);
                        }
                    }
                }
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
        }

        // プレビューカードクリックで試聴
        if (PtInRectF(D2D1::RectF(pad, L.addY, pad + 70.0f, L.addY + 26.0f), x, y)) {
            std::string sym = MusicEngine::PitchToNote(m_customRoot) + m_customSuffix;
            if (m_customBass != PitchClass::Unknown) sym += "/" + MusicEngine::PitchToNote(m_customBass);
            ChordToken c = MusicEngine::ParseChordSymbol(sym, keyRoot, mode);
            if (m_customTension != 0) c.tensions.push_back(m_customTension);
            AuditionChord(c);
            return;
        }

        // 追加ボタン
        if (PtInRectF(D2D1::RectF(pad + 70.0f + L.gap, L.addY, pad + innerW, L.addY + 26.0f), x, y)) {
            std::string sym = MusicEngine::PitchToNote(m_customRoot) + m_customSuffix;
            if (m_customTension != 0) {
                if (m_customTension == 9) sym += "(9)";
                else if (m_customTension == -9) sym += "(b9)";
                else if (m_customTension == 99) sym += "(#9)";
                else if (m_customTension == 11) sym += "(11)";
                else if (m_customTension == 13) sym += "(13)";
            }
            if (m_customBass != PitchClass::Unknown) sym += "/" + MusicEngine::PitchToNote(m_customBass);
            ChordToken c = MusicEngine::ParseChordSymbol(sym, keyRoot, mode);
            c.durationTicks = m_inputGridTicks;
            c.durationBeats = std::max(1, (m_inputGridTicks + TICKS_PER_BEAT / 2) / TICKS_PER_BEAT);

            AuditionChord(c);
            AppendChordToTimeline(c);
            // 追加直後のカードを選択したままにすると、続けてビルダーを操作した際に
            // いま追加したコードを上書きしてしまうため、選択を解除する
            ClearSelection();
            return;
        }
        return;
    }

    // ---------------- 3. 中央ペイン ----------------
    float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
    float centerX = m_leftPaneWidth;
    float centerW = m_width - rightW - centerX;

    if (x >= centerX && x <= centerX + centerW) {
        // パートタブバー
        if (y >= mainY && y <= mainY + m_partTabHeight) {
            const auto& parts = m_partManager.GetParts();
            const PartTabLayout layout = ComputePartTabLayout(centerX, centerW, mainY, m_partTabHeight, parts.size(), m_showRightPane);
            if (!m_showRightPane && PtInRectF(layout.expand, x, y)) {
                m_showRightPane = true;
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }

            if (PtInRectF(layout.add, x, y)) {
                PushUndo();
                m_isMergedView = false;
                m_partManager.AddPart("New Part");
                ClearSelection(); // 前のパートの選択位置を持ち越さない
                ResetViewForNewPart();
                SyncTimelineToText();
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
            if (PtInRectF(layout.playAll, x, y)) {
                TogglePlayAll();
                return;
            }
            // 全パート結合 (新規パートへ複製)
            if (PtInRectF(layout.merge, x, y)) {
                DoMergeAllToNewPart();
                return;
            }

            const float pTabW = layout.tabW;
            float curX = layout.startX;
            float tabH = m_partTabHeight - 3.0f;
            float ty = mainY + 3.0f;

            for (size_t i = 0; i < parts.size(); ++i) {
                if (PtInRectF(D2D1::RectF(curX, ty, curX + pTabW, ty + tabH), x, y)) {
                    // 選択中タブの鉛筆は名称変更
                    if (!m_isMergedView && static_cast<int>(i) == m_partManager.GetActiveIndex() &&
                        pTabW >= kTabPencilMinWidth && x >= curX + pTabW - kTabPencilWidth) {
                        OpenRenamePartModal(static_cast<int>(i));
                        return;
                    }
                    const bool partChanged = static_cast<int>(i) != m_partManager.GetActiveIndex();
                    m_isMergedView = false;
                    m_partManager.SetActiveIndex(static_cast<int>(i));
                    ClearSelection(); // 別パートの添字・tickを持ち越さない
                    if (partChanged) ResetViewForNewPart();
                    SyncTimelineToText();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                    return;
                }
                curX += pTabW + 3.0f;
            }

            return;
        }

        // パートタブ直下の帯 (キー、スケール、BPM、TAP、全パートに反映)
        if (y > mainY + m_partTabHeight && y < mainY + m_partTabHeight + kPartBandHeight) {
            HandlePartBandClick(x, y, centerX, mainY + m_partTabHeight, centerW);
            return;
        }

        // 下部ドック (鍵盤試聴 ＆ 鍵盤切替 ＆ ズームボタン)
        float curDockH = m_showKeyboard ? m_bottomDockHeight : 28.0f;
        float dockY = m_height - curDockH;
        if (y >= dockY && y <= m_height) {
            if (m_showKeyboard) {
                float kbWidth = std::min(360.0f, centerW * 0.45f);
                float kbX = centerX + 12.0f;
                float kbY = dockY + 6.0f;
                float kbH = curDockH - 12.0f;
                if (PtInRectF(D2D1::RectF(kbX, kbY, kbX + kbWidth - 24.0f, kbY + kbH), x, y)) {
                    int startNote = 48;
                    int numWhiteKeys = 21;
                    float whiteKeyW = (kbWidth - 24.0f) / numWhiteKeys;
                    float blackKeyW = whiteKeyW * 0.65f;
                    float blackKeyH = kbH * 0.60f;
                    int curWhite = 0;
                    int clickedNote = -1;
                    for (int n = startNote; curWhite < numWhiteKeys; ++n) {
                        int ni = n % 12;
                        bool isBlack = (ni == 1 || ni == 3 || ni == 6 || ni == 8 || ni == 10);
                        if (isBlack) {
                            float bx = kbX + curWhite * whiteKeyW - blackKeyW * 0.5f;
                            if (PtInRectF(D2D1::RectF(bx, kbY, bx + blackKeyW, kbY + blackKeyH), x, y)) {
                                clickedNote = n;
                                break;
                            }
                        } else {
                            curWhite++;
                        }
                    }
                    if (clickedNote < 0) {
                        curWhite = 0;
                        for (int n = startNote; curWhite < numWhiteKeys; ++n) {
                            int ni = n % 12;
                            bool isBlack = (ni == 1 || ni == 3 || ni == 6 || ni == 8 || ni == 10);
                            if (!isBlack) {
                                float wx = kbX + curWhite * whiteKeyW;
                                if (PtInRectF(D2D1::RectF(wx, kbY, wx + whiteKeyW, kbY + kbH), x, y)) {
                                    clickedNote = n;
                                    break;
                                }
                                curWhite++;
                            }
                        }
                    }
                    if (clickedNote >= 0) {
                        PlayOnActiveBackend({ clickedNote });
                    }
                    return;
                }
            }

            const DockControlRects dock = ComputeDockControls(centerX, dockY, centerW, curDockH, m_showKeyboard);
            if (PtInRectF(dock.keyboard, x, y)) {
                m_showKeyboard = !m_showKeyboard;
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
            if (PtInRectF(dock.minus, x, y)) {
                m_pixelsPerBeat = std::max(kMinPixelsPerBeat, m_pixelsPerBeat - 8.0f);
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
            if (PtInRectF(dock.plus, x, y)) {
                m_pixelsPerBeat = std::min(kMaxPixelsPerBeat, m_pixelsPerBeat + 8.0f);
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
            if (PtInRectF(dock.home, x, y)) {
                ScrollTimelineToStart();
                return;
            }
            if (PtInRectF(dock.fit, x, y)) {
                FitTimelineToSong();
                return;
            }
            return;
        }

        // スクロールバー操作
        float scrollY = dockY - m_scrollBarHeight;
        if (y >= scrollY && y < dockY) {
            m_dragMode = DragMode::ScrollBarThumb;
            m_dragStartX = x;
            SetCapture(m_hwnd);
            OnMouseMove(x, y);
            return;
        }

        // タイムラインルーラー (上部クリック・ドラッグで再生ヘッドをシーク移動)
        float rulerY = mainY + m_partTabHeight + kPartBandHeight;
        if (y >= rulerY && y < rulerY + m_rulerHeight) {
            float relX = (x - centerX) + m_timelineScrollX;
            if (relX >= 0.0f) {
                float barWidth = m_pixelsPerBeat * 4.0f;
                double clickedTick = (relX / barWidth) * TICKS_PER_BAR_4_4;
                SeekToTick(clickedTick, false);
                m_dragMode = DragMode::RulerSeek;
                SetCapture(m_hwnd);
            }
            return;
        }

        // コードカードトラック
        float cardY = mainY + m_partTabHeight + kPartBandHeight + m_rulerHeight + 5.0f;
        float cardH = m_cardTrackHeight - 10.0f;

        if (y >= cardY && y <= cardY + cardH) {
            Part* pActive = m_partManager.GetActivePart();
            std::vector<Bar> mergedBars;
            if (m_isMergedView) mergedBars = m_partManager.GenerateMergedProgression();
            std::vector<Bar>& bars = m_isMergedView ? mergedBars : (pActive ? pActive->bars : mergedBars);
            float barWidth = m_pixelsPerBeat * 4.0f;

            for (size_t b = 0; b < bars.size(); ++b) {
                float bx = centerX + b * barWidth - m_timelineScrollX;
                int barTicks = bars[b].GetTotalTicks();
                if (barTicks <= 0) barTicks = TICKS_PER_BAR_4_4;

                float offsetTicks = 0.0f;

                for (size_t ci = 0; ci < bars[b].chords.size(); ++ci) {
                    const auto& chord = bars[b].chords[ci];
                    int cTicks = chord.durationTicks > 0 ? chord.durationTicks : (chord.durationBeats * TICKS_PER_BEAT);
                    float cx = bx + (offsetTicks / barTicks) * barWidth;
                    float cw = (static_cast<float>(cTicks) / barTicks) * barWidth;
                    offsetTicks += cTicks;

                    D2D1_RECT_F cardRc = D2D1::RectF(cx + 2.0f, cardY, cx + cw - 2.0f, cardY + cardH);

                    if (chord.isRest) continue; // 空白スロットはカード掴み・削除判定をスキップ

                    if (PtInRectF(cardRc, x, y)) {
                        D2D1_RECT_F closeRc = D2D1::RectF(cardRc.right - 16.0f, cardRc.top + 2.0f, cardRc.right - 2.0f, cardRc.top + 16.0f);
                        if (!m_isMergedView && cardRc.right - cardRc.left >= kCardCloseMinWidth && PtInRectF(closeRc, x, y)) {
                            PushUndo();
                            if (bars[b].chords.size() > 1) {
                                bars[b].chords[ci].isRest = true;
                                bars[b].chords[ci].quality = ChordQuality::Rest;
                                bars[b].chords[ci].rootName = "R";
                                bars[b].chords[ci].degreeRoman = "R";
                                bars[b].chords[ci].rawText = "_";
                            } else {
                                if (bars.size() > 1) {
                                    bars.erase(bars.begin() + b);
                                } else {
                                    bars[b].chords[ci].isRest = true;
                                    bars[b].chords[ci].quality = ChordQuality::Rest;
                                    bars[b].chords[ci].rootName = "R";
                                    bars[b].chords[ci].degreeRoman = "R";
                                    bars[b].chords[ci].rawText = "_";
                                }
                            }
                            m_selectedBarIndex = -1;
                            m_selectedChordIndex = -1;
                            SyncTimelineToText();
                            InvalidateRect(m_hwnd, nullptr, FALSE);
                            return;
                        }

                        if (!m_isMergedView && (GetKeyState(VK_CONTROL) & 0x8000)) {
                            // Ctrl+クリック: 選択に追加/除外（ドラッグ操作は開始しない）
                            ToggleChordSelection(static_cast<int>(b), static_cast<int>(ci));
                            AuditionChord(chord);
                            return;
                        }
                        if (!m_isMergedView && (GetKeyState(VK_SHIFT) & 0x8000)) {
                            // Shift+クリック: アンカーからの範囲選択
                            ExtendSelectionTo(static_cast<int>(b), static_cast<int>(ci));
                            AuditionChord(chord);
                            return;
                        }

                        SelectChord(static_cast<int>(b), static_cast<int>(ci));
                        AuditionChord(chord);

                        if (!m_isMergedView) {
                            float cardW = cardRc.right - cardRc.left;
                            float edgeMargin = std::min(8.0f, cardW * 0.20f);
                            if (x >= cardRc.right - edgeMargin) {
                                PushUndo();
                                m_dragMode = DragMode::CardResizeRight;
                                m_dragBarIndex = static_cast<int>(b);
                                m_dragChordIndex = static_cast<int>(ci);
                                m_dragStartX = x;
                                int barStartTick = TimelineEdit::BarStartTick(bars, static_cast<int>(b));
                                m_dragChordStartTick = static_cast<int>(offsetTicks) - cTicks;
                                m_dragChordEndTick = static_cast<int>(offsetTicks);
                                m_dragChordStartGlobal = barStartTick + m_dragChordStartTick;
                                m_dragChordEndGlobal = barStartTick + m_dragChordEndTick;
                                m_dragBaseBars = pActive ? pActive->bars : std::vector<Bar>{};
                                SetCapture(m_hwnd);
                                SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
                                return;
                            }

                            if (x <= cardRc.left + edgeMargin) {
                                PushUndo();
                                m_dragMode = DragMode::CardResizeLeft;
                                m_dragBarIndex = static_cast<int>(b);
                                m_dragChordIndex = static_cast<int>(ci);
                                m_dragStartX = x;
                                int barStartTick = TimelineEdit::BarStartTick(bars, static_cast<int>(b));
                                m_dragChordStartTick = static_cast<int>(offsetTicks) - cTicks;
                                m_dragChordEndTick = static_cast<int>(offsetTicks);
                                m_dragChordStartGlobal = barStartTick + m_dragChordStartTick;
                                m_dragChordEndGlobal = barStartTick + m_dragChordEndTick;
                                m_dragBaseBars = pActive ? pActive->bars : std::vector<Bar>{};

                                SetCapture(m_hwnd);
                                SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
                                return;
                            }

                            // カード面全体のドラッグ移動（中央を掴んだ場合は自由に左右移動可能）
                            m_dragMode = DragMode::CardTimelineDrag;
                            m_dragPaletteChord = chord;
                            m_dragBarIndex = static_cast<int>(b);
                            m_dragChordIndex = static_cast<int>(ci);
                            m_dragStartX = x;
                            m_dragStartY = y;
                            m_dragCurrentX = x;
                            m_dragCurrentY = y;
                            m_dragCardGrabOffsetX = std::clamp(x - cx, 0.0f, cw);
                            m_isPaletteDragging = false;
                            SetCapture(m_hwnd);
                        }
                        return;
                    }
                }
            }
        }
        // カード以外（空白スロット・ピアノロール領域）のクリックで選択を解除する
        ClearSelection();
        return;
    }

    // ---------------- 4. 右ペイン ----------------
    if (x >= m_width - rightW && m_showRightPane) {
        HandleRightPaneClick(x, y);
    }
}

bool AppWindow::HandlePartBandClick(float x, float y, float left, float top, float width) {
    const PartBandLayout L = ComputePartBand(left, top, width);

    if (PtInRectF(L.link, x, y)) {
        m_linkEnabled = !m_linkEnabled;
        SetStatusMessage(m_linkEnabled
            ? TR(L"全パートに反映: オン（キー・モード・BPMの変更を同じ値のパートへ反映）", L"All parts: On (key/mode/BPM changes apply to parts sharing the same value)")
            : TR(L"全パートに反映: オフ（表示中のパートだけを変更）", L"All parts: Off (changes apply to the active part only)"));
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return true;
    }

    // ラベル／値のどちらをクリックしても同じプルダウンを開く
    auto openMenu = [&](const D2D1_RECT_F& lbl, const D2D1_RECT_F& val, void (AppWindow::*show)(float, float)) -> bool {
        if (!PtInRectF(lbl, x, y) && !PtInRectF(val, x, y)) return false;
        const POINT btnPt = ClientDipToScreen(lbl.left, val.bottom);
        (this->*show)(static_cast<float>(btnPt.x), static_cast<float>(btnPt.y));
        return true;
    };
    if (openMenu(L.keyLbl, L.key, &AppWindow::ShowKeyMenu)) return true;
    if (openMenu(L.scale, L.scale, &AppWindow::ShowScaleMenu)) return true;

    // BPM 上下スピンボタン (Shiftで5ずつ)
    const bool up = PtInRectF(L.spinUp, x, y);
    if (up || PtInRectF(L.spinDown, x, y)) {
        const int step = (GetKeyState(VK_SHIFT) & 0x8000) != 0 ? 5 : 1;
        Part* pActive = m_partManager.GetActivePart();
        if (pActive) {
            const bool linked = IsPartLinkActive();
            m_partManager.ApplyBpm(up ? std::min(280, pActive->bpm + step) : std::max(40, pActive->bpm - step), linked);
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return true;
    }

    // TAP テンポ (モーダル起動)
    if (PtInRectF(L.tap, x, y)) {
        OpenModal(ModalType::TapTempo);
        HandleTapTempo();
        return true;
    }
    return false;
}

const ChordToken* AppWindow::InspectorChord() const {
    const Part* pActive = m_partManager.GetActivePart();
    if (!pActive || m_isMergedView) return nullptr;
    if (m_selectedBarIndex < 0 || m_selectedBarIndex >= static_cast<int>(pActive->bars.size())) return nullptr;
    const auto& bar = pActive->bars[m_selectedBarIndex];
    if (m_selectedChordIndex < 0 || m_selectedChordIndex >= static_cast<int>(bar.chords.size())) return nullptr;
    return &bar.chords[m_selectedChordIndex];
}

// 選択中コードの長さを変える（右端をドラッグしたときと同じ処理）
void AppWindow::SetSelectedChordLength(int ticks) {
    Part* pActive = m_partManager.GetActivePart();
    const ChordToken* chord = InspectorChord();
    const int startTick = PrimaryChordStartTick();
    if (!pActive || !chord || startTick < 0 || ticks <= 0) return;
    const int current = chord->durationTicks > 0 ? chord->durationTicks : chord->durationBeats * TICKS_PER_BEAT;
    if (current == ticks) return;

    std::vector<Bar> base = pActive->bars;
    TimelineEdit::EnsureBarsCoverTick(base, startTick + ticks, pActive->timeNumerator, pActive->timeDenominator);
    auto res = TimelineEdit::ResizeChordSpan(base, startTick, startTick, startTick + ticks, std::min(ticks, TICKS_PER_BEAT / 4));
    if (res.selectedBar < 0) return;

    PushUndo();
    pActive->bars = std::move(res.bars);
    m_selectedBarIndex = res.selectedBar;
    m_selectedChordIndex = res.selectedChord;
    m_selAnchorTick = PrimaryChordStartTick();
    EnsureVisible(m_selectedBarIndex);
    SyncTimelineToText();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

// 右クリックと右の欄で共用するオンベースの一覧
HMENU AppWindow::CreateBassMenu(const ChordToken& chord) const {
    HMENU hBassSub = CreatePopupMenu();
    AppendMenuW(hBassSub, chord.bassName.empty() ? (MF_STRING | MF_CHECKED) : MF_STRING, IDM_CTX_CARD_BASS_NONE, TR(L"オンベース解除 (通常コード)", L"Clear Slash Bass (Normal)"));
    AppendMenuW(hBassSub, MF_STRING, IDM_CTX_CARD_BASS_3RD, TR(L"第3音ベース (1st Inv / On 3rd)", L"Bass on 3rd (1st Inv)"));
    AppendMenuW(hBassSub, MF_STRING, IDM_CTX_CARD_BASS_5TH, TR(L"第5音ベース (2nd Inv / On 5th)", L"Bass on 5th (2nd Inv)"));
    AppendMenuW(hBassSub, MF_STRING, IDM_CTX_CARD_BASS_7TH, TR(L"第7音ベース (3rd Inv / On 7th)", L"Bass on 7th (3rd Inv)"));
    AppendMenuW(hBassSub, MF_SEPARATOR, 0, nullptr);
    const char* noteNames[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    for (int ni = 0; ni < 12; ++ni) {
        std::wstring lbl = L"/" + ToWString(noteNames[ni]);
        bool isCur = (!chord.bassName.empty() && static_cast<int>(chord.bassPitch) == ni);
        AppendMenuW(hBassSub, isCur ? (MF_STRING | MF_CHECKED) : MF_STRING, IDM_CTX_CARD_BASS_BASE + ni, lbl.c_str());
    }

    return hBassSub;
}

void AppWindow::HandleInspectorClick(float x, float y) {
    const InspectorLayout L = ComputeInspector(m_width - m_rightPaneWidth, m_toolbarHeight, m_rightPaneWidth);
    if (PtInRectF(L.close, x, y)) {
        m_showRightPane = false;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    const ChordToken* chord = InspectorChord();
    if (!chord) return;
    const bool sounding = !chord->isRest;
    const bool pitched = sounding && chord->rootPitch != PitchClass::Unknown;

    // 削除と複製は Del / Ctrl+D と同じく、複数選択中は選択全体が対象
    if (PtInRectF(L.remove, x, y)) { DeleteSelection(); return; }
    if (!sounding) return;
    if (PtInRectF(L.duplicate, x, y)) { DuplicateSelection(); return; }

    // 以下は欄に表示している1枚だけを変える（右クリックと同じ）
    auto below = [&](const D2D1_RECT_F& rc) { return ClientDipToScreen(rc.left, rc.bottom); };
    if (PtInRectF(L.split, x, y)) {
        m_multiSelTicks.clear();
        SplitSelectedChord();
        return;
    }
    if (PtInRectF(L.autoInv, x, y)) {
        AutoInvertSelection();
        return;
    }
    for (int n = 0; n < 4; ++n) {
        if (PtInRectF(L.inv[n], x, y)) {
            m_multiSelTicks.clear();
            SendMessageW(m_hwnd, WM_COMMAND, static_cast<WPARAM>(IDM_CTX_CARD_INV0 + n), 0);
            return;
        }
    }
    if (pitched && (PtInRectF(L.octDown, x, y) || PtInRectF(L.octVal, x, y) || PtInRectF(L.octUp, x, y))) {
        m_multiSelTicks.clear();
        if (PtInRectF(L.octDown, x, y)) ShiftSelectedChordOctave(-1);
        else if (PtInRectF(L.octUp, x, y)) ShiftSelectedChordOctave(1);
        else if (chord->octaveOffset != 0) ResetSelectedChordOctave();
        return;
    }
    if (PtInRectF(L.len, x, y)) {
        const int lengths[] = { TICKS_PER_BEAT / 4, TICKS_PER_BEAT / 2, TICKS_PER_BEAT, TICKS_PER_BEAT * 2, TICKS_PER_BEAT * 3, TICKS_PER_BEAT * 4, TICKS_PER_BEAT * 8 };
        const wchar_t* names[] = { TR(L"1/4拍", L"1/4 beat"), TR(L"1/2拍", L"1/2 beat"), TR(L"1拍", L"1 beat"), TR(L"2拍", L"2 beats"), TR(L"3拍", L"3 beats"), TR(L"4拍", L"4 beats"), TR(L"8拍", L"8 beats") };
        const int current = chord->durationTicks > 0 ? chord->durationTicks : chord->durationBeats * TICKS_PER_BEAT;
        HMENU hMenu = CreatePopupMenu();
        for (int n = 0; n < 7; ++n) {
            AppendMenuW(hMenu, lengths[n] == current ? (MF_STRING | MF_CHECKED) : MF_STRING, static_cast<UINT_PTR>(n) + 1, names[n]);
        }
        PreparePopupMenu(hMenu);
        const POINT pt = below(L.len);
        const int picked = static_cast<int>(TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hwnd, nullptr));
        DestroyMenu(hMenu);
        if (picked >= 1 && picked <= 7) {
            m_multiSelTicks.clear();
            SetSelectedChordLength(lengths[picked - 1]);
        }
        return;
    }
    if (pitched && PtInRectF(L.bass, x, y)) {
        m_multiSelTicks.clear();
        HMENU hMenu = CreateBassMenu(*chord);
        PreparePopupMenu(hMenu);
        const POINT pt = below(L.bass);
        TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);
    }
}

void AppWindow::HandleRightPaneClick(float x, float y) {
    const float mainY = m_toolbarHeight;
    const float left = m_width - m_rightPaneWidth;
    if (y < ComputeInspector(left, mainY, m_rightPaneWidth).bottom) {
        HandleInspectorClick(x, y);
        return;
    }

    const RightTabsLayout tabs = ComputeRightTabs(left, mainY, m_rightPaneWidth);
    if (PtInRectF(tabs.ideas, x, y) || PtInRectF(tabs.sound, x, y)) {
        m_rightTab = PtInRectF(tabs.sound, x, y) ? 1 : 0;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    if (m_rightTab == 1) {
        const SoundPanelLayout S = ComputeSoundPanel(left, m_rightPaneWidth, tabs.contentTop);
        void (AppWindow::*const menus[5])(float, float) = {
            &AppWindow::ShowPresetMenu, &AppWindow::ShowVoicingMenu, &AppWindow::ShowBassMenu,
            &AppWindow::ShowInputGridMenu, &AppWindow::ShowGridMenu
        };
        for (int n = 0; n < 5; ++n) {
            if (PtInRectF(S.label[n], x, y) || PtInRectF(S.value[n], x, y)) {
                const POINT pt = ClientDipToScreen(S.value[n].left, S.value[n].bottom);
                (this->*menus[n])(static_cast<float>(pt.x), static_cast<float>(pt.y));
                return;
            }
        }
        return;
    }

    const bool use7th = MusicEngine::IsSeventhDiatonicTab(m_diatonicChordTypeTab);
    if (PtInRectF(tabs.triad, x, y)) {
        // 7th系のときだけ3和音へ戻す（sus4 等の非7thバリエーションは維持する）
        if (use7th) m_diatonicChordTypeTab = 0;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (PtInRectF(tabs.seventh, x, y)) {
        m_diatonicChordTypeTab = 1;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (y < tabs.contentTop || y >= m_height - 4.0f) return;

    const bool open[4] = { m_accSuggestionsOpen, m_accBorrowOpen, m_accSecondaryOpen, m_accTemplatesOpen };
    const IdeaLayout L = ComputeScrolledIdeas(left, m_rightPaneWidth, tabs.contentTop, m_height - 4.0f, open, m_ideaScroll);
    bool* const sections[4] = { &m_accSuggestionsOpen, &m_accBorrowOpen, &m_accSecondaryOpen, &m_accTemplatesOpen };
    for (int n = 0; n < 4; ++n) {
        if (PtInRectF(L.head[n], x, y)) {
            *sections[n] = !*sections[n];
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
    }

    // カードは試聴し、そのままドラッグできる
    auto startDrag = [&](const std::vector<ChordToken>& chords, const D2D1_RECT_F* cells, size_t count) -> bool {
        for (size_t i = 0; i < std::min(chords.size(), count); ++i) {
            if (!PtInRectF(cells[i], x, y)) continue;
            ChordToken c = chords[i];
            c.durationTicks = m_inputGridTicks;
            c.durationBeats = std::max(1, (m_inputGridTicks + TICKS_PER_BEAT / 2) / TICKS_PER_BEAT);
            AuditionChord(c);
            m_dragMode = DragMode::PaletteCardDrag;
            m_dragPaletteChord = c;
            m_dragStartX = x;
            m_dragStartY = y;
            m_dragCurrentX = x;
            m_dragCurrentY = y;
            m_isPaletteDragging = false;
            SetCapture(m_hwnd);
            return true;
        }
        return false;
    };
    if (m_accSuggestionsOpen && startDrag(BuildSuggestionList(use7th), L.suggestion, 4)) return;
    if (m_accBorrowOpen && startDrag(BuildBorrowedList(use7th), L.borrowed, 6)) return;
    if (m_accSecondaryOpen && startDrag(BuildSecondaryList(), L.secondary, 5)) return;

    if (!m_accTemplatesOpen) return;
    const auto& templates = MusicEngine::GetAllGenreTemplates();
    for (size_t i = 0; i < std::min<size_t>(templates.size(), 6); ++i) {
        const D2D1_RECT_F tplRc = L.templates[i];
        if (!PtInRectF(tplRc, x, y)) continue;
        // 「挿入」以外の行クリックは試聴だけで、タイムラインは変えない
        if (!PtInRectF(TemplateInsertRect(tplRc), x, y)) {
            AuditionTemplate(templates[i]);
            return;
        }
        Part* pActive = m_partManager.GetActivePart();
        if (pActive) {
            PushUndo();
            m_isMergedView = false;
            ApplyTemplateProgression(templates[i].progression);
            SyncTimelineToText();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return;
    }
}

bool AppWindow::HitTestPaletteCard(float x, float y, ChordToken& outChord) {
    float mainY = m_toolbarHeight;
    Part* pActive = m_partManager.GetActivePart();
    std::string keyRoot = pActive ? pActive->keyRoot : "C";
    MusicalMode mode = pActive ? pActive->mode : MusicalMode::Major;

    // 左ペイン: ダイアトニックコード
    if (x >= 0.0f && x <= m_leftPaneWidth && y > mainY && y < m_height - 22.0f) {
        const LeftPaneLayout L = ComputeLeftPaneLayout(mainY, m_leftPaneWidth, m_accCustomBuilderOpen, m_height);
        auto diatonicChords = MusicEngine::GetDiatonicChordsByTab(keyRoot, mode, m_diatonicChordTypeTab);

        for (size_t i = 0; i < 8; ++i) {
            float cy = L.cardY + static_cast<float>(i / 4) * (L.cardH + L.gap);
            D2D1_RECT_F cardRc = GridCellRect(L.pad, L.innerW, 4, static_cast<int>(i % 4), cy, L.cardH, L.gap);
            if (PtInRectF(cardRc, x, y)) {
                if (i < 7 && i < diatonicChords.size()) {
                    outChord = diatonicChords[i];
                } else {
                    outChord = ChordToken{};
                    outChord.isRest = true;
                    outChord.rootName = "R";
                    outChord.degreeRoman = "R";
                }
                outChord.durationTicks = m_inputGridTicks;
                outChord.durationBeats = std::max(1, (m_inputGridTicks + TICKS_PER_BEAT / 2) / TICKS_PER_BEAT);
                return true;
            }
        }
        return false;
    }

    // 右ペイン: 次の候補 / 借用コード / 繋ぎコード
    if (m_showRightPane && m_rightTab == 0 && x >= m_width - m_rightPaneWidth) {
        const float left = m_width - m_rightPaneWidth;
        const float contentTop = ComputeRightTabs(left, mainY, m_rightPaneWidth).contentTop;
        if (y < contentTop || y >= m_height - 4.0f) return false;
        const bool open[4] = { m_accSuggestionsOpen, m_accBorrowOpen, m_accSecondaryOpen, m_accTemplatesOpen };
        const IdeaLayout L = ComputeScrolledIdeas(left, m_rightPaneWidth, contentTop, m_height - 4.0f, open, m_ideaScroll);
        const bool use7th = MusicEngine::IsSeventhDiatonicTab(m_diatonicChordTypeTab);
        auto pick = [&](const std::vector<ChordToken>& chords, const D2D1_RECT_F* cells, size_t count) -> bool {
            for (size_t i = 0; i < std::min(chords.size(), count); ++i) {
                if (!PtInRectF(cells[i], x, y)) continue;
                outChord = chords[i];
                outChord.durationTicks = m_inputGridTicks;
                outChord.durationBeats = std::max(1, (m_inputGridTicks + TICKS_PER_BEAT / 2) / TICKS_PER_BEAT);
                return true;
            }
            return false;
        };
        if (m_accSuggestionsOpen && pick(BuildSuggestionList(use7th), L.suggestion, 4)) return true;
        if (m_accBorrowOpen && pick(BuildBorrowedList(use7th), L.borrowed, 6)) return true;
        if (m_accSecondaryOpen && pick(BuildSecondaryList(), L.secondary, 5)) return true;
    }
    return false;
}

void AppWindow::OnLButtonDblClk(float x, float y) {
    if (m_activeModal == ModalType::Dashboard) {
        int hit = HitTestDashboardRecent(x, y);
        if (hit >= 0) {
            m_dashboardSelectedRecentIndex = hit;
            OpenRecentFile(hit);
            CloseModal();
        }
        return;
    }

    if (m_activeModal != ModalType::None) return;

    // 分割バーのダブルクリックで表示比率を初期状態（自動）へ戻す
    if (HitTestSplitBar(x, y)) {
        if (m_dragMode == DragMode::SplitDrag) {
            m_dragMode = DragMode::None;
            ReleaseCapture();
        }
        m_cardSplitRatio = 0.0f;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    // パートタブのダブルクリックで名前変更モーダルを開く
    float mainY = m_toolbarHeight;
    float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
    float centerX = m_leftPaneWidth;
    float centerW = m_width - rightW - centerX;
    if (x >= centerX && x <= centerX + centerW && y >= mainY && y <= mainY + m_partTabHeight) {
        const auto& parts = m_partManager.GetParts();
        const PartTabLayout layout = ComputePartTabLayout(centerX, centerW, mainY, m_partTabHeight, parts.size(), m_showRightPane);
        const float pTabW = layout.tabW;

        float curX = centerX + 8.0f;
        float tabH = m_partTabHeight - 3.0f;
        float ty = mainY + 3.0f;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (PtInRectF(D2D1::RectF(curX, ty, curX + pTabW, ty + tabH), x, y)) {
                OpenRenamePartModal(static_cast<int>(i));
                return;
            }
            curX += pTabW + 3.0f;
        }
    }

    // ルーラーのダブルクリックで、その小節のマーカー編集モーダルを開く
    {
        float rulerTop = mainY + m_partTabHeight + kPartBandHeight;
        if (x >= centerX && x <= centerX + centerW && y >= rulerTop && y < rulerTop + m_rulerHeight) {
            int tick = HitTestRulerTick(x);
            if (tick >= 0) {
                if (m_dragMode == DragMode::RulerSeek) {
                    m_dragMode = DragMode::None;
                    ReleaseCapture();
                }
                OpenMarkerModal(tick);
                return;
            }
        }
    }

    ChordToken chord;
    if (HitTestPaletteCard(x, y, chord)) {
        if (m_dragMode == DragMode::PaletteCardDrag || m_dragMode == DragMode::CardTimelineDrag) {
            m_dragMode = DragMode::None;
            m_isPaletteDragging = false;
            ReleaseCapture();
        }
        AppendChordToTimeline(chord);
        return;
    }
    OnLButtonDown(x, y);
}

// アイコンのみのボタン上にいる間、上段のTipsエリアへ説明を表示する
void AppWindow::UpdateToolbarTip(float x, float y) {
    std::wstring tip;
    if (m_activeModal == ModalType::None && m_dragMode == DragMode::None && y > m_toolbarHeight) {
        tip = BuildHoverTip(x, y);
    }
    if (tip != m_tipText) {
        m_tipText = std::move(tip);
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void AppWindow::OnMouseMove(float x, float y) {
    UpdateToolbarTip(x, y);

    // カードの × はホバー中だけ描くため、カードの段を動く間は描き直す
    const bool moved = (x != m_hoverX || y != m_hoverY);
    m_hoverX = x;
    m_hoverY = y;
    if (moved && m_activeModal == ModalType::None && y > m_toolbarHeight + m_partTabHeight + kPartBandHeight + m_rulerHeight) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }

    // 分割バーのドラッグ: カード領域の高さをマウス位置に追従させる
    if (m_dragMode == DragMode::SplitDrag) {
        SetCursor(LoadCursor(nullptr, IDC_SIZENS));
        const float cardTop = m_toolbarHeight + m_partTabHeight + kPartBandHeight + m_rulerHeight;
        m_cardSplitRatio = CardSplitRatioFromHeight(y - cardTop, TimelineAvailHeight());
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    {
        const bool hov = (m_dragMode == DragMode::None) && HitTestSplitBar(x, y);
        if (hov != m_splitHover) {
            m_splitHover = hov;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        if (hov) SetCursor(LoadCursor(nullptr, IDC_SIZENS));
    }

    if (m_dragMode == DragMode::PianoNoteDrag) {
        SetCursor(LoadCursor(nullptr, IDC_SIZENS));
        OnPianoNoteDrag(y);
        return;
    }

    if (m_dragMode == DragMode::RulerSeek) {
        float centerX = m_leftPaneWidth;
        float relX = (x - centerX) + m_timelineScrollX;
        if (relX >= 0.0f) {
            float barWidth = m_pixelsPerBeat * 4.0f;
            double clickedTick = (relX / barWidth) * TICKS_PER_BAR_4_4;
            SeekToTick(clickedTick, false);
        }
        return;
    }

    if (m_dragMode == DragMode::PaletteCardDrag || m_dragMode == DragMode::CardTimelineDrag) {
        float dx = x - m_dragStartX;
        float dy = y - m_dragStartY;
        if (!m_isPaletteDragging && (dx * dx + dy * dy) >= 16.0f) {
            m_isPaletteDragging = true;
        }
        if (m_isPaletteDragging) {
            m_dragCurrentX = x;
            m_dragCurrentY = y;
            SetCursor(LoadCursor(nullptr, IDC_HAND));
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return;
    }

    if (m_dragMode == DragMode::CardResizeRight) {
        SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
        Part* pActive = m_partManager.GetActivePart();
        if (pActive && !m_dragBaseBars.empty()) {
            int barTicks = m_dragBaseBars[0].GetTotalTicks();
            if (m_dragBarIndex >= 0 && m_dragBarIndex < static_cast<int>(m_dragBaseBars.size())) {
                barTicks = m_dragBaseBars[m_dragBarIndex].GetTotalTicks();
            }
            if (barTicks <= 0) barTicks = TICKS_PER_BAR_4_4;
            float pxPerTick = (m_pixelsPerBeat * 4.0f) / static_cast<float>(barTicks);
            float dx = x - m_dragStartX;
            int snapTicks = std::max(1, m_timelineGridTicks);
            int deltaTicks = static_cast<int>(std::lround(dx / pxPerTick / static_cast<float>(snapTicks))) * snapTicks;

            // 開始位置を固定したまま右端を動かす。小節線を越えると次小節の先頭を切り詰める。
            // 曲末より先へ伸ばす分は、ドラッグ開始時の状態へ休符小節を足してから反映する（戻せば消える）。
            std::vector<Bar> base = m_dragBaseBars;
            TimelineEdit::EnsureBarsCoverTick(base, m_dragChordEndGlobal + deltaTicks,
                                              pActive->timeNumerator, pActive->timeDenominator);
            auto res = TimelineEdit::ResizeChordSpan(base, m_dragChordStartGlobal,
                                                     m_dragChordStartGlobal,
                                                     m_dragChordEndGlobal + deltaTicks,
                                                     snapTicks);
            if (res.selectedBar >= 0) {
                pActive->bars = std::move(res.bars);
                m_selectedBarIndex = res.selectedBar;
                m_selectedChordIndex = res.selectedChord;
                EnsureVisible(m_selectedBarIndex);
                SyncTimelineToText();
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
        }
        return;
    }

    if (m_dragMode == DragMode::CardResizeLeft) {
        SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
        Part* pActive = m_partManager.GetActivePart();
        if (pActive && !m_dragBaseBars.empty()) {
            int barTicks = m_dragBaseBars[0].GetTotalTicks();
            if (m_dragBarIndex >= 0 && m_dragBarIndex < static_cast<int>(m_dragBaseBars.size())) {
                barTicks = m_dragBaseBars[m_dragBarIndex].GetTotalTicks();
            }
            if (barTicks <= 0) barTicks = TICKS_PER_BAR_4_4;
            float pxPerTick = (m_pixelsPerBeat * 4.0f) / static_cast<float>(barTicks);
            float dx = x - m_dragStartX; // 右へ動かすと正 (縮小)、左へ動かすと負 (伸長)
            int snapTicks = std::max(1, m_timelineGridTicks);
            int deltaTicks = static_cast<int>(std::lround(dx / pxPerTick / static_cast<float>(snapTicks))) * snapTicks;

            // 終端を固定したまま左端を動かす。小節線を越えると前小節の末尾を切り詰める。
            auto res = TimelineEdit::ResizeChordSpan(m_dragBaseBars, m_dragChordStartGlobal,
                                                     m_dragChordStartGlobal + deltaTicks,
                                                     m_dragChordEndGlobal,
                                                     snapTicks);
            if (res.selectedBar >= 0) {
                pActive->bars = std::move(res.bars);
                m_selectedBarIndex = res.selectedBar;
                m_selectedChordIndex = res.selectedChord;
                EnsureVisible(m_selectedBarIndex);
                SyncTimelineToText();
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
        }
        return;
    }

    if (m_dragMode == DragMode::CardMove) {
        Part* pActive = m_partManager.GetActivePart();
        if (pActive && m_dragBarIndex >= 0 && m_dragBarIndex < static_cast<int>(pActive->bars.size())) {
            auto& bar = pActive->bars[m_dragBarIndex];
            // 小節線を越えるカードを含む小節では入れ替えない（後続が小節外へ出てしまうため）
            const bool barSpills = TimelineEdit::TotalTicks(bar) > std::max(1, bar.GetTotalTicks());
            if (!barSpills && m_dragChordIndex >= 0 && m_dragChordIndex < static_cast<int>(bar.chords.size())) {
                float dx = x - m_dragStartX;
                if (dx > m_pixelsPerBeat && m_dragChordIndex + 1 < static_cast<int>(bar.chords.size())) {
                    std::swap(bar.chords[m_dragChordIndex], bar.chords[m_dragChordIndex + 1]);
                    m_dragChordIndex++;
                    m_selectedChordIndex = m_dragChordIndex;
                    m_dragStartX = x;
                    SyncTimelineToText();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                } else if (dx < -m_pixelsPerBeat && m_dragChordIndex > 0) {
                    std::swap(bar.chords[m_dragChordIndex], bar.chords[m_dragChordIndex - 1]);
                    m_dragChordIndex--;
                    m_selectedChordIndex = m_dragChordIndex;
                    m_dragStartX = x;
                    SyncTimelineToText();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                }
            }
        }
        return;
    }

    if (m_dragMode == DragMode::ScrollBarThumb) {
        float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
        float centerX = m_leftPaneWidth;
        float viewWidth = m_width - centerX - rightW;
        if (viewWidth > 0.0f) {
            Part* pActive = m_partManager.GetActivePart();
            size_t actualBars = m_isMergedView ? m_partManager.GenerateMergedProgression().size() : (pActive ? pActive->bars.size() : 0);
            size_t numBars = std::max<size_t>(actualBars + 16, 64);
            float totalContentWidth = numBars * (m_pixelsPerBeat * 4.0f);
            float maxScroll = std::max(0.0f, totalContentWidth - viewWidth);
            float ratio = std::clamp((x - centerX) / viewWidth, 0.0f, 1.0f);
            m_timelineScrollX = -kTimelineGutter + ratio * (maxScroll + kTimelineGutter);
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return;
    }

    // カード端ホバー時のリサイズカーソル表示
    if (m_activeModal == ModalType::None && !m_isMergedView) {
        float mainY = m_toolbarHeight;
        float cardY = mainY + m_partTabHeight + kPartBandHeight + m_rulerHeight + 5.0f;
        float cardH = m_cardTrackHeight - 10.0f;
        float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
        float centerX = m_leftPaneWidth;
        float centerW = m_width - rightW - centerX;
        if (x >= centerX && x <= centerX + centerW && y >= cardY && y <= cardY + cardH) {
            Part* pActive = m_partManager.GetActivePart();
            if (pActive) {
                float barWidth = m_pixelsPerBeat * 4.0f;
                for (size_t b = 0; b < pActive->bars.size(); ++b) {
                    float bx = centerX + b * barWidth - m_timelineScrollX;
                    int barTicks = std::max(1, pActive->bars[b].GetTotalTicks());
                    float offsetTicks = 0.0f;
                    for (size_t ci = 0; ci < pActive->bars[b].chords.size(); ++ci) {
                        const auto& chord = pActive->bars[b].chords[ci];
                        int cTicks = chord.durationTicks > 0 ? chord.durationTicks : (chord.durationBeats * TICKS_PER_BEAT);
                        float cx = bx + (offsetTicks / barTicks) * barWidth;
                        float cw = (static_cast<float>(cTicks) / barTicks) * barWidth;
                        offsetTicks += cTicks;
                        if (chord.isRest) continue; // 休符スロットはリサイズカーソルを表示しない
                        D2D1_RECT_F cardRc = D2D1::RectF(cx + 2.0f, cardY, cx + cw - 2.0f, cardY + cardH);
                        float edgeMargin = std::min(8.0f, cw * 0.20f);
                        if (PtInRectF(cardRc, x, y) && (x <= cardRc.left + edgeMargin || x >= cardRc.right - edgeMargin)) {
                            SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
                            return;
                        }
                    }
                }
            }
        }
    }
}

void AppWindow::OnLButtonUp(float x, float y) {
    if (m_dragMode == DragMode::SplitDrag) {
        m_dragMode = DragMode::None;
        ReleaseCapture();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    if (m_dragMode == DragMode::PianoNoteDrag) {
        m_dragMode = DragMode::None;
        ReleaseCapture();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    if (m_dragMode == DragMode::RulerSeek) {
        m_dragMode = DragMode::None;
        ReleaseCapture();
        return;
    }

    if (m_dragMode == DragMode::CardTimelineDrag) {
        bool wasDragging = m_isPaletteDragging;
        int srcBar = m_dragBarIndex;
        int srcChord = m_dragChordIndex;
        m_dragMode = DragMode::None;
        m_isPaletteDragging = false;
        ReleaseCapture();

        if (wasDragging) {
            float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
            float centerX = m_leftPaneWidth;
            float centerW = m_width - rightW - centerX;
            float curDockH = m_showKeyboard ? m_bottomDockHeight : 28.0f;
            if (x >= centerX && x <= centerX + centerW && y >= m_toolbarHeight && y <= m_height - curDockH) {
                Part* pActive = m_partManager.GetActivePart();
                if (pActive && srcBar >= 0 && srcBar < static_cast<int>(pActive->bars.size())) {
                    if (srcChord >= 0 && srcChord < static_cast<int>(pActive->bars[srcBar].chords.size())) {
                        MoveChordToTimelineX(srcBar, srcChord, x - m_dragCardGrabOffsetX);
                    }
                }
            }
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return;
    }

    if (m_dragMode == DragMode::PaletteCardDrag) {
        bool wasDragging = m_isPaletteDragging;
        ChordToken droppedChord = m_dragPaletteChord;
        m_dragMode = DragMode::None;
        m_isPaletteDragging = false;
        ReleaseCapture();

        if (wasDragging) {
            float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
            float centerX = m_leftPaneWidth;
            float centerW = m_width - rightW - centerX;
            float curDockH = m_showKeyboard ? m_bottomDockHeight : 28.0f;
            if (x >= centerX && x <= centerX + centerW && y >= m_toolbarHeight && y <= m_height - curDockH) {
                InsertChordAtTimelineX(droppedChord, x, true, m_inputGridTicks);
            }
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return;
    }

    if (m_dragMode == DragMode::CardResizeLeft) {
        m_dragMode = DragMode::None;
        m_dragBaseBars.clear();
        ReleaseCapture();
        SyncTimelineToText();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    if (m_dragMode != DragMode::None) {
        m_dragMode = DragMode::None;
        m_dragBaseBars.clear();
        ReleaseCapture();
    }
}
void AppWindow::OnRButtonUp(float x, float y) {
    if (m_activeModal != ModalType::None) return;

    float mainY = m_toolbarHeight;
    float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
    float centerX = m_leftPaneWidth;
    float centerW = m_width - rightW - centerX;

    // パートタブ右クリックメニュー
    if (x >= centerX && x <= centerX + centerW && y >= mainY && y <= mainY + m_partTabHeight) {
        const auto& parts = m_partManager.GetParts();
        const PartTabLayout layout = ComputePartTabLayout(centerX, centerW, mainY, m_partTabHeight, parts.size(), m_showRightPane);
        const float pTabW = layout.tabW;

        float curX = centerX + 8.0f;
        float tabH = m_partTabHeight - 3.0f;
        float ty = mainY + 3.0f;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (PtInRectF(D2D1::RectF(curX, ty, curX + pTabW, ty + tabH), x, y)) {
                m_contextPartIndex = static_cast<int>(i);
                HMENU hMenu = CreatePopupMenu();
                AppendMenuW(hMenu, MF_STRING, IDM_CTX_PART_RENAME, TR(L"名前の変更(&R)...", L"Rename Part(&R)..."));
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hMenu, MF_STRING, IDM_CTX_PART_DUP, TR(L"このパートを複製", L"Duplicate Part"));
                AppendMenuW(hMenu, (parts.size() > 1) ? MF_STRING : (MF_STRING | MF_GRAYED), IDM_CTX_PART_DEL, TR(L"このパートを削除", L"Delete Part"));
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hMenu, (i > 0) ? MF_STRING : (MF_STRING | MF_GRAYED), IDM_CTX_PART_LEFT, TR(L"左へ移動", L"Move Left"));
                AppendMenuW(hMenu, (i + 1 < parts.size()) ? MF_STRING : (MF_STRING | MF_GRAYED), IDM_CTX_PART_RIGHT, TR(L"右へ移動", L"Move Right"));
                const POINT pt = ClientDipToScreen(x, y);
                PreparePopupMenu(hMenu);
                TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, m_hwnd, nullptr);
                DestroyMenu(hMenu);
                return;
            }
            curX += pTabW + 3.0f;
        }
        return;
    }

    // ルーラー右クリックメニュー（小節マーカーの追加・編集・削除）
    {
        float rulerTop = mainY + m_partTabHeight + kPartBandHeight;
        if (x >= centerX && x <= centerX + centerW && y >= rulerTop && y < rulerTop + m_rulerHeight) {
            int tick = HitTestRulerTick(x);
            Part* pRulerPart = m_partManager.GetActivePart();
            if (tick >= 0 && pRulerPart) {
                const int tol = MarkerHitToleranceTicks();
                const int hit = m_partManager.FindMarkerNear(m_partManager.GetActiveIndex(), tick, tol);
                const bool atStart = (hit < 0 && tick <= tol);
                m_contextMarkerTick = (hit >= 0) ? hit : tick;
                HMENU hMenu = CreatePopupMenu();
                AppendMenuW(hMenu, MF_STRING, IDM_CTX_MARKER_EDIT,
                    atStart ? TR(L"パート名（先頭マーカー）を変更...", L"Rename Part (first marker)...")
                            : (hit >= 0 ? TR(L"マーカーを編集...", L"Edit Marker...") : TR(L"ここにマーカーを追加...", L"Add Marker Here...")));
                AppendMenuW(hMenu, (hit >= 0) ? MF_STRING : (MF_STRING | MF_GRAYED), IDM_CTX_MARKER_DEL, TR(L"マーカーを削除", L"Remove Marker"));
                const POINT pt = ClientDipToScreen(x, y);
                PreparePopupMenu(hMenu);
                TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, m_hwnd, nullptr);
                DestroyMenu(hMenu);
                return;
            }
        }
    }

    // コードカード右クリックメニュー
    float cardY = mainY + m_partTabHeight + kPartBandHeight + m_rulerHeight + 5.0f;
    float cardH = m_cardTrackHeight - 10.0f;
    if (!m_isMergedView && x >= centerX && x <= centerX + centerW && y >= cardY && y <= cardY + cardH) {
        Part* pActive = m_partManager.GetActivePart();
        if (!pActive) return;
        float barWidth = m_pixelsPerBeat * 4.0f;
        for (size_t b = 0; b < pActive->bars.size(); ++b) {
            float bx = centerX + b * barWidth - m_timelineScrollX;
            int barTicks = std::max(1, pActive->bars[b].GetTotalTicks());
            float offsetTicks = 0.0f;
            for (size_t ci = 0; ci < pActive->bars[b].chords.size(); ++ci) {
                const auto& chord = pActive->bars[b].chords[ci];
                int cTicks = chord.durationTicks > 0 ? chord.durationTicks : (chord.durationBeats * TICKS_PER_BEAT);
                float cx = bx + (offsetTicks / barTicks) * barWidth;
                float cw = (static_cast<float>(cTicks) / barTicks) * barWidth;
                offsetTicks += cTicks;
                D2D1_RECT_F cardRc = D2D1::RectF(cx + 2.0f, cardY, cx + cw - 2.0f, cardY + cardH);
                if (PtInRectF(cardRc, x, y)) {
                    SelectChord(static_cast<int>(b), static_cast<int>(ci));
                    HMENU hMenu = CreatePopupMenu();
                    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_SPLIT, TR(L"コードを分割 (B)", L"Split Chord (B)"));
                    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_DUPLICATE, TR(L"コードを複製 (Ctrl+D)", L"Duplicate Chord (Ctrl+D)"));
                    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_DELETE, TR(L"コードを削除 (Del)", L"Delete Chord (Del)"));
                    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(hMenu, (chord.inversion == 0) ? (MF_STRING | MF_CHECKED) : MF_STRING, IDM_CTX_CARD_INV0, TR(L"基本形 (Root)", L"Root Position"));
                    AppendMenuW(hMenu, (chord.inversion == 1) ? (MF_STRING | MF_CHECKED) : MF_STRING, IDM_CTX_CARD_INV1, TR(L"第1転回形 (1st Inv)", L"1st Inversion"));
                    AppendMenuW(hMenu, (chord.inversion == 2) ? (MF_STRING | MF_CHECKED) : MF_STRING, IDM_CTX_CARD_INV2, TR(L"第2転回形 (2nd Inv)", L"2nd Inversion"));
                    AppendMenuW(hMenu, (chord.inversion == 3) ? (MF_STRING | MF_CHECKED) : MF_STRING, IDM_CTX_CARD_INV3, TR(L"第3転回形 (3rd Inv)", L"3rd Inversion"));
                    if (!chord.isRest && chord.rootPitch != PitchClass::Unknown) {
                        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                        HMENU hOctSub = CreatePopupMenu();
                        std::wstring octCur = TR(L"現在: ", L"Current: ");
                        octCur += (chord.octaveOffset > 0 ? L"+" : L"") + std::to_wstring(chord.octaveOffset) + L" Oct";
                        AppendMenuW(hOctSub, MF_STRING | MF_GRAYED, 0, octCur.c_str());
                        AppendMenuW(hOctSub, MF_SEPARATOR, 0, nullptr);
                        AppendMenuW(hOctSub, (chord.octaveOffset < 3) ? MF_STRING : (MF_STRING | MF_GRAYED), IDM_CTX_CARD_OCT_UP, TR(L"1オクターブ上へ (Ctrl+↑)", L"Octave Up (Ctrl+Up)"));
                        AppendMenuW(hOctSub, (chord.octaveOffset > -3) ? MF_STRING : (MF_STRING | MF_GRAYED), IDM_CTX_CARD_OCT_DOWN, TR(L"1オクターブ下へ (Ctrl+↓)", L"Octave Down (Ctrl+Down)"));
                        AppendMenuW(hOctSub, (chord.octaveOffset != 0) ? MF_STRING : (MF_STRING | MF_GRAYED), IDM_CTX_CARD_OCT_RESET, TR(L"オクターブをリセット", L"Reset Octave"));
                        AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hOctSub), TR(L"オクターブ変更", L"Change Octave"));
                        HMENU hBassSub = CreateBassMenu(chord);
                        AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hBassSub), TR(L"分数コード (オンベース指定)", L"Slash Chord (Bass Note)"));
                    }
                    const POINT pt = ClientDipToScreen(x, y);
                    PreparePopupMenu(hMenu);
                    TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, m_hwnd, nullptr);
                    DestroyMenu(hMenu);
                    return;
                }
            }
        }
    }
}

void AppWindow::OnMouseWheel(short delta, float x, float y) {
    if (m_activeModal == ModalType::Templates && !m_tmplEditorOpen) {
        auto categories = MusicEngine::GetTemplateMajorCategories();
        std::string curCat = (m_selectedTmplCategoryIndex < static_cast<int>(categories.size())) ? categories[m_selectedTmplCategoryIndex] : "👤 ユーザー定義";
        auto tmpls = MusicEngine::GetTemplatesByCategory(curCat);
        int maxScroll = std::max(0, static_cast<int>(tmpls.size()) - 5);
        m_tmplListScroll = std::clamp(m_tmplListScroll - (delta / 120), 0, maxScroll);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (m_activeModal != ModalType::None) return;

    // 修飾キー付きホイール: Ctrl = 横ズーム / Ctrl+Shift = ピアノロール縦ズーム / Shift = 縦スクロール（ピアノロール上）
    const bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool overRoll = m_prValid && PtInRectF(m_prRect, x, y);
    int wheelSteps = delta / WHEEL_DELTA;
    if (wheelSteps == 0) wheelSteps = (delta > 0) ? 1 : -1;
    if (ctrlDown && shiftDown) {
        if (overRoll) ZoomPianoRollV(wheelSteps);
        return;
    }
    if (ctrlDown) {
        ZoomTimelineAt(wheelSteps, x);
        return;
    }
    if (shiftDown && overRoll) {
        ScrollPianoRollV(wheelSteps);
        return;
    }

    // 右ペインの提案は、収まりきらないときホイールでスクロールする
    if (m_showRightPane && m_rightTab == 0 && x >= m_width - m_rightPaneWidth) {
        const float left = m_width - m_rightPaneWidth;
        const float contentTop = ComputeRightTabs(left, m_toolbarHeight, m_rightPaneWidth).contentTop;
        if (y >= contentTop) {
            const bool open[4] = { m_accSuggestionsOpen, m_accBorrowOpen, m_accSecondaryOpen, m_accTemplatesOpen };
            m_ideaScroll -= (delta / 120.0f) * 42.0f;
            ComputeScrolledIdeas(left, m_rightPaneWidth, contentTop, m_height - 4.0f, open, m_ideaScroll);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
    }

    m_timelineScrollX -= (delta / 120.0f) * (m_pixelsPerBeat * 2.0f);

    Part* pActive = m_partManager.GetActivePart();
    size_t numBars = m_isMergedView ? m_partManager.GenerateMergedProgression().size() : (pActive ? pActive->bars.size() : 8);
    float totalContentWidth = std::max<size_t>(numBars + 16, 64) * (m_pixelsPerBeat * 4.0f);
    float rightW = m_showRightPane ? m_rightPaneWidth : 0.0f;
    float viewWidth = m_width - m_leftPaneWidth - rightW;

    float maxScroll = std::max(0.0f, totalContentWidth - viewWidth);
    m_timelineScrollX = std::clamp(m_timelineScrollX, -kTimelineGutter, maxScroll);

    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void AppWindow::OnKeyDown(WPARAM key) {
    if (m_activeModal == ModalType::Dashboard) {
        if (key == VK_RETURN) {
            if (m_dashboardSelectedRecentIndex >= 0 && m_dashboardSelectedRecentIndex < static_cast<int>(m_recentFiles.size())) {
                OpenRecentFile(m_dashboardSelectedRecentIndex);
                CloseModal();
            }
            return;
        }
        if (key == VK_ESCAPE) {
            CloseModal();
            return;
        }
        if (key == VK_UP) {
            if (!m_recentFiles.empty()) {
                if (m_dashboardSelectedRecentIndex <= 0) {
                    m_dashboardSelectedRecentIndex = static_cast<int>(m_recentFiles.size()) - 1;
                } else {
                    --m_dashboardSelectedRecentIndex;
                }
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            return;
        }
        if (key == VK_DOWN) {
            if (!m_recentFiles.empty()) {
                if (m_dashboardSelectedRecentIndex < 0 || m_dashboardSelectedRecentIndex >= static_cast<int>(m_recentFiles.size()) - 1) {
                    m_dashboardSelectedRecentIndex = 0;
                } else {
                    ++m_dashboardSelectedRecentIndex;
                }
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            return;
        }
        return;
    }

    if (m_activeModal == ModalType::RenamePart) {
        if (key == VK_RETURN) {
            CommitRenameModal();
            CloseModal();
            return;
        }
        if (key == VK_ESCAPE) {
            CloseModal();
            return;
        }
        return;
    }

    bool isCtrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool isShift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (isCtrl) {
        int gridIndex = -1;
        if (key == '1' || key == VK_NUMPAD1) gridIndex = 0;
        else if (key == '2' || key == VK_NUMPAD2) gridIndex = 1;
        else if (key == '3' || key == VK_NUMPAD3) gridIndex = 2;
        else if (key == '4' || key == VK_NUMPAD4) gridIndex = 3;
        else if (key == '5' || key == VK_NUMPAD5) gridIndex = 4;

        if (gridIndex >= 0) {
            const int grids[] = { TICKS_PER_BAR_4_4, TICKS_PER_BEAT * 2, TICKS_PER_BEAT, TICKS_PER_BEAT / 2, TICKS_PER_BEAT / 4 };
            const wchar_t* jaNames[] = { L"1小節", L"2拍", L"1拍", L"1/2拍", L"1/4拍" };
            const wchar_t* enNames[] = { L"1 Bar", L"2 Beats", L"1 Beat", L"1/2 Beat", L"1/4 Beat" };
            std::wstring msg;
            std::wstring combo = L" (Ctrl+" + std::wstring(isShift ? L"Shift+" : L"") + std::to_wstring(gridIndex + 1) + L")";
            if (isShift) {
                m_inputGridTicks = grids[gridIndex];
                msg = TR(L"入力グリッド: ", L"Input grid: ");
                msg += (m_settingLanguage == 1 ? enNames[gridIndex] : jaNames[gridIndex]);
                msg += combo;
            } else {
                m_timelineGridTicks = grids[gridIndex];
                msg = TR(L"タイムライングリッド: ", L"Timeline grid: ");
                msg += (m_settingLanguage == 1 ? enNames[gridIndex] : jaNames[gridIndex]);
                msg += combo;
            }
            SetStatusMessage(msg);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
        if (key == VK_UP) {
            ShiftSelectedChordOctave(1);
            return;
        }
        if (key == VK_DOWN) {
            ShiftSelectedChordOctave(-1);
            return;
        }
        if (key == 'D' || key == 'd') {
            DuplicateSelectedChord();
            return;
        }
    }

    if (key == VK_SPACE) TogglePlayback();
    else if (key == VK_ESCAPE) StopPlayback();
    else if (key == 'B' || key == 'b') SplitSelectedChord();
    else if (key == 'M' || key == 'm') {
        AddMarkerAtPlayhead();
    }
    else if (key == VK_DELETE) DeleteSelection();
}

} // namespace clp
