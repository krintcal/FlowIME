#include "flowime/extensions.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace flowime {

namespace {

class MathParser {
public:
    explicit MathParser(std::string_view expr) : s_(expr) {}

    std::optional<double> parse() {
        skip_ws();
        auto val = parse_expr();
        skip_ws();
        if (!val.has_value() || pos_ != s_.size()) return std::nullopt;
        if (!std::isfinite(*val)) return std::nullopt;
        return val;
    }

private:
    std::string_view s_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }

    char peek() const { return pos_ < s_.size() ? s_[pos_] : '\0'; }

    std::optional<double> parse_expr() {
        auto lhs = parse_term();
        if (!lhs) return std::nullopt;
        while (true) {
            skip_ws();
            char op = peek();
            if (op == '+' || op == '-') {
                ++pos_;
                auto rhs = parse_term();
                if (!rhs) return std::nullopt;
                *lhs = (op == '+') ? (*lhs + *rhs) : (*lhs - *rhs);
            } else {
                break;
            }
        }
        return lhs;
    }

    std::optional<double> parse_term() {
        auto lhs = parse_power();
        if (!lhs) return std::nullopt;
        while (true) {
            skip_ws();
            char op = peek();
            if (op == '*' || op == '/' || op == '%') {
                ++pos_;
                auto rhs = parse_power();
                if (!rhs) return std::nullopt;
                if (op == '*') *lhs *= *rhs;
                else if (op == '/') {
                    if (std::fabs(*rhs) < 1e-15) return std::nullopt;
                    *lhs /= *rhs;
                } else {
                    if (std::fabs(*rhs) < 1e-15) return std::nullopt;
                    *lhs = std::fmod(*lhs, *rhs);
                }
            } else {
                break;
            }
        }
        return lhs;
    }

    std::optional<double> parse_power() {
        auto base = parse_unary();
        if (!base) return std::nullopt;
        skip_ws();
        if (peek() == '^') {
            ++pos_;
            auto exp = parse_power();
            if (!exp) return std::nullopt;
            return std::pow(*base, *exp);
        }
        return base;
    }

    std::optional<double> parse_unary() {
        skip_ws();
        if (peek() == '+') {
            ++pos_;
            return parse_unary();
        }
        if (peek() == '-') {
            ++pos_;
            auto v = parse_unary();
            return v ? std::optional<double>(-*v) : std::nullopt;
        }
        return parse_primary();
    }

    std::optional<double> parse_primary() {
        skip_ws();
        if (peek() == '(') {
            ++pos_;
            auto v = parse_expr();
            skip_ws();
            if (!v || peek() != ')') return std::nullopt;
            ++pos_;
            return v;
        }
        size_t start = pos_;
        bool seen_dot = false;
        while (pos_ < s_.size()) {
            char c = s_[pos_];
            if (std::isdigit(static_cast<unsigned char>(c))) {
                ++pos_;
            } else if (c == '.' && !seen_dot) {
                seen_dot = true;
                ++pos_;
            } else {
                break;
            }
        }
        if (pos_ == start) return std::nullopt;
        try {
            return std::stod(std::string(s_.substr(start, pos_ - start)));
        } catch (...) {
            return std::nullopt;
        }
    }
};

std::string format_number_clean(double v) {
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) {
        return std::to_string(static_cast<long long>(std::llround(v)));
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(6) << v;
    std::string s = oss.str();
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

bool is_pure_number(std::string_view s) {
    if (s.empty()) return false;
    bool dot = false;
    bool digit = false;
    for (char c : s) {
        if (std::isdigit(static_cast<unsigned char>(c))) digit = true;
        else if (c == '.' && !dot) dot = true;
        else return false;
    }
    return digit;
}

} // namespace

ExtensionEngine::ExtensionEngine() {
    init_chaizi();
    init_emoji();
}

