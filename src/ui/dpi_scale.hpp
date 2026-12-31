#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>

namespace clp {

// レイアウトは DIP (96 DPI 基準) で持ち、Win32 の座標・寸法 (物理ピクセル) との境界だけで換算する
inline constexpr UINT kBaseDpi = USER_DEFAULT_SCREEN_DPI;

// dpi = 0 (取得失敗) は等倍として扱う
inline float PxToDip(int px, UINT dpi) {
    const UINT effective = dpi ? dpi : kBaseDpi;
    return static_cast<float>(px) * static_cast<float>(kBaseDpi) / static_cast<float>(effective);
}

// 小数部は切り捨てる (100% 表示の結果を変えない)。加算値は float の誤差で 1px 欠けるのを防ぐ
inline int DipToPx(float dip, UINT dpi) {
    const UINT effective = dpi ? dpi : kBaseDpi;
    return static_cast<int>(std::floor(dip * static_cast<float>(effective) / static_cast<float>(kBaseDpi) + 0.001f));
}

// ウィンドウの外形を作業領域の大きさ以内にし、領域内へ移動する
inline RECT ClampToWorkArea(const RECT& window, const RECT& work) {
    const LONG width  = std::min(window.right - window.left, work.right - work.left);
    const LONG height = std::min(window.bottom - window.top, work.bottom - work.top);
    const LONG left = std::clamp(window.left, work.left, work.right - width);
    const LONG top  = std::clamp(window.top, work.top, work.bottom - height);
    return RECT{ left, top, left + width, top + height };
}

} // namespace clp
