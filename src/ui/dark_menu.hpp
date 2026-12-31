#pragma once
// 暗色テーマ用のメニュー。公開されている API (オーナードローと SetMenuInfo) だけで描く。
// 明色のときは適用せず、Windows 標準のメニューをそのまま使う。
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

namespace clp {

class DarkMenu {
public:
    DarkMenu() = default;
    ~DarkMenu();
    DarkMenu(const DarkMenu&) = delete;
    DarkMenu& operator=(const DarkMenu&) = delete;

    // menu と入れ子のメニューを独自描画にする。isBar はメニューバー本体のとき true。
    // 項目の文字はこのオブジェクトが保持するため、メニューを使う間は Reset しないこと
    void Apply(HMENU menu, bool isBar);
    void Reset();

    // このオブジェクトの項目でなければ false
    bool OnMeasure(MEASUREITEMSTRUCT& info, HWND owner) const;
    bool OnDraw(const DRAWITEMSTRUCT& info, HWND owner) const;
    // キー入力に対応する項目があれば WM_MENUCHAR の戻り値、なければ 0
    LRESULT OnMenuChar(wchar_t ch, HMENU menu) const;

private:
    struct Item {
        std::wstring text;
        bool isBar = false;
        bool separator = false;
        bool hasSubMenu = false;
    };

    const Item* Find(ULONG_PTR data) const;

    std::vector<std::unique_ptr<Item>> m_items;
    HBRUSH m_barBrush = nullptr;
    HBRUSH m_popupBrush = nullptr;
};

// メニューバー直下に残る明るい1pxの線を塗りつぶす (WM_NCPAINT / WM_NCACTIVATE の後に呼ぶ)
void PaintDarkMenuBarLine(HWND hwnd);

} // namespace clp