void ExtensionEngine::init_chaizi() {
    chaizi_table_ = {
        {"huohuohuo", "焱", "yàn"},
        {"mumumu", "森", "sēn"},
        {"shuishuishui", "淼", "miǎo"},
        {"jinjinjin", "鑫", "xīn"},
        {"tututu", "垚", "yáo"},
        {"ririri", "晶", "jīng"},
        {"koukoukou", "品", "pǐn"},
        {"renrenren", "众", "zhòng"},
        {"shishishi", "磊", "lěi"},
        {"checheche", "轰", "hōng"},
        {"niuniuniu", "犇", "bēn"},
        {"mamama", "骉", "biāo"},
        {"yuyuyu", "鱻", "xiān"},
        {"longlonglong", "龘", "dá"},
        {"riyue", "明", "míng"},
        {"nvzi", "好", "hǎo"},
        {"mumu", "林", "lín"},
        {"huohuo", "炎", "yán"},
        {"renmu", "休", "xiū"},
        {"tianli", "男", "nán"},
        {"xiaotu", "尘", "chén"},
        {"xiaoda", "尖", "jiān"},
        {"shanshi", "岩", "yán"},
        {"zhuma", "笃", "dǔ"},
        {"kouwen", "问", "wèn"},
        {"menkou", "问", "wèn"},
        {"menri", "间", "jiān"},
        {"mener", "闻", "wén"},
        {"baiwang", "皇", "huáng"},
        {"wangbai", "碧", "bì"},
        {"qianli", "重", "zhòng"},
        {"badao", "分", "fēn"},
        {"yikou", "名", "míng"},
        {"guyue", "胡", "hú"},
        {"shuiyou", "汉", "hàn"},
        {"shuigong", "江", "jiāng"},
        {"shuike", "河", "hé"},
        {"yanshe", "话", "huà"},
        {"xinqing", "情", "qíng"},
        {"rizhe", "暑", "shǔ"},
        {"baishui", "泉", "quán"},
        {"mizi", "籽", "zǐ"},
        {"hekou", "和", "hé"},
        {"kouhe", "味", "wèi"},
    };
}

void ExtensionEngine::init_emoji() {
    emoji_table_ = {
        {"kai xin", {"😄", "😊", "🥳"}},
        {"gao xing", {"😄", "🎉"}},
        {"ha ha", {"😂", "🤣"}},
        {"ha ha ha", {"🤣", "😂"}},
        {"xiao", {"😊", "😄"}},
        {"ku", {"😭", "😢"}},
        {"ai", {"❤️", "🥰"}},
        {"xi huan", {"❤️", "😍"}},
        {"jia you", {"💪", "🔥"}},
        {"xie xie", {"🙏", "💐"}},
        {"gan xie", {"🙏", "❤️"}},
        {"wan an", {"🌙", "😴"}},
        {"zao an", {"☀️", "🌅"}},
        {"zao shang hao", {"☀️", "👋"}},
        {"ni hao", {"👋", "😊"}},
        {"zai jian", {"👋"}},
        {"zan", {"👍", "👏"}},
        {"niu", {"🐂", "🔥"}},
        {"huo", {"🔥"}},
        {"qian", {"💰", "💸"}},
        {"fa cai", {"🧧", "💰"}},
        {"sheng ri", {"🎂", "🎉"}},
        {"qing zhu", {"🎉", "🥳"}},
        {"cheng gong", {"✅", "🎉"}},
        {"shi bai", {"❌", "😅"}},
        {"wen ti", {"❓", "🤔"}},
        {"si kao", {"🤔", "💡"}},
        {"ling gan", {"💡", "✨"}},
        {"dian nao", {"💻"}},
        {"shou ji", {"📱"}},
        {"ka fei", {"☕"}},
        {"chi fan", {"🍚", "🍜"}},
        {"tian qi", {"🌤️", "☀️"}},
        {"tai yang", {"☀️"}},
        {"xia yu", {"🌧️", "☔"}},
        {"xing xing", {"⭐", "✨"}},
        {"yin yue", {"🎵", "🎧"}},
        {"shui jiao", {"😴", "💤"}},
    };
}

std::optional<double> ExtensionEngine::evaluate_math(std::string_view expr) {
    MathParser p(expr);
    return p.parse();
}

