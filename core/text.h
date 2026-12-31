#pragma once
// UTF-8 小工具。核心一律使用 UTF-8，到 TSF 邊界才轉成 UTF-16。
#include <string>
#include <string_view>
#include <vector>

namespace miaomi {

inline size_t charLen(unsigned char lead) { return lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4; }

inline std::vector<std::string> chars(std::string_view s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();) {
        size_t n = charLen((unsigned char)s[i]);
        out.emplace_back(s.substr(i, n));
        i += n;
    }
    return out;
}

inline size_t charCount(std::string_view s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

inline std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}

inline std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) if (c >= 'a' && c <= 'z') c -= 32;
    return out;
}

inline std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

/// 逐行處理，接受 \n、\r\n、\r，並略過開頭的 BOM
template <class F> void eachLine(std::string_view s, F f) {
    if (s.substr(0, 3) == "\xEF\xBB\xBF") s.remove_prefix(3);
    while (!s.empty()) {
        size_t end = s.find_first_of("\r\n");
        f(s.substr(0, end));
        if (end == s.npos) return;
        size_t skip = s[end] == '\r' && end + 1 < s.size() && s[end + 1] == '\n' ? 2 : 1;
        s.remove_prefix(end + skip);
    }
}

bool validUtf8(std::string_view s);

/// 切成「第一欄、其餘」；切不開時回傳 false
bool splitOnce(std::string_view line, char sep, std::string_view& a, std::string_view& b);

} // namespace miaomi
