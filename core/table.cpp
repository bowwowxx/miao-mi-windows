#include "table.h"
#include "text.h"
#include <algorithm>
#include <set>

namespace miaomi {

namespace {
constexpr uint32_t kVersion = 3, kNoShortest = 0xFFFFFFFF;
constexpr size_t kHeader = 128, kFirstPage = 10;

void put32(std::string& s, uint32_t v) { for (int i = 0; i < 4; i++) s += char(v >> (8 * i)); }
void put16(std::string& s, uint16_t v) { for (int i = 0; i < 2; i++) s += char(v >> (8 * i)); }
void set32(std::string& s, size_t off, uint32_t v) { for (int i = 0; i < 4; i++) s[off + i] = char(v >> (8 * i)); }

std::vector<std::string> words(std::string_view s) {
    std::vector<std::string> out;
    while (!s.empty()) {
        size_t end = s.find(' ');
        if (end) out.emplace_back(s.substr(0, end));
        if (end == s.npos) break;
        s.remove_prefix(end + 1);
    }
    return out;
}

struct Range { uint32_t from, to; };
#include "skipped.inc"

/// Mac 版會略過這種資料，這裡照做，兩邊的選字位置才會一致
bool skippedOnMac(std::string_view s, bool tab) {
    unsigned char c = s[0];
    size_t n = charLen(c);
    uint32_t u = n == 1 ? c : c & (0x7F >> n);
    for (size_t i = 1; i < n; i++) u = u << 6 | ((unsigned char)s[i] & 0x3F);
    auto in = [u](auto& ranges) {
        auto it = std::upper_bound(std::begin(ranges), std::end(ranges), u, [](uint32_t v, auto& r) { return v < r.from; });
        return it != std::begin(ranges) && u <= std::prev(it)->to;
    };
    return tab ? in(kSkipTab) : in(kSkipSpace);
}
} // namespace

bool splitOnce(std::string_view line, char sep, std::string_view& a, std::string_view& b) {
    while (!line.empty() && line.front() == sep) line.remove_prefix(1);
    size_t at = line.find(sep);
    if (at == line.npos) return false;
    a = line.substr(0, at);
    b = line.substr(at + 1);
    while (!b.empty() && b.front() == sep) b.remove_prefix(1);
    return !a.empty() && !b.empty();
}

bool validUtf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        for (size_t j = 1; j < n; j++) if (((unsigned char)s[i + j] & 0xC0) != 0x80) return false;
        if (c == 0xE0 && (unsigned char)s[i + 1] < 0xA0) return false;
        if (c == 0xF0 && (unsigned char)s[i + 1] < 0x90) return false;
        i += n;
    }
    return true;
}

// MARK: - 編譯

std::string compileCin(std::string_view cin) {
    if (!validUtf8(cin)) return {};
    std::map<std::string, std::vector<std::string>> entries;   // 依字碼的 ASCII 順序
    std::string selkeys = "0123456789", cname;                 // 與讀取端的預設值不同，和 Mac 版一致
    bool inside = false;
    eachLine(cin, [&](std::string_view raw) {
        auto t = trim(raw);
        if (t.starts_with("%selkey ")) { selkeys = trim(t.substr(8)); return; }
        if (t.starts_with("%cname ")) { cname = trim(t.substr(7)); return; }
        if (t == "%chardef begin") { inside = true; return; }
        if (t == "%chardef end") { inside = false; return; }
        if (!inside) return;
        std::string_view a, b;
        bool tab = t.find('\t') != t.npos;
        if (!splitOnce(t, tab ? '\t' : ' ', a, b) || skippedOnMac(b, tab)) return;
        if (std::any_of(a.begin(), a.end(), [](char c) { return (unsigned char)c >= 0x80; })) return;
        entries[lower(a)].emplace_back(trim(b));
    });
    if (entries.empty()) return {};

    // 每個值的最短字碼：依序比較長度、候選位置、字母順序；只列入排在第一頁的
    struct Best { size_t len, pos, index; };
    std::unordered_map<std::string, Best> best;
    size_t index = 0;
    for (auto& [code, vals] : entries) {
        for (size_t pos = 0; pos < std::min(vals.size(), kFirstPage); pos++) {
            auto [it, fresh] = best.try_emplace(vals[pos], Best{code.size(), pos, index});
            if (!fresh && std::pair(code.size(), pos) < std::pair(it->second.len, it->second.pos)) it->second = {code.size(), pos, index};
        }
        index++;
    }

    std::string codes, vals, strings, valueTable, shortest, pool;
    uint64_t valueCount = 0;
    for (auto& [code, list] : entries) {
        if (code.size() > 0xFFFF || list.size() > 0xFFFF) return {};
        put32(codes, (uint32_t)strings.size()); put16(codes, (uint16_t)code.size());
        strings += code;
        put32(vals, (uint32_t)valueCount); put16(vals, (uint16_t)list.size()); put16(vals, 0);
        for (auto& v : list) {
            if (v.size() > 0xFFFF) return {};
            put32(valueTable, (uint32_t)pool.size()); put16(valueTable, (uint16_t)v.size()); put16(valueTable, 0);
            pool += v;
            auto it = best.find(v);
            put32(shortest, it == best.end() ? kNoShortest : (uint32_t)it->second.index);
        }
        valueCount += list.size();
    }

    std::string head(kHeader, '\0');
    head.replace(0, 4, "CINM");
    set32(head, 4, (uint32_t)entries.size());
    if (std::any_of(selkeys.begin(), selkeys.end(), [](char c) { return (unsigned char)c >= 0x80; })) selkeys.clear();
    selkeys.resize(std::min<size_t>(selkeys.size(), 10));
    head[8] = (char)selkeys.size();
    head.replace(9, selkeys.size(), selkeys);
    size_t nameLen = std::min<size_t>(cname.size(), 64);
    while (nameLen < cname.size() && nameLen && ((unsigned char)cname[nameLen] & 0xC0) == 0x80) nameLen--;
    cname.resize(nameLen);
    head[20] = (char)cname.size();
    head.replace(22, cname.size(), cname);
    size_t off = kHeader;
    auto place = [&](size_t at, const std::string& s) { set32(head, at, (uint32_t)off); off += s.size(); };
    place(96, codes); place(100, vals); place(104, strings); place(108, valueTable); place(124, shortest); place(116, pool);
    if (off > 0xFFFFFFFFull) return {};
    set32(head, 112, kVersion);
    set32(head, 120, (uint32_t)valueCount);
    return head + codes + vals + strings + valueTable + shortest + pool;
}

