// 核心測試。字表一律自製，不用真正的字表。
#include "keys.h"
#include "text.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <random>
using namespace miaomi;

static int passed = 0, failed = 0;
#define check(cond, what) ((cond) ? (void)passed++ : (void)(failed++, std::printf("✗ %s:%d %s\n", __FILE__, __LINE__, std::string(what).c_str())))

static std::string readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static std::string dataDir = "data";

static std::shared_ptr<Table> makeTable(const std::string& rows, const std::string& head = "", const std::string& extra = "") {
    auto t = std::make_shared<Table>();
    t->load(std::make_shared<StringBlob>(compileCin(head + "%chardef begin\n" + rows + "%chardef end\n")));
    if (!extra.empty()) t->addExtra(extra);
    return t;
}

/// 模擬一個輸入框
struct Bench {
    std::shared_ptr<CodeCoach> coach = std::make_shared<CodeCoach>();
    double time = 0;
    Engine e;
    KeyHandler k{e};
    std::string doc, marked, toast;
    std::vector<std::string> signals, hints, bubbles;

    explicit Bench(std::shared_ptr<const Table> t) : e({t, [] () -> const Zhuyin& { static Zhuyin z(readFile(dataDir + "/zhuyin.txt")); return z; },
                                                       [] () -> const Converter& { static Converter c(readFile(dataDir + "/convert.txt")); return c; }}, coach) {
        e.now = [this] { return time; };
    }
    bool key(Key k0) {
        bool w = k.wants(k0), h = k.handle(k0);
        check(w == h, "wants 與 handle 一致 vk=" + std::to_string(k0.vk));
        apply();
        return h;
    }
    void apply() {
        for (auto& a : e.take()) switch (a.kind) {
            case Action::Compose: marked = a.text; break;
            case Action::Clear: marked.clear(); break;
            case Action::Commit: doc += a.text; marked.clear(); break;
            case Action::Toast: toast = a.text; break;
            case Action::Hint: hints.push_back(a.text); break;
            case Action::Coach: bubbles.push_back(a.lesson.bubble()); break;
            case Action::Reload: signals.push_back("reload"); break;
            default: signals.push_back(a.text);
        }
    }
    static int vkOf(char c) {
        if (c >= 'a' && c <= 'z') return c - 32;
        switch (c) { case ',': return 0xBC; case '.': return 0xBE; case ';': return 0xBA; case '/': return 0xBF; case '\'': return 0xDE;
                     case '[': return 0xDB; case ']': return 0xDD; case '-': return 0xBD; case '=': return 0xBB; case '\\': return 0xDC; case '`': return 0xC0; }
        return c;   // 數字與空白的 vk 等於 ASCII
    }
    /// 打一串鍵；輸入法不要的字元由「程式」自己輸入
    Bench& type(const std::string& s) { for (char c : s) if (!key({vkOf(c)})) doc += c; return *this; }
    std::string flush() { return std::exchange(doc, {}); }
};

