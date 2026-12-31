#pragma once
// 暗色テーマ用の確認画面と、ダイアログ共通の暗色部品。
#include <windows.h>

namespace clp {

// MessageBoxW の代わり。MB_OK / MB_YESNO / MB_YESNOCANCEL と MB_ICON* に対応し、同じ戻り値を返す
int ShowDarkMessage(HWND owner, const wchar_t* text, const wchar_t* caption, UINT type, bool english);

// タイトルバーを暗色にする
void ApplyDarkTitleBar(HWND hwnd);

// BS_OWNERDRAW のボタンを暗色で描く (WM_DRAWITEM から呼ぶ)
void DrawDarkButton(const DRAWITEMSTRUCT& info);

// 暗色ダイアログの色
COLORREF DarkDialogBack();
COLORREF DarkDialogField();
COLORREF DarkDialogText();
COLORREF DarkDialogFrame();

} // namespace clp
