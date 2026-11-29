#pragma once

#include "flowime/lexicon.hpp"
#include "flowime/pinyin.hpp"
#include "flowime/reranker.hpp"
#include "flowime/types.hpp"
#include "flowime/user_db.hpp"
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace flowime {

class LatticeDecoder {
public:
    LatticeDecoder(const CompositeLexicon& lexicon, const UserDatabase& user_db);

    void set_reranker(std::shared_ptr<IReranker> reranker);
    void invalidate_cache();

    // Decode a SyllableDAG into ranked Top-K candidates using Incremental Trigram/Bigram Beam Search.
    // Optional `locked_spans` pins specific syllable spans (McBopomofo-style) while Trigram re-optimizes the rest!
    std::vector<CandidateItem> decode(
        std::string_view raw_input,
        const SyllableDAG& dag,
        const EngineConfig& config,
        std::string_view prev_context_char = "",
        const std::vector<LockedSpan>& locked_spans = {},
        std::string_view prev2_context = ""
    ) const;

private:
    const CompositeLexicon& lexicon_;
    const UserDatabase& user_db_;
    std::shared_ptr<IReranker> reranker_;

    struct LatticeNode {
        size_t start = 0;
        size_t end = 0;
        std::string word;
        std::string pinyin_key;
        double unigram_score = -5.0;
        double extra_bonus = 0.0;
        CandidateSource source = CandidateSource::SystemDict;
    };

    struct BeamState {
        size_t pos = 0;
        double score = 0.0;
        std::string text;
        std::string pinyin_key;
        std::string prev2_word;
        std::string last_word;
        size_t word_count = 0;
        bool last_from_pack = false;
    };

    // Incremental prefix cache for <0.8ms long-sentence typing latency
    struct SessionCache {
        std::string raw_input;
        std::string prev_context;
        std::string prev2_context;
        uint64_t config_sig = 0;
        std::vector<std::vector<LatticeNode>> lattice_from;
        std::vector<std::vector<BeamState>> beams;
    };
    mutable SessionCache cache_;

    static uint64_t compute_config_sig(const EngineConfig& cfg);
};

} // namespace flowime