std::string ExtensionEngine::to_chinese_number(double value, bool financial) {
    if (value < 0 || value >= 1e12) return "";
    static const char* kNormalDigits[] = {"零","一","二","三","四","五","六","七","八","九"};
    static const char* kFinDigits[]    = {"零","壹","贰","叁","肆","伍","陆","柒","捌","玖"};
    static const char* kNormalUnits[]  = {"","十","百","千"};
    static const char* kFinUnits[]     = {"","拾","佰","仟"};
    static const char* kBigUnits[]     = {"","万","亿"};

    const char** digits = financial ? kFinDigits : kNormalDigits;
    const char** units  = financial ? kFinUnits : kNormalUnits;

    long long int_part = static_cast<long long>(std::floor(value + 1e-9));
    long long frac_cents = static_cast<long long>(std::llround((value - static_cast<double>(int_part)) * 100.0));
    if (frac_cents >= 100) {
        int_part += 1;
        frac_cents -= 100;
    }

    auto convert_section = [&](int sec) -> std::string {
        std::string res;
        bool zero_flag = false;
        for (int i = 3; i >= 0; --i) {
            int p = 1;
            for (int k = 0; k < i; ++k) p *= 10;
            int d = (sec / p) % 10;
            if (d == 0) {
                if (!res.empty()) zero_flag = true;
            } else {
                if (zero_flag) {
                    res += digits[0];
                    zero_flag = false;
                }
                res += digits[d];
                res += units[i];
            }
        }
        return res;
    };

    std::string out;
    if (int_part == 0) {
        out = digits[0];
    } else {
        int secs[3] = {
            static_cast<int>(int_part % 10000),
            static_cast<int>((int_part / 10000) % 10000),
            static_cast<int>((int_part / 100000000) % 10000)
        };
        bool need_zero = false;
        for (int i = 2; i >= 0; --i) {
            if (secs[i] == 0) {
                if (!out.empty()) need_zero = true;
            } else {
                if (need_zero || (!out.empty() && secs[i] < 1000)) {
                    out += digits[0];
                }
                need_zero = false;
                out += convert_section(secs[i]);
                out += kBigUnits[i];
            }
        }
    }

    if (financial) {
        out += "元";
        if (frac_cents == 0) {
            out += "整";
        } else {
            int jiao = static_cast<int>(frac_cents / 10);
            int fen = static_cast<int>(frac_cents % 10);
            if (jiao > 0) {
                out += digits[jiao];
                out += "角";
            } else {
                out += "零";
            }
            if (fen > 0) {
                out += digits[fen];
                out += "分";
            }
        }
    } else if (frac_cents > 0) {
        out += "点";
        int d1 = static_cast<int>(frac_cents / 10);
        int d2 = static_cast<int>(frac_cents % 10);
        out += digits[d1];
        if (d2 > 0) out += digits[d2];
    }
    return out;
}

std::vector<CandidateItem> ExtensionEngine::handle_v_mode(std::string_view raw_after_v) const {
    std::vector<CandidateItem> out;
    if (raw_after_v.empty()) {
        out.push_back(CandidateItem{expand_snippet_template("$date"), expand_snippet_template("$date"), "当前日期", "", 10.0, 1, CandidateSource::ExtensionV});
        out.push_back(CandidateItem{expand_snippet_template("$time"), expand_snippet_template("$time"), "当前时间", "", 9.0, 1, CandidateSource::ExtensionV});
        return out;
    }

    if (raw_after_v == "date" || raw_after_v == "rq") {
        std::string d = expand_snippet_template("$date");
        out.push_back(CandidateItem{d, d, "日期", "", 10.0, raw_after_v.size() + 1, CandidateSource::ExtensionV});
        return out;
    }
    if (raw_after_v == "time" || raw_after_v == "sj") {
        std::string t = expand_snippet_template("$time");
        out.push_back(CandidateItem{t, t, "时间", "", 10.0, raw_after_v.size() + 1, CandidateSource::ExtensionV});
        return out;
    }

    // Try math / number evaluation
    auto val = evaluate_math(raw_after_v);
    if (val.has_value()) {
        std::string num_str = format_number_clean(*val);
        bool pure_num = is_pure_number(raw_after_v);

        if (!pure_num) {
            out.push_back(CandidateItem{num_str, num_str, "计算结果", "", 10.0, raw_after_v.size() + 1, CandidateSource::ExtensionV});
            std::string eq = std::string(raw_after_v) + "=" + num_str;
            out.push_back(CandidateItem{eq, eq, "完整算式", "", 9.0, raw_after_v.size() + 1, CandidateSource::ExtensionV});
        }
        if (*val >= 0 && *val < 1e12) {
            std::string cn_normal = to_chinese_number(*val, false);
            std::string cn_fin = to_chinese_number(*val, true);
            if (!cn_normal.empty()) {
                out.push_back(CandidateItem{cn_normal, cn_normal, "中文数字", "", pure_num ? 10.0 : 8.0, raw_after_v.size() + 1, CandidateSource::ExtensionV});
            }
            if (!cn_fin.empty()) {
                out.push_back(CandidateItem{cn_fin, cn_fin, "财务大写", "", pure_num ? 9.5 : 7.5, raw_after_v.size() + 1, CandidateSource::ExtensionV});
            }
        }
    }

    // Always allow committing raw text without leading 'v'
    out.push_back(CandidateItem{std::string(raw_after_v), std::string(raw_after_v), "原样输出", "", -1.0, raw_after_v.size() + 1, CandidateSource::Raw});
    return out;
}

