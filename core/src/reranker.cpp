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

    // Gentle coherence signals: reward balanced natural phrasing and context continuity
    static const std::unordered_set<std::string> kCommonConnectors = {
        "的", "了", "在", "是", "和", "有", "不", "就", "都", "要", "很", "也", "会", "可", "用"
    };

    for (size_t i = 0; i < candidates.size(); ++i) {
        const auto& c = candidates[i];
        size_t len = count_utf8_chars(c);
        double d = 0.0;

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
