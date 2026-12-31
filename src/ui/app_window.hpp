#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <vector>
#include <string>
#include <string_view>
#include <chrono>
#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include "music_theory.hpp"
#include "music_engine.hpp"
#include "part_manager.hpp"
#include "timeline_edit.hpp"
#include "wasapi_synth.hpp"
#include "vst3_host.hpp"
#include "license_manager.hpp"
#include "icon_sheet.hpp"
#include "dpi_scale.hpp"
#include "dark_menu.hpp"

namespace clp {

enum class IconType {
    None = 0,
    Play,
    Pause,
    Stop,
    Loop,
    Settings,
    Music,
    Close,
    Plus,
    ChevronUp,
    ChevronDown,
    Template,
    Help,
    SaveDisk,
    DawDrag,
    Keyboard,
    Zoom,
    New,
    Open,
    SaveProject,
    SaveMidi,
    Link,
    Merge
};

enum class ModalType {
    None = 0,
    Dashboard,
    Settings,
    Templates,
    Help,
    TapTempo,
    RenamePart,
    About
};

class AppWindow {
public:
    AppWindow();
    ~AppWindow();

    bool Create(HINSTANCE hInstance, int nCmdShow);
    int Run();
    int RunMessageLoop() { return Run(); }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    // Direct2D / DirectWrite リソース管理
    HRESULT CreateDeviceIndependentResources();
    HRESULT CreateDeviceResources();
    void DiscardDeviceResources();

    // 描画ルーチン
    void OnRender();
    void RenderToolbar(float x, float y, float width, float height);
    void RenderLeftPane(float x, float y, float width, float height);
    void RenderCenterPane(float x, float y, float width, float height);
    void RenderPartTabs(float x, float y, float width, float height);
    void RenderTimelineCards(float x, float y, float width, float height);
    void RenderPianoRoll(float x, float y, float width, float height);
    void RenderBottomDock(float x, float y, float width, float height);
    void RenderRightPane(float x, float y, float width, float height);
    void RenderTimelineScrollBar(float x, float y, float width, float height);

    // モーダルダイアログ描画ルーチン
    void RenderModal(float width, float height);
    void RenderDashboardModal(const D2D1_RECT_F& rc);
    // ダッシュボード各要素の矩形（描画・クリック・ダブルクリックで共通使用）
    struct DashboardLayout {
        D2D1_RECT_F newBox, nameBox, dirBox, browseBtn, createBtn;
        D2D1_RECT_F openBox, openFileBtn, listBox;
        D2D1_RECT_F checkbox, licenseBtn, openBtn, closeBtn;
        float itemH = 48.0f;
        float itemGap = 2.0f;
        size_t maxItems = 0;
    };
    DashboardLayout GetDashboardLayout(const D2D1_RECT_F& bodyRc) const;
    D2D1_RECT_F GetDashboardBodyRc() const;
    int HitTestDashboardRecent(float x, float y) const;
    bool CreateProjectFromDashboard();
    void RenderSettingsModal(const D2D1_RECT_F& rc);
    void RenderTemplatesModal(const D2D1_RECT_F& rc);
    void RenderHelpModal(const D2D1_RECT_F& rc);
    void RenderAboutModal(const D2D1_RECT_F& rc);
    void RenderTapTempoModal(const D2D1_RECT_F& rc);
    void RenderRenamePartModal(const D2D1_RECT_F& rc);