std::vector<CandidateItem> ExtensionEngine::handle_u_mode(std::string_view raw_after_u) const {
    std::vector<CandidateItem> out;
    if (raw_after_u.empty()) return out;

    std::string query;
    for (char c : raw_after_u) {
        if (std::isalpha(static_cast<unsigned char>(c))) {
            query.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }

    for (const auto& entry : chaizi_table_) {
        if (entry.components == query) {
            out.push_back(CandidateItem{
                entry.character, entry.character, "[" + entry.reading + "]", "", 10.0, raw_after_u.size() + 1, CandidateSource::ExtensionU
            });
        } else if (entry.components.size() > query.size() && entry.components.compare(0, query.size(), query) == 0) {
            out.push_back(CandidateItem{
                entry.character, entry.character, "[" + entry.reading + "] " + entry.components, "", 5.0, raw_after_u.size() + 1, CandidateSource::ExtensionU
            });
        }
    }
    return out;
}

std::vector<CandidateItem> ExtensionEngine::lookup_emoji(std::string_view pinyin) const {
    std::vector<CandidateItem> out;
    for (const auto& [py, list] : emoji_table_) {
        if (py == pinyin) {
            for (const auto& em : list) {
                out.push_back(CandidateItem{em, em, "Emoji", "", -10.0, 0, CandidateSource::Emoji});
            }
            break;
        }
    }
    return out;
}

std::string ExtensionEngine::expand_snippet_template(std::string_view tmpl) const {
    std::time_t t = std::time(nullptr);
    std::tm local_tm{};
#ifdef _WIN32
    localtime_s(&local_tm, &t);
#else
    localtime_r(&t, &local_tm);
#endif

    char buf_year[8], buf_month[8], buf_day[8], buf_ym[16], buf_date[32], buf_date_cn[48], buf_time[32], buf_dt[64], buf_iso[64];
    std::snprintf(buf_year, sizeof(buf_year), "%04d", local_tm.tm_year + 1900);
    std::snprintf(buf_month, sizeof(buf_month), "%02d", local_tm.tm_mon + 1);
    std::snprintf(buf_day, sizeof(buf_day), "%02d", local_tm.tm_mday);
    std::snprintf(buf_ym, sizeof(buf_ym), "%04d-%02d", local_tm.tm_year + 1900, local_tm.tm_mon + 1);
    std::snprintf(buf_date, sizeof(buf_date), "%04d-%02d-%02d", local_tm.tm_year + 1900, local_tm.tm_mon + 1, local_tm.tm_mday);
    std::snprintf(buf_date_cn, sizeof(buf_date_cn), "%04d年%d月%d日", local_tm.tm_year + 1900, local_tm.tm_mon + 1, local_tm.tm_mday);
    std::snprintf(buf_time, sizeof(buf_time), "%02d:%02d:%02d", local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec);
    std::snprintf(buf_dt, sizeof(buf_dt), "%s %s", buf_date, buf_time);
    std::snprintf(buf_iso, sizeof(buf_iso), "%sT%s", buf_date, buf_time);

    static const char* kWeekdays[] = {"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};
    const char* weekday = kWeekdays[local_tm.tm_wday % 7];

    std::string out(tmpl);
    auto replace_all = [&](std::string_view key, std::string_view val) {
        size_t pos = 0;
        while ((pos = out.find(key, pos)) != std::string::npos) {
            out.replace(pos, key.size(), val);
            pos += val.size();
        }
    };

    replace_all("$timestamp", buf_dt);
    replace_all("$datetime", buf_dt);
    replace_all("$iso", buf_iso);
    replace_all("$date_cn", buf_date_cn);
    replace_all("$date", buf_date);
    replace_all("$time", buf_time);
    replace_all("$ym", buf_ym);
    replace_all("$year", buf_year);
    replace_all("$month", buf_month);
    replace_all("$day", buf_day);
    replace_all("$weekday", weekday);
    return out;
}

std::optional<std::string> ExtensionEngine::map_punctuation(
    char c,
    std::string_view surrounding_before,
    bool smart_punctuation,
    bool auto_pair_quotes,
    bool& double_quote_open,
    bool& single_quote_open
) const {
    // Smart context: if right after a digit or ASCII URL/email char, keep '.' ':' ',' half-width
    if (smart_punctuation && !surrounding_before.empty()) {
        char prev = surrounding_before.back();
        if (std::isdigit(static_cast<unsigned char>(prev)) && (c == '.' || c == ':' || c == ',')) {
            return std::string(1, c);
        }
    }

    switch (c) {
        case ',': return "，";
        case '.': return "。";
        case '?': return "？";
        case '!': return "！";
        case ':': return "：";
        case ';': return "；";
        case '(': return "（";
        case ')': return "）";
        case '[': return "【";
        case ']': return "】";
        case '<': return "《";
        case '>': return "》";
        case '\\': return "、";
        case '^': return "……";
        case '_': return "——";
        case '"': {
            if (!auto_pair_quotes) return "“";
            std::string q = double_quote_open ? "”" : "“";
            double_quote_open = !double_quote_open;
            return q;
        }
        case '\'': {
            if (!auto_pair_quotes) return "‘";
            std::string q = single_quote_open ? "’" : "‘";
            single_quote_open = !single_quote_open;
            return q;
        }
        default:
            return std::nullopt;
    }
}

bool ExtensionEngine::is_cjk_codepoint(uint32_t cp) {
    return (cp >= 0x4E00 && cp <= 0x9FFF) ||
           (cp >= 0x3400 && cp <= 0x4DBF) ||
           (cp >= 0xF900 && cp <= 0xFAFF);
}

bool ExtensionEngine::is_ascii_alnum(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

uint32_t ExtensionEngine::first_utf8_codepoint(std::string_view s) {
    if (s.empty()) return 0;
    unsigned char c0 = static_cast<unsigned char>(s[0]);
    if (c0 < 0x80) return c0;
    if ((c0 & 0xE0) == 0xC0 && s.size() >= 2) {
        return ((c0 & 0x1F) << 6) | (static_cast<unsigned char>(s[1]) & 0x3F);
    }
    if ((c0 & 0xF0) == 0xE0 && s.size() >= 3) {
        return ((c0 & 0x0F) << 12) |
               ((static_cast<unsigned char>(s[1]) & 0x3F) << 6) |
               (static_cast<unsigned char>(s[2]) & 0x3F);
    }
    if ((c0 & 0xF8) == 0xF0 && s.size() >= 4) {
        return ((c0 & 0x07) << 18) |
               ((static_cast<unsigned char>(s[1]) & 0x3F) << 12) |
               ((static_cast<unsigned char>(s[2]) & 0x3F) << 6) |
               (static_cast<unsigned char>(s[3]) & 0x3F);
    }
    return 0;
}

uint32_t ExtensionEngine::last_utf8_codepoint(std::string_view s) {
    if (s.empty()) return 0;
    size_t i = s.size() - 1;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) {
        --i;
    }
    return first_utf8_codepoint(s.substr(i));
}

std::string ExtensionEngine::apply_auto_space(
    std::string_view surrounding_before,
    std::string_view commit_text
) const {
    if (surrounding_before.empty() || commit_text.empty()) {
        return std::string(commit_text);
    }
    uint32_t prev_cp = last_utf8_codepoint(surrounding_before);
    uint32_t next_cp = first_utf8_codepoint(commit_text);

    bool prev_cjk = is_cjk_codepoint(prev_cp);
    bool prev_ascii = (prev_cp < 128 && is_ascii_alnum(static_cast<char>(prev_cp)));
    bool next_cjk = is_cjk_codepoint(next_cp);
    bool next_ascii = (next_cp < 128 && is_ascii_alnum(static_cast<char>(next_cp)));

    if ((prev_cjk && next_ascii) || (prev_ascii && next_cjk)) {
        return " " + std::string(commit_text);
    }
    return std::string(commit_text);
}

} // namespace flowime