static void testTable() {
    auto t = makeTable("ab\t好\nAB\t妤\nab 女子\nabc 好\nb\t三個字的詞\nz\t\U0002000B\n中 x\n", "%selkey 1234567890\n");
    check((t->lookup("ab") == std::vector<std::string>{"好", "妤", "女子"}), "同碼依出現順序，不分大小寫");
    check(t->lookup("b")[0] == "三個字的詞", "多字詞不拆開");
    check(t->lookup("z")[0] == "\U0002000B", "擴充區漢字");
    check(t->lookup("").empty() && t->lookup("x").empty(), "沒有的碼");
    check(t->selKeys() == "1234567890", "選字鍵");
    check(t->hasPrefix("a") && t->hasPrefix("abc") && !t->hasPrefix("abd"), "前綴");
    check(t->maxCodeLength() == 4, "最長碼至少 4");
    check((t->reverse("好") == std::vector<std::string>{"ab", "abc"}), "反查");
    check(t->distinctCount() == 5, "不同字數");
    check((t->wildcard("a*") == std::vector<std::string>{"好", "妤", "女子"}), "萬用字元，不重複");
    check(t->wildcard("*bc").size() == 1 && t->wildcard("ab*").size() == 1, "* 至少代表一個字元");

    auto x = makeTable("ab 好\n", "", "# 註解\nab\t擴充\nlongcode\t長\n沒有tab\n");
    check((x->lookup("ab") == std::vector<std::string>{"擴充", "好"}), "擴充表排前面");
    check(x->binLookup("ab").size() == 1 && x->maxCodeLength() == 8 && x->hasPrefix("long"), "主字表不含擴充表");

    check(compileCin("").empty() && compileCin("%chardef begin\n%chardef end\n").empty(), "空表失敗");
    check(compileCin("%chardef begin\nab \xA6\x6E\n%chardef end\n").empty(), "不是 UTF-8 就失敗（例如 Big5）");
    check(!compileCin("\xEF\xBB\xBF%chardef begin\r\nab 好\r\n%chardef end\r\n").empty(), "BOM 與 CRLF");
    check(makeTable("ab 好\r\n")->lookup("ab")[0] == "好", "CRLF 不留在字裡");
    check(compileCin("%chardef begin\na " + std::string(70000, 'x') + "\n%chardef end\n").empty(), "超出格式範圍不截斷");

    auto bin = compileCin("%chardef begin\nab 好\nc 天\n%chardef end\n");
    for (size_t n = 0; n < bin.size(); n++) { Table bad; if (bad.load(std::make_shared<StringBlob>(bin.substr(0, n)))) { check(false, "截斷的檔案要擋下"); break; } }
    for (size_t i = 0; i < bin.size(); i++) for (int bit : {1, 128}) {   // 損毀的檔案不可當掉
        auto s = bin; s[i] ^= (char)bit;
        Table bad;
        if (bad.load(std::make_shared<StringBlob>(s))) { bad.lookup("ab"); bad.wildcard("*"); bad.reverse("好"); bad.shorterCode("好", "ab"); }
    }
    passed++;
}

static void testShortest() {
    auto t = makeTable("abcd 好\nab 好\nba 好\nxy 甲\nxyz 乙\nxyzw 甲\nq \uF900\nqqq \u8C48\n");
    check(t->shorterCode("好", "abcd") == "ab", "同長度取位置在前、字母在前");
    check(!t->shorterCode("好", "ab") && !t->shorterCode("乙", "xyz"), "已經最短");
    check(!t->shorterCode("甲", "abcd"), "不是這個碼打出來的字");
    check(!t->shorterCode("\u8C48", "qqq"), "相容漢字不是同一字");
    std::string rows;
    for (int i = 0; i < 10; i++) rows += "s 字" + std::to_string(i) + "\n";
    check(!makeTable(rows + "s 難\nlong 難\n")->shorterCode("難", "long"), "要翻頁的不算");
}

static std::shared_ptr<Table> typing() {
    return makeTable(", ，\n, 甲\n, 乙\n, 丙\n, 丁\nab 好\nab 妤\nab 女\nab 子\nab 孑\nabv 罕\na 對\ncccc 中\nd 發\nmm 罷\n. 。\n"
                     "p 一\np 二\np 三\np 四\np 五\np 六\np 七\np 八\np 九\np 十\np 十一\n", "%selkey 1234567890\n");
}