    // UIヘルパー描画
    void DrawButton(
        const D2D1_RECT_F& rect,
        const std::wstring& text,
        IconType icon = IconType::None,
        bool isHovered = false,
        bool isPressed = false,
        bool isPrimary = false,
        D2D1_COLOR_F primaryColor = {0,0,0,0},
        bool dropdown = false   // 右端に小型のV字（プルダウン表示）を描く
    );
    // 小型のV字（上向き/下向き）。プルダウン表示・スピンボタン用
    void DrawChevronV(const D2D1_RECT_F& rect, ID2D1Brush* pBrush, bool up);
    void DrawCard(
        const D2D1_RECT_F& rect,
        const std::wstring& chordName,
        const std::wstring& degree,
        bool isHovered,
        bool isSelected,
        bool isRest = false,
        bool showCloseButton = false,
        bool isCloseHovered = false,
        bool closeVisible = true   // false: × の余白は保ち、印だけ描かない
    );
    void DrawSectionHeader(
        const D2D1_RECT_F& rect,
        const std::wstring& title,
        bool isOpen,
        bool isHovered = false
    );
    void DrawTextSafe(
        const std::wstring& text,
        IDWriteTextFormat* pFormat,
        const D2D1_RECT_F& rect,
        ID2D1Brush* pBrush
    );
    void DrawTextLeft(const std::wstring& text, IDWriteTextFormat* pFont, const D2D1_RECT_F& rc, ID2D1SolidColorBrush* pBrush);
    // 入力欄の文字（左寄せ・上下中央・枠内クリップ）
    void DrawTextInBox(const std::wstring& text, IDWriteTextFormat* pFont, const D2D1_RECT_F& box, ID2D1Brush* pBrush, float padX);
    // ヘルプ用: キーキャップ（kbd 風）。左端 x から描画し、描画後の右端 x を返す
    float DrawKeyCap(const std::wstring& label, float x, float cy, float maxRight, bool large = false);
    // ヘルプ用: "Ctrl + Shift + ホイール" のようなキー列を kbd 風に描画する（large: 大きめの文字・キーキャップ）
    void DrawKeyCombo(const std::wstring& combo, float x, float cy, float maxRight, bool large = false);

