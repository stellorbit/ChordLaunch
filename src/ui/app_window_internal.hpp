#pragma once
#include "app_window.hpp"
#include "theme.hpp"
#include "i18n.hpp"
#include "progression_parser.hpp"
#include "timeline_edit.hpp"
#include "midi_builder.hpp"
#include "ole_dnd.hpp"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cmath>

namespace clp {

#define IDM_FILE_NEW         1001
#define IDM_FILE_OPEN        1002
#define IDM_FILE_DASHBOARD   1007
#define IDM_FILE_SAVE        1003
#define IDM_FILE_SAVEAS      1004
#define IDM_FILE_EXPORT_MIDI 1005
#define IDM_FILE_EXIT        1006
#define IDM_FILE_MRU_BASE    1100 // 1100..1110 for MRU items

#define IDM_EDIT_UNDO        1011
#define IDM_EDIT_REDO        1012
#define IDM_EDIT_DUPLICATE   1013
#define IDM_EDIT_DELETE      1014
#define IDM_EDIT_SELECTALL   1015
#define IDM_EDIT_CLEARALL    1016
#define IDM_EDIT_SPLIT       1017
#define IDM_EDIT_OCTAVE_UP   1018
#define IDM_EDIT_OCTAVE_DOWN 1019
#define IDM_EDIT_OCTAVE_RESET 1020
#define IDM_EDIT_CUT         1026
#define IDM_EDIT_COPY        1027
#define IDM_EDIT_PASTE       1028
#define IDM_EDIT_AUTO_INVERT 1029

#define IDM_VIEW_PIANOROLL   1021
#define IDM_VIEW_RIGHTPANE   1022
#define IDM_VIEW_ZOOMIN      1023
#define IDM_VIEW_ZOOMOUT     1024
#define IDM_VIEW_ZOOMRESET   1025

#define IDM_PLAY_PLAYPAUSE   1031
#define IDM_PLAY_STOP        1032
#define IDM_PLAY_LOOP        1033
#define IDM_PLAY_ALL         1034

#define IDM_TOOL_TEMPLATES   1041
#define IDM_TOOL_SETTINGS    1042
#define IDM_TOOL_HELP        1043
#define IDM_TOOL_MERGE_NEW   1044
#define IDM_TOOL_ABOUT       1045
#define IDM_TOOL_LICENSE     1046

// プルダウンメニュー用コマンドID
#define IDM_KEY_BASE         3000
#define IDM_SCALE_BASE       3100
#define IDM_VOICING_BASE     3200
#define IDM_BASS_BASE        3300
#define IDM_GRID_BASE        3400
#define IDM_INPUT_GRID_BASE  3420
#define IDM_PRESET_BASE      3500
#define IDM_DIA_VARIANT_BASE 3550
#define IDM_VST_BASE         3900   // 3900..3999: スキャン済み VST3 音源の選択 (最大 100 件)
#define IDM_VST_MAX          100
#define IDM_VST_SCAN         3800
#define IDM_VST_ADDDIR       3801
#define IDM_VST_EDITOR       3802
#define WM_APP_VST_SCAN_DONE (WM_APP + 1)
#define IDM_CTX_PART_DUP     3601
#define IDM_CTX_PART_DEL     3602
#define IDM_CTX_PART_LEFT    3603
#define IDM_CTX_PART_RIGHT   3604
#define IDM_CTX_PART_RENAME  3605
#define IDM_CTX_MARKER_EDIT  3606
#define IDM_CTX_MARKER_DEL   3607
#define IDM_EDIT_ADD_MARKER  3608
#define IDM_CTX_CARD_INV0    3700
#define IDM_CTX_CARD_INV1    3701
#define IDM_CTX_CARD_INV2    3702
#define IDM_CTX_CARD_INV3    3703
#define IDM_CTX_CARD_BASS_NONE 3710
#define IDM_CTX_CARD_BASS_3RD  3711
#define IDM_CTX_CARD_BASS_5TH  3712
#define IDM_CTX_CARD_BASS_7TH  3713
#define IDM_CTX_CARD_BASS_BASE 3720
#define IDM_CTX_CARD_OCT_UP    3730
#define IDM_CTX_CARD_OCT_DOWN  3731
#define IDM_CTX_CARD_OCT_RESET 3732
// 範囲で受ける VST の番号は、カード操作の番号と重ねない
static_assert(IDM_VST_BASE > IDM_CTX_CARD_OCT_RESET);

#define IDC_TEXT_EDIT        2001
#define IDC_FIELD_BASE       2010 // モーダル内の入力欄（FieldId を加算）
#define TIMER_ID_AUTOBACKUP  2050

inline std::wstring ToWString(std::string_view str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
    std::wstring result(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), result.data(), size);
    return result;
}

inline std::string ToUtf8String(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
    std::string result(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), result.data(), size, nullptr, nullptr);
    return result;
}