static void testTyping() {
    Bench b(typing());
    check(b.type("ab ").flush() == "好" && b.marked.empty(), "空白送第一個");
    check(b.type("ab2").flush() == "妤", "數字選字");
    check(b.type("abr").flush() == "女" && b.type("abs").flush() == "子" && b.type("abf").flush() == "孑", "R/S/F 選字");
    check(b.type("abv ").flush() == "罕", "V 是下一碼時不當成選字");
    check(b.type("cccca ").flush() == "中對", "超過最長碼時先送出");
    check(b.type("hello ").flush() == "hello", "沒有候選字原樣送出");
    check(b.type("12 3").flush() == "12 3", "沒在打字時數字與空白交給程式");
    check(b.type("ab-").flush() == "好-" && b.type("-;").flush() == "-;", "標點先送字");
    b.type("ab"); b.key({vk::Back}); check(b.marked == "a", "退格"); b.key({vk::Back}); check(b.marked.empty(), "退到空");
    check(!b.key({vk::Back}) && !b.key({vk::Enter}) && !b.key({vk::Esc}) && !b.key({vk::Left}), "沒在打字時不攔");
    b.type("ab"); b.key({vk::Esc}); check(b.marked.empty() && b.flush().empty(), "Esc 取消");
    b.type("ab"); b.key({vk::Enter}); check(b.flush() == "ab", "Enter 送出字母");
    b.type("ab"); b.key({vk::Down}); b.key({vk::Enter}); check(b.flush() == "妤", "移動過再按 Enter 送反白的字");
    b.type("p"); b.key({vk::PageDown}); check(b.type("2").flush() == "十一", "翻頁後選字");
    b.type("p"); b.key({vk::Tab}); b.key({vk::Tab}); check(b.k.pager.start() == 9, "最後一頁不再翻");
    b.key({vk::PageUp}); check(b.type("1").flush() == "一", "往前翻");
    b.k.horizontal = true;
    b.type("ab"); b.key({vk::Right}); b.key({vk::Right}); b.key({vk::Left}); check(b.k.pager.index == 1, "橫排用左右移動"); b.key({vk::Esc});
    check(!b.key({'C', false, true}) && !b.key({'A', false, false, true}) && !b.key({'A', false, false, false, true}), "組合鍵不攔");
    b.type("ab"); check(b.key({0x74}) && b.marked == "ab", "打字中的功能鍵不影響組字"); b.key({vk::Esc});
    b.type("ab"); check(!b.key({vk::Shift, true}) && !b.key({0x14}) && !b.key({0xE7}) && b.marked == "ab", "單按 Shift、Caps Lock 不影響組字"); b.key({vk::Esc});
}

static void testShiftKeys() {
    Bench b(typing());
    b.key({'A', true}); check(b.flush() == "a", "Shift 加字母是小寫");
    b.key({'A', true, false, false, false, true}); check(b.flush() == "A", "Caps Lock 時大寫");
    b.type("ab"); b.key({'B', true}); check(b.flush() == "好b", "先送出打到一半的字");
    b.type("ab"); b.key({'3', true}); check(b.flush() == "好3", "候選時 Shift 加數字是數字");
    b.type("ax"); b.key({'8', true}); check(b.marked == "ax*", "萬用字元"); b.key({vk::Esc}); b.flush();
    b.key({vk::Space, true}); check(b.flush() == "\u3000", "全形空白");
    check(!b.key({'1', true}) && !b.key({0xBF, true}), "沒在打字時符號交給程式");
    b.type("ab"); b.key({0xBF, true}); check(b.flush() == "好?", "打字中的符號");

    ShiftTap s;
    s.down({vk::Shift, true}, 1); check(s.up(1.1), "單擊");
    s.down({vk::Shift, true}, 1); s.down({vk::Shift, true}, 1.2); check(!s.up(1.5), "按太久，重複訊號不重新起算");
    s.down({vk::Shift, true}, 1); s.down({'A', true}, 1.05); check(!s.up(1.1), "中間按了別的鍵");
    s.down({vk::Shift, true, true}, 1); s.down({vk::Shift, true}, 1.1); check(!s.up(1.2), "和 Ctrl 一起按");
    s.down({vk::Shift, true}, 2); check(s.up(2.1), "之後恢復正常");
}

static void testEnglishMode() {
    Bench b(typing());
    b.type("ab"); b.e.toggleEnglish(); b.apply();
    check(b.marked.empty() && b.toast == "英", "切英文會取消組字");
    check(b.type("ab 1").flush() == "ab 1", "英文模式全部交給程式");
    b.k.toggleKey = {vk::Space, true, true};
    check(b.key({vk::Space, true, true}) && b.toast == "繁中", "自訂切換鍵");
}

static void testCommands() {
    Bench b(typing());
    b.type(",,"); check(b.marked == ",," && b.e.candidates().empty(), "進入指令時清空候選字");
    check(b.type(" ").flush() == "\u3000", "空指令是全形空白");
    b.type(",,rl "); check(b.signals.back() == "reload" && b.flush().empty(), ",,RL 的 R 不當成快速選字");
    for (auto [cmd, sig] : {std::pair{"ai", "rewrite"}, {"say", "chat"}, {"h", "help"}, {"vt", "vt"}, {"vs", "vs"}, {"v", "v"}, {"xyz", "xyz"}, {"sh", "sh"}, {"cm", "cm"}}) {
        b.type(std::string(",,") + cmd); b.key({vk::Enter});
        check(b.signals.back() == sig && b.flush().empty() && b.marked.empty(), cmd);
    }
    b.type(",,a"); b.key({vk::Back}); check(b.marked == ",,", "退格"); b.key({vk::Back});
    check(b.marked == "," && !b.e.candidates().empty(), "退回逗號"); check(b.type(" ").flush() == "，", "逗號");
    b.type(",,s"); b.key({vk::Esc}); check(b.type("ab ").flush() == "好", "Esc 離開指令");
    check(Engine::keepsSelection(",") && Engine::keepsSelection(",,ai") && !Engine::keepsSelection("ab") && !Engine::keepsSelection(",a"), "有選取時先不寫入");
}

