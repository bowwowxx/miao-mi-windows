#pragma once
// 按鍵規則。平台層先用 wants() 問「這個鍵要不要」，再用 handle() 真的處理；兩者走同一段程式，不會不一致。
#include "engine.h"

namespace miaomi {

/// Windows 的 virtual-key code
struct Key {
    int vk = 0;
    bool shift = false, ctrl = false, alt = false, win = false, caps = false;
    bool operator==(const Key&) const = default;
};

namespace vk {
enum { Back = 0x08, Tab = 0x09, Enter = 0x0D, Shift = 0x10, Esc = 0x1B, Space = 0x20, PageUp = 0x21, PageDown = 0x22,
       Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28 };
}

/// 選字窗的翻頁與反白
class Pager {
public:
    static constexpr size_t kPage = 9;
    void set(const std::vector<std::string>& c) { items = c; index = 0; moved = false; }
    size_t start() const { return index / kPage * kPage; }
    size_t end() const { return std::min(start() + kPage, items.size()); }
    size_t pages() const { return (items.size() + kPage - 1) / kPage; }
    void pageDown() { if (start() + kPage < items.size()) index = start() + kPage; }
    void pageUp() { index = start() >= kPage ? start() - kPage : 0; }
    void prev() { if (index) { index--; moved = true; } }
    void next() { if (index + 1 < items.size()) { index++; moved = true; } }
    /// 只有 1–2 個候選時精簡顯示：不加數字、不反白，移動過才反白
    bool compact() const { return items.size() <= 2; }
    bool highlights() const { return !compact() || moved; }

    std::vector<std::string> items;
    size_t index = 0;
    bool moved = false;
};

class KeyHandler {
public:
    explicit KeyHandler(Engine& e) : engine(e) {}
    bool wants(const Key& k) { return process(k, true); }
    bool handle(const Key& k);
    void select(size_t index);   // 滑鼠點選
    void sync();                 // 引擎狀態改變後更新選字窗內容

    Engine& engine;
    Pager pager;
    bool horizontal = false;     // 橫排或固定在螢幕下方
    Key toggleKey;               // 另外指定的中英切換鍵，vk 0＝沒有

private:
    bool process(const Key& k, bool dry);
    bool zhuyin(const Key& k, bool dry);
    bool navigate(int vk, bool dry);
    /// 把打到一半的字送出或取消
    void settle();
};

/// 單擊 Shift：0.3 秒內放開，中間沒有按別的鍵
class ShiftTap {
public:
    void down(const Key& k, double now);
    /// 放開 Shift 時呼叫；是單擊就回傳 true
    bool up(double now);
    void cancel() { at_ = -1; used_ = false; }
private:
    double at_ = -1;
    bool used_ = false;
};

} // namespace miaomi