// グローバルメモリ上の UTF-16 文字列を読む。他アプリが置くクリップボードのデータは NUL 終端とは限らないため、
// GlobalSize を上限にする。無効なハンドルや 1 文字に満たないサイズは空文字列を返す。
inline std::wstring ReadGlobalWideText(HANDLE hData) {
    if (!hData) return L"";
    const size_t maxChars = GlobalSize(hData) / sizeof(wchar_t);
    if (maxChars == 0) return L"";
    const wchar_t* pText = static_cast<const wchar_t*>(GlobalLock(hData));
    if (!pText) return L"";
    struct Unlocker {
        HANDLE handle;
        ~Unlocker() { GlobalUnlock(handle); }
    } unlocker{ hData };
    return std::wstring(pText, wcsnlen(pText, maxChars));
}

inline bool PtInRectF(const D2D1_RECT_F& rc, float x, float y) {
    return (x >= rc.left && x <= rc.right && y >= rc.top && y <= rc.bottom);
}

// ---------------------------------------------------------------------------
// 共通レイアウト算出（描画とヒットテストが同じ矩形を使い、座標のズレを根絶する）
// ---------------------------------------------------------------------------

// n列グリッドの1セル。右端が必ず innerW に一致するよう幅を均等割りする。
inline D2D1_RECT_F GridCellRect(float left, float innerW, int cols, int col, float top, float h, float gap) {
    float w = (innerW - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    float x = left + static_cast<float>(col) * (w + gap);
    return D2D1::RectF(x, top, x + w, top + h);
}

// ツールバー（上段: 再生系・保存系 / 下段: ラベル＋プルダウン群）
struct ToolbarLayout {
    // 「ファイル」「再生」「書き出し」の3群。右端に補助（テンプレート・ヘルプ・設定）
    D2D1_RECT_F fileNew, fileOpen, fileSave;
    D2D1_RECT_F play, stop, loop;
    D2D1_RECT_F counter;
    D2D1_RECT_F midiSave, dawDrag, templates, help, settings;
};
inline ToolbarLayout ComputeToolbarLayout(float width) {
    ToolbarLayout L{};
    const float r1Y = 5.0f, r1H = 28.0f;
    const float gap = 4.0f;

    // 幅に余裕があるときだけ、新規・開く・保存・設定にも文字を出す
    const bool wide = width >= 1280.0f;
    const float fileW = wide ? 56.0f : 32.0f;
    const float settingsW = wide ? 72.0f : 32.0f;

    // 左端: ファイル
    float x = 12.0f;
    L.fileNew  = D2D1::RectF(x, r1Y, x + fileW, r1Y + r1H); x += fileW + gap;
    L.fileOpen = D2D1::RectF(x, r1Y, x + fileW, r1Y + r1H); x += fileW + gap;
    L.fileSave = D2D1::RectF(x, r1Y, x + fileW, r1Y + r1H);

    // 中央: 再生 [停止][再生] 小節/拍カウンター [ループ]（再生ボタンはカウンターの左隣）
    const float counterW = 124.0f;
    float counterX = (width - counterW) * 0.5f;
    L.counter = D2D1::RectF(counterX, r1Y, counterX + counterW, r1Y + r1H);
    L.play = D2D1::RectF(counterX - gap - 32.0f, r1Y, counterX - gap, r1Y + r1H);
    L.stop = D2D1::RectF(L.play.left - gap - 32.0f, r1Y, L.play.left - gap, r1Y + r1H);
    L.loop = D2D1::RectF(counterX + counterW + gap, r1Y, counterX + counterW + gap + 32.0f, r1Y + r1H);

    // 右側: 書き出しと補助（右端から順に）
    float rx = width - 12.0f;
    rx -= settingsW; L.settings = D2D1::RectF(rx, r1Y, rx + settingsW, r1Y + r1H); rx -= gap;
    rx -= 72.0f;  L.help      = D2D1::RectF(rx, r1Y, rx + 72.0f,  r1Y + r1H); rx -= gap;
    // アイコン付きボタンは英語表記でも文字が詰まらないよう、アイコン分の余白を含めた幅にする
    rx -= 100.0f; L.templates = D2D1::RectF(rx, r1Y, rx + 100.0f, r1Y + r1H); rx -= gap;
    rx -= 128.0f; L.dawDrag   = D2D1::RectF(rx, r1Y, rx + 128.0f, r1Y + r1H); rx -= gap;
    rx -= 108.0f; L.midiSave  = D2D1::RectF(rx, r1Y, rx + 108.0f, r1Y + r1H);
    return L;
}

// 左ペイン（上から: ダイアトニックコード → コード進行テキスト入力 → カスタムコードビルダー）
struct LeftPaneLayout {
    float pad, innerW, gap;
    float diaTitleY, tabY, tabH, cardY, cardH, sep1Y;
    float textTitleY, editY, editH, applyY, applyH, sep2Y;
    float builderHeaderY, builderTop;
    // ビルダー内（builderTop 起点の絶対Y）
    float rootsY, suffixY, tensionY, bassY, addY;
    float btnH, rowGap;
};

// builderOpen=false のときは、空く高さ（paneBottom の状態表示より上）をテキスト入力欄に回す
inline LeftPaneLayout ComputeLeftPaneLayout(float top, float paneW, bool builderOpen, float paneBottom) {
    LeftPaneLayout L{};
    L.pad = 16.0f;
    L.gap = 4.0f;
    L.innerW = paneW - L.pad * 2.0f;
    L.btnH = 20.0f;
    L.rowGap = 3.0f;

    float y = top + 5.0f;
    L.diaTitleY = y;           y += 17.0f;
    L.tabY = y; L.tabH = 21.0f; y += 24.0f;
    L.cardY = y; L.cardH = 38.0f; y += L.cardH * 2.0f + L.gap + 6.0f;
    L.sep1Y = y;               y += 4.0f;
    L.textTitleY = y;          y += 18.0f;
    L.editY = y; L.editH = 50.0f;
    if (!builderOpen) {
        // 入力欄の下に残すもの: 余白(4)・追記ボタン行(28)・区切り(4)・ビルダー見出し(22)・状態表示(26)
        constexpr float kBelowEdit = 4.0f + 28.0f + 4.0f + 22.0f + 26.0f; // 合計 84
        L.editH = std::max(L.editH, paneBottom - L.editY - kBelowEdit);
    }
    y += L.editH + 4.0f;
    L.applyY = y; L.applyH = 24.0f; y += 28.0f;
    L.sep2Y = y;               y += 4.0f;
    L.builderHeaderY = y;      y += 22.0f;
    L.builderTop = y;

    const float rowPair = L.btnH * 2.0f + L.rowGap;
    L.rootsY   = y;                          y += rowPair + 4.0f;
    L.suffixY  = y;                          y += rowPair + 4.0f;
    L.tensionY = y;                          y += L.btnH + 4.0f;
    L.bassY    = y;                          y += rowPair + 5.0f;
    L.addY     = y;
    return L;
}

// コードカード領域の高さ。ratio が 0 以下なら自動（利用可能高の28%、58〜80px）。
// 指定時は比率に従うが、カードは最低 58px、ピアノロールには最低 60px を残す。
inline float ComputeCardTrackHeight(float avail, float ratio) {
    constexpr float kMinCard = 58.0f;
    constexpr float kMinRoll = 60.0f;
    if (!(ratio > 0.0f) || !(avail > 0.0f)) {
        return std::clamp(std::floor(avail * 0.28f), kMinCard, 80.0f);
    }
    return std::clamp(std::floor(avail * ratio), kMinCard, std::max(kMinCard, avail - kMinRoll));
}

// ドラッグで得たカード領域の高さ（px）を、保存用の比率へ変換する（描画側と同じ範囲に丸める）
inline float CardSplitRatioFromHeight(float desiredH, float avail) {
    constexpr float kMinCard = 58.0f;
    constexpr float kMinRoll = 60.0f;
    if (!(avail > 0.0f)) return 0.0f;
    return std::clamp(desiredH, kMinCard, std::max(kMinCard, avail - kMinRoll)) / avail;
}

// ピアノロールの表示窓（縦ズーム・縦スクロール適用後）。baseMin〜baseMax が自動算出した全音域。
struct PianoRollWindow {
    int minMidi;
    int maxMidi;
    int scrollRows; // 有効範囲へ丸めた縦スクロール量（正で上方向）
};

inline PianoRollWindow ComputePianoRollWindow(int baseMin, int baseMax, float zoom, int scrollRows) {
    const int baseRows = std::max(1, baseMax - baseMin + 1);
    int visRows = baseRows;
    if (zoom > 1.0f) {
        visRows = std::clamp(static_cast<int>(std::lround(static_cast<float>(baseRows) / zoom)), std::min(6, baseRows), baseRows);
    }
    if (visRows >= baseRows) return { baseMin, baseMin + baseRows - 1, 0 };
    const int slack = baseRows - visRows;
    const int startOff = std::clamp(slack / 2 + scrollRows, 0, slack);
    return { baseMin + startOff, baseMin + startOff + visRows - 1, startOff - slack / 2 };
}

inline std::string StripLeadingEmoji(std::string_view s) {
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == ' ') {
            ++i;
            break;
        }
        if (c >= 0xF0 || (i + 2 < s.size() && c == 0xE2) || (i + 2 < s.size() && c == 0xEF)) {
            if (c >= 0xF0) i += 4;
            else i += 3;
        } else {
            break;
        }
    }
    while (i < s.size() && s[i] == ' ') ++i;
    return (i < s.size()) ? std::string(s.substr(i)) : std::string(s);
}

