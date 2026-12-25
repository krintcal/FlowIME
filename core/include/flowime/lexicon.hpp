#pragma once

#include "flowime/types.hpp"
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace flowime {

struct LexiconEntry {
    std::string word;
    std::string pinyin;
    float weight = 0.0f;
    CandidateSource source = CandidateSource::SystemDict;
};

struct RawDictEntry {
    std::string word;
    std::string pinyin;
    float weight = -4.0f;
};

struct RawUnigramLM {
    std::string word;
    float log_prob = -5.0f;
    float bow = 0.0f;
};

struct RawBigramEntry {
    std::string prev_word;
    std::string curr_word;
    float log_prob = -3.0f;
    float bow = 0.0f;
};

struct RawTrigramEntry {
    std::string prev2_word;
    std::string prev1_word;
    std::string curr_word;
    float log_prob = -2.5f;
};

struct CompileOptions {
    size_t max_initials_entries = 450000; // Selective initials indexing (top-K by frequency)
    bool build_reverse_index = true;
};

enum class NgramHitLevel : uint8_t {
    Fallback = 0,
    Unigram = 1,
    Bigram = 2,
    Trigram = 3,
};

struct NgramScoreResult {
    float log_prob = -5.5f;
    NgramHitLevel level = NgramHitLevel::Fallback;
};

// Binary mmap-backed read-only dictionary (.fdict / .fpack, FDICT003 SoA int16 quantized format)
class BinaryDictionary {
public:
    BinaryDictionary() = default;
    ~BinaryDictionary();

    BinaryDictionary(const BinaryDictionary&) = delete;
    BinaryDictionary& operator=(const BinaryDictionary&) = delete;

    bool load(const std::string& path, bool is_system = false);
    void unload();
    bool is_loaded() const { return mapped_data_ != nullptr; }

    void lookup_exact(std::string_view pinyin, size_t max_results, std::vector<LexiconEntry>& out) const;
    void lookup_initials(std::string_view initials, size_t max_results, std::vector<LexiconEntry>& out) const;
    void lookup_english_prefix(std::string_view prefix_lower, size_t max_results, std::vector<LexiconEntry>& out) const;
    bool lookup_english_exact(std::string_view lower_word, LexiconEntry& out) const;

    bool lookup_unigram_lm(std::string_view word, float& out_log_prob, float& out_bow) const;
    bool lookup_bigram(std::string_view prev_word, std::string_view curr_word, float& out_log_prob, float* out_bow = nullptr) const;
    bool lookup_trigram(std::string_view prev2_word, std::string_view prev1_word, std::string_view curr_word, float& out_log_prob) const;
    NgramScoreResult score_ngram(std::string_view prev2_word, std::string_view prev1_word, std::string_view curr_word, float fallback_unigram) const;

    bool lookup_word_pinyin(std::string_view word, std::string& out_pinyin) const;
    bool has_word(std::string_view word) const;
    void predict_next_words(std::string_view prev_word, size_t max_results, std::vector<std::pair<std::string, float>>& out) const;

    uint64_t entry_count() const { return entry_count_; }
    uint64_t initials_count() const { return initials_count_; }
    uint64_t unigram_lm_count() const { return unigram_lm_count_; }
    uint64_t bigram_count() const { return bigram_count_; }
    struct NgramContextSlice {
        size_t tg_lo = 0, tg_hi = 0;
        size_t bg_lo = 0, bg_hi = 0;
        float bg_bow = 0.0f;
        float ctx_bow = 0.0f;
    };
    struct PrecompNodeLM {
        uint64_t word_hash = 0;
        float blended_uni_lp = 0.0f;
        bool hit_uni = false;
    };

    NgramContextSlice prepare_ngram_context(std::string_view prev2_word, std::string_view prev1_word) const;
    PrecompNodeLM prepare_node_lm(std::string_view curr_word, float fallback_unigram) const;
    NgramScoreResult score_ngram_sliced(const NgramContextSlice& ctx, const PrecompNodeLM& node_lm) const;
    void predict_prefix_continuations(
        std::string_view prev_word,
        size_t max_results,
        std::vector<std::pair<std::string, float>>& out
    ) const;

    uint64_t trigram_count() const { return trigram_count_; }
    uint64_t english_count() const { return en_count_; }
    const std::string& path() const { return path_; }

    static bool compile_to_file(
        const std::string& output_path,
        std::vector<RawDictEntry> entries,
        std::vector<RawBigramEntry> bigrams,
        std::vector<std::pair<std::string, float>> english_words = {},
        std::vector<RawUnigramLM> unigram_lms = {},
        std::vector<RawTrigramEntry> trigrams = {},
        CompileOptions opts = {}
    );

    static uint64_t fnv1a_64(std::string_view s);
    static uint64_t hash_pair(std::string_view a, std::string_view b);

private:
    std::string path_;
    bool is_system_ = false;
    void* mapped_data_ = nullptr;
    size_t mapped_size_ = 0;
#ifdef _WIN32
    void* win_file_handle_ = nullptr;
    void* win_map_handle_ = nullptr;
#else
    int fd_ = -1;
#endif

    uint64_t entry_count_ = 0;
    uint64_t initials_count_ = 0;
    uint64_t unigram_lm_count_ = 0;
    uint64_t bigram_count_ = 0;
    uint64_t trigram_count_ = 0;
    uint64_t en_count_ = 0;
    uint64_t reverse_count_ = 0;

    const char* string_pool_ = nullptr;
    size_t string_pool_size_ = 0;

    const void* entries_ptr_ = nullptr;
    const void* initials_index_ptr_ = nullptr;
    const void* unigram_keys_ptr_ = nullptr;
    const void* unigram_vals_ptr_ = nullptr;
    const void* bigram_keys_ptr_ = nullptr;
    const void* bigram_vals_ptr_ = nullptr;
    const void* trigram_keys_ptr_ = nullptr;
    const void* trigram_vals_ptr_ = nullptr;
    const void* english_ptr_ = nullptr;
    const void* reverse_ptr_ = nullptr;
    std::vector<uint32_t> sorted_word_indices_;
};

class PinyinAnnotator {
public:
    explicit PinyinAnnotator(const std::vector<std::shared_ptr<BinaryDictionary>>& dicts);
    std::string annotate(std::string_view chinese_text) const;
    static std::vector<std::string> split_utf8_chars(std::string_view text);

private:
    const std::vector<std::shared_ptr<BinaryDictionary>>& dicts_;
};

class LexiconImporter {
public:
    static bool parse_file(
        const std::string& source_path,
        const PinyinAnnotator& annotator,
        std::vector<RawDictEntry>& out_entries,
        uint64_t& out_auto_annotated,
        uint64_t& out_skipped,
        std::string& out_error
    );

private:
    static bool parse_scel(
        const std::string& path,
        std::vector<RawDictEntry>& out_entries,
        uint64_t& out_skipped,
        std::string& out_error
    );
    static bool parse_text_or_rime(
        const std::string& path,
        bool is_rime_yaml,
        const PinyinAnnotator& annotator,
        std::vector<RawDictEntry>& out_entries,
        uint64_t& out_auto_annotated,
        uint64_t& out_skipped,
        std::string& out_error
    );
};

class CompositeLexicon {
public:
    bool load_system_dict(const std::string& path);
    bool load_pack(const std::string& id, const std::string& name, const std::string& path, bool enabled = true);
    bool set_pack_enabled(const std::string& id, bool enabled);
    bool remove_pack(const std::string& id);
    void set_active_domain(ContextDomain domain, double boost);
    ContextDomain active_domain() const;
    std::vector<PackInfo> list_packs() const;
    void get_lm_stats(uint64_t& entries, uint64_t& unigrams, uint64_t& bigrams, uint64_t& trigrams, uint64_t& english) const;

    void lookup_exact(std::string_view pinyin, size_t max_results, std::vector<LexiconEntry>& out) const;
    void lookup_initials(std::string_view initials, size_t max_results, std::vector<LexiconEntry>& out) const;
    void lookup_english_prefix(std::string_view prefix_lower, size_t max_results, std::vector<LexiconEntry>& out) const;
    bool lookup_english_exact(std::string_view lower_word, LexiconEntry& out) const;
    NgramScoreResult score_ngram(std::string_view prev2_word, std::string_view prev1_word, std::string_view curr_word, float fallback_unigram) const;
    bool has_word(std::string_view word, bool* from_pack = nullptr) const;
    void predict_next_words(std::string_view prev_word, size_t max_results, std::vector<std::pair<std::string, float>>& out) const;

    std::string annotate_pinyin(std::string_view chinese_text) const;
    std::shared_ptr<BinaryDictionary> get_system_dict() const {
        std::shared_lock lk(mu_);
        return system_dict_;
    }

private:
    struct LoadedPack {
        PackInfo info;
        std::shared_ptr<BinaryDictionary> dict;
    };

    mutable std::shared_mutex mu_;
    std::shared_ptr<BinaryDictionary> system_dict_;
    std::vector<LoadedPack> packs_;
    ContextDomain active_domain_ = ContextDomain::General;
    std::string active_domain_tag_ = "general";
    double active_domain_boost_ = 0.0;
};

} // namespace flowime
