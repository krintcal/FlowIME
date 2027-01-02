#include "flowime/pinyin.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace flowime {

namespace {

// Standard Mandarin syllables (~410)
static const char* kAllSyllables[] = {
    "a","ai","an","ang","ao",
    "ba","bai","ban","bang","bao","bei","ben","beng","bi","bian","biao","bie","bin","bing","bo","bu",
    "ca","cai","can","cang","cao","ce","cen","ceng","cha","chai","chan","chang","chao","che","chen","cheng","chi","chong","chou","chu","chua","chuai","chuan","chuang","chui","chun","chuo","ci","cong","cou","cu","cuan","cui","cun","cuo",
    "da","dai","dan","dang","dao","de","dei","den","deng","di","dia","dian","diao","die","ding","diu","dong","dou","du","duan","dui","dun","duo",
    "e","ei","en","eng","er",
    "fa","fan","fang","fei","fen","feng","fo","fou","fu",
    "ga","gai","gan","gang","gao","ge","gei","gen","geng","gong","gou","gu","gua","guai","guan","guang","gui","gun","guo",
    "ha","hai","han","hang","hao","he","hei","hen","heng","hong","hou","hu","hua","huai","huan","huang","hui","hun","huo",
    "ji","jia","jian","jiang","jiao","jie","jin","jing","jiong","jiu","ju","juan","jue","jun",
    "ka","kai","kan","kang","kao","ke","kei","ken","keng","kong","kou","ku","kua","kuai","kuan","kuang","kui","kun","kuo",
    "la","lai","lan","lang","lao","le","lei","leng","li","lia","lian","liang","liao","lie","lin","ling","liu","lo","long","lou","lu","luan","lue","lun","luo","lv","lve",
    "ma","mai","man","mang","mao","me","mei","men","meng","mi","mian","miao","mie","min","ming","miu","mo","mou","mu",
    "na","nai","nan","nang","nao","ne","nei","nen","neng","ni","nian","niang","niao","nie","nin","ning","niu","nong","nou","nu","nuan","nue","nun","nuo","nv","nve",
    "o","ou",
    "pa","pai","pan","pang","pao","pei","pen","peng","pi","pian","piao","pie","pin","ping","po","pou","pu",
    "qi","qia","qian","qiang","qiao","qie","qin","qing","qiong","qiu","qu","quan","que","qun",
    "ran","rang","rao","re","ren","reng","ri","rong","rou","ru","rua","ruan","rui","run","ruo",
    "sa","sai","san","sang","sao","se","sen","seng","sha","shai","shan","shang","shao","she","shei","shen","sheng","shi","shou","shu","shua","shuai","shuan","shuang","shui","shun","shuo","si","song","sou","su","suan","sui","sun","suo",
    "ta","tai","tan","tang","tao","te","tei","teng","ti","tian","tiao","tie","ting","tong","tou","tu","tuan","tui","tun","tuo",
    "wa","wai","wan","wang","wei","wen","weng","wo","wu",
    "xi","xia","xian","xiang","xiao","xie","xin","xing","xiong","xiu","xu","xuan","xue","xun",
    "ya","yan","yang","yao","ye","yi","yin","ying","yo","yong","you","yu","yuan","yue","yun",
    "za","zai","zan","zang","zao","ze","zei","zen","zeng","zha","zhai","zhan","zhang","zhao","zhe","zhei","zhen","zheng","zhi","zhong","zhou","zhu","zhua","zhuai","zhuan","zhuang","zhui","zhun","zhuo","zi","zong","zou","zu","zuan","zui","zun","zuo"
};

static const char* kInitials[] = {
    "b","p","m","f","d","t","n","l","g","k","h","j","q","x",
    "zh","ch","sh","r","z","c","s","y","w"
};

struct DoublePinyinLayout {
    std::unordered_map<char, std::string> initials;
    std::unordered_map<char, std::vector<std::string>> finals;
    std::unordered_map<std::string, std::string> zero_initials;
};

const DoublePinyinLayout& get_double_pinyin_layout(InputSchema schema) {
    static const DoublePinyinLayout xiaohe = [] {
        DoublePinyinLayout l;
        l.initials = {
            {'v', "zh"}, {'i', "ch"}, {'u', "sh"},
            {'b',"b"},{'p',"p"},{'m',"m"},{'f',"f"},{'d',"d"},{'t',"t"},{'n',"n"},{'l',"l"},
            {'g',"g"},{'k',"k"},{'h',"h"},{'j',"j"},{'q',"q"},{'x',"x"},{'r',"r"},{'z',"z"},
            {'c',"c"},{'s',"s"},{'y',"y"},{'w',"w"}
        };
        l.finals = {
            {'q', {"iu"}}, {'w', {"ei"}}, {'e', {"e"}}, {'r', {"uan"}}, {'t', {"ue", "ve"}},
            {'y', {"un"}}, {'u', {"u"}}, {'i', {"i"}}, {'o', {"o", "uo"}}, {'p', {"ie"}},
            {'a', {"a"}}, {'s', {"ong", "iong"}}, {'d', {"ai"}}, {'f', {"en"}}, {'g', {"eng"}},
            {'h', {"ang"}}, {'j', {"an"}}, {'k', {"ing", "uai"}}, {'l', {"iang", "uang"}},
            {'z', {"ou"}}, {'x', {"ia", "ua"}}, {'c', {"ao"}}, {'v', {"ui", "v"}}, {'b', {"in"}},
            {'n', {"iao"}}, {'m', {"ian"}}
        };
        l.zero_initials = {
            {"aa","a"},{"ai","ai"},{"an","an"},{"ah","ang"},{"ao","ao"},
            {"ee","e"},{"ei","ei"},{"en","en"},{"eg","eng"},{"er","er"},
            {"oo","o"},{"ou","ou"}
        };
        return l;
    }();

    static const DoublePinyinLayout ziranma = [] {
        DoublePinyinLayout l = xiaohe;
        l.finals['y'] = {"uai", "ing"};
        l.finals['k'] = {"ao"};
        l.finals['c'] = {"iao"};
        l.finals['n'] = {"in"};
        l.finals['b'] = {"ou"};
        l.finals['z'] = {"ei"};
        l.finals['w'] = {"ia", "ua"};
        l.finals['x'] = {"ie"};
        l.finals['p'] = {"un"};
        l.finals['l'] = {"ai"};
        l.finals['d'] = {"iang", "uang"};
        return l;
    }();

    static const DoublePinyinLayout microsoft = [] {
        DoublePinyinLayout l = ziranma;
        l.finals[';'] = {"ing"};
        l.finals['y'] = {"uai"};
        l.finals['v'] = {"ui", "ve"};
        l.zero_initials = {
            {"oa","a"},{"ol","ai"},{"oj","an"},{"oh","ang"},{"ok","ao"},
            {"oe","e"},{"oz","ei"},{"of","en"},{"og","eng"},{"or","er"},
            {"oo","o"},{"ob","ou"}
        };
        return l;
    }();

    static const DoublePinyinLayout sogou = [] {
        DoublePinyinLayout l = ziranma;
        l.finals[';'] = {"ing"};
        l.zero_initials = microsoft.zero_initials;
        return l;
    }();

    switch (schema) {
        case InputSchema::DoublePinyinXiaohe: return xiaohe;
        case InputSchema::DoublePinyinZiranma: return ziranma;
        case InputSchema::DoublePinyinMicrosoft: return microsoft;
        case InputSchema::DoublePinyinSogou: return sogou;
        default: return xiaohe;
    }
}

} // namespace