inline std::wstring GetLocalizedCategoryName(std::string_view rawCat, bool isEn) {
    std::string stripped = StripLeadingEmoji(rawCat);
    if (!isEn) return ToWString(stripped);
    if (stripped == "ポップス・アニソン") return L"J-Pop / Anime";
    if (stripped == "EDM / クラブミュージック") return L"EDM / Club Music";
    if (stripped == "ユーロビート") return L"Eurobeat";
    if (stripped == "フュージョン") return L"Fusion";
    if (stripped == "City Pop・Neo Soul") return L"City Pop / Neo Soul";
    if (stripped == "Jazz・Lo-Fi") return L"Jazz / Lo-Fi";
    if (stripped == "Rock・Punk") return L"Rock / Punk";
    if (stripped == "ユーザー定義") return L"User Custom";
    return ToWString(stripped);
}

// テキスト入力欄の下の「末尾に追加」と「戻す」。left はペイン内の左端X
constexpr float kRecallButtonWidth = 52.0f;
inline D2D1_RECT_F AppendButtonRect(const LeftPaneLayout& L, float left) {
    return D2D1::RectF(left, L.applyY, left + L.innerW - kRecallButtonWidth - L.gap, L.applyY + L.applyH);
}
inline D2D1_RECT_F RecallButtonRect(const LeftPaneLayout& L, float left) {
    return D2D1::RectF(left + L.innerW - kRecallButtonWidth, L.applyY, left + L.innerW, L.applyY + L.applyH);
}