static void testModes() {
    Bench b(makeTable("a 國\na 国\nb 发\nc 發\nd 體育\n"));
    b.type(",,ts "); check(b.toast == "繁→簡", "模式名稱");
    b.type("a"); check((b.e.candidates() == std::vector<std::string>{"国"}), "繁轉簡並去重"); b.type(" "); b.flush();
    check(b.type("d ").flush() == "体育", "多字詞逐字轉");
    b.type(",,s "); b.type("a"); check((b.e.candidates() == std::vector<std::string>{"国"}), "簡體模式只留簡體"); b.type(" "); b.flush();
    b.type(",,st "); check(b.type("a ").flush() == "國", "簡轉繁");
    b.type(",,t "); b.type("a"); check(b.e.candidates().size() == 2 && b.toast == "繁中", "回到繁體"); b.key({vk::Esc});
    b.toast.clear(); b.type(",,c "); check(b.toast == "繁中", "顯示目前模式");
}

static void testZhuyin() {
    Bench b(makeTable("ab 罷\nmm 把\n", "%selkey 1234567890\n"));
    b.type(",,zh "); check(b.toast == "注" && b.e.zhuyinMode(), "注音模式");
    b.type("18"); check(b.marked == "ㄅㄚ", "注音組字");
    b.key({vk::Back}); check(b.marked == "ㄅ", "退格去掉韻母");
    b.type("84"); check(b.marked == "ㄅㄚˋ" && !b.e.candidates().empty(), "聲調查字");
    size_t at = 0; while (at < b.e.candidates().size() && !b.e.candidates()[at].starts_with("罷")) at++;
    check(at < b.e.candidates().size() && b.e.candidates()[at] == "罷 ab", "候選字附字碼");
    b.k.select(at); b.apply();
    check(b.flush() == "罷" && b.hints.back() == "罷 → ab" && !b.e.zhuyinMode(), "選字後提示字碼並離開");
    b.type(",,zh "); check(!b.key({vk::Back}) && !b.key({vk::Enter}) && !b.key({0x24}), "沒打注音時一般鍵交給程式");
    b.type("1"); b.key({vk::Esc}); check(b.marked.empty() && !b.e.zhuyinMode() && b.toast == "繁中", "Esc 離開並清掉注音");

    b.type(",,to "); check(b.toast == "同音字", "同音字模式");
    b.type("ab "); check(b.marked.starts_with("罷[") && b.flush().empty() && !b.e.candidates().empty(), "先列同音字");
    auto first = b.e.candidates()[0]; check(first != "罷", "不含自己");
    b.type("1"); check(b.flush() == first && b.marked.empty(), "送出同音字");
    b.type("ab "); b.type("m"); check(b.marked == "m" && b.flush().empty(), "不選就直接打下一個字");
    b.key({vk::Esc}); check(!b.e.special(), "Esc 離開");
}

static void testCoach() {
    Bench b(makeTable("abcd 好\nab 好\nxy 天\n"));
    b.type("abcd "); check(b.bubbles.size() == 1 && b.bubbles[0] == "「好」打 ab 就好喔", "提示短碼");
    b.type("abcd "); check(b.bubbles.size() == 1, "短時間不重複");
    b.type("ab "); check(b.bubbles.size() == 2 && b.bubbles[1] == "「好」學會了！", "誇獎");
    b.type("ab xy "); check(b.bubbles.size() == 2, "只誇一次");
    check(b.coach->newHints == 1 && b.coach->newAdopted == 1, "統計");
    b.time = 601; b.type("abcd "); check(b.bubbles.size() == 3, "隔十分鐘再提示");
    b.coach->adopted = 9; b.type("ab "); check(b.bubbles.back() == "已經改用短碼 10 次了！", "里程碑");
    b.e.coachEnabled = false; b.time = 2000; size_t n = b.bubbles.size(); b.type("abcd "); check(b.bubbles.size() == n, "可以關掉");
    check(b.flush() == "好好好好天好好好", "教練不影響送出的字");
}

