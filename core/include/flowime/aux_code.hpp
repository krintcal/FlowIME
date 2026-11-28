#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace flowime {

// Compact radical/shape auxiliary code table inspired by rime-wanxiang / Xiaohe shape codes.
// Enables semicolon-triggered zero-paging disambiguation (e.g. "li;m" -> 李/梨/栗, "he;s" -> 河, "shuan;m" -> 栓).
class AuxCodeTable {
public:
    AuxCodeTable();

    // Returns true if the first or last UTF-8 character of `word` matches the auxiliary code prefix.
    bool matches_aux(std::string_view word, std::string_view aux_prefix) const;

    // Returns human-readable radical hint for UI aux_hint (e.g. "m" -> "木/米/门/目").
    std::string describe_code(std::string_view aux_prefix) const;

private:
    std::unordered_map<std::string, std::string> char_to_codes_;
    static std::string first_utf8_char(std::string_view s);
    static std::string last_utf8_char(std::string_view s);
};

} // namespace flowime