// パート名・マーカー名の入力枠（body はモーダル本文の矩形）
inline D2D1_RECT_F RenameBoxRect(const D2D1_RECT_F& body) {
    return D2D1::RectF(body.left + 16.0f, body.top + 44.0f, body.right - 16.0f, body.top + 88.0f);
}

// テンプレート追加・編集パネル（中央の固定寸法）と、その入力枠（0:名前 1:進行 2:説明）
constexpr float kTmplFormWidth = 520.0f;
constexpr float kTmplFormHeight = 340.0f;
inline D2D1_RECT_F TemplateFieldRect(const D2D1_RECT_F& body, int index) {
    const float fx = (body.left + body.right - kTmplFormWidth) * 0.5f;
    const float fy = (body.top + body.bottom - kTmplFormHeight) * 0.5f;
    const float y = fy + 70.0f + 62.0f * static_cast<float>(index);
    return D2D1::RectF(fx + 20.0f, y, fx + kTmplFormWidth - 20.0f, y + 32.0f);
}

// タイムラインの横幅（1拍あたりの px）の範囲。−／＋、ホイール、キー、「全体」で共通
constexpr float kMinPixelsPerBeat = 8.0f;
constexpr float kMaxPixelsPerBeat = 140.0f;

// 目盛り線が詰まりすぎないように、1小節の分割数を間引く（吸着の単位は変えない）
inline int VisibleGridDivisions(int divisions, float barWidth) {
    while (divisions > 1 && barWidth / static_cast<float>(divisions) < 6.0f) divisions /= 2;
    return divisions;
}

// これより細いカードには削除の × を出さない
constexpr float kCardCloseMinWidth = 28.0f;

// 選択中のパートタブに出す鉛筆（名称変更）。狭いタブには出さない
constexpr float kTabPencilMinWidth = 60.0f;
constexpr float kTabPencilWidth = 18.0f;

// 下部の帯の操作ボタン。鍵盤表示中は上段に表示切替と横幅、下段に「先頭」「全体」を置く
// 下段の鍵盤の幅。右側のコード情報（長さと構成音）が省略されない幅を残す
inline float DockKeyboardWidth(float centerWidth) {
    const float wide = std::min(360.0f, centerWidth * 0.45f);
    return std::max(std::min(wide, centerWidth - 378.0f), std::min(wide, 180.0f));
}

struct DockControlRects { D2D1_RECT_F keyboard, zoomLabel, minus, plus, home, fit; };
inline DockControlRects ComputeDockControls(float x, float y, float width, float height, bool keyboardShown) {
    const float right = x + width;
    const float zoomX = right - 84.0f;
    const float mainY = keyboardShown ? y + 8.0f : y + (height - 22.0f) * 0.5f;
    DockControlRects r{};
    r.keyboard  = D2D1::RectF(right - 136.0f, mainY, right - 104.0f, mainY + 22.0f);
    r.zoomLabel = D2D1::RectF(zoomX - 18.0f, mainY, zoomX + 22.0f, mainY + 22.0f);
    r.minus     = D2D1::RectF(zoomX + 22.0f, mainY, zoomX + 46.0f, mainY + 22.0f);
    r.plus      = D2D1::RectF(zoomX + 50.0f, mainY, zoomX + 74.0f, mainY + 22.0f);
    if (keyboardShown) {
        const float rowY = y + height - 30.0f;
        r.home = D2D1::RectF(right - 102.0f, rowY, right - 58.0f, rowY + 22.0f);
        r.fit  = D2D1::RectF(right - 54.0f, rowY, right - 10.0f, rowY + 22.0f);
    } else {
        r.home = D2D1::RectF(right - 232.0f, mainY, right - 188.0f, mainY + 22.0f);
        r.fit  = D2D1::RectF(right - 184.0f, mainY, right - 140.0f, mainY + 22.0f);
    }
    return r;
}