PinyinProcessor::PinyinProcessor() {
    init_tables();
}

void PinyinProcessor::init_tables() {
    for (const char* s : kAllSyllables) {
        std::string_view syl(s);
        valid_syllables_.insert(pack_ascii8(syl));
        for (size_t len = 1; len <= syl.size(); ++len) {
            valid_prefixes_.insert(pack_ascii8(syl.substr(0, len)));
        }
    }
    for (const char* ini : kInitials) {
        valid_initials_.insert(pack_ascii8(ini));
    }
}

bool PinyinProcessor::is_valid_syllable(std::string_view syl) const {
    return valid_syllables_.contains(pack_ascii8(syl));
}

bool PinyinProcessor::is_valid_initial(std::string_view ini) const {
    return valid_initials_.contains(pack_ascii8(ini));
}

bool PinyinProcessor::is_valid_prefix(std::string_view prefix) const {
    return valid_prefixes_.contains(pack_ascii8(prefix));
}

std::vector<std::string> PinyinProcessor::expand_double_pinyin(std::string_view pair, InputSchema schema) const {
    std::vector<std::string> out;
    if (pair.size() != 2) return out;
    char c1 = static_cast<char>(std::tolower(static_cast<unsigned char>(pair[0])));
    char c2 = static_cast<char>(std::tolower(static_cast<unsigned char>(pair[1])));
    const auto& layout = get_double_pinyin_layout(schema);

    std::string key;
    key.push_back(c1);
    key.push_back(c2);
    auto zit = layout.zero_initials.find(key);
    if (zit != layout.zero_initials.end() && is_valid_syllable(zit->second)) {
        out.push_back(zit->second);
    }

    auto iit = layout.initials.find(c1);
    auto fit = layout.finals.find(c2);
    if (iit != layout.initials.end() && fit != layout.finals.end()) {
        for (const auto& fin : fit->second) {
            std::string candidate = iit->second + fin;
            if (is_valid_syllable(candidate)) {
                if (std::find(out.begin(), out.end(), candidate) == out.end()) {
                    out.push_back(candidate);
                }
            } else if ((iit->second == "j" || iit->second == "q" || iit->second == "x" || iit->second == "y") && fin == "v") {
                candidate = iit->second + "u";
                if (is_valid_syllable(candidate) && std::find(out.begin(), out.end(), candidate) == out.end()) {
                    out.push_back(candidate);
                }
            }
        }
    }
    return out;
}

std::vector<std::pair<std::string, double>> PinyinProcessor::expand_fuzzy(std::string_view syl, uint32_t flags) const {
    std::vector<std::pair<std::string, double>> results;
    std::string base(syl);
    results.emplace_back(base, 0.0);
    if (flags == FUZZY_NONE) return results;

    auto add_if_valid = [&](const std::string& cand, double pen) {
        if (!is_valid_syllable(cand)) return;
        for (const auto& existing : results) {
            if (existing.first == cand) return;
        }
        results.emplace_back(cand, pen);
    };

    // Initial swaps
    auto apply_initial_swap = [&](uint32_t flag, std::string_view a, std::string_view b) {
        if (!(flags & flag)) return;
        size_t cur_n = results.size();
        for (size_t i = 0; i < cur_n; ++i) {
            const std::string s = results[i].first;
            double p = results[i].second;
            if (s.rfind(a, 0) == 0) {
                add_if_valid(std::string(b) + s.substr(a.size()), p + 0.6);
            } else if (s.rfind(b, 0) == 0 && !(b.size() == 1 && s.size() > 1 && s[1] == 'h')) {
                add_if_valid(std::string(a) + s.substr(b.size()), p + 0.6);
            }
        }
    };

    apply_initial_swap(FUZZY_ZH_Z, "zh", "z");
    apply_initial_swap(FUZZY_CH_C, "ch", "c");
    apply_initial_swap(FUZZY_SH_S, "sh", "s");
    apply_initial_swap(FUZZY_L_N, "l", "n");
    apply_initial_swap(FUZZY_F_H, "f", "h");
    apply_initial_swap(FUZZY_R_L, "r", "l");

    // Final swaps
    auto apply_final_swap = [&](uint32_t flag, std::string_view a, std::string_view b) {
        if (!(flags & flag)) return;
        size_t cur_n = results.size();
        for (size_t i = 0; i < cur_n; ++i) {
            const std::string s = results[i].first;
            double p = results[i].second;
            if (s.size() >= a.size() && s.compare(s.size() - a.size(), a.size(), a) == 0) {
                add_if_valid(s.substr(0, s.size() - a.size()) + std::string(b), p + 0.6);
            } else if (s.size() >= b.size() && s.compare(s.size() - b.size(), b.size(), b) == 0) {
                add_if_valid(s.substr(0, s.size() - b.size()) + std::string(a), p + 0.6);
            }
        }
    };

    apply_final_swap(FUZZY_AN_ANG, "ang", "an");
    apply_final_swap(FUZZY_EN_ENG, "eng", "en");
    apply_final_swap(FUZZY_IN_ING, "ing", "in");
    apply_final_swap(FUZZY_IAN_IANG, "iang", "ian");
    apply_final_swap(FUZZY_UAN_UANG, "uang", "uan");

    return results;
}