static void testFinish() {
    Bench b(typing());
    b.type("ab"); check(b.e.finish() == "好" && b.e.composing().empty() && b.e.take().empty(), "換輸入框時送出第一個字");
    b.type("zz"); check(b.e.finish().empty(), "沒有候選字就丟掉");
    b.type(",,ai"); check(b.e.finish().empty(), "指令丟掉");
    b.type("d ").flush(); check(b.type("d ").flush() == "發", "之後正常");
}

static void testMascot() {
    MascotMood m;
    check(m.face(0) == Face::idle && !m.nextChange(0), "還沒打字");
    m.press(0); check(m.face(1.4) == Face::typing && m.face(1.5) == Face::idle && m.face(8) == Face::sleep, "打字、待機、睡著");
    check(m.nextChange(1) == 1.5 && m.nextChange(2) == 8 && !m.nextChange(9), "下次換圖");
    MascotMood c; for (int i = 0; i < 5; i++) c.press(10 + i * .2);
    c.press(10.801); check(c.face(10.81) == Face::typing, "同一次按鍵只算一次");
    c.press(11); check(c.face(11) == Face::combo, "連打");
    Rect screen{-1000, 100, 1000, 800};
    std::vector<int> sides(4);
    for (int y = 100; y <= 870; y += 35) for (int x = -1000; x <= -80; x += 20) for (bool up : {false, true}) {
        Rect p{x, y, 80, 30};
        auto cat = MascotMood::beside(p, 56, screen, up, 4);
        if (!cat || !screen.contains(*cat) || cat->intersects(p)) { check(false, "貓娘位置"); return; }
        auto bub = MascotMood::bubble(150, 40, *cat, p, screen, up);
        if (!bub || !screen.contains(bub->frame) || bub->frame.intersects(p) || bub->frame.intersects(*cat)) { check(false, "泡泡位置"); return; }
        sides[(int)bub->side]++;
    }
    check(sides[0] && sides[1] && sides[2] + sides[3], "會依位置換邊");
    check(!MascotMood::beside({-980, 400, 960, 30}, 56, screen, false, 4), "兩側都放不下");
}

/// 隨機亂按：wants 與 handle 必須一致，也不可當掉
static void testRandomKeys() {
    std::mt19937 rng(7);
    const int vks[] = {'A','B','C','D','M','P','R','S','T','V','Z','I','H','Y','O', 0xBC,0xBC,0xBC,0xBE,0xBA,0xBF,0xBD, '1','2','3','4','8',
                       vk::Space,vk::Space,vk::Back,vk::Enter,vk::Esc,vk::Tab,vk::PageDown,vk::PageUp,vk::Left,vk::Right,vk::Up,vk::Down,0x74};
    for (int round = 0; round < 40; round++) {
        Bench b(typing());
        for (int i = 0; i < 1500; i++) {
            int r = rng() % 100;
            if (r == 0) { b.e.toggleEnglish(); b.k.sync(); }
            else if (r == 1) { b.e.finish(); b.marked.clear(); b.k.sync(); }
            else b.key({vks[rng() % std::size(vks)], r < 12, r == 99});
            b.apply();
            bool typing = !b.e.composing().empty() || !b.e.zhuyinBuffer().empty();
            if (typing != !b.marked.empty()) { check(false, "組字顯示與狀態不符：" + b.e.composing() + "／" + b.marked); return; }
            if (b.k.pager.items != b.e.candidates()) { check(false, "選字窗與候選字不符"); return; }
        }
    }
}

int main(int argc, char** argv) {
    if (argc > 1) dataDir = argv[1];
    if (readFile(dataDir + "/zhuyin.txt").empty()) { std::printf("找不到資料檔 %s\n", dataDir.c_str()); return 2; }
    testTable(); testShortest(); testTyping(); testShiftKeys(); testEnglishMode(); testCommands(); testModes();
    testZhuyin(); testCoach(); testFinish(); testMascot(); testRandomKeys();
    std::printf("通過 %d，失敗 %d\n", passed, failed);
    return failed ? 1 : 0;
}