// MARK: - 讀取

uint32_t Table::u32(size_t o) const {
    auto p = (const unsigned char*)d_.data() + o;
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}
uint16_t Table::u16(size_t o) const {
    auto p = (const unsigned char*)d_.data() + o;
    return uint16_t(p[0] | p[1] << 8);
}

bool Table::load(std::shared_ptr<const Blob> bin) {
    if (!bin) return false;
    d_ = bin->view();
    auto fail = [&] { d_ = {}; return false; };
    if (d_.size() < kHeader || d_.substr(0, 4) != "CINM" || u32(112) != kVersion) return fail();
    uint64_t n = u32(4), m = u32(120), codes = u32(96), vals = u32(100), strings = u32(104), table = u32(108), shortest = u32(124), pool = u32(116);
    if (!n || !m || codes != kHeader || vals != codes + n * 6 || strings != vals + n * 8 || table < strings ||
        shortest != table + m * 8 || pool != shortest + m * 4 || pool > d_.size()) return fail();
    // 最後一筆的結尾必須剛好是區段結尾，截斷的檔案在這裡就會被擋下
    size_t lastCode = size_t(codes + (n - 1) * 6), lastValue = size_t(table + (m - 1) * 8);
    if (strings + u32(lastCode) + u16(lastCode + 4) != table || pool + u32(lastValue) + u16(lastValue + 4) != d_.size()) return fail();

    blob_ = std::move(bin);
    entryCount_ = size_t(n); valueCount_ = size_t(m);   // 都不超過檔案大小，32 位元也放得下
    valsOff_ = size_t(vals); stringsOff_ = size_t(strings); valueTableOff_ = size_t(table); shortestOff_ = size_t(shortest); poolOff_ = size_t(pool);
    size_t keys = (unsigned char)d_[8];
    if (keys && keys <= 10) selKeys_ = d_.substr(9, keys);
    for (size_t i = 0; i < entryCount_; i++) maxCode_ = std::max<size_t>(maxCode_, u16(kHeader + i * 6 + 4));
    return true;
}

void Table::addExtra(std::string_view text) {
    if (!validUtf8(text)) return;
    eachLine(text, [&](std::string_view raw) {
        auto t = trim(raw);
        std::string_view a, b;
        if (t.empty() || t.front() == '#' || !splitOnce(t, '\t', a, b)) return;
        auto code = lower(a);
        maxCode_ = std::max(maxCode_, code.size());
        extra_[code].emplace_back(b);
    });
}

std::string_view Table::code(size_t i) const {
    size_t off = stringsOff_ + u32(kHeader + i * 6), len = u16(kHeader + i * 6 + 4);
    return off + len <= valueTableOff_ ? d_.substr(off, len) : std::string_view{};
}

std::vector<std::string> Table::values(size_t i) const {
    std::vector<std::string> out;
    size_t first = u32(valsOff_ + i * 8), n = u16(valsOff_ + i * 8 + 4);
    if (first + n > valueCount_) return out;
    out.reserve(n);
    for (size_t j = first; j < first + n; j++) {
        size_t off = poolOff_ + u32(valueTableOff_ + j * 8), len = u16(valueTableOff_ + j * 8 + 4);
        if (off + len > d_.size()) return {};
        out.emplace_back(d_.substr(off, len));
    }
    return out;
}

size_t Table::lowerBound(std::string_view key) const {
    size_t lo = 0, hi = entryCount_;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (code(mid) < key) lo = mid + 1; else hi = mid;
    }
    return lo;
}

std::optional<size_t> Table::find(std::string_view c) const {
    size_t i = lowerBound(c);
    if (i < entryCount_ && code(i) == c) return i;
    return {};
}

