#pragma once
// 字表：編譯 .cin → liu.bin（格式 v3，與 Mac 版相同），以及唯讀查表。
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace miaomi {

/// 把 .cin 內容編成 liu.bin 的內容。失敗（沒有字碼、數值超出格式範圍）回傳空字串，不截斷。
std::string compileCin(std::string_view cin);

/// 檔案內容（記憶體對映或一般緩衝區）
struct Blob {
    virtual ~Blob() = default;
    virtual std::string_view view() const = 0;
};
struct StringBlob : Blob {
    explicit StringBlob(std::string s) : data(std::move(s)) {}
    std::string_view view() const override { return data; }
    std::string data;
};

/// 建好之後就不再改動；換字表＝換一份新的 Table。反查表第一次用到才建立。
class Table {
public:
    Table() = default;
    /// 檢查檔頭與所有區段；不是完整的現行版本就不載入，回傳 false
    bool load(std::shared_ptr<const Blob> bin);
    /// 擴充表：每行「編碼<Tab>內容」，排在主字表前面
    void addExtra(std::string_view text);

    bool empty() const { return entryCount_ == 0 && extra_.empty(); }
    const std::string& selKeys() const { return selKeys_; }
    size_t maxCodeLength() const { return maxCode_; }
    size_t distinctCount() const;

    std::vector<std::string> lookup(std::string_view code) const;
    /// 只查主字表（不含擴充表）— 拆碼教練用
    std::vector<std::string> binLookup(std::string_view code) const;
    std::vector<std::string> wildcard(std::string_view pattern) const;
    bool hasPrefix(std::string_view prefix) const;
    /// 以 typed 打出 text 時，主字表若有更短的字碼就回傳它
    std::optional<std::string> shorterCode(std::string_view text, std::string_view typed) const;
    std::vector<std::string> reverse(const std::string& ch) const;

private:
    std::string_view code(size_t i) const;
    std::vector<std::string> values(size_t i) const;
    size_t lowerBound(std::string_view key) const;
    std::optional<size_t> find(std::string_view code) const;
    uint32_t u32(size_t off) const;
    uint16_t u16(size_t off) const;

    std::shared_ptr<const Blob> blob_;
    std::string_view d_;
    size_t entryCount_ = 0, valueCount_ = 0;
    size_t valsOff_ = 0, stringsOff_ = 0, valueTableOff_ = 0, shortestOff_ = 0, poolOff_ = 0;
    std::string selKeys_ = "1234567890";
    size_t maxCode_ = 4;
    std::map<std::string, std::vector<std::string>> extra_;
    mutable std::once_flag reverseOnce_;
    mutable std::unordered_map<std::string, std::vector<std::string>> reverse_;
};

/// 繁簡對照（data/convert.txt）
class Converter {
public:
    explicit Converter(std::string_view text);
    std::string toSimplified(const std::string& s) const { return convert(s, t2s_); }
    std::string toTraditional(const std::string& s) const { return convert(s, s2t_); }
    /// 有對應的簡體且與自己不同
    bool isTraditionalOnly(const std::string& s) const;
private:
    using Map = std::unordered_map<std::string, std::string>;
    static std::string convert(const std::string& s, const Map& map);
    Map t2s_, s2t_;
};

/// 注音與同音字（data/zhuyin.txt，已依字頻排序）
class Zhuyin {
public:
    explicit Zhuyin(std::string_view text);
    std::vector<std::string> charsFor(const std::string& zhuyin) const;
    struct Homophones { std::string zhuyin; std::vector<std::string> chars; };
    /// 只用最常用、而且有其他同音字的讀音
    std::optional<Homophones> homophones(const std::string& ch) const;
private:
    std::unordered_map<std::string, std::vector<std::string>> toChars_, toZhuyin_;
};

} // namespace miaomi
