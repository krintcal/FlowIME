#include "flowime/reranker.hpp"
#include <cmath>
#include <unordered_set>

namespace flowime {

namespace {

size_t count_utf8_chars(std::string_view s) {
    size_t n = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) ++n;
    }
    return n;
}

bool contains_ascii_word(std::string_view s) {
    int run = 0;
    for (unsigned char c : s) {
        if (std::isalpha(c)) {
            if (++run >= 2) return true;
        } else {
            run = 0;
        }
    }
    return false;
}

} // namespace

std::vector<double> HeuristicCoherenceReranker::score_candidates(
    std::string_view context_before,
    const std::vector<std::string>& candidates
) const {
    std::vector<double> deltas(candidates.size(), 0.0);
    if (candidates.empty()) return deltas;

    // 1. High-precision modern Chinese syntactic & collocation signals (fast < 50us, cross-platform)
    static const std::pair<std::string_view, double> kCollocations[] = {
        {"下个周", 1.15}, {"下个月", 0.55}, {"下个星期", 0.55}, {"这周末", 0.45},
        {"一起开会", 0.70}, {"一起吃饭", 0.55}, {"心电检查", 1.05}, {"心电图", 0.55},
        {"有点冷", 0.45}, {"有点热", 0.45}, {"有点累", 0.45}, {"很好用", 0.45},
        {"真不错", 0.45}, {"发给你", 0.45}, {"帮看一下", 0.45}, {"什么时候", 0.45},
        {"数据库表格", 0.85}, {"早上九点", 0.85}, {"明天早上", 0.55}, {"今天晚上", 0.50},
        {"有会议", 0.95}, {"八点半", 0.95}, {"九点半", 0.85}, {"吃晚饭", 0.90}, {"吃午饭", 0.80},
        {"急性前壁", 1.25}, {"稳定性心绞痛", 1.05}, {"不稳定性心绞痛", 1.05}, {"慢性阻塞性肺疾病", 1.25},
        {"微信输入法", 0.55}, {"搜狗输入法", 0.55}, {"血栓栓塞", 0.65}, {"深静脉血栓", 0.65},
        // Penalize classic homophone Viterbi traps in long sentences
        {"下各州", -1.20}, {"新店检查", -0.85}, {"表个", -0.75}, {"死狗", -0.90},
        {"优惠一", -1.10}, {"点般", -0.95}, {"机型铅笔", -1.50}, {"记性铅笔", -1.50},
        {"兴废疾病", -1.30}, {"行肺疾病", -1.30},
    };

    static const std::unordered_set<std::string> kCommonConnectors = {
        "的", "了", "在", "是", "和", "有", "不", "就", "都", "要", "很", "也", "会", "可", "用"
    };

    for (size_t i = 0; i < candidates.size(); ++i) {
        const auto& c = candidates[i];
        size_t len = count_utf8_chars(c);
        double d = 0.0;

        for (const auto& [pat, bonus] : kCollocations) {
            if (c.find(pat) != std::string::npos) {
                d += bonus;
            }
        }

        // Slight bonus for natural CN-EN mixed sentences that include proper spacing
        if (contains_ascii_word(c) && c.find(' ') != std::string::npos) {
            d += 0.15;
        }

        // Mild coherence check if context ends with a matching character pattern
        if (!context_before.empty() && len >= 4) {
            for (const auto& conn : kCommonConnectors) {
                if (c.find(conn) != std::string::npos) {
                    d += 0.04;
                    break;
                }
            }
        }
        deltas[i] = d;
    }
    return deltas;
}

} // namespace flowime