    // ベクター図形アイコン描画ルーチン (絵文字不使用)
    void DrawIcon(IconType type, const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconPlay(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconPause(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconStop(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconLoop(const D2D1_RECT_F& rect, ID2D1Brush* pBrush, bool active);
    void DrawIconSettings(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconMusic(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconClose(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconPlus(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconChevron(const D2D1_RECT_F& rect, ID2D1Brush* pBrush, bool open);
    void DrawIconTemplate(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconHelp(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconSaveDisk(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconDawDrag(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconKeyboard(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);
    void DrawIconZoom(const D2D1_RECT_F& rect, ID2D1Brush* pBrush);

    // イベント・入力ハンドラ
    void OnLButtonDown(float x, float y);
    void OnLButtonDblClk(float x, float y);
    void OnLButtonUp(float x, float y);
    void OnRButtonUp(float x, float y);
    void OnMouseMove(float x, float y);
    void OnMouseWheel(short delta, float x, float y);
    void OnKeyDown(WPARAM key);
    void OnSize(UINT width, UINT height);
    bool HitTestPaletteCard(float x, float y, ChordToken& outChord);
    void InsertChordAtTimelineX(const ChordToken& chord, float x, bool pushUndo = true, int snapTicks = 0);
    void MoveChordToTimelineX(int srcBar, int srcChord, float x);
    // x座標 → グリッドにスナップした絶対tick（小節内の上限・前小節のカバー範囲による制限なし。曲末より後ろも可）
    int  TimelineTickFromX(float x, int gridTicks, int* outBar = nullptr, int* outTickInBar = nullptr, int* outBarTicks = nullptr) const;
    // 曲末が endTick に満たない場合、休符のみの小節を末尾に足す
    void EnsureBarsCoverTick(std::vector<Bar>& bars, int endTick) const;
    void InsertChordAtTimelinePosition(const ChordToken& chord, int targetBarIdx, int targetBeat);
    void InsertChordAtTimelineTick(const ChordToken& chord, int targetBarIdx, int targetTickInBar, bool pushUndo = true);
    void SplitSelectedChord();
    void DuplicateSelectedChord();
    void ShiftSelectedChordOctave(int delta);
    void ShiftSelectedChordInversion(int delta);
    void ResetSelectedChordOctave();
    void AddRecentFile(const std::wstring& path);
    void LoadAppSettings();
    void SaveAppSettings();
    void OpenRecentFile(int index);
    void ChooseDirectory(std::wstring& outDir, const wchar_t* title);

    // ライセンス / VST3 音源 (app_window_license.cpp)
    void InitLicenseAndVst();
    void ShutdownVst();
    ISynthBackend& ActiveBackend();
    void PlayOnActiveBackend(const std::vector<int>& notes);
    void StopAllSound();
    bool ActivateVst(const Vst3PluginInfo& info, std::wstring& error);
    void DeactivateVst();
    void LoadVstSettings();
    void SaveVstSettings();
    void OpenLicenseDialog();
    std::wstring VstActiveName() const;
    // VST3 のスキャン (別スレッド, app_window_vst_scan.cpp) と、音色メニューからの操作
    void StartVstScan();                         // 走査を開始する (走査中なら何もしない)
    void FinishVstScan();                        // 走査完了の通知を受けて結果を取り込む
    void CancelVstScan();                        // 中断してスレッドの終了を待つ
    bool VstScanning() const { return m_vstScanState.load() == 1; }
    bool HandleVstScanInput(UINT msg, LPARAM lParam);   // 走査中の入力を遮断する (遮断したら true)
    void RenderVstScanOverlay(float width, float height);
    void AddVstFolder();
    void ActivateVstIndex(int index);
    void OpenVstEditor();
    void DoMergeAllToNewPart();
    void OpenRenamePartModal(int partIndex);
    // 自由位置マーカー（tick 単位）。編集には RenamePart モーダルを流用する。
    // パート先頭（tick 0 付近）はパート名変更へ振り替える。
    void OpenMarkerModal(int tick);
    void AddMarkerAtPlayhead();      // M キー: 再生ヘッド位置（グリッドへスナップ）にマーカーを追加/編集
    void ClearMarker(int tick);
    // ルーラー上の x 座標を、アクティブパート内の tick に変換する（パート外・全体表示は -1）
    int HitTestRulerTick(float x) const;
    // 既存マーカーを指しているとみなす tick 幅（約 8px 相当）
    int MarkerHitToleranceTicks() const;
    // 表示中のビュー（パート / 全体）のマーカー一覧
    std::vector<PartMarker> CurrentViewMarkers() const;
    // RenamePart モーダルの確定（パート名 / マーカー）。空のパート名は無視。
    void CommitRenameModal();
    void OpenDashboardModal();

    // プルダウンメニュー表示・メニューバー言語更新
    void RebuildMainMenu();
    void ShowKeyMenu(float screenX, float screenY);
    void ShowScaleMenu(float screenX, float screenY);
    void ShowPresetMenu(float screenX, float screenY);
    void ShowVoicingMenu(float screenX, float screenY);
    void ShowBassMenu(float screenX, float screenY);
    void ShowGridMenu(float screenX, float screenY);
    void ShowInputGridMenu(float screenX, float screenY);
    void ShowDiatonicVariantMenu(float screenX, float screenY);

    const wchar_t* TR(const wchar_t* ja, const wchar_t* en) const {
        return (m_settingLanguage == 1) ? en : ja;
    }

    // タップテンポ処理
    void HandleTapTempo();
    void ConfirmTapTempo();

    // モーダルイベントハンドラ
    bool OnModalClick(float x, float y);

    // タイムライン・コード操作
    void SelectChord(int barIndex, int chordIndex);
    void AuditionChord(const ChordToken& chord);
    void AppendChordToTimeline(const ChordToken& chord);
    // テンプレート進行を現在のパートへ展開する（各コードの音価は入力グリッド）
    void ApplyTemplateProgression(const ProgressionTemplate& tmpl);
    // 解析済み小節を最後のコード（休符除く）の終端へ追記する。unitTicks<=0 なら解析結果の音価を保つ
    bool AppendParsedBars(const std::vector<Bar>& parsed, int unitTicks);
    void SyncTextToTimeline();
    void SyncTimelineToText();
    void PushUndo();
    void Undo();
    void Redo();
    void DuplicateSelection();
    void DeleteSelection();
    void SelectAll();
    void EnsureVisible(int barIndex);

    // パートのキー/スケール変更後に、全コードの度数表記をそのパートのキーで計算し直す
    void RefreshPartDegrees(Part& part);

    // 選択解除・複数選択・コード単位のクリップボード
    void ClearSelection();
    // 停止中に表示パートが変わったら、前のパートの横位置と再生位置を持ち越さない
    void ResetViewForNewPart();
    int  PrimaryChordStartTick() const;               // 主選択コードの絶対開始tick（なし/休符は -1）
    std::vector<int> GetSelectedStartTicks() const;   // 複数選択があればそれ、なければ主選択のみ
    void ToggleChordSelection(int barIndex, int chordIndex); // Ctrl+クリック
    void ExtendSelectionTo(int barIndex, int chordIndex);    // Shift+クリック（アンカーから範囲）
    void DoEditCut();
    void DoEditCopy();
    void DoEditPaste();

    // コード提案の基準: 直前パート（空パートはさかのぼる）の最終コード（接続先 = 表示中パート）。
    // 直前パートに最終コードがなければ、表示中パート自身の最終コード（接続先なし）。選択コードには依存しない。
    bool FindSuggestionBase(ChordToken& outChord, const Part*& outBasePart, const Part*& outTargetPart) const;
    // 繋ぎコード（セカンダリードミナント）: 接続先（表示中パート）のキーで生成する
    std::vector<ChordToken> BuildSecondaryList() const;
    std::vector<ChordToken> BuildSuggestionList(bool use7th) const;
    std::vector<ChordToken> BuildBorrowedList(bool use7th) const;

    // 再生エンジン (tick単位精密制御)
    void TogglePlayback();
    void StopPlayback();
    void RewindPlayback();
    void StepPlayback();
    void FollowPlayhead();
    void AdvancePlayback(float deltaSeconds);
    // scrollToChord=false: ルーラー操作中に画面が動かないよう、コード位置へのスクロールを行わない
    void SeekToTick(double tick, bool scrollToChord = true);

    // クリップボード・ファイル・MIDIドラッグ
    void CopyProgressionToClipboard();
    void PasteProgressionFromClipboard();
    bool ConfirmDiscardChanges();
    bool DoFileNew();
    void DoFileOpen();
    void DoFileSave();
    void DoFileSaveAs();
    void DoMidiSaveAs();
    void StartDawDrag();
    void UpdateWindowTitle();
    void SetStatusMessage(const std::wstring& msg);
    void UpdateToolbarTip(float x, float y);
    void TriggerAutoBackup();

    // テンプレート管理・試聴
    void OpenTemplateEditor(bool isEdit);
    void CloseTemplateEditor();
    void SaveTemplateFromEditor();
    void DeleteSelectedUserTemplate();
    void AuditionTemplate(const ProgressionTemplate& tmpl);

    // タイムライン横ズーム（anchorX の下の拍位置を保つ）/ ピアノロール縦ズーム・縦スクロール
    void ZoomTimelineAt(int steps, float anchorX);
    void ZoomPianoRollV(int steps);
    void ScrollPianoRollV(int rows);
    // コードカード領域とピアノロールの境界（分割バー）
    float TimelineAvailHeight() const;
    float SplitBarY() const;
    bool HitTestSplitBar(float x, float y) const;
    // マウス位置の説明（上段Tipsエリアに表示）。該当なしは空
    std::wstring BuildHoverTip(float x, float y);
    // タイムラインのカード（休符を除く）の位置判定。outEdge は左右端の掴み範囲
    bool HitTestTimelineCard(float x, float y, bool& outEdge);

    // モーダル開閉
    void OpenModal(ModalType modal);
    void CloseModal();

private:
    HWND m_hwnd = nullptr;
    HWND m_hwndEdit = nullptr;
    HFONT m_hFontEdit = nullptr;
    WNDPROC m_origEditWndProc = nullptr;
    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    // モーダル内の1行入力欄（表示する間だけ作る Windows 標準の EDIT）
    enum FieldId { FieldDashName, FieldRename, FieldTmplName, FieldTmplProg, FieldTmplDesc, FieldCount };
    HWND m_fields[FieldCount] = {};
    HWND m_lastFocusedField = nullptr; // ウィンドウが再びアクティブになったときに戻す欄
    HFONT m_hFontFieldLarge = nullptr;
    WNDPROC m_origFieldWndProc = nullptr;
    void SyncModalFields();           // 現在のモーダルに合わせて欄を作成・配置・破棄する
    void FocusField(int field);       // 欄へフォーカスを移して全選択する
    bool HandleFieldKey(int field, WPARAM key); // 欄の Enter / Esc / Tab / Ctrl+A。処理したら true
    int FieldIndexOf(HWND hwnd) const;
    std::wstring* FieldModel(int field);
    D2D1_RECT_F FieldBoxRect(int field) const;  // 欄を囲む枠の矩形
    static LRESULT CALLBACK FieldSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    D2D1_RECT_F GetModalCardRc(float width, float height) const;

    // 表示倍率 (96 = 100%)。レイアウト・m_width / m_height・マウス座標は DIP で持つ
    UINT m_dpi = kBaseDpi;
    POINT ClientDipToScreen(float x, float y) const;   // メニュー表示位置などの画面座標
    void LayoutTextEdit();                             // 左ペインの入力欄を現在の倍率で配置する
    void RebuildEditFonts();                           // 入力欄のフォントと余白を現在の倍率で作り直す
    void OnDpiChanged(UINT dpi, const RECT& suggested);
    void DrawTextEllipsis(const std::wstring& text, IDWriteTextFormat* pFont, const D2D1_RECT_F& box, ID2D1Brush* pBrush, float padX);

    HMENU m_hMainMenu = nullptr;

    // Direct2D / DirectWrite インターフェース
    ID2D1Factory*          m_pD2DFactory = nullptr;
    ID2D1HwndRenderTarget* m_pRenderTarget = nullptr;
    IDWriteFactory*        m_pDWriteFactory = nullptr;

    // DirectWrite テキストフォーマット
    IDWriteTextFormat*     m_pFontMain = nullptr;
    IDWriteTextFormat*     m_pFontButton = nullptr;
    IDWriteTextFormat*     m_pFontCardTitle = nullptr;
    IDWriteTextFormat*     m_pFontCardDegree = nullptr;
    IDWriteTextFormat*     m_pFontRuler = nullptr;
    IDWriteTextFormat*     m_pFontInspector = nullptr;
    IDWriteTextFormat*     m_pFontTab = nullptr;
    IDWriteTextFormat*     m_pFontModalTitle = nullptr;
    IDWriteTextFormat*     m_pFontModalBody = nullptr;
    IDWriteTextFormat*     m_pFontHelp = nullptr;      // ヘルプ（キーボードタブ）の説明文 13px
    IDWriteTextFormat*     m_pFontHelpKey = nullptr;   // ヘルプのキーキャップ内文字 12px（中央揃え）
    IDWriteTextFormat*     m_pFontBigNumber = nullptr;

    // ソリッドブラシ
    ID2D1SolidColorBrush*  m_pBrushBg = nullptr;
    ID2D1SolidColorBrush*  m_pBrushText = nullptr;
    ID2D1SolidColorBrush*  m_pBrushTextMuted = nullptr;
    ID2D1SolidColorBrush*  m_pBrushBorder = nullptr;
    ID2D1SolidColorBrush*  m_pBrushBorderLight = nullptr;
    ID2D1SolidColorBrush*  m_pBrushCardBg = nullptr;
    ID2D1SolidColorBrush*  m_pBrushIconFile = nullptr;
    ID2D1SolidColorBrush*  m_pBrushIconPlay = nullptr;
    ID2D1SolidColorBrush*  m_pBrushIconExport = nullptr;
    ID2D1SolidColorBrush*  m_pBrushIconMaterial = nullptr;
    ID2D1SolidColorBrush*  m_pBrushIconAssist = nullptr;
    ID2D1SolidColorBrush*  IconGroupBrush(IconType icon) const; // 機能の群の色（該当なしは文字色）

    // ボタンの説明（Windows 標準のツールチップ1つを、指している場所に合わせて動かす）
    struct TipRegion { D2D1_RECT_F rect; std::wstring text; };
    std::vector<TipRegion> m_tipRegions; // 描画のたびに作り直す（描画と当たり判定がずれない）
    HWND m_hTooltip = nullptr;
    RECT m_tooltipRect = {};
    std::wstring m_tooltipText;
    float m_hoverX = -1.0f;              // カードの × をホバー時だけ出すためのマウス位置
    float m_hoverY = -1.0f;
    void ScrollTimelineToTick(int tick);  // 指定位置が見えなければ左端へ寄せる
    void ScrollTimelineToStart();         // 再生位置と表示を先頭へ
    void FitTimelineToSong();             // 表示中の進行全体が入る横幅にする
    // 保存の結果は上段の説明欄にも数秒出す
    std::wstring m_saveNotice;
    std::chrono::steady_clock::time_point m_saveNoticeTime;
    void SetSaveNotice(const std::wstring& msg);
    // 配色（0=Windows に合わせる / 1=明るい / 2=暗い）
    int m_themeMode = 0;
    int m_savedThemeMode = 0;   // settings.json に保存済みの値（環境設定のキャンセルで戻す）
    bool m_darkTheme = false;
    HBRUSH m_hEditBrush = nullptr; // 暗色時の入力欄の背景
    void ApplyTheme();
    // 右ペインと、パートタブ直下の帯
    int m_rightTab = 0;          // 0=提案 / 1=音と入力
    float m_ideaScroll = 0.0f;   // 提案のスクロール量
    void RenderPartBand(float x, float y, float width);
    void RenderInspector(float left, float top, float paneW);
    void RenderSoundPanel(float left, float top, float paneW);
    bool HandlePartBandClick(float x, float y, float left, float top, float width);
    void HandleRightPaneClick(float x, float y);
    void HandleInspectorClick(float x, float y);
    const ChordToken* InspectorChord() const;   // 右ペインで編集できる選択中コード（無ければ nullptr）
    void SetSelectedChordLength(int ticks);
    void AutoInvertSelection();
    // 通し再生: パートを順に再生し、鳴っているパートへ表示を移す
    bool m_playAll = false;
    void TogglePlayAll();
    void ShowPartForPlayback(int index);
    HMENU CreateBassMenu(const ChordToken& chord) const;
    void CreateButtonTooltip();
    void ApplyTooltipStyle();
    // 暗色時の独自描画メニュー
    DarkMenu m_barMenu;
    DarkMenu m_popupMenu;
    bool m_menuIsDark = false;
    void PreparePopupMenu(HMENU menu);   // TrackPopupMenu の直前に呼ぶ
    // 左のテキスト欄は配色に合わせて作り直す（暗色では標準の枠とスクロールバーを使わない）
    bool m_editIsDark = false;
    int m_editWheelRemainder = 0;
    void CreateTextEdit();
    void RecreateTextEdit();
    // 暗色のときは自前の画面、明色のときは標準の MessageBox を出す
    int ShowMessage(const wchar_t* text, const wchar_t* caption, UINT type);
    void AddTip(const D2D1_RECT_F& rect, const std::wstring& text) { m_tipRegions.push_back({ rect, text }); }
    void UpdateButtonTip(float x, float y);
    void RelayTooltip(UINT msg, WPARAM wParam, LPARAM lParam);
    void HideButtonTip();
    ID2D1SolidColorBrush*  m_pBrushCardActive = nullptr;
    ID2D1SolidColorBrush*  m_pBrushCardSelected = nullptr;
    ID2D1SolidColorBrush*  m_pBrushAccent = nullptr;
    ID2D1SolidColorBrush*  m_pBrushPlay = nullptr;
    ID2D1SolidColorBrush*  m_pBrushStop = nullptr;
    ID2D1SolidColorBrush*  m_pBrushPlayhead = nullptr;
    IconSheet              m_iconSheet;
    ID2D1SolidColorBrush*  m_pBrushPianoRollNote = nullptr;
    ID2D1SolidColorBrush*  m_pBrushPianoRollRest = nullptr;
    ID2D1SolidColorBrush*  m_pBrushModalBackdrop = nullptr;
    ID2D1SolidColorBrush*  m_pBrushOnAccent = nullptr;
    ID2D1SolidColorBrush*  m_pBrushAccentText = nullptr;
    ID2D1SolidColorBrush*  m_pBrushAccentTextSelected = nullptr;
    ID2D1SolidColorBrush*  m_pBrushStopText = nullptr;
    ID2D1SolidColorBrush*  m_pBrushWhiteKey = nullptr;
    ID2D1SolidColorBrush*  m_pBrushBlackKey = nullptr;

    // アプリケーション状態
    PartManager m_partManager;
    WasapiSynth m_synth;

    // ライセンス (Free / Trial / Paid) と VST3 インストゥルメント音源
    std::unique_ptr<lic::ILicenseStore> m_licStore;
    std::unique_ptr<lic::LicenseManager> m_license;
    Vst3Backend m_vst;
    bool m_useVst = false;                       // VST3 音源を使用中
    std::vector<Vst3PluginInfo> m_vstPlugins;    // 走査結果 (セッション内キャッシュ)
    Vst3PluginInfo m_vstSaved;                   // 前回選択したプラグイン (起動時に自動読込)
    bool m_vstSavedValid = false;
    bool m_vstResumeOnStart = false;
    std::vector<std::wstring> m_vstExtraDirs;    // ユーザー追加の走査フォルダ
    std::thread m_vstScanThread;
    std::atomic<int> m_vstScanState{0};          // 0: 待機 / 1: 走査中 / 2: 完了 (結果の取込待ち)
    Vst3ScanControl m_vstScanCtl;
    std::vector<Vst3PluginInfo> m_vstScanResult; // 走査スレッドが state=2 にする前にだけ書く
    D2D1_RECT_F m_vstScanCancelRc{};             // 走査中モーダルの中断ボタン

    // UIレイアウト寸法 (ツールバー2段化・コンパクト縦幅)
    float m_width = 1280.0f;
    float m_height = 670.0f;
    float m_toolbarHeight = 38.0f; // 1段のツールバー
    float m_leftPaneWidth = 280.0f;
    float m_rightPaneWidth = 270.0f;
    float m_partTabHeight = 28.0f;
    float m_rulerHeight = 22.0f;
    float m_cardTrackHeight = 76.0f;
    float m_bottomDockHeight = 68.0f;
    float m_scrollBarHeight = 12.0f;

    // タイムライン表示パラメータ (tickベース)
    // タイムライン左端の余白(=ピアノロール音名ガイド幅)。スクロール下限を負にして1小節目をガイドの右へ出す
    static constexpr float kTimelineGutter = 28.0f;
    float m_timelineScrollX = -kTimelineGutter;
    float m_pixelsPerBeat = 64.0f;
    int   m_selectedBarIndex = -1;
    int   m_selectedChordIndex = -1;
    // いまの選択が追加操作で自動的に付いたもの。ビルダーはこのカードを書き換えない（選び直すと解除）
    bool  m_selectionFromAdd = false;
    std::vector<int> m_multiSelTicks;                    // 複数選択中コードの絶対開始tick（単一選択時は空）
    int   m_selAnchorTick = -1;                          // Shift範囲選択のアンカー
    std::vector<TimelineEdit::RangeItem> m_chordClipboard; // アプリ内コードクリップボード
    DWORD m_chordClipSeq = 0;                            // コピー時のOSクリップボード連番（変化したら無効）

    // リサイズ・ドラッグ＆ドロップ状態
    enum class DragMode { None, CardMove, CardResizeLeft, CardResizeRight, ScrollBarThumb, PaletteCardDrag, CardTimelineDrag, RulerSeek, PianoNoteDrag, SplitDrag };
    DragMode m_dragMode = DragMode::None;

    // パート連動リンク（キー/モード/BPM の変更を同じ値のパートへ一括反映）。Ctrl 押下中は一時的に反転
    bool m_linkEnabled = false;
    bool IsPartLinkActive() const { return m_linkEnabled != ((GetKeyState(VK_CONTROL) & 0x8000) != 0); }
    // 直前にテキスト欄から追記できた入力（「戻す」で欄へ呼び戻す。保存はしない）
    std::wstring m_lastAppliedText;

    // ピアノロールのレイアウト（描画時に更新）とノートドラッグ状態
    D2D1_RECT_F m_prRect = {};
    int   m_prMinMidi = 0;
    float m_prNoteRowH = 0.0f;
    bool  m_prValid = false;
    float m_prZoomV = 1.0f;          // ピアノロール縦ズーム倍率 (1.0〜4.0)
    int   m_prScrollRows = 0;        // 縦ズーム時の縦スクロール量（行。正で上方向）
    int   m_selNotePc = -1;          // フォーカス中のノートの音名 (0〜11)。-1 は未選択
    float m_cardSplitRatio = 0.0f;   // コードカード領域の高さ比率。0 以下は自動
    bool  m_splitHover = false;      // 分割バー上にカーソルがある
    int   m_prDragPc = 0;            // ドラッグ中の音名 (0〜11)
    int   m_prDragStartPitch = 0;    // ドラッグ開始時のノート高さ (MIDI)
    int   m_prDragStartShift = 0;    // ドラッグ開始時のオクターブ移動量
    bool  m_prDragUndoPushed = false;
    int   m_prDragMin = 0;           // ドラッグ中に固定する表示音域（音域の自動調整による揺れ防止）
    int   m_prDragMax = 0;
    bool HitTestPianoRollNote(float x, float y, int& outBar, int& outChord, int& outPitch) const;
    void OnPianoNoteDrag(float y);
    int   m_dragBarIndex = -1;
    int   m_dragChordIndex = -1;
    float m_dragStartX = 0.0f;
    float m_dragStartY = 0.0f;
    float m_dragCurrentX = 0.0f;
    float m_dragCurrentY = 0.0f;
    bool  m_isPaletteDragging = false;
    ChordToken m_dragPaletteChord;
    int   m_dragChordStartTick = 0;
    int   m_dragChordEndTick = 0;
    int   m_dragChordStartGlobal = 0;
    int   m_dragChordEndGlobal = 0;
    std::vector<Bar> m_dragBaseBars;     // リサイズ開始時点のパートスナップショット
    float m_dragCardGrabOffsetX = 0.0f; // カード左端からのクリック位置オフセット

    // 再生状態 (tick時間管理)
    bool   m_isPlaying = false;
    bool   m_isLooping = false;
    bool   m_isMergedView = false;
    double m_playbackTick = 0.0;
    int    m_lastSoundedChordUid = -1;
    std::chrono::steady_clock::time_point m_lastPlaybackTime;

    // 音声・ボイシング設定
    VoicingStyle m_selectedVoicing = VoicingStyle::RootPosition;
    int m_baseOctave = 4;
    int m_bassOctaveMode = 0;
    int m_inputGridTicks = TICKS_PER_BEAT;      // コード入力時の音価グリッド
    int m_timelineGridTicks = TICKS_PER_BEAT;   // タイムラインのスナップ/表示グリッド

    // 右ペインのアコーディオン開閉状態
    bool m_accSuggestionsOpen = true;
    bool m_accBorrowOpen = true;
    bool m_accSecondaryOpen = true;
    bool m_accTemplatesOpen = true;

    // 左ペイン・カスタムコードビルダー状態
    PitchClass m_customRoot = PitchClass::C;
    std::string m_customSuffix = "";
    int8_t m_customTension = 0;
    PitchClass m_customBass = PitchClass::Unknown;
    int m_diatonicChordTypeTab = 0; // 0=3和音 / 1=7th / 2以上=「その他」バリエーション (MusicEngine::GetDiatonicChordsByTab の tabIndex)
    bool m_accCustomBuilderOpen = true;

    // 表示切り替え
    bool m_showPianoRoll = true;
    bool m_showKeyboard = true;
    bool m_showRightPane = true;

    // モーダルダイアログ状態
    ModalType m_activeModal = ModalType::None;
    int m_settingLanguage = 0;
    int m_settingZoomStyle = 0;
    int m_selectedTmplCategoryIndex = 0;
    int m_selectedTmplIndex = 0;
    int m_tmplListScroll = 0;
    int m_helpActiveTab = 0;
    int m_helpKbCategory = 0;   // キーボードタブの表示カテゴリ（再生/選択/編集/ファイル/表示）
    int m_helpMouseCategory = 0; // マウスタブの表示カテゴリ（カード/ピアノロール/ホイール/画面ツール/リンク）
    int m_contextPartIndex = -1;
    int m_renamePartIndex = -1;
    int m_renameMarkerTick = -1;  // >0: RenamePart モーダルをマーカー編集（その tick）として使用中
    int m_contextMarkerTick = -1; // ルーラー右クリックメニューの対象 tick
    std::wstring m_renamePartName;
    bool m_isCardResizingHover = false;

    // テンプレート追加・編集サブダイアログ状態
    bool m_tmplEditorOpen = false;
    bool m_tmplIsEditingExisting = false;
    std::string m_tmplEditId;
    std::wstring m_tmplEditName;
    std::wstring m_tmplEditProg;
    std::wstring m_tmplEditDesc;

    // プロジェクト保存・自動バックアップ・ダッシュボード設定
    std::wstring m_currentProjectPath;
    std::string m_projectTitle = "MyProgression";
    bool m_isDirty = false;
    std::vector<std::wstring> m_recentFiles;
    std::wstring m_projectDirectory;
    std::wstring m_autoBackupDirectory;
    bool m_autoBackupInProjectDir = true;
    bool m_showDashboardOnStartup = true;
    int m_dashboardSelectedRecentIndex = -1;
    std::wstring m_dashNewName = L"MyProgression"; // ダッシュボード: 新規プロジェクト名
    std::wstring m_tipText;          // 上段Tipsエリアに表示するアイコンボタンの説明
    bool m_mouseTracking = false;    // WM_MOUSELEAVE 追跡中
    std::wstring m_statusMessage;
    std::chrono::steady_clock::time_point m_statusMessageTime;

    // タップテンポ測定状態
    std::vector<std::chrono::steady_clock::time_point> m_tapTimes;
    int m_measuredBpm = 120;
    bool m_tapBlinked = false;
    std::chrono::steady_clock::time_point m_lastTapBlinkTime;

    // Undo / Redo スタック
    struct UndoSnapshot {
        std::vector<Part> parts;
        int activePartIndex;
    };
    std::vector<UndoSnapshot> m_undoStack;
    std::vector<UndoSnapshot> m_redoStack;
};

} // namespace clp