SyllableDAG PinyinProcessor::build_dag(std::string_view raw_input, const EngineConfig& config) const {
    if (config.schema != InputSchema::FullPinyin) {
        return build_double_pinyin_dag(raw_input, config);
    }
    return build_full_pinyin_dag(raw_input, config);
}

SyllableDAG PinyinProcessor::build_full_pinyin_dag(std::string_view raw_input, const EngineConfig& config) const {
    SyllableDAG dag;
    std::string lower;
    lower.reserve(raw_input.size());
    for (char c : raw_input) {
        char ch = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        // Standard Mandarin ü->v equivalence after j/q/x/y (jv/qv/xv/yv, jve/qve/xve/yve, jvan/jvn -> ju/qu/xu/yu...)
        if (ch == 'v' && !lower.empty() &&
            (lower.back() == 'j' || lower.back() == 'q' || lower.back() == 'x' || lower.back() == 'y')) {
            ch = 'u';
        }
        lower.push_back(ch);
    }
    dag.normalized_input = lower;
    dag.length = lower.size();
    dag.edges_from.resize(dag.length + 1);

    // Precompute positions strictly inside a valid multi-char syllable (e.g. 'a' inside "jiao", "xia", "xian")
    // AND whether the whole input cleanly segments as pure pinyin WITHOUT any medial vowel splits (like "zu|ang" in "guanzuang...").
    std::vector<bool> inside_valid_syl(dag.length + 1, false);
    for (size_t s = 0; s < dag.length; ++s) {
        if (lower[s] == '\'') continue;
        size_t mlen = std::min<size_t>(6, dag.length - s);
        for (size_t l = 2; l <= mlen; ++l) {
            std::string_view sv(lower.data() + s, l);
            if (sv.find('\'') != std::string_view::npos) break;
            if (is_valid_syllable(sv)) {
                for (size_t k = s + 1; k < s + l; ++k) inside_valid_syl[k] = true;
            }
        }
    }
    auto is_medial_split_at = [&](size_t pos) -> bool {
        if (pos == 0 || !inside_valid_syl[pos]) return false;
        char prev_c = lower[pos - 1];
        char curr_c = lower[pos];
        return (prev_c == 'i' || prev_c == 'u' || prev_c == 'a' || prev_c == 'o' || prev_c == 'e') &&
               (curr_c == 'a' || curr_c == 'o' || curr_c == 'e');
    };
    std::vector<bool> pure_dp(dag.length + 1, false);
    pure_dp[0] = true;
    for (size_t s = 0; s < dag.length; ++s) {
        if (!pure_dp[s]) continue;
        if (lower[s] == '\'') { pure_dp[s + 1] = true; continue; }
        if (is_medial_split_at(s)) continue;
        size_t mlen = std::min<size_t>(6, dag.length - s);
        for (size_t l = 1; l <= mlen; ++l) {
            std::string_view sv(lower.data() + s, l);
            if (sv.find('\'') != std::string_view::npos) break;
            if (is_valid_syllable(sv)) pure_dp[s + l] = true;
        }
    }
    const bool whole_is_pure = (dag.length >= 2) && pure_dp[dag.length];

    for (size_t i = 0; i < dag.length; ++i) {
        if (lower[i] == '\'') {
            // Explicit separator edge (zero cost skip)
            dag.edges_from[i].push_back(SyllableEdge{i, i + 1, "", false, 0.0});
            continue;
        }

        // Apostrophe-less medial vowel split penalty (e.g. "ji|ao" inside "tijiao", "xi|a" inside "xiazai")
        double medial_split_pen = 0.0;
        if (i > 0 && inside_valid_syl[i]) {
            char prev_c = lower[i - 1];
            char curr_c = lower[i];
            if ((prev_c == 'i' || prev_c == 'u' || prev_c == 'a' || prev_c == 'o' || prev_c == 'e') &&
                (curr_c == 'a' || curr_c == 'o' || curr_c == 'e')) {
                medial_split_pen = 2.4;
            }
        }

        bool found_full = false;
        size_t max_len = std::min<size_t>(6, dag.length - i);
        // Track the longest valid zero-penalty syllable starting at i (e.g. "chao" len=4, "sheng" len=5, "dong" len=4)
        // so we NEVER run kInsertChars/kNeighbors on strict prefixes ("ch", "sh", "do", "zh", "don") of an intact syllable!
        size_t longest_valid_len = 0;
        for (size_t l = max_len; l >= 2; --l) {
            std::string_view sv(lower.data() + i, l);
            if (sv.find('\'') != std::string_view::npos) continue;
            if (is_valid_syllable(sv)) { longest_valid_len = l; break; }
        }
        for (size_t len = 1; len <= max_len; ++len) {
            std::string_view sub(lower.data() + i, len);
            if (sub.find('\'') != std::string_view::npos) break;

            if (is_valid_syllable(sub)) {
                found_full = true;
                auto emit_valid_syl = [&](std::string_view syl_sv) {
                    if (config.fuzzy_flags == FUZZY_NONE) {
                        dag.edges_from[i].push_back(SyllableEdge{i, i + len, std::string(syl_sv), false, medial_split_pen});
                    } else {
                        auto fuzzy_list = expand_fuzzy(syl_sv, config.fuzzy_flags);
                        for (const auto& [fsyl, fpen] : fuzzy_list) {
                            dag.edges_from[i].push_back(SyllableEdge{i, i + len, fsyl, false, fpen + medial_split_pen});
                        }
                    }
                };
                emit_valid_syl(sub);
                // Standard Pinyin ü equivalence: nue <-> nve (疟疾/虐待) and lue <-> lve (策略/忽略/省略) at zero penalty!
                if (sub == "nue") emit_valid_syl("nve");
                else if (sub == "nve") emit_valid_syl("nue");
                else if (sub == "lue") emit_valid_syl("lve");
                else if (sub == "lve") emit_valid_syl("lue");

                // Strong whole-phrase typo tolerance for valid-syllable slips (e.g. "weixingshurifa" -> "微信输入法":
                // "xing"->"xin" nasal slip + "ri"->"ru" QWERTY i<->u vowel neighbor slip).
                // Only activates on longer multi-syllable inputs (dag.length >= 7) with calibrated penalty so exact matches win & latency stays low!
                auto add_typo_edge = [&](size_t end_pos, const std::string& cand, double pen) {
                    if (end_pos == i + len && cand == sub) return;
                    for (const auto& existing : dag.edges_from[i]) {
                        if (existing.end == end_pos && existing.syllable == cand) return;
                    }
                    dag.edges_from[i].push_back(SyllableEdge{i, end_pos, cand, false, pen});
                };

                if (config.typo_correction && dag.length >= 7 && len >= 3 && len <= 5) {
                    // A) Nasal slip (-in <-> -ing, -en <-> -eng, -an <-> -ang)
                    // Calibrated at 2.65 so 4-5 char multi-syllable typos (weixingshurifa->微信输入法) still recover,
                    // while 2-char typo words (nang mo -> 男模) NEVER hijack clean pure-pinyin inputs (hou'nang'mo)!
                    std::string s(sub);
                    if (s.size() >= 3 && s.back() == 'g' && s[s.size() - 2] == 'n') {
                        std::string c = s.substr(0, s.size() - 1);
                        if (is_valid_syllable(c)) add_typo_edge(i + len, c, 2.65);
                    } else if (s.size() >= 2 && s.back() == 'n') {
                        std::string c = s + "g";
                        if (is_valid_syllable(c)) add_typo_edge(i + len, c, 2.65);
                    }
                }

                if (config.typo_correction && dag.length >= 6 && len >= 2 && len <= 3) {
                    // B) Adjacent QWERTY vowel-key slip on final vowel (i<->u, o<->i) e.g. zhidai->zhidao, ri->ru, shi->shu, ji->ju
                    // Skip "lo" -> "li": at end of input, "lo" is an unfinished prefix of "lou"/"long", not a typo for "li"!
                    char last_ch = sub.back();
                    const char* vowel_swaps = nullptr;
                    if (last_ch == 'i') vowel_swaps = "uo";
                    else if (last_ch == 'u') vowel_swaps = "i";
                    else if (last_ch == 'o' && sub != "lo") vowel_swaps = "i";
                    if (vowel_swaps) {
                        for (const char* p = vowel_swaps; *p; ++p) {
                            std::string cand(sub);
                            cand.back() = *p;
                            if (is_valid_syllable(cand)) add_typo_edge(i + len, cand, 2.15);
                        }
                    }
                }

                // Trailing unfinished "lo" prefix completion (e.g. cha'que'bu'lo -> 查缺补漏 before typing 'u')
                if (sub == "lo" && i + len == dag.length && dag.length >= 4) {
                    add_typo_edge(i + len, "lou", 0.8);
                    add_typo_edge(i + len, "long", 1.2);
                }

                // C) Controlled valid-syllable missing-key recovery (O(1) table for fast-typing vowel/nasal omissions
                //    such as jintan->jintian, mingtan->mingtian, xihun->xihuan, pengyu->pengyou, sheme->shenme, zhida->zhidao)
                if (config.typo_correction && dag.length >= 5 && len >= 2 && len <= 4) {
                    static const std::unordered_map<std::string_view, const char*> kValidMissingKey = {
                        {"tan", "tian"}, {"dan", "dian"}, {"lan", "lian"}, {"man", "mian"},
                        {"nan", "nian"}, {"pan", "pian"}, {"ban", "bian"},
                        {"hun", "huan"}, {"gun", "guan"}, {"kun", "kuan"},
                        {"zhun", "zhuan"}, {"shun", "shuan"}, {"chun", "chuan"},
                        {"yu", "you"}, {"xu", "xiu"}, {"ju", "jiu"}, {"qu", "qiu"},
                        {"she", "shen"}, {"zhe", "zhen"}, {"re", "ren"}, {"me", "men"},
                        {"he", "hen"}, {"ge", "gen"},
                        {"da", "dao"}, {"ha", "hao"}, {"ga", "gao"}, {"ka", "kao"},
                        {"la", "lao"}, {"ma", "mao"}, {"ba", "bao"}, {"ya", "yao"},
                        {"sha", "shao"}, {"zha", "zhao"}, {"ji", "jia"}, {"xi", "xia"},
                        {"sa", "sai"},
                        {"mao", "miao"}, {"bao", "biao"}, {"pao", "piao"},
                        {"dao", "diao"}, {"tao", "tiao"}, {"lao", "liao"}, {"nao", "niao"}
                    };
                    auto mit = kValidMissingKey.find(sub);
                    if (mit != kValidMissingKey.end()) {
                        add_typo_edge(i + len, mit->second, 1.95);
                    }
                    // Additional common -un / -ing omissions on longer multi-syllable phrases (>= 6 chars):
                    // recovers jijiyudong -> 积极运动, momiqimiao -> 莫名其妙 without hijacking clean jijiyundong -> 积极运动!
                    if (dag.length >= 6 && len == 2) {
                        if (sub == "yu") add_typo_edge(i + len, "yun", 2.05);
                        else if (sub == "mi") add_typo_edge(i + len, "ming", 2.35);
                    }
                    // General missing-final-'n' recovery on longer phrases (dag.length >= 8, e.g. ga->gan in
                    // manjiajixinggashuaijie->慢加急性肝衰竭, xi->xin in xigongneng->心功能, jia->jian, xia->xian)
                    if (dag.length >= 8 && len >= 2 && len <= 3) {
                        char lc = sub.back();
                        if (lc == 'a' || lc == 'e' || lc == 'i' || lc == 'u') {
                            std::string with_n(sub);
                            with_n.push_back('n');
                            if (is_valid_syllable(with_n)) {
                                add_typo_edge(i + len, with_n, 2.35);
                            }
                        }
                    }

                    // C2) Valid-syllable vowel-pair transposition (ou<->uo, ie<->ei):
                    // recovers gongzou->工作, zhunbie->准备, chabudou->差不多, zhenbucou->真不错!
                    if (len >= 3) {
                        std::string_view tail2 = sub.substr(len - 2);
                        const char* rep = nullptr;
                        if (tail2 == "ou") rep = "uo";
                        else if (tail2 == "uo") rep = "ou";
                        else if (tail2 == "ie") rep = "ei";
                        else if (tail2 == "ei") rep = "ie";
                        if (rep) {
                            std::string cand(sub.substr(0, len - 2));
                            cand.append(rep);
                            if (is_valid_syllable(cand)) {
                                add_typo_edge(i + len, cand, 1.95);
                            }
                        }
                    }

                    // D) Cross-syllable double-'n' elision (e.g. "dianao" -> "dian nao", "renai" -> "ren nai")
                    if (len >= 2 && sub.back() == 'n' && i + len < dag.length) {
                        size_t rem_max = std::min<size_t>(4, dag.length - (i + len));
                        for (size_t rlen = rem_max; rlen >= 1; --rlen) {
                            std::string_view tail(lower.data() + i + len, rlen);
                            if (tail.find('\'') != std::string_view::npos) continue;
                            std::string n_tail = "n";
                            n_tail.append(tail);
                            if (is_valid_syllable(n_tail)) {
                                add_typo_edge(i + len + rlen, std::string(sub) + " " + n_tail, 2.05);
                                break;
                            }
                        }
                    }
                }
            } else if (config.typo_correction && len >= 2) {
                auto add_invalid_typo = [&](const std::string& cand, double pen) {
                    for (const auto& existing : dag.edges_from[i]) {
                        if (existing.end == i + len && existing.syllable == cand) return false;
                    }
                    dag.edges_from[i].push_back(SyllableEdge{i, i + len, cand, false, pen});
                    return true;
                };

                // Common typo: trailing "gn" -> "ng" (e.g., "zhogn" -> "zhong")
                std::string fixed(sub);
                if (fixed.size() >= 3 && fixed[fixed.size() - 2] == 'g' && fixed[fixed.size() - 1] == 'n') {
                    fixed[fixed.size() - 2] = 'n';
                    fixed[fixed.size() - 1] = 'g';
                    if (is_valid_syllable(fixed)) {
                        add_invalid_typo(fixed, 1.8);
                    }
                }
                // "uen" -> "un", "iou" -> "iu", "uei" -> "ui"
                auto try_replace = [&](std::string_view from, std::string_view to) {
                    std::string s(sub);
                    auto pos = s.find(from);
                    if (pos != std::string::npos) {
                        s.replace(pos, from.size(), to);
                        if (is_valid_syllable(s)) {
                            add_invalid_typo(s, 1.6);
                        }
                    }
                };
                try_replace("uen", "un");
                try_replace("iou", "iu");
                try_replace("uei", "ui");

                // 1) Adjacent letter transposition inside syllable (e.g., "jign"->"jing", "zhnog"->"zhong")
                // Never transpose 2-letter inputs (e.g., "ap"->安排, "az"->安装 must NOT turn into "pa"->怕 / "za"->咋!)
                if (len >= 3 || dag.length >= 4) {
                    for (size_t sw = 0; sw + 1 < len; ++sw) {
                        if (sub[sw] == sub[sw + 1]) continue;
                        std::string swapped(sub);
                        std::swap(swapped[sw], swapped[sw + 1]);
                        if (is_valid_syllable(swapped)) {
                            add_invalid_typo(swapped, 1.85);
                            break;
                        }
                    }
                }

                // 2) Accidental doubled-key dedup (e.g., "wwei"->"wei", "xxin"->"xin")
                if (len >= 3) {
                    std::string dedup;
                    dedup.reserve(len);
                    for (char ch : sub) {
                        if (dedup.empty() || dedup.back() != ch) dedup.push_back(ch);
                    }
                    if (dedup.size() < len && is_valid_syllable(dedup)) {
                        add_invalid_typo(dedup, 1.75);
                    }
                }

                // 2b) Missing-key single letter insertion (including 'h' for zhuang/shuan/chuan, and 6-char syllables!)
                // Skip strict prefixes of an intact valid syllable at i (e.g. "ch" inside "chao", "sh" inside "sheng", "do" inside "dong")!
                // For len == 2, NEVER insert vowels into two-consonant pairs (e.g. "zn" in rgzn, "bc" in zhenbc) since those are intentional abbreviations!
                auto is_ascii_vowel = [](char ch) -> bool {
                    return ch == 'a' || ch == 'e' || ch == 'i' || ch == 'o' || ch == 'u' || ch == 'v';
                };
                bool sub_has_vowel = false;
                for (char ch : sub) {
                    if (is_ascii_vowel(ch)) { sub_has_vowel = true; break; }
                }
                bool allow_len2_typo = (len == 2 && dag.length >= 4 && sub_has_vowel);
                // 3-letter all-consonant sequences (e.g. "gzn" in rgzn, "bgs", "zgc", "dsj") are intentional
                // initial-letter abbreviations, NOT misspelled single syllables — never mutate them into fake typos!
                bool allow_len3_plus_typo = (len >= 3 && len <= 6 && (sub_has_vowel || len >= 4));
                if (!whole_is_pure && len >= longest_valid_len && (allow_len3_plus_typo || allow_len2_typo)) {
                    static constexpr const char kInsertChars[] = "hiuoaeng";
                    size_t added_ins = 0;
                    char probe[8];
                    for (size_t pos_ins = len; pos_ins >= 1 && added_ins < 4; --pos_ins) {
                        std::memcpy(probe, sub.data(), pos_ins);
                        std::memcpy(probe + pos_ins + 1, sub.data() + pos_ins, len - pos_ins);
                        for (const char* cp = kInsertChars; *cp && added_ins < 4; ++cp) {
                            probe[pos_ins] = *cp;
                            std::string_view cand_sv(probe, len + 1);
                            if (is_valid_syllable(cand_sv) && add_invalid_typo(std::string(cand_sv), 1.95)) {
                                ++added_ins;
                            }
                        }
                    }
                }

                // 3) QWERTY physical neighbor single-key typo tolerance (len 3..6 including pos 0 for invalid syllables like fong->dong, zhuanf->zhuang!)
                // Skip all-consonant len 2..3 sequences (e.g. mk in haomk, bc in zhenbc, gzn in rgzn) since those are intentional abbreviations!
                if (!whole_is_pure && len >= longest_valid_len && (allow_len3_plus_typo || allow_len2_typo)) {
                    static constexpr const char* kNeighbors[26] = {
                        "qwsz",   // a
                        "vghn",   // b
                        "xdfv",   // c
                        "serfcx", // d
                        "wrd",    // e
                        "drtgvc", // f
                        "ftyhbv", // g
                        "gyujnb", // h
                        "uok",    // i
                        "huikmn", // j
                        "jiolm",  // k
                        "kop",    // l
                        "njk",    // m
                        "bhjm",   // n
                        "ipl",    // o
                        "ol",     // p
                        "wa",     // q
                        "etf",    // r
                        "awedxz", // s
                        "ryg",    // t
                        "yij",    // u
                        "cfgb",   // v
                        "qes",    // w
                        "zsdc",   // x
                        "tuh",    // y
                        "asx"     // z
                    };
                    // Detect when sub is an intact valid syllable + trailing consonant initial (e.g. "jin"+"t" in jint,
                    // "shu"+"j" in dashuj, "zhen"+"b" in zhenbc). If it sits at end-of-input or before another bare
                    // consonant, raise the trailing-letter neighbor penalty above the 2.8 abbrev cost so real mixed
                    // full+abbrev words (今天/大数据/真不错/学习/知道) NEVER get hijacked by fake typos (经/大水/政策)!
                    bool trailing_abbrev_like = false;
                    if (len >= 3 && longest_valid_len == len - 1 && is_valid_initial(sub.substr(len - 1, 1))) {
                        if (i + len == dag.length) {
                            trailing_abbrev_like = true;
                        } else {
                            size_t nxt = i + len;
                            bool nxt_has_full = false;
                            size_t nml = std::min<size_t>(6, dag.length - nxt);
                            for (size_t nl = nml; nl >= 2; --nl) {
                                std::string_view nsv(lower.data() + nxt, nl);
                                if (nsv.find('\'') != std::string_view::npos) continue;
                                if (is_valid_syllable(nsv)) { nxt_has_full = true; break; }
                            }
                            if (!nxt_has_full) trailing_abbrev_like = true;
                        }
                    }
                    size_t added_typos = 0;
                    size_t start_pos = (len >= 3) ? 0 : 1;
                    char probe[8];
                    std::memcpy(probe, sub.data(), len);
                    for (size_t pos_c = start_pos; pos_c < len && added_typos < 3; ++pos_c) {
                        char orig = probe[pos_c];
                        if (orig < 'a' || orig > 'z') continue;
                        double nb_pen = (trailing_abbrev_like && pos_c == len - 1) ? 4.2 : 2.25;
                        const char* nb = kNeighbors[orig - 'a'];
                        for (const char* np = nb; *np && added_typos < 3; ++np) {
                            probe[pos_c] = *np;
                            std::string_view cand_sv(probe, len);
                            if (is_valid_syllable(cand_sv) && add_invalid_typo(std::string(cand_sv), nb_pen)) {
                                ++added_typos;
                            }
                        }
                        probe[pos_c] = orig;
                    }
                }
            }
        }

        // Cross-syllable adjacent transposition recovery (e.g., "kasihi"->"kai shi", "xinjigensgi"->"geng si", "niaho"->"ni hao", "wexiin"->"wei xin")
        // Trigger whenever the whole input is NOT clean pure pinyin (!whole_is_pure), NOT !found_full (which falsely skipped "ka"+sihi, "ni"+aho, "gen"+sgi)!
        if (config.typo_correction && !whole_is_pure && dag.length >= 4 && dag.length <= 24) {
            size_t max_pair = std::min<size_t>(8, dag.length - i);
            size_t emitted_pairs = 0;
            char fixed[10];
            for (size_t plen = max_pair; plen >= 4 && emitted_pairs < 2; --plen) {
                std::string_view sub(lower.data() + i, plen);
                if (sub.find('\'') != std::string_view::npos) continue;
                bool matched_this_len = false;
                for (size_t sw = 1; sw + 1 < plen && !matched_this_len; ++sw) {
                    if (sub[sw] == sub[sw + 1]) continue;
                    std::memcpy(fixed, sub.data(), plen);
                    std::swap(fixed[sw], fixed[sw + 1]);
                    for (size_t cut = 1; cut < plen; ++cut) {
                        std::string_view s1(fixed, cut);
                        std::string_view s2(fixed + cut, plen - cut);
                        if (is_valid_syllable(s1) && is_valid_syllable(s2)) {
                            std::string pair_syl;
                            pair_syl.reserve(plen + 1);
                            pair_syl.append(s1);
                            pair_syl.push_back(' ');
                            pair_syl.append(s2);
                            dag.edges_from[i].push_back(SyllableEdge{
                                i, i + plen, std::move(pair_syl), false, 2.0
                            });
                            matched_this_len = true;
                            ++emitted_pairs;
                            break;
                        }
                    }
                }
            }
        }

        // Initial abbreviation edges (single letter or zh/ch/sh)
        if (i + 2 <= dag.length && dag.length >= 3) {
            std::string_view sub2(lower.data() + i, 2);
            if (sub2 == "zh" || sub2 == "ch" || sub2 == "sh") {
                // Keep exact "zh"/"ch"/"sh" prefix for strict mixed-span verification in 3+ char inputs.
                // For exact 2-letter inputs ("sh", "zh", "ch"), let s+h / z+h / c+h return 2-char abbreviations (上海/生活/中国)!
                dag.edges_from[i].push_back(SyllableEdge{i, i + 2, std::string(sub2), true, 2.2});
            }
        }
        char c = lower[i];
        if (c >= 'a' && c <= 'z') {
            std::string s1(1, c);
            // Allow a/e/o as initial abbreviations too so "eq"->而且, "aq"->安全, "az"->安装, "ap"->安排, "ej"->耳机, "oz"->欧洲 work!
            if (is_valid_initial(s1) || c == 'a' || c == 'e' || c == 'o' || (!found_full && is_valid_prefix(s1))) {
                dag.edges_from[i].push_back(SyllableEdge{i, i + 1, s1, true, 2.8});
            }
        }
    }

    compute_best_segments(dag);
    return dag;
}

