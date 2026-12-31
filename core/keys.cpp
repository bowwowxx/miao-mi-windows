#include "keys.h"
#include <map>

namespace miaomi {

namespace {
/// 實體鍵的字元（美式配置），不受目前鍵盤配置影響
char plain(int v) {
    if (v >= 'A' && v <= 'Z') return char(v + 32);
    switch (v) {
        case 0xBC: return ','; case 0xBE: return '.'; case 0xBA: return ';'; case 0xBF: return '/'; case 0xDE: return '\'';
        case 0xDB: return '['; case 0xDD: return ']'; case 0xBD: return '-'; case 0xBB: return '='; case 0xDC: return '\\'; case 0xC0: return '`';
    }
    return 0;
}
char digit(int v) { return v >= '0' && v <= '9' ? char(v) : 0; }
char shifted(int v) {
    if (v >= '0' && v <= '9') return ")!@#$%^&*("[v - '0'];
    switch (plain(v)) {
        case ',': return '<'; case '.': return '>'; case ';': return ':'; case '/': return '?'; case '\'': return '"';
        case '[': return '{'; case ']': return '}'; case '-': return '_'; case '=': return '+'; case '\\': return '|'; case '`': return '~';
    }
    return 0;
}
/// 標準注音鍵盤
const std::map<char, const char*> kZhuyin{
    {'1', "ㄅ"}, {'2', "ㄉ"}, {'5', "ㄓ"}, {'8', "ㄚ"}, {'9', "ㄞ"}, {'0', "ㄢ"}, {'-', "ㄦ"},
    {'q', "ㄆ"}, {'w', "ㄊ"}, {'e', "ㄍ"}, {'r', "ㄐ"}, {'t', "ㄔ"}, {'y', "ㄗ"}, {'u', "ㄧ"}, {'i', "ㄛ"}, {'o', "ㄟ"}, {'p', "ㄣ"},
    {'a', "ㄇ"}, {'s', "ㄋ"}, {'d', "ㄎ"}, {'f', "ㄑ"}, {'g', "ㄕ"}, {'h', "ㄘ"}, {'j', "ㄨ"}, {'k', "ㄜ"}, {'l', "ㄠ"}, {';', "ㄤ"},
    {'z', "ㄈ"}, {'x', "ㄌ"}, {'c', "ㄏ"}, {'v', "ㄒ"}, {'b', "ㄖ"}, {'n', "ㄙ"}, {'m', "ㄩ"}, {',', "ㄝ"}, {'.', "ㄡ"}, {'/', "ㄥ"},
};
const std::map<char, const char*> kTones{{'6', "ˊ"}, {'3', "ˇ"}, {'4', "ˋ"}, {'7', "˙"}, {' ', ""}};
} // namespace

void KeyHandler::sync() { if (pager.items != engine.candidates()) pager.set(engine.candidates()); }

bool KeyHandler::handle(const Key& k) {
    // 同一批候選字連續兩次按鍵都一樣時，翻頁位置也要歸零
    auto before = engine.composing() + engine.zhuyinBuffer();
    bool eaten = process(k, false);
    if (before != engine.composing() + engine.zhuyinBuffer()) pager.set(engine.candidates()); else sync();
    return eaten;
}

void KeyHandler::select(size_t i) { engine.select(i); pager.set(engine.candidates()); }

void KeyHandler::settle() {
    if (engine.composing().empty()) return;
    if (engine.candidates().empty()) engine.escape(); else engine.space();
}

bool KeyHandler::navigate(int v, bool dry) {
    void (Pager::*move)() = nullptr;
    switch (v) {
        case vk::Tab: case vk::PageDown: move = &Pager::pageDown; break;
        case vk::PageUp: move = &Pager::pageUp; break;
        case vk::Left:  move = horizontal ? &Pager::prev : &Pager::pageUp; break;
        case vk::Right: move = horizontal ? &Pager::next : &Pager::pageDown; break;
        case vk::Up:    move = horizontal ? &Pager::pageUp : &Pager::prev; break;
        case vk::Down:  move = horizontal ? &Pager::pageDown : &Pager::next; break;
    }
    if (!move || engine.candidates().empty()) return false;
    if (!dry) (pager.*move)();
    return true;
}

bool KeyHandler::process(const Key& k, bool dry) {
    auto act = [&](auto f) { if (!dry) f(); return true; };

    if (toggleKey.vk && k.vk == toggleKey.vk && k.shift == toggleKey.shift && k.ctrl == toggleKey.ctrl && k.alt == toggleKey.alt && k.win == toggleKey.win)
        return act([&] { engine.toggleEnglish(); });
    // 修飾鍵本身、Caps Lock，以及程式直接送出的 Unicode 字元（VK_PACKET）
    if ((k.vk >= 0x10 && k.vk <= 0x14) || (k.vk >= 0xA0 && k.vk <= 0xA5) || k.vk == 0x5B || k.vk == 0x5C || k.vk == 0xE7) return false;
    if (k.ctrl || k.alt || k.win) return false;
    if (engine.english()) return false;

    bool composing = !engine.composing().empty(), choosing = !engine.candidates().empty();
    char d = digit(k.vk), c = plain(k.vk);

    // Shift：臨時英數、萬用字元、全形空白
    if (k.shift) {
        if (engine.zhuyinMode() && (choosing || !engine.zhuyinBuffer().empty())) return true;   // 注音打到一半，不處理
        if (d && choosing) return act([&] { settle(); engine.insert(std::string(1, d)); });
        if (d == '8' && composing) return act([&] { engine.wildcard(); });
        if (k.vk == vk::Space) return act([&] { settle(); engine.insert("\u3000"); });
        if (c >= 'a' && c <= 'z') return act([&] { settle(); engine.insert(std::string(1, k.caps ? char(c - 32) : c)); });
        char s = shifted(k.vk);
        if (!composing) return false;   // 交給程式自己處理
        return act([&] { settle(); if (s) engine.insert(std::string(1, s)); });
    }

    if (engine.zhuyinMode()) return zhuyin(k, dry);

    switch (k.vk) {
        case vk::Space: return composing && act([&] { engine.space(); });
        case vk::Back:  return composing && act([&] { engine.backspace(); });
        case vk::Enter: return composing && act([&] {
            // 用方向鍵移動過就送出反白的字，否則送出打的字母
            if (pager.moved && pager.index < engine.candidates().size()) engine.select(pager.index); else engine.enter();
        });
        case vk::Esc:   return (composing || engine.special()) && act([&] { engine.escape(); });
    }
    if (navigate(k.vk, dry)) return true;

    if (size_t i = c ? engine.quickIndex(c) : 0) return act([&] { engine.select(i); });
    if (d && choosing) {
        size_t at = engine.table().selKeys().find(d);
        if (at != std::string::npos && pager.start() + at < pager.items.size()) return act([&] { engine.select(pager.start() + at); });
    }
    // 字表不用的標點：先送出打到一半的字，再送標點
    if (c && std::string("-=\\`';/").find(c) != std::string::npos)
        return composing && act([&] { settle(); engine.insert(std::string(1, c)); });
    if (c) return act([&] { engine.letter(c); });
    return composing;
}

bool KeyHandler::zhuyin(const Key& k, bool dry) {
    auto act = [&](auto f) { if (!dry) f(); return true; };
    bool choosing = !engine.candidates().empty(), typing = choosing || !engine.zhuyinBuffer().empty();
    if (k.vk == vk::Esc) return act([&] { engine.exitZhuyin(); });
    if (k.vk == vk::Back) return typing && act([&] { engine.backspace(); });
    char key = k.vk == vk::Space ? ' ' : digit(k.vk) ? digit(k.vk) : plain(k.vk);
    if (choosing) {
        if (k.vk == vk::Space) return act([&] { pager.pageDown(); });
        if (k.vk == vk::Enter) return act([&] { engine.select(pager.index); });
        if (navigate(k.vk, dry)) return true;
        size_t at = digit(k.vk) ? engine.table().selKeys().find(digit(k.vk)) : std::string::npos;
        if (at != std::string::npos && pager.start() + at < pager.items.size()) return act([&] { engine.select(pager.start() + at); });
        return true;
    }
    // 逗號要留給 ,, 指令以外的 ㄝ；要離開注音按 Esc
    if (auto it = kTones.find(key); it != kTones.end() && typing) return act([&] { engine.zhuyinTone(it->second); });
    if (auto it = kZhuyin.find(key); it != kZhuyin.end()) return act([&] { engine.zhuyinSymbol(it->second); });
    return typing;
}

void ShiftTap::down(const Key& k, double now) {
    if (k.vk != vk::Shift) { if (k.shift) used_ = true; return; }
    if (k.ctrl || k.alt || k.win) used_ = true;
    else if (at_ < 0 && !used_) at_ = now;
}

bool ShiftTap::up(double now) {
    bool tap = at_ >= 0 && now - at_ < 0.3 && !used_;
    cancel();
    return tap;
}

} // namespace miaomi