// 環境設定の1行目。左に表示言語、右にテーマ（描画とクリックで共通）
struct SettingsTopRects { D2D1_RECT_F ja, en, themeTitle, themeSystem, themeLight, themeDark; };
inline SettingsTopRects ComputeSettingsTopRects(const D2D1_RECT_F& body) {
    auto button = [&](float left, float right) { return D2D1::RectF(left, body.top + 12.0f, right, body.top + 42.0f); };
    SettingsTopRects r{};
    r.ja          = button(body.left + 144.0f, body.left + 244.0f);
    r.en          = button(body.left + 250.0f, body.left + 340.0f);
    r.themeTitle  = D2D1::RectF(body.right - 344.0f, body.top + 16.0f, body.right - 292.0f, body.top + 36.0f);
    r.themeSystem = button(body.right - 288.0f, body.right - 150.0f);
    r.themeLight  = button(body.right - 144.0f, body.right - 82.0f);
    r.themeDark   = button(body.right - 76.0f, body.right - 14.0f);
    return r;
}

// パートタブ直下の帯（表示中のパートのキー・スケール・BPM・TAP・全パートへの反映）
constexpr float kPartBandHeight = 32.0f;
struct PartBandLayout { D2D1_RECT_F keyLbl, key, scale, bpmLbl, bpmVal, spinUp, spinDown, tap, link; float sepX; };
inline PartBandLayout ComputePartBand(float left, float top, float width) {
    PartBandLayout r{};
    const float y = top + 4.0f, h = 24.0f;
    float x = left + 8.0f;
    auto box = [&](float w) { const D2D1_RECT_F rc = D2D1::RectF(x, y, x + w, y + h); x += w; return rc; };
    r.keyLbl = box(28.0f);
    r.key = box(44.0f);     x += 8.0f;
    r.scale = box(112.0f);  x += 8.0f;
    r.sepX = x;             x += 8.0f;
    r.bpmLbl = box(34.0f);
    r.bpmVal = box(40.0f);  x += 2.0f;
    r.spinUp   = D2D1::RectF(x, y, x + 18.0f, y + h * 0.5f - 1.0f);
    r.spinDown = D2D1::RectF(x, y + h * 0.5f + 1.0f, x + 18.0f, y + h);
    x += 22.0f;
    r.tap = box(44.0f);     x += 8.0f;
    r.link = D2D1::RectF(std::max(x, left + width - 168.0f), y, left + width - 8.0f, y + h);
    return r;
}

// パートタブの並びと、右に置く［＋パート］［結合］［通し再生］［右ペインを開く］
struct PartTabLayout { float startX, tabW; D2D1_RECT_F add, merge, playAll, expand; bool compact; };
inline PartTabLayout ComputePartTabLayout(float left, float width, float top, float barHeight, size_t partCount, bool rightShown) {
    PartTabLayout r{};
    const float rightReserve = rightShown ? 8.0f : 126.0f;
    const float availTotalW = std::max(200.0f, width - 8.0f - rightReserve);
    const float tabs = static_cast<float>(partCount == 0 ? 1 : partCount);
    r.compact = availTotalW < tabs * 86.0f + 276.0f;
    const float addW = r.compact ? 32.0f : 66.0f;
    const float mergeW = r.compact ? 32.0f : 104.0f;
    const float playW = r.compact ? 32.0f : 92.0f;
    const float availTabsW = std::max(120.0f, availTotalW - addW - mergeW - playW - 14.0f);
    r.tabW = std::clamp((availTabsW - tabs * 3.0f) / tabs, 32.0f, 120.0f);
    r.startX = left + 8.0f;
    const float y0 = top + 3.0f, y1 = top + barHeight - 3.0f;
    // パートが多くて並びきらないときも、ボタンは右端に残す（タブより手前に描き、当たり判定も先）
    const float addX = std::min(r.startX + static_cast<float>(partCount) * (r.tabW + 3.0f) + 2.0f,
                                left + width - rightReserve - addW - 4.0f - mergeW - 4.0f - playW);
    r.add = D2D1::RectF(addX, y0, addX + addW, y1);
    r.merge = D2D1::RectF(r.add.right + 4.0f, y0, r.add.right + 4.0f + mergeW, y1);
    r.playAll = D2D1::RectF(r.merge.right + 4.0f, y0, r.merge.right + 4.0f + playW, y1);
    r.expand = D2D1::RectF(left + width - 120.0f, y0, left + width - 8.0f, y1);
    return r;
}