std::vector<std::string> Table::binLookup(std::string_view c) const {
    auto i = find(lower(c));
    return i ? values(*i) : std::vector<std::string>{};
}

std::vector<std::string> Table::lookup(std::string_view c) const {
    auto out = binLookup(c);
    if (auto it = extra_.find(lower(c)); it != extra_.end()) out.insert(out.begin(), it->second.begin(), it->second.end());
    return out;
}

bool Table::hasPrefix(std::string_view prefix) const {
    auto p = lower(prefix);
    size_t i = lowerBound(p);
    if (i < entryCount_ && code(i).starts_with(p)) return true;
    auto it = extra_.lower_bound(p);
    return it != extra_.end() && it->first.starts_with(p);
}

std::optional<std::string> Table::shorterCode(std::string_view text, std::string_view typed) const {
    auto i = find(lower(typed));
    if (!i) return {};
    auto list = values(*i);
    auto pos = std::find(list.begin(), list.end(), text);
    if (pos == list.end()) return {};
    size_t value = u32(valsOff_ + *i * 8) + (pos - list.begin());
    size_t shortest = u32(shortestOff_ + value * 4);
    if (shortest >= entryCount_) return {};
    auto c = code(shortest);
    if (c.empty() || c.size() >= typed.size()) return {};
    return std::string(c);
}

/// `*` 代表一個以上的任意字元
static bool matches(std::string_view p, std::string_view s) {
    if (p.empty()) return s.empty();
    if (p[0] != '*') return !s.empty() && s[0] == p[0] && matches(p.substr(1), s.substr(1));
    for (size_t n = 1; n <= s.size(); n++) if (matches(p.substr(1), s.substr(n))) return true;
    return false;
}

std::vector<std::string> Table::wildcard(std::string_view pattern) const {
    auto pat = lower(pattern);
    size_t star = pat.find('*');
    if (star == pat.npos) return lookup(pat);
    auto fix = pat.substr(0, star);
    std::vector<std::string> out;
    std::set<std::string> seen;
    auto add = [&](const std::vector<std::string>& list) { for (auto& v : list) if (seen.insert(v).second) out.push_back(v); };
    for (size_t i = lowerBound(fix); i < entryCount_ && code(i).starts_with(fix); i++) if (matches(pat, code(i))) add(values(i));
    for (auto it = extra_.lower_bound(fix); it != extra_.end() && it->first.starts_with(fix); ++it) if (matches(pat, it->first)) add(it->second);
    return out;
}

std::vector<std::string> Table::reverse(const std::string& ch) const {
    std::call_once(reverseOnce_, [&] {
        for (size_t i = 0; i < entryCount_; i++) for (auto& v : values(i)) reverse_[v].emplace_back(code(i));
        for (auto& [c, list] : extra_) for (auto& v : list) reverse_[v].push_back(c);
    });
    auto it = reverse_.find(ch);
    return it == reverse_.end() ? std::vector<std::string>{} : it->second;
}

size_t Table::distinctCount() const {
    std::set<std::string> seen;
    for (size_t i = 0; i < entryCount_; i++) for (auto& v : values(i)) seen.insert(v);
    for (auto& [c, list] : extra_) seen.insert(list.begin(), list.end());
    return seen.size();
}

// MARK: - 繁簡與注音

/// 每行「標記<Tab>鍵<Tab>值」
template <class F> static void eachRow(std::string_view text, F f) {
    eachLine(text, [&](std::string_view line) {
        std::string_view tag, rest, key, value;
        if (splitOnce(line, '\t', tag, rest) && splitOnce(rest, '\t', key, value)) f(tag, std::string(key), value);
    });
}

Converter::Converter(std::string_view text) {
    eachRow(text, [&](std::string_view tag, std::string key, std::string_view value) { (tag == "t2s" ? t2s_ : s2t_)[key] = value; });
}

bool Converter::isTraditionalOnly(const std::string& s) const {
    auto it = t2s_.find(s);
    return it != t2s_.end() && it->second != s;
}

std::string Converter::convert(const std::string& s, const Map& map) {
    if (auto it = map.find(s); it != map.end()) return it->second;
    std::string out;
    for (auto& c : chars(s)) { auto it = map.find(c); out += it == map.end() ? c : it->second; }
    return out;
}

Zhuyin::Zhuyin(std::string_view text) {
    eachRow(text, [&](std::string_view tag, std::string key, std::string_view value) { (tag == "z" ? toChars_ : toZhuyin_)[key] = words(value); });
}

std::vector<std::string> Zhuyin::charsFor(const std::string& zhuyin) const {
    auto it = toChars_.find(zhuyin);
    return it == toChars_.end() ? std::vector<std::string>{} : it->second;
}

std::optional<Zhuyin::Homophones> Zhuyin::homophones(const std::string& ch) const {
    auto it = toZhuyin_.find(ch);
    if (it == toZhuyin_.end()) return {};
    for (auto& zy : it->second) {
        auto list = charsFor(zy);
        std::erase(list, ch);
        if (!list.empty()) return Homophones{zy, list};
    }
    return {};
}

} // namespace miaomi
