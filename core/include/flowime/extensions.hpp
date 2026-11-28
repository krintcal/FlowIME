#pragma once

#include "flowime/types.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace flowime {

class ExtensionEngine {
public:
    ExtensionEngine();

    // v-mode: calculator, Chinese uppercase numbers, financial amounts, date/time
    std::vector<CandidateItem> handle_v_mode(std::string_view raw_after_v) const;

    // u-mode: component/radical splitting & stroke lookup with pronunciation hints
    std::vector<CandidateItem> handle_u_mode(std::string_view raw_after_u) const;

    // Emoji semantic lookup by normalized pinyin
    std::vector<CandidateItem> lookup_emoji(std::string_view pinyin) const;

    // Expand dynamic snippet templates ($year, $month, $day, $date, $time, $datetime, $weekday)
    std::string expand_snippet_template(std::string_view tmpl) const;

    // Context-aware Chinese punctuation mapping
    std::optional<std::string> map_punctuation(
        char ascii_punct,
        std::string_view surrounding_before,
        bool smart_punctuation,
        bool auto_pair_quotes,
        bool& double_quote_open,
        bool& single_quote_open
    ) const;

    // Smart auto-spacing between CJK and ASCII/numbers
    std::string apply_auto_space(
        std::string_view surrounding_before,
        std::string_view commit_text
    ) const;

    static bool is_cjk_codepoint(uint32_t cp);
    static bool is_ascii_alnum(char c);
    static uint32_t last_utf8_codepoint(std::string_view s);
    static uint32_t first_utf8_codepoint(std::string_view s);

private:
    struct ChaiZiEntry {
        std::string components; // e.g., "huohuohuo"
        std::string character;  // e.g., "焱"
        std::string reading;    // e.g., "yàn"
    };

    std::vector<ChaiZiEntry> chaizi_table_;
    std::vector<std::pair<std::string, std::vector<std::string>>> emoji_table_;

    void init_chaizi();
    void init_emoji();

    // Recursive descent arithmetic expression evaluator
    static std::optional<double> evaluate_math(std::string_view expr);
    static std::string to_chinese_number(double value, bool financial);
};

} // namespace flowime
