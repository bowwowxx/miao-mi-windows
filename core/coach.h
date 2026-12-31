#pragma once
// 拆碼教練與貓娘的純邏輯。不知道打了什麼以外的事，也不寫檔。
#include "table.h"
#include <algorithm>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace miaomi {

struct Lesson {
    std::string text, code;        // code 空字串＝剛學會
    int milestone = 0;             // 改用短碼的總次數剛好到里程碑
    bool learned() const { return code.empty(); }
    std::string bubble() const;
};

/// 送字後，若同一字有更短的字碼就提示。教過的字只留在記憶體。
class CodeCoach {
public:
    static constexpr double kRepeat = 600;   // 同一個字在這段時間（秒）內不重複提示
    /// now：秒，只用來比較間隔
    std::optional<Lesson> lesson(const std::string& text, const std::string& typed, const Table& table, double now);
    static int milestone(int n) { return n == 10 || n == 50 || (n > 0 && n % 100 == 0) ? n : 0; }

    /// 累計的總數（由設定檔帶入）與尚未回報的增量
    int adopted = 0;
    int newHints = 0, newAdopted = 0;
private:
    std::unordered_map<std::string, double> lastHinted_;
    std::unordered_map<std::string, std::string> pending_;
};

/// 座標向下為正（與 Windows 相同）
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool contains(const Rect& r) const { return r.x >= x && r.y >= y && r.right() <= right() && r.bottom() <= bottom(); }
    bool intersects(const Rect& r) const { return x < r.right() && r.x < right() && y < r.bottom() && r.y < bottom(); }
    bool operator==(const Rect&) const = default;
};

enum class Face { idle, typing, combo, sleep };
enum class Side { right, left, above, below };

/// 貓娘的狀態與位置。只記按鍵時間。
class MascotMood {
public:
    static constexpr double kIdleAfter = 1.5, kSleepAfter = 8, kComboWindow = 2.5, kSameKey = 0.01;
    static constexpr size_t kCombo = 6;
    void press(double t);
    Face face(double t) const;
    /// 沒有新按鍵時，下一次要換圖的時間
    std::optional<double> nextChange(double t) const;

    /// 放在選字窗右側，放不下改左側，兩側都放不下回傳空。growUp：與選字窗底部對齊向上延伸
    static std::optional<Rect> beside(const Rect& panel, int size, const Rect& bounds, bool growUp, int gap);
    struct Bubble { Rect frame; Side side; };
    /// 先放遠離選字窗的那一側，再試上下。不蓋住選字窗、不超出螢幕，都放不下回傳空
    static std::optional<Bubble> bubble(int w, int h, const Rect& cat, const Rect& panel, const Rect& bounds, bool growUp);
private:
    std::vector<double> presses_;
};

} // namespace miaomi