// 右ペイン上部: 選択中コードの欄（未選択でも高さは変えない）
struct InspectorLayout {
    D2D1_RECT_F title, close, split, duplicate, remove, invLbl, inv[4], autoInv, octLbl, octDown, octVal, octUp, lenLbl, len, bassLbl, bass;
    float bottom;
};
inline InspectorLayout ComputeInspector(float left, float top, float paneW) {
    InspectorLayout r{};
    const float x0 = left + 12.0f, w = paneW - 24.0f;
    float y = top + 6.0f;
    r.title = D2D1::RectF(x0, y, x0 + w - 56.0f, y + 20.0f);
    r.close = D2D1::RectF(x0 + w - 52.0f, y, x0 + w, y + 20.0f);
    y += 24.0f;
    const float third = (w - 8.0f) / 3.0f;
    r.split     = D2D1::RectF(x0, y, x0 + third, y + 22.0f);
    r.duplicate = D2D1::RectF(x0 + third + 4.0f, y, x0 + third * 2.0f + 4.0f, y + 22.0f);
    r.remove    = D2D1::RectF(x0 + third * 2.0f + 8.0f, y, x0 + w, y + 22.0f);
    y += 26.0f;
    r.invLbl = D2D1::RectF(x0, y, x0 + 52.0f, y + 22.0f);
    const float invW = (w - 56.0f - 16.0f) / 5.0f;
    for (int n = 0; n < 4; ++n) {
        const float ix = x0 + 56.0f + n * (invW + 4.0f);
        r.inv[n] = D2D1::RectF(ix, y, ix + invW, y + 22.0f);
    }
    r.autoInv = D2D1::RectF(x0 + w - invW, y, x0 + w, y + 22.0f);
    y += 26.0f;
    r.octLbl  = D2D1::RectF(x0, y, x0 + 64.0f, y + 22.0f);
    r.octDown = D2D1::RectF(x0 + 66.0f, y, x0 + 88.0f, y + 22.0f);
    r.octVal  = D2D1::RectF(x0 + 90.0f, y, x0 + 116.0f, y + 22.0f);
    r.octUp   = D2D1::RectF(x0 + 118.0f, y, x0 + 140.0f, y + 22.0f);
    r.lenLbl  = D2D1::RectF(x0 + 146.0f, y, x0 + 176.0f, y + 22.0f);
    r.len     = D2D1::RectF(x0 + 178.0f, y, x0 + w, y + 22.0f);
    y += 26.0f;
    r.bassLbl = D2D1::RectF(x0, y, x0 + 68.0f, y + 22.0f);
    r.bass    = D2D1::RectF(x0 + 72.0f, y, x0 + w, y + 22.0f);
    r.bottom = y + 26.0f;
    return r;
}

// 右ペインの「提案」「音と入力」の切り替えと 3和音／7th
struct RightTabsLayout { D2D1_RECT_F ideas, sound, triad, seventh; float contentTop; };
inline RightTabsLayout ComputeRightTabs(float left, float mainY, float paneW) {
    RightTabsLayout r{};
    const float x0 = left + 12.0f, w = paneW - 24.0f;
    const float y = ComputeInspector(left, mainY, paneW).bottom + 4.0f;
    r.ideas   = D2D1::RectF(x0, y, x0 + 60.0f, y + 22.0f);
    r.sound   = D2D1::RectF(x0 + 62.0f, y, x0 + 156.0f, y + 22.0f);
    r.triad   = D2D1::RectF(x0 + w - 74.0f, y, x0 + w - 32.0f, y + 22.0f);
    r.seventh = D2D1::RectF(x0 + w - 30.0f, y, x0 + w, y + 22.0f);
    r.contentTop = y + 28.0f;
    return r;
}

