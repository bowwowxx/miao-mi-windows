#include "coach.h"
#include "text.h"

namespace miaomi {

std::string Lesson::bubble() const {
    if (!learned()) return "「" + text + "」打 " + code + " 就好喔";
    if (milestone) return "已經改用短碼 " + std::to_string(milestone) + " 次了！";
    return "「" + text + "」學會了！";
}

std::optional<Lesson> CodeCoach::lesson(const std::string& text, const std::string& typed, const Table& table, double now) {
    std::optional<Lesson> learned;
    if (auto it = pending_.find(text); it != pending_.end() && it->second.size() == typed.size()) {
        auto list = table.binLookup(typed);
        if (std::find(list.begin(), list.end(), text) != list.end()) {
            pending_.erase(it);
            adopted++; newAdopted++;
            learned = Lesson{text, "", milestone(adopted)};
        }
    }
    auto shorter = table.shorterCode(text, typed);
    if (!shorter) return learned;
    if (auto it = lastHinted_.find(text); it != lastHinted_.end() && now - it->second < kRepeat) return {};
    lastHinted_[text] = now;
    pending_[text] = *shorter;
    newHints++;
    return Lesson{text, *shorter};
}

void MascotMood::press(double t) {
    if (!presses_.empty() && t - presses_.back() < kSameKey) return;
    std::erase_if(presses_, [&](double p) { return t - p >= kComboWindow; });
    presses_.push_back(t);
}

Face MascotMood::face(double t) const {
    if (presses_.empty()) return Face::idle;
    if (t >= presses_.back() + kSleepAfter) return Face::sleep;
    if (t >= presses_.back() + kIdleAfter) return Face::idle;
    return presses_.size() >= kCombo ? Face::combo : Face::typing;
}

std::optional<double> MascotMood::nextChange(double t) const {
    if (presses_.empty()) return {};
    for (double after : {kIdleAfter, kSleepAfter}) if (presses_.back() + after > t) return presses_.back() + after;
    return {};
}

static int fit(int v, int lo, int hi) { return std::max(lo, std::min(v, hi)); }

std::optional<Rect> MascotMood::beside(const Rect& p, int size, const Rect& b, bool growUp, int gap) {
    int x = p.right() + gap;
    if (x + size > b.right()) x = p.x - gap - size;
    if (x < b.x) return {};
    return Rect{x, fit(growUp ? p.bottom() - size : p.y, b.y, b.bottom() - size), size, size};
}

std::optional<MascotMood::Bubble> MascotMood::bubble(int w, int h, const Rect& cat, const Rect& panel, const Rect& b, bool growUp) {
    Side outward = cat.x * 2 + cat.w >= panel.x * 2 + panel.w ? Side::right : Side::left;
    for (Side side : {outward, growUp ? Side::above : Side::below, growUp ? Side::below : Side::above}) {
        Rect f{0, 0, w, h};
        // 只沿著貓娘的邊移動，尾巴才會指向她
        if (side == Side::right || side == Side::left) {
            f.x = side == Side::right ? cat.right() : cat.x - w;
            f.y = fit(cat.y + (cat.h - h) / 2, b.y, b.bottom() - h);
        } else {
            f.y = side == Side::above ? cat.y - h : cat.bottom();
            f.x = fit(cat.x + (cat.w - w) / 2, b.x, b.right() - w);
        }
        if (b.contains(f) && !f.intersects(panel)) return Bubble{f, side};
    }
    return {};
}

} // namespace miaomi
