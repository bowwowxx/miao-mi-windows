#pragma once
// 組字、選字與 ,, 指令。不碰系統：做完一個按鍵後，把要做的事列成 Action 交給平台層。
#include "coach.h"
#include "table.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace miaomi {

struct Action {
    enum Kind {
        Compose,      // 更新組字內容 text
        Clear,        // 清掉組字內容
        Commit,       // 送出 text（取代組字內容）
        Toast,        // 畫面中央的模式提示
        Hint,         // 小提示，seconds 秒
        Coach,        // 拆碼教練 lesson
        Paste,        // 貼上剪貼簿的純文字，text 是 v／vt／vs
        Signal,       // 交給喵米程式：text 是 rewrite／chat／help
        Command,      // 自訂指令名稱 text，找不到時由平台層提示
        Reload,       // 重載字表與設定
    } kind;
    std::string text;
    double seconds = 0;
    Lesson lesson;
};

enum class Mode { t, s, ts, st };

/// 查表用的資料。平台層換字表時整份替換。
struct Resources {
    std::shared_ptr<const Table> table = std::make_shared<Table>();
    std::function<const Zhuyin&()> zhuyin;         // 第一次用到才載入
    std::function<const Converter&()> converter;
};

class Engine {
public:
    Engine(Resources res, std::shared_ptr<CodeCoach> coach) : res_(std::move(res)), coach_(std::move(coach)) {}

    void setTable(std::shared_ptr<const Table> t) { res_.table = std::move(t); }
    const Table& table() const { return *res_.table; }

    void letter(char c);
    void space();
    void backspace();
    void enter();
    void escape();
    void wildcard();
    void select(size_t index);
    void zhuyinSymbol(const std::string& s);
    void zhuyinTone(const std::string& tone);   // 空字串＝一聲
    void exitZhuyin();
    void toggleEnglish();
    void setEnglish(bool v) { english_ = v; }
    /// V/R/S/F 快速選字會選到第幾個；不適用時回傳 0
    size_t quickIndex(char c) const;
    /// 換到別的輸入框或組字被中斷時，要留在文件裡的文字（第一個候選字，沒有就是空的）。呼叫後回到初始狀態
    std::string finish();

    const std::string& composing() const { return composing_; }
    const std::string& zhuyinBuffer() const { return zyBuffer_; }
    const std::vector<std::string>& candidates() const { return cands_; }
    bool english() const { return english_; }
    bool zhuyinMode() const { return zhuyin_; }
    bool special() const { return zhuyin_ || sameSound_; }
    std::string modeLabel() const;
    /// 組字會取代選取的文字。有選取時，`,` 與 `,,` 指令打到一半不可寫進文件
    static bool keepsSelection(const std::string& composing) { return composing == "," || composing.starts_with(",,"); }

    std::vector<Action> take() { return std::exchange(out_, {}); }
    void insert(const std::string& s) { emit(Action::Commit, s); }

    bool coachEnabled = true;
    std::function<double()> now = [] { return 0.0; };

private:
    void emit(Action::Kind k, std::string text = {}, double seconds = 0) { out_.push_back({k, std::move(text), seconds, {}}); }
    void refresh();
    void commit(std::string text);
    void reset();
    void dispatch();
    void clearZhuyin();
    void lookupZhuyin(const std::string& zhuyin);
    void hintCodes(const std::string& ch);

    Resources res_;
    std::shared_ptr<CodeCoach> coach_;
    std::vector<Action> out_;

    std::string composing_;
    std::vector<std::string> cands_;
    bool english_ = false, wildcard_ = false, zhuyin_ = false, sameSound_ = false, command_ = false;
    std::string sameBase_, commandBuffer_;
    std::string zyInitial_, zyMedial_, zyFinal_, zyBuffer_;
    Mode mode_ = Mode::t;
};

} // namespace miaomi
