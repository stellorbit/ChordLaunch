#pragma once
#include <d2d1.h>

namespace clp {

// 画面の色の一式。明色と暗色の2組から Theme::Apply で選ぶ
struct ThemeColors {
    D2D1_COLOR_F WindowBackground;
    D2D1_COLOR_F CardBackground;
    D2D1_COLOR_F CardHeaderBg;
    D2D1_COLOR_F CardHover;
    D2D1_COLOR_F CardActive;
    D2D1_COLOR_F CardSelected;
    D2D1_COLOR_F CardBorder;
    D2D1_COLOR_F CardBorderHover;
    D2D1_COLOR_F CardBorderFocus;
    D2D1_COLOR_F PillBorder;
    D2D1_COLOR_F TextPrimary;
    D2D1_COLOR_F TextSecondary;
    D2D1_COLOR_F TextMuted;
    D2D1_COLOR_F OnAccent;
    D2D1_COLOR_F AccentText;
    D2D1_COLOR_F AccentTextSelected;
    D2D1_COLOR_F IconFile;
    D2D1_COLOR_F IconPlayGroup;
    D2D1_COLOR_F IconExport;
    D2D1_COLOR_F IconMaterial;
    D2D1_COLOR_F IconAssist;
    D2D1_COLOR_F AccentWarm;
    D2D1_COLOR_F AccentPlay;
    D2D1_COLOR_F AccentStop;
    D2D1_COLOR_F StopText;
    D2D1_COLOR_F AccentAction;
    D2D1_COLOR_F Playhead;
    D2D1_COLOR_F LoopRangeFill;
    D2D1_COLOR_F RestBlockFill;
    D2D1_COLOR_F WhiteKey;
    D2D1_COLOR_F BlackKey;
    D2D1_COLOR_F ActiveKey;
    D2D1_COLOR_F ModalBackdrop;
    D2D1_COLOR_F ModalCardBg;
    D2D1_COLOR_F ModalCardBorder;
};

constexpr D2D1_COLOR_F ThemeRgb(unsigned int hex, float alpha = 1.0f) {
    return { static_cast<float>((hex >> 16) & 0xFF) / 255.0f, static_cast<float>((hex >> 8) & 0xFF) / 255.0f,
             static_cast<float>(hex & 0xFF) / 255.0f, alpha };
}

// Ver 2026.9.2 準拠のソフトで洗練されたライトテーマ（目に優しい淡いグレーベース＋白カード）
inline constexpr ThemeColors kLightColors = {
    .WindowBackground = { 0.965f, 0.961f, 0.973f, 1.0f },
    .CardBackground = { 1.000f, 1.000f, 1.000f, 1.0f },
    .CardHeaderBg = { 0.973f, 0.976f, 0.980f, 1.0f },
    .CardHover = { 0.945f, 0.965f, 1.000f, 1.0f },
    .CardActive = { 0.880f, 0.925f, 0.985f, 1.0f },
    .CardSelected = { 0.820f, 0.890f, 0.990f, 1.0f },
    .CardBorder = { 0.886f, 0.894f, 0.918f, 1.0f },
    .CardBorderHover = { 0.650f, 0.720f, 0.820f, 1.0f },
    .CardBorderFocus = { 0.231f, 0.510f, 0.965f, 1.0f },
    .PillBorder = { 0.820f, 0.835f, 0.859f, 1.0f },
    .TextPrimary = { 0.118f, 0.161f, 0.231f, 1.0f },
    .TextSecondary = { 0.392f, 0.455f, 0.545f, 1.0f },
    .TextMuted = { 0.373f, 0.420f, 0.494f, 1.0f },
    .OnAccent = { 0.965f, 0.961f, 0.973f, 1.0f },
    .AccentText = { 0.145f, 0.388f, 0.922f, 1.0f },
    .AccentTextSelected = { 0.145f, 0.388f, 0.922f, 1.0f },
    .IconFile = { 0.541f, 0.353f, 0.169f, 1.0f },
    .IconPlayGroup = { 0.086f, 0.639f, 0.290f, 1.0f },
    .IconExport = { 0.145f, 0.388f, 0.922f, 1.0f },
    .IconMaterial = { 0.706f, 0.325f, 0.122f, 1.0f },
    .IconAssist = { 0.392f, 0.455f, 0.545f, 1.0f },
    .AccentWarm = { 0.850f, 0.420f, 0.220f, 1.0f },
    .AccentPlay = { 0.086f, 0.639f, 0.290f, 1.0f },
    .AccentStop = { 0.863f, 0.149f, 0.149f, 1.0f },
    .StopText = { 0.863f, 0.149f, 0.149f, 1.0f },
    .AccentAction = { 0.145f, 0.388f, 0.922f, 1.0f },
    .Playhead = { 0.900f, 0.220f, 0.200f, 1.0f },
    .LoopRangeFill = { 0.231f, 0.510f, 0.965f, 0.12f },
    .RestBlockFill = { 0.940f, 0.940f, 0.945f, 1.0f },
    .WhiteKey = { 0.965f, 0.961f, 0.973f, 1.0f },
    .BlackKey = { 0.118f, 0.161f, 0.231f, 1.0f },
    .ActiveKey = { 0.980f, 0.750f, 0.450f, 1.0f },
    .ModalBackdrop = { 0.000f, 0.000f, 0.000f, 0.45f },
    .ModalCardBg = { 1.000f, 1.000f, 1.000f, 1.0f },
    .ModalCardBorder = { 0.800f, 0.820f, 0.850f, 1.0f },
};

// 暗色（黒を避けた、やや紫寄りの濃いグレー）。docs/ui-proposal/05-dark-mode.md
inline constexpr ThemeColors kDarkColors = {
    .WindowBackground = ThemeRgb(0x26252B),
    .CardBackground = ThemeRgb(0x302F36),
    .CardHeaderBg = ThemeRgb(0x2C2B32),
    .CardHover = ThemeRgb(0x373A46),
    .CardActive = ThemeRgb(0x33415C),
    .CardSelected = ThemeRgb(0x3A4D73),
    .CardBorder = ThemeRgb(0x45444D),
    .CardBorderHover = ThemeRgb(0x6B7A96),
    .CardBorderFocus = ThemeRgb(0x7AA7FF),
    .PillBorder = ThemeRgb(0x4E4D57),
    .TextPrimary = ThemeRgb(0xECEAF0),
    .TextSecondary = ThemeRgb(0xB6B3BF),
    .TextMuted = ThemeRgb(0x9B98A4),
    .OnAccent = ThemeRgb(0xFFFFFF),
    .AccentText = ThemeRgb(0x7AA7FF),
    .AccentTextSelected = ThemeRgb(0xA8C4FF),
    .IconFile = ThemeRgb(0xD2A679),
    .IconPlayGroup = ThemeRgb(0x5CC98A),
    .IconExport = ThemeRgb(0x7AA7FF),
    .IconMaterial = ThemeRgb(0xE8935F),
    .IconAssist = ThemeRgb(0xB6B3BF),
    .AccentWarm = ThemeRgb(0xB4531F),
    .AccentPlay = ThemeRgb(0x23824A),
    .AccentStop = ThemeRgb(0xC4423F),
    .StopText = ThemeRgb(0xFF7B72),
    .AccentAction = ThemeRgb(0x3D6FD1),
    .Playhead = ThemeRgb(0xFF6B61),
    .LoopRangeFill = ThemeRgb(0x7AA7FF, 0.22f),
    .RestBlockFill = ThemeRgb(0x2E2D33),
    .WhiteKey = ThemeRgb(0xD9D6DE),
    .BlackKey = ThemeRgb(0x1B1A1F),
    .ActiveKey = ThemeRgb(0xE8A862),
    .ModalBackdrop = ThemeRgb(0x000000, 0.60f),
    .ModalCardBg = ThemeRgb(0x302F36),
    .ModalCardBorder = ThemeRgb(0x55545E),
};

inline ThemeColors g_themeColors = kLightColors;

struct Theme {
    // 現在の配色を参照する。切り替えた後はブラシを作り直すこと
    static inline D2D1_COLOR_F& WindowBackground = g_themeColors.WindowBackground;
    static inline D2D1_COLOR_F& CardBackground = g_themeColors.CardBackground;
    static inline D2D1_COLOR_F& CardHeaderBg = g_themeColors.CardHeaderBg;
    static inline D2D1_COLOR_F& CardHover = g_themeColors.CardHover;
    static inline D2D1_COLOR_F& CardActive = g_themeColors.CardActive;
    static inline D2D1_COLOR_F& CardSelected = g_themeColors.CardSelected;
    static inline D2D1_COLOR_F& CardBorder = g_themeColors.CardBorder;
    static inline D2D1_COLOR_F& CardBorderHover = g_themeColors.CardBorderHover;
    static inline D2D1_COLOR_F& CardBorderFocus = g_themeColors.CardBorderFocus;
    static inline D2D1_COLOR_F& PillBorder = g_themeColors.PillBorder;
    static inline D2D1_COLOR_F& TextPrimary = g_themeColors.TextPrimary;
    static inline D2D1_COLOR_F& TextSecondary = g_themeColors.TextSecondary;
    static inline D2D1_COLOR_F& TextMuted = g_themeColors.TextMuted;
    static inline D2D1_COLOR_F& OnAccent = g_themeColors.OnAccent;
    static inline D2D1_COLOR_F& AccentText = g_themeColors.AccentText;
    static inline D2D1_COLOR_F& AccentTextSelected = g_themeColors.AccentTextSelected;
    static inline D2D1_COLOR_F& IconFile = g_themeColors.IconFile;
    static inline D2D1_COLOR_F& IconPlayGroup = g_themeColors.IconPlayGroup;
    static inline D2D1_COLOR_F& IconExport = g_themeColors.IconExport;
    static inline D2D1_COLOR_F& IconMaterial = g_themeColors.IconMaterial;
    static inline D2D1_COLOR_F& IconAssist = g_themeColors.IconAssist;
    static inline D2D1_COLOR_F& AccentWarm = g_themeColors.AccentWarm;
    static inline D2D1_COLOR_F& AccentPlay = g_themeColors.AccentPlay;
    static inline D2D1_COLOR_F& AccentStop = g_themeColors.AccentStop;
    static inline D2D1_COLOR_F& StopText = g_themeColors.StopText;
    static inline D2D1_COLOR_F& AccentAction = g_themeColors.AccentAction;
    static inline D2D1_COLOR_F& Playhead = g_themeColors.Playhead;
    static inline D2D1_COLOR_F& LoopRangeFill = g_themeColors.LoopRangeFill;
    static inline D2D1_COLOR_F& RestBlockFill = g_themeColors.RestBlockFill;
    static inline D2D1_COLOR_F& WhiteKey = g_themeColors.WhiteKey;
    static inline D2D1_COLOR_F& BlackKey = g_themeColors.BlackKey;
    static inline D2D1_COLOR_F& ActiveKey = g_themeColors.ActiveKey;
    static inline D2D1_COLOR_F& ModalBackdrop = g_themeColors.ModalBackdrop;
    static inline D2D1_COLOR_F& ModalCardBg = g_themeColors.ModalCardBg;
    static inline D2D1_COLOR_F& ModalCardBorder = g_themeColors.ModalCardBorder;

    static void Apply(bool dark) { g_themeColors = dark ? kDarkColors : kLightColors; }

    // メトリクス
    static constexpr float CardRadius = 6.0f;
    static constexpr float PillRadius = 18.0f;
    static constexpr float OuterPadding = 12.0f;
    static constexpr float ColumnGap = 8.0f;
    
    // UDフォント名（BIZ UDPゴシック優先、環境フォールバックにYu Gothic UI）
    static constexpr const wchar_t* FontName = L"BIZ UDPGothic";
    static constexpr const wchar_t* FallbackFontName = L"Yu Gothic UI";
};

} // namespace clp