SyllableDAG PinyinProcessor::build_double_pinyin_dag(std::string_view raw_input, const EngineConfig& config) const {
    SyllableDAG dag;
    std::string lower;
    lower.reserve(raw_input.size());
    for (char c : raw_input) {
        char ch = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        // Standard Mandarin ü->v equivalence after j/q/x/y (jv/qv/xv/yv, jve/qve/xve/yve, jvan/jvn -> ju/qu/xu/yu...)
        if (ch == 'v' && !lower.empty() &&
            (lower.back() == 'j' || lower.back() == 'q' || lower.back() == 'x' || lower.back() == 'y')) {
            ch = 'u';
        }
        lower.push_back(ch);
    }
    dag.normalized_input = lower;
    dag.length = lower.size();
    dag.edges_from.resize(dag.length + 1);

    for (size_t i = 0; i < dag.length; ++i) {
        if (lower[i] == '\'') {
            dag.edges_from[i].push_back(SyllableEdge{i, i + 1, "", false, 0.0});
            continue;
        }
        if (i + 2 <= dag.length && lower[i + 1] != '\'') {
            std::string_view pair(lower.data() + i, 2);
            auto expanded = expand_double_pinyin(pair, config.schema);
            if (!expanded.empty()) {
                for (const auto& syl : expanded) {
                    auto emit_dp = [&](const std::string& s_in) {
                        auto fuzzy_list = expand_fuzzy(s_in, config.fuzzy_flags);
                        for (const auto& [fsyl, fpen] : fuzzy_list) {
                            dag.edges_from[i].push_back(SyllableEdge{i, i + 2, fsyl, false, fpen});
                        }
                    };
                    emit_dp(syl);
                    if (syl == "nue") emit_dp("nve");
                    else if (syl == "nve") emit_dp("nue");
                    else if (syl == "lue") emit_dp("lve");
                    else if (syl == "lve") emit_dp("lue");
                }
            } else if (config.typo_correction && std::isalpha(static_cast<unsigned char>(pair[0])) &&
                       std::isalpha(static_cast<unsigned char>(pair[1]))) {
                // Double-pinyin typo recovery: 1) adjacent key transposition (e.g. "bw" -> "wb")
                std::string swapped;
                swapped.push_back(pair[1]);
                swapped.push_back(pair[0]);
                auto sw_exp = expand_double_pinyin(swapped, config.schema);
                for (const auto& syl : sw_exp) {
                    dag.edges_from[i].push_back(SyllableEdge{i, i + 2, syl, false, 1.9});
                }
                // 2) QWERTY neighbor slip on final key (pair[1]) when invalid
                if (sw_exp.empty()) {
                    static const std::unordered_map<char, const char*> kDpNeighbors = {
                        {'q',"wa"},{'w',"qes"},{'e',"wrd"},{'r',"etf"},{'t',"ryg"},{'y',"tuh"},
                        {'u',"yij"},{'i',"uok"},{'o',"ipl"},{'p',"ol"},{'a',"qwsz"},{'s',"awedxz"},
                        {'d',"serfcx"},{'f',"drtgvc"},{'g',"ftyhbv"},{'h',"gyujnb"},{'j',"huikmn"},
                        {'k',"jiolm"},{'l',"kop"},{'z',"asx"},{'x',"zsdc"},{'c',"xdfv"},{'v',"cfgb"},
                        {'b',"vghn"},{'n',"bhjm"},{'m',"njk"}
                    };
                    auto nit = kDpNeighbors.find(pair[1]);
                    if (nit != kDpNeighbors.end()) {
                        size_t added = 0;
                        for (const char* np = nit->second; *np && added < 2; ++np) {
                            std::string cand_pair;
                            cand_pair.push_back(pair[0]);
                            cand_pair.push_back(*np);
                            for (const auto& syl : expand_double_pinyin(cand_pair, config.schema)) {
                                dag.edges_from[i].push_back(SyllableEdge{i, i + 2, syl, false, 2.2});
                                ++added;
                                if (added >= 2) break;
                            }
                        }
                    }
                }
            }
        }
        // Single char fallback (for incomplete trailing keystroke or initial abbrev)
        char c = lower[i];
        if (c >= 'a' && c <= 'z') {
            const auto& layout = get_double_pinyin_layout(config.schema);
            auto it = layout.initials.find(c);
            std::string ini = (it != layout.initials.end()) ? std::string(1, it->second[0]) : std::string(1, c);
            dag.edges_from[i].push_back(SyllableEdge{i, i + 1, ini, true, 3.0});
        }
    }

    compute_best_segments(dag);
    return dag;
}

