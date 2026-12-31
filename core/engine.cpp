#include "engine.h"
#include "text.h"
#include <set>
#include <utility>

namespace miaomi {

static std::string join(const std::vector<std::string>& v, const char* sep) {
    std::string out;
    for (auto& s : v) { if (!out.empty()) out += sep; out += s; }
    return out;
}

std::string Engine::modeLabel() const {
    if (english_) return "英";
    switch (mode_) {
        case Mode::s:  return "簡中";
        case Mode::ts: return "繁→簡";
        case Mode::st: return "簡→繁";
        default:       return "繁中";
    }
}

void Engine::letter(char c) {
    if (!sameBase_.empty()) reset();   // 不選同音字，直接打下一個字
    // ,, 指令：第二個逗號
    if (composing_ == "," && c == ',') {
        command_ = true; commandBuffer_.clear(); composing_ = ",,";
        cands_.clear();   // `,` 的候選字要清掉，否則指令裡的 V/R/S/F 會被當成快速選字
        emit(Action::Compose, composing_);
        return;
    }
    if (command_) {
        commandBuffer_ += c; composing_ += c;
        emit(Action::Compose, composing_);
        return;
    }
    if (composing_.size() + 1 > table().maxCodeLength() && !cands_.empty()) {
        commit(cands_[0]);
        // 同音字模式：剛送出的字變成查詢對象，等使用者選字
        if (!sameBase_.empty()) return;
        composing_ = c; wildcard_ = false;
    } else {
        composing_ += c;   // 沒有候選字時不清空、不限長度，按空白會原樣送出（直接打英文）
    }
    refresh();
    emit(Action::Compose, composing_);
}

void Engine::space() {
    if (composing_.empty()) return;
    if (command_) {
        if (commandBuffer_.empty()) { reset(); emit(Action::Commit, "\u3000"); }
        else dispatch();
        return;
    }
    commit(cands_.empty() ? composing_ : cands_[0]);
}

void Engine::backspace() {
    if (command_) {
        if (commandBuffer_.empty()) { command_ = false; composing_ = ","; refresh(); }
        else { commandBuffer_.pop_back(); composing_.pop_back(); }
        emit(Action::Compose, composing_);
        return;
    }
    if (zhuyin_) {
        if (!cands_.empty()) cands_.clear();
        else if (!zyFinal_.empty()) zyFinal_.clear();
        else if (!zyMedial_.empty()) zyMedial_.clear();
        else zyInitial_.clear();
        zyBuffer_ = zyInitial_ + zyMedial_ + zyFinal_;
        if (zyBuffer_.empty()) emit(Action::Clear); else emit(Action::Compose, zyBuffer_);
        return;
    }
    if (composing_.empty()) return;
    // 同音字的查詢對象不是字碼，整個取消
    if (!sameBase_.empty() || composing_.size() == 1) { reset(); return; }
    composing_.pop_back();
    wildcard_ = composing_.find('*') != std::string::npos;
    refresh();
    emit(Action::Compose, composing_);
}

void Engine::enter() {
    if (command_) { dispatch(); return; }
    if (!sameBase_.empty()) { reset(); return; }   // 關掉同音字，留在模式裡
    if (!composing_.empty()) commit(composing_);
}

void Engine::escape() {
    bool wasSpecial = special();
    zhuyin_ = sameSound_ = false;
    reset();
    if (wasSpecial) emit(Action::Toast, modeLabel());
}

void Engine::wildcard() {
    if (composing_.empty()) return;
    composing_ += '*'; wildcard_ = true;
    refresh();
    emit(Action::Compose, composing_);
}

void Engine::hintCodes(const std::string& ch) {
    auto codes = table().reverse(ch);
    if (!codes.empty()) emit(Action::Hint, ch + " → " + join(codes, " / "), 3);
}

void Engine::select(size_t i) {
    if (i >= cands_.size()) return;
    if (zhuyin_) {
        auto ch = chars(cands_[i])[0];   // 候選字後面附有字碼
        zhuyin_ = false;                 // 選完自動離開
        reset();
        out_.pop_back();                 // Commit 會取代組字內容，不必先清
        emit(Action::Commit, ch);
        hintCodes(ch);
    } else if (!sameBase_.empty()) {
        auto ch = cands_[i];
        composing_.clear(); sameBase_.clear(); cands_.clear();
        emit(Action::Commit, ch);
        hintCodes(ch);
    } else {
        commit(cands_[i]);
    }
}

size_t Engine::quickIndex(char c) const {
    size_t i = c == 'v' ? 1 : c == 'r' ? 2 : c == 's' ? 3 : c == 'f' ? 4 : 0;
    return i && cands_.size() > i && !table().hasPrefix(composing_ + c) ? i : 0;
}

void Engine::toggleEnglish() {
    english_ = !english_;
    reset();
    emit(Action::Toast, modeLabel());
}

std::string Engine::finish() {
    std::string text = !zhuyin_ && !command_ && !cands_.empty() ? cands_[0] : "";
    zhuyin_ = sameSound_ = false;
    reset();
    out_.clear();
    return text;
}

// MARK: - 注音

void Engine::zhuyinSymbol(const std::string& s) {
    static const std::set<std::string> medials{"ㄧ", "ㄨ", "ㄩ"};
    static const std::set<std::string> finals{"ㄚ", "ㄛ", "ㄜ", "ㄝ", "ㄞ", "ㄟ", "ㄠ", "ㄡ", "ㄢ", "ㄣ", "ㄤ", "ㄥ", "ㄦ"};
    (medials.count(s) ? zyMedial_ : finals.count(s) ? zyFinal_ : zyInitial_) = s;
    zyBuffer_ = zyInitial_ + zyMedial_ + zyFinal_;
    emit(Action::Compose, zyBuffer_);
}

void Engine::zhuyinTone(const std::string& tone) {
    if (!zyBuffer_.empty()) lookupZhuyin(tone == "˙" ? tone + zyBuffer_ : zyBuffer_ + tone);
}

void Engine::lookupZhuyin(const std::string& zhuyin) {
    auto list = res_.zhuyin().charsFor(zhuyin);
    if (list.empty()) return;
    cands_.clear();
    for (auto& ch : list) {
        auto codes = table().reverse(ch);
        cands_.push_back(codes.empty() ? ch : ch + " " + join(codes, "/"));
    }
    emit(Action::Compose, zhuyin);
}

void Engine::exitZhuyin() {
    if (!zhuyin_) return;
    zhuyin_ = false;
    reset();
    emit(Action::Toast, modeLabel());
}

void Engine::clearZhuyin() { zyInitial_.clear(); zyMedial_.clear(); zyFinal_.clear(); zyBuffer_.clear(); }

// MARK: - ,, 指令

void Engine::dispatch() {
    auto cmd = lower(commandBuffer_);
    reset();
    if (cmd == "ai") { emit(Action::Signal, "rewrite"); return; }
    if (cmd == "say") { emit(Action::Signal, "chat"); return; }
    if (cmd == "h") { emit(Action::Signal, "help"); return; }
    if (cmd == "rl") { emit(Action::Reload); return; }
    if (cmd == "v" || cmd == "vt" || cmd == "vs") { emit(Action::Paste, cmd); return; }
    if (cmd == "c") { emit(Action::Toast, modeLabel()); return; }
    if (cmd == "zh") {
        zhuyin_ = !zhuyin_; sameSound_ = false;
        emit(Action::Toast, zhuyin_ ? "注" : modeLabel());
        return;
    }
    if (cmd == "to") {
        sameSound_ = !sameSound_; zhuyin_ = false;
        emit(Action::Toast, sameSound_ ? "同音字" : modeLabel());
        return;
    }
    static const std::map<std::string, Mode> modes{{"t", Mode::t}, {"s", Mode::s}, {"ts", Mode::ts}, {"st", Mode::st}};
    auto it = modes.find(cmd);
    if (it == modes.end()) { if (!cmd.empty()) emit(Action::Command, cmd); return; }
    zhuyin_ = sameSound_ = false;
    mode_ = it->second;
    emit(Action::Toast, modeLabel());
}

// MARK: - 內部

void Engine::refresh() {
    auto raw = wildcard_ ? table().wildcard(composing_) : table().lookup(composing_);
    if (mode_ == Mode::t || raw.empty()) { cands_ = std::move(raw); return; }
    auto& conv = res_.converter();
    cands_.clear();
    std::set<std::string> seen;
    for (auto& c : raw) {
        if (mode_ == Mode::s) { if (!conv.isTraditionalOnly(c)) cands_.push_back(c); continue; }
        auto v = mode_ == Mode::ts ? conv.toSimplified(c) : conv.toTraditional(c);
        if (seen.insert(v).second) cands_.push_back(v);
    }
}

void Engine::commit(std::string text) {
    // 同音字第一步：把打出來的字換成同音字清單
    if (sameSound_ && sameBase_.empty() && charCount(text) == 1) {
        if (auto same = res_.zhuyin().homophones(text)) {
            sameBase_ = composing_ = text;
            wildcard_ = false;
            cands_ = same->chars;
            emit(Action::Compose, text + "[" + same->zhuyin + "]");
            return;
        }
    }
    auto typed = wildcard_ || sameSound_ ? "" : composing_;   // 教練只看一般打字
    composing_.clear(); cands_.clear(); wildcard_ = false; sameBase_.clear();
    emit(Action::Commit, text);
    if (!coachEnabled || typed.empty()) return;
    if (auto l = coach_->lesson(text, typed, table(), now())) out_.push_back({Action::Coach, {}, 0, *l});
}

void Engine::reset() {
    composing_.clear(); cands_.clear(); wildcard_ = false; sameBase_.clear();
    command_ = false; commandBuffer_.clear();
    clearZhuyin();
    emit(Action::Clear);
}

} // namespace miaomi