// 「提案」の中身。描画・クリック・ダブルクリックで共通
struct IdeaLayout { D2D1_RECT_F head[4], suggestion[4], borrowed[6], secondary[5], templates[6]; float bottom, maxScroll; };
inline IdeaLayout ComputeIdeaLayout(float left, float paneW, float top, const bool (&open)[4]) {
    IdeaLayout r{};
    const float x0 = left + 12.0f, w = paneW - 24.0f;
    float y = top;
    auto header = [&](int section) { r.head[section] = D2D1::RectF(x0, y, x0 + w, y + 21.0f); y += 24.0f; };
    auto grid = [&](D2D1_RECT_F* cells, int count, int columns) {
        const float cw = (w - (columns - 1) * 4.0f) / columns;
        for (int n = 0; n < count; ++n) {
            const float cx = x0 + (n % columns) * (cw + 4.0f);
            const float cy = y + (n / columns) * 42.0f;
            cells[n] = D2D1::RectF(cx, cy, cx + cw, cy + 38.0f);
        }
        y += ((count + columns - 1) / columns) * 42.0f - 4.0f + 7.0f;
    };
    header(0); if (open[0]) grid(r.suggestion, 4, 4);
    header(1); if (open[1]) grid(r.borrowed, 6, 3);
    header(2); if (open[2]) grid(r.secondary, 5, 3);
    header(3);
    if (open[3]) {
        for (auto& row : r.templates) { row = D2D1::RectF(x0, y, x0 + w, y + 22.0f); y += 25.0f; }
    }
    r.bottom = y;
    return r;
}
// scroll を収まる範囲に直してから、スクロール後の配置を返す
inline IdeaLayout ComputeScrolledIdeas(float left, float paneW, float contentTop, float paneBottom,
                                       const bool (&open)[4], float& scroll) {
    const float maxScroll = std::max(0.0f, ComputeIdeaLayout(left, paneW, contentTop, open).bottom - paneBottom);
    scroll = std::clamp(scroll, 0.0f, maxScroll);
    IdeaLayout r = ComputeIdeaLayout(left, paneW, contentTop - scroll, open);
    r.maxScroll = maxScroll;
    return r;
}

// 「音と入力」の行（音色、ボイシング、ベース、音符の長さ、吸着）
struct SoundPanelLayout { D2D1_RECT_F label[5], value[5]; };
inline SoundPanelLayout ComputeSoundPanel(float left, float paneW, float top) {
    SoundPanelLayout r{};
    const float x0 = left + 12.0f, w = paneW - 24.0f;
    for (int n = 0; n < 5; ++n) {
        const float y = top + n * 30.0f;
        r.label[n] = D2D1::RectF(x0, y, x0 + 80.0f, y + 24.0f);
        r.value[n] = D2D1::RectF(x0 + 84.0f, y, x0 + w, y + 24.0f);
    }
    return r;
}

// 右ペインの定番テンプレート行にある「挿入」ボタン
inline D2D1_RECT_F TemplateInsertRect(const D2D1_RECT_F& row) {
    return D2D1::RectF(row.right - 46.0f, row.top + 2.0f, row.right - 2.0f, row.bottom - 2.0f);
}

inline std::wstring GetLocalizedTemplateName(const ProgressionTemplate& t, bool isEn) {
    if (!isEn || t.isUserCustom) return ToWString(t.name);
    if (t.id == "oudo") return L"Royal Road (4536)";
    if (t.id == "marusa") return L"Just The Two of Us Loop";
    if (t.id == "komuro") return L"Komuro Progression (6451)";
    if (t.id == "canon") return L"Canon Progression";
    if (t.id == "pop-punk-four") return L"4-Chord Pop (Let It Be)";
    if (t.id == "cycle") return L"Turnaround (1625)";
    if (t.id == "confirmation-anime") return L"Confirmation Cadence";
    if (t.id == "jpop-emotional") return L"Youth Emotional Chorus";
    if (t.id == "subdominant-minor") return L"Subdominant Minor Cadence";
    if (t.id == "jrock-drive") return L"Fast J-Rock Drive";
    if (t.id == "anison-climax") return L"Anime Climax Chorus";
    if (t.id == "future-bass-kawaii") return L"Future Bass 7th Loop";
    if (t.id == "future-bass-emotional") return L"Future Bass Emotional";
    if (t.id == "progressive-house-anthem") return L"Festival Anthem (Avicii Style)";
    if (t.id == "progressive-house-buildup") return L"Progressive Buildup";
    if (t.id == "melodic-dubstep-illenium") return L"Melodic Dubstep (Illenium Style)";
    if (t.id == "deep-house-minimal") return L"Deep House Minor";
    if (t.id == "deep-house-classic") return L"90s Club Groove";
    if (t.id == "synthwave-retro") return L"80s Synthwave Riff";
    if (t.id == "synthwave-outrun") return L"Outrun Night Drive";
    if (t.id == "eurobeat-initial-d") return L"Initial D Classic Eurobeat";
    if (t.id == "eurobeat-hyper") return L"Hyper Eurobeat";
    if (t.id == "eurobeat-dejavu") return L"Melodic Euro (Deja Vu Cadence)";
    if (t.id == "eurobeat-parapara") return L"90s ParaPara (Night of Fire)";
    if (t.id == "fusion-t-square") return L"T-SQUARE Style Fusion";
    if (t.id == "fusion-casiopea") return L"CASIOPEA Style Slap Funk";
    if (t.id == "fusion-modern") return L"Modern Fusion Tension";
    if (t.id == "fusion-mellow-cruising") return L"Mellow Fusion Ballad";
    if (t.id == "citypop-breeze") return L"80s City Pop Loop";
    if (t.id == "neosoul-groove") return L"Neo Soul Smooth (2-5-1-6)";
    if (t.id == "backdoor-prog") return L"Backdoor Cadence (bVII7-I)";
    if (t.id == "jazz-two-five-one") return L"Major II-V-I";
    if (t.id == "minor-two-five-one") return L"Minor ii-V-i";
    if (t.id == "autumn-cadence") return L"Autumn Leaves Progression";
    if (t.id == "greenday-punk") return L"Punk Rock Anthem";
    if (t.id == "grunge-loop") return L"Grunge / Alternative";
    if (t.id == "hardrock-riff") return L"Hard Rock Minor Riff";
    return ToWString(t.name);
}