void PinyinProcessor::compute_best_segments(SyllableDAG& dag) const {
    const size_t n = dag.length;
    if (n == 0) return;

    const double INF = std::numeric_limits<double>::infinity();
    std::vector<double> dp(n + 1, INF);
    std::vector<int> prev(n + 1, -1);
    dp[0] = 0.0;

    for (size_t i = 0; i < n; ++i) {
        if (dp[i] >= INF / 2.0) continue;
        for (const auto& edge : dag.edges_from[i]) {
            // Prefer fewer, longer full syllables over abbreviations
            double edge_cost = edge.syllable.empty() ? 0.01 : (1.0 + edge.penalty - 0.05 * static_cast<double>(edge.end - edge.start));
            if (dp[i] + edge_cost < dp[edge.end]) {
                dp[edge.end] = dp[i] + edge_cost;
                prev[edge.end] = static_cast<int>(i);
            }
        }
        // Fallback single char step if stuck
        if (dp[i] + 10.0 < dp[i + 1]) {
            dp[i + 1] = dp[i] + 10.0;
            prev[i + 1] = static_cast<int>(i);
        }
    }

    std::vector<std::pair<size_t, size_t>> segs;
    int cur = static_cast<int>(n);
    while (cur > 0 && prev[cur] >= 0) {
        int p = prev[cur];
        if (!(cur - p == 1 && dag.normalized_input[p] == '\'')) {
            segs.emplace_back(static_cast<size_t>(p), static_cast<size_t>(cur));
        }
        cur = p;
    }
    std::reverse(segs.begin(), segs.end());
    dag.best_segments = std::move(segs);
}

