#pragma once

#include "flowime/types.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace flowime {

struct SyllableEdge {
    size_t start = 0;           // Start index in raw ASCII input
    size_t end = 0;             // End index (exclusive) in raw ASCII input
    std::string syllable;       // Normalized full pinyin (or initial if is_abbrev)
    bool is_abbrev = false;     // True if this edge represents an initial-only abbreviation
    double penalty = 0.0;       // 0.0 for exact full syllable; >0 for abbrev/fuzzy/typo
};

struct SyllableDAG {
    size_t length = 0;
    std::string normalized_input;
    // edges_from[i] contains all outgoing edges starting at position i
    std::vector<std::vector<SyllableEdge>> edges_from;
    // Best segmentation path for preedit display (e.g. "wei'xin'shu'ru'fa")
    std::vector<std::pair<size_t, size_t>> best_segments;
};

class PinyinProcessor {
public:
    PinyinProcessor();

    bool is_valid_syllable(std::string_view syl) const;
    bool is_valid_initial(std::string_view ini) const;
    bool is_valid_prefix(std::string_view prefix) const;

    // Expand Double Pinyin 2-char pair to full pinyin syllable(s)
    std::vector<std::string> expand_double_pinyin(std::string_view pair, InputSchema schema) const;

    // Expand fuzzy pinyin variants for a single full syllable
    std::vector<std::pair<std::string, double>> expand_fuzzy(std::string_view syl, uint32_t fuzzy_flags) const;

    // Build Syllable DAG for full pinyin or double pinyin input
    SyllableDAG build_dag(std::string_view raw_input, const EngineConfig& config) const;

    // Format segmented preedit string (e.g., "wei'xin" -> "wei xin")
    std::string format_preedit(std::string_view raw_input, const SyllableDAG& dag, size_t lock_prefix_len = 0) const;

    // Predict normalized next-key probability distribution over 'a'..'z' (for mobile dynamic touch targets)
    void predict_next_keys(std::string_view raw_input, const EngineConfig& config, float out_probs[26]) const;

    // Extract initial string from space-separated full pinyin ("wei xin" -> "w x")
    static std::string to_initials(std::string_view space_pinyin);

    // Normalize raw pinyin string (lowercase, strip tone digits, normalize ü/u: -> v, collapse spaces)
    static std::string normalize_pinyin(std::string_view raw);

private:
    // L1-cache-resident open-addressed flat sets for zero-allocation 2ns syllable/prefix/initial checks
    static inline uint64_t pack_ascii8(std::string_view sv) noexcept {
        if (sv.empty() || sv.size() > 8) return 0;
        uint64_t v = 0;
        for (unsigned char c : sv) v = (v << 8) | c;
        return v;
    }

    template <size_t N>
    struct FlatU64Set {
        std::array<uint64_t, N> slots{};
        void insert(uint64_t k) noexcept {
            if (k == 0) return;
            size_t idx = (k * 11400714819323198485ULL) & (N - 1);
            while (slots[idx] != 0 && slots[idx] != k) idx = (idx + 1) & (N - 1);
            slots[idx] = k;
        }
        bool contains(uint64_t k) const noexcept {
            if (k == 0) return false;
            size_t idx = (k * 11400714819323198485ULL) & (N - 1);
            while (slots[idx] != 0) {
                if (slots[idx] == k) return true;
                idx = (idx + 1) & (N - 1);
            }
            return false;
        }
    };

    FlatU64Set<1024> valid_syllables_;
    FlatU64Set<2048> valid_prefixes_;
    FlatU64Set<64>   valid_initials_;

    void init_tables();
    SyllableDAG build_full_pinyin_dag(std::string_view raw_input, const EngineConfig& config) const;
    SyllableDAG build_double_pinyin_dag(std::string_view raw_input, const EngineConfig& config) const;
    void compute_best_segments(SyllableDAG& dag) const;
};

} // namespace flowime