inline std::wstring GetLocalizedTemplateDesc(const ProgressionTemplate& t, bool isEn) {
    if (!isEn || t.isUserCustom) return ToWString(t.description);
    if (t.id == "oudo") return L"Most beloved J-Pop & Anime hit progression";
    if (t.id == "marusa") return L"Groovy Neo-Soul & R&B loop with III7 secondary dominant";
    if (t.id == "komuro") return L"Dramatic and driving 90s-modern hit progression";
    if (t.id == "canon") return L"Timeless emotional progression from Pachelbel's Canon";
    if (t.id == "pop-punk-four") return L"World's most famous 4-chord hit progression";
    if (t.id == "cycle") return L"Classic jazz & standard turnaround loop";
    if (t.id == "confirmation-anime") return L"Jazz-inspired emotional anime chorus cadence";
    if (t.id == "jpop-emotional") return L"Bright yet nostalgic J-Pop chorus progression";
    if (t.id == "subdominant-minor") return L"Bittersweet cadence using borrowed minor iv chord";
    if (t.id == "jrock-drive") return L"Upbeat minor progression ideal for intros and verses";
    if (t.id == "anison-climax") return L"Dramatic climax progression resolving strongly to I";
    if (t.id == "future-bass-kawaii") return L"Lush 7th voicings ideal for sidechain synth chords";
    if (t.id == "future-bass-emotional") return L"Uplifting wide synth stab progression";
    if (t.id == "progressive-house-anthem") return L"Evergreen mainstage festival singalong chords";
    if (t.id == "progressive-house-buildup") return L"Rising tension buildup leading into the drop";
    if (t.id == "melodic-dubstep-illenium") return L"Emotional piano & supersaw bass music progression";
    if (t.id == "deep-house-minimal") return L"Hypnotic minimal minor club loop";
    if (t.id == "deep-house-classic") return L"Soulful 90s house progression for organ & stabs";
    if (t.id == "synthwave-retro") return L"Retro-future progression for analog synth arps";
    if (t.id == "synthwave-outrun") return L"Cyberpunk night highway driving progression";
    if (t.id == "eurobeat-initial-d") return L"Explosive speed and melancholy of Super Eurobeat";
    if (t.id == "eurobeat-hyper") return L"High-energy Eurobeat chorus loop";
    if (t.id == "eurobeat-dejavu") return L"Dramatic III7 turnaround pulling back into the loop";
    if (t.id == "eurobeat-parapara") return L"Non-stop 90s dancefloor Eurobeat foundation";
    if (t.id == "fusion-t-square") return L"Refreshing 80s-90s Japanese instrumental fusion";
    if (t.id == "fusion-casiopea") return L"Tight 16-beat slap bass funk progression";
    if (t.id == "fusion-modern") return L"Sophisticated voicings with floating melody sense";
    if (t.id == "fusion-mellow-cruising") return L"Urban night cruising adult fusion ballad";
    if (t.id == "citypop-breeze") return L"Breezy urban tension chord progression";
    if (t.id == "neosoul-groove") return L"Smooth R&B / Neo-Soul 2-5-1-6 turnaround";
    if (t.id == "backdoor-prog") return L"Stylish resolution sliding from bVII7 to IMaj7";
    if (t.id == "jazz-two-five-one") return L"Essential cadence underlying all popular music";
    if (t.id == "minor-two-five-one") return L"Sophisticated minor cadence great for Lo-Fi HipHop";
    if (t.id == "autumn-cadence") return L"Iconic jazz standard circle-of-fifths progression";
    if (t.id == "greenday-punk") return L"Straightforward driving power-chord progression";
    if (t.id == "grunge-loop") return L"Raw alternative rock loop featuring bVII";
    if (t.id == "hardrock-riff") return L"Heavy minor riff progression for hard rock";
    return ToWString(t.description);
}

inline std::wstring NormalizePathString(const std::wstring& pathStr) {
    if (pathStr.empty()) return L"";
    std::wstring out;
    out.reserve(pathStr.size());
    bool prevSep = false;
    for (size_t i = 0; i < pathStr.size(); ++i) {
        wchar_t c = pathStr[i];
        if (c == L'\\' || c == L'/') {
            if (!prevSep || (i == 1 && out[0] == L'\\')) {
                out += L'\\';
            }
            prevSep = true;
        } else {
            out += c;
            prevSep = false;
        }
    }
    return out;
}

} // namespace clp