std::string PinyinProcessor::format_preedit(std::string_view raw_input, const SyllableDAG& dag, size_t lock_prefix_len) const {
    if (dag.best_segments.empty()) return std::string(raw_input);
    std::string out;
    out.reserve(raw_input.size() + dag.best_segments.size());
    bool first = true;
    for (const auto& [s, e] : dag.best_segments) {
        if (e <= lock_prefix_len) continue;
        size_t start = std::max(s, lock_prefix_len);
        if (!first) out.push_back('\'');
        first = false;
        out.append(raw_input.substr(start, e - start));
    }
    return out;
}

void PinyinProcessor::predict_next_keys(std::string_view raw_input, const EngineConfig& config, float out_probs[26]) const {
    if (!out_probs) return;
    std::array<float, 26> weights{};

    auto is_pinyin_start = [](char c) -> bool {
        return c >= 'a' && c <= 'z' && c != 'i' && c != 'u' && c != 'v';
    };

    // Strip non-alpha prefix/separators cleanly
    std::string clean;
    clean.reserve(raw_input.size());
    for (char c : raw_input) {
        if (std::isalpha(static_cast<unsigned char>(c))) {
            clean.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        } else if (c == '\'') {
            clean.push_back('\'');
        }
    }

    if (clean.empty() || clean.back() == '\'') {
        if (config.schema == InputSchema::FullPinyin) {
            for (const char* s : kAllSyllables) {
                char c = s[0];
                if (c >= 'a' && c <= 'z') weights[static_cast<size_t>(c - 'a')] += 1.0f;
            }
        } else {
            const auto& layout = get_double_pinyin_layout(config.schema);
            for (const auto& [ch, _] : layout.initials) {
                if (ch >= 'a' && ch <= 'z') weights[static_cast<size_t>(ch - 'a')] += 1.0f;
            }
            for (char c : {'a', 'e', 'o'}) weights[static_cast<size_t>(c - 'a')] += 0.5f;
        }
    } else if (config.schema != InputSchema::FullPinyin) {
        // Double Pinyin: inspect trailing alpha run parity
        size_t sep = clean.find_last_of('\'');
        std::string_view tail_run = (sep == std::string::npos) ? std::string_view(clean) : std::string_view(clean).substr(sep + 1);
        const auto& layout = get_double_pinyin_layout(config.schema);
        if (tail_run.size() % 2 == 1) {
            char c1 = tail_run.back();
            for (char c2 = 'a'; c2 <= 'z'; ++c2) {
                char pair[2] = {c1, c2};
                auto expanded = expand_double_pinyin(std::string_view(pair, 2), config.schema);
                for (const auto& syl : expanded) {
                    if (is_valid_syllable(syl)) {
                        weights[static_cast<size_t>(c2 - 'a')] += 2.0f;
                        break;
                    }
                }
            }
        } else {
            for (const auto& [ch, _] : layout.initials) {
                if (ch >= 'a' && ch <= 'z') weights[static_cast<size_t>(ch - 'a')] += 1.0f;
            }
            for (char c : {'a', 'e', 'o'}) weights[static_cast<size_t>(c - 'a')] += 0.5f;
        }
    } else {
        // Full Pinyin: use DAG's best segmentation tail segment
        SyllableDAG dag = build_dag(clean, config);
        std::string_view tail;
        if (!dag.best_segments.empty()) {
            const auto [s, e] = dag.best_segments.back();
            if (e <= dag.normalized_input.size() && s < e) {
                tail = std::string_view(dag.normalized_input).substr(s, e - s);
            }
        }
        if (tail.empty()) tail = clean;

        bool has_extension = false;
        for (const char* s : kAllSyllables) {
            std::string_view syl(s);
            if (syl.size() > tail.size() && syl.substr(0, tail.size()) == tail) {
                char nxt = syl[tail.size()];
                if (nxt >= 'a' && nxt <= 'z') {
                    weights[static_cast<size_t>(nxt - 'a')] += 2.5f;
                    has_extension = true;
                }
            }
        }
        // Extra weight for zh/ch/sh retroflex completion
        if (tail == "z" || tail == "c" || tail == "s") {
            weights['h' - 'a'] += 6.0f;
        }
        // If current tail is already a complete syllable (or valid initial), also allow starting next syllable
        const bool complete_syl = is_valid_syllable(tail);
        if (complete_syl || !has_extension) {
            const float next_start_w = complete_syl ? 0.35f : 0.12f;
            for (char c = 'a'; c <= 'z'; ++c) {
                if (is_pinyin_start(c)) weights[static_cast<size_t>(c - 'a')] += next_start_w;
            }
        } else if (is_valid_initial(tail)) {
            // Very slight probability for initial-only abbreviation followed by another initial
            for (char c = 'a'; c <= 'z'; ++c) {
                if (is_pinyin_start(c)) weights[static_cast<size_t>(c - 'a')] += 0.04f;
            }
        }
    }

    float total = 0.0f;
    for (float w : weights) total += w;
    if (total > 0.0f) {
        for (size_t i = 0; i < 26; ++i) out_probs[i] = weights[i] / total;
    } else {
        for (size_t i = 0; i < 26; ++i) out_probs[i] = 1.0f / 26.0f;
    }
}

std::string PinyinProcessor::to_initials(std::string_view space_pinyin) {
    std::string out;
    bool at_word_start = true;
    for (char c : space_pinyin) {
        if (c == ' ' || c == '\'') {
            at_word_start = true;
        } else if (at_word_start) {
            if (!out.empty()) out.push_back(' ');
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            at_word_start = false;
        }
    }
    return out;
}

std::string PinyinProcessor::normalize_pinyin(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool last_space = true;
    for (size_t i = 0; i < raw.size(); ++i) {
        unsigned char uc = static_cast<unsigned char>(raw[i]);
        // Handle UTF-8 'ü' (0xC3 0xBC)
        if (uc == 0xC3 && i + 1 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0xBC) {
            out.push_back('v');
            last_space = false;
            ++i;
            continue;
        }
        if (std::isalpha(uc)) {
            out.push_back(static_cast<char>(std::tolower(uc)));
            last_space = false;
        } else if (raw[i] == '\'' || raw[i] == ' ' || raw[i] == '-' || raw[i] == '_') {
            if (!last_space) {
                out.push_back(' ');
                last_space = true;
            }
        }
        // Ignore tone digits 1-5
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace flowime
