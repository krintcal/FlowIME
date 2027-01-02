#pragma once

#include "flowime/aux_code.hpp"
#include "flowime/context_router.hpp"
#include "flowime/decoder.hpp"
#include "flowime/extensions.hpp"
#include "flowime/lexicon.hpp"
#include "flowime/pinyin.hpp"
#include "flowime/reranker.hpp"
#include "flowime/sync.hpp"
#include "flowime/types.hpp"
#include "flowime/user_db.hpp"
#include <functional>
#include <utility>
#include <memory>
#include <string>
#include <vector>

namespace flowime {

class FlowEngine {
public:
    FlowEngine();
    ~FlowEngine();

    bool initialize(const std::string& data_dir, const std::string& user_dir);

    // Core event processing
    EngineResponse handle_key(const KeyEvent& ev);
    EngineResponse select_candidate(size_t index_in_page);
    EngineResponse page_delta(int32_t delta);
    EngineResponse toggle_expand_grid();
    EngineResponse commit_raw();
    EngineResponse reset();

    // Context & app-level CN/EN memory
    void set_context(const std::string& app_bundle_id, const std::string& surrounding_before);
    bool is_chinese_mode() const { return config_.chinese_mode; }
    void set_chinese_mode(bool chinese, bool remember_for_app = false);

    // Configuration
    EngineConfig get_config() const { return config_; }
    void set_config(const EngineConfig& cfg);

    // Lexicon & personal dictionary APIs
    ImportResult import_lexicon(const std::string& source_path, const std::string& pack_name, bool as_pack);
    bool add_user_word(const std::string& word, const std::string& pinyin_optional);
    bool set_user_word_pinned(const std::string& pinyin, const std::string& word, bool pinned);
    bool delete_user_word(const std::string& pinyin, const std::string& word);
    bool delete_candidate(size_t index_in_page);
    bool pin_candidate(size_t index_in_page);
    bool unblock_word(const std::string& pinyin, const std::string& word);
    std::vector<UserWordEntry> search_user_words(const std::string& query, size_t limit = 200) const;
    std::vector<BlockedWordEntry> list_blocked_words() const;
    std::string export_user_backup_json() const;
    uint64_t prune_stale_user_words(int64_t older_than_days = 30);

    bool set_pack_enabled(const std::string& pack_id, bool enabled);
    bool remove_pack(const std::string& pack_id);
    std::vector<PackInfo> list_packs() const;

    // Snippets
    bool upsert_snippet(const SnippetItem& item);
    bool delete_snippet(const std::string& code, const std::string& expansion);
    std::vector<SnippetItem> list_snippets() const;

    // App rules, LM stats, CRDT sync, clipboard & reranker
    std::vector<std::pair<std::string, bool>> list_app_modes() const;
    void set_app_mode_rule(const std::string& bundle_id, bool chinese_mode);
    void delete_app_mode_rule(const std::string& bundle_id);
    void get_lm_stats(uint64_t& entries, uint64_t& unigrams, uint64_t& bigrams, uint64_t& trigrams, uint64_t& english) const;
    TypingStats get_typing_stats() const;
    void reset_typing_stats();
    SyncReport sync_with_directory(const std::string& sync_dir);
    SyncReport sync_if_needed(const std::string& sync_dir);
    void set_sync_config(const std::string& sync_dir, bool auto_sync_enabled, uint32_t interval_minutes);
    ContextDecision get_active_context() const { return active_context_; }
    void set_context_adaptive(bool enabled);
    void predict_next_keys(float out_probs[26]) const;
    void set_clipboard_history(std::vector<std::string> items);
    void set_reranker(std::shared_ptr<IReranker> reranker);
    void reload_from_disk();
    bool has_external_db_changes() { return user_db_.has_external_changes(); }
    void set_session_chinese_mode(bool chinese) { config_.chinese_mode = chinese; }
    void set_host_edit(std::function<bool(const std::string&, bool)> edit) { host_edit_ = std::move(edit); }
    void reset_host_context();
    bool can_undo() const;
    bool flush();

private:
    std::string data_dir_;
    std::string user_dir_;
    std::string packs_dir_;

    EngineConfig config_;
    std::function<bool(const std::string&, bool)> host_edit_;
    PinyinProcessor pinyin_;
    CompositeLexicon lexicon_;
    UserDatabase user_db_;
    std::unique_ptr<LatticeDecoder> decoder_;
    ExtensionEngine extensions_;
    AuxCodeTable aux_code_;

    // Active session state
    std::string raw_buffer_;
    size_t raw_caret_pos_ = 0; // Byte offset inside raw_buffer_ for in-preedit editing
    std::string committed_prefix_text_;
    std::string committed_prefix_pinyin_;
    std::string last_segment_word_;
    std::vector<CandidateItem> all_candidates_;
    size_t page_index_ = 0;
    size_t highlighted_in_page_ = 0;
    bool grid_expanded_ = false;
    bool prediction_mode_ = false;
    std::string active_aux_hint_;

    // v3.0 Mid-sentence segment-level locking (McBopomofo-style)
    std::vector<LockedSpan> locked_spans_;
    bool segment_edit_mode_ = false;
    size_t edit_seg_index_ = 0;
    size_t edit_seg_start_ = 0;
    size_t edit_seg_end_ = 0;

    // Context & cross-commit bigram / auto-phrase state
    std::string current_app_id_;
    std::string surrounding_before_;
    std::string sentence_context_;
    std::string session_doc_text_;          // Ephemeral in-memory input-box text (never persisted)
    std::vector<std::string> session_en_tokens_; // Ephemeral rare/mixed ASCII tokens seen in current input box
    std::string last_committed_prev2_word_;
    std::string last_committed_prev2_pinyin_;
    std::string last_committed_word_;
    std::string last_committed_pinyin_;
    std::unordered_map<std::string, uint8_t> trigram_phrase_counts_;
    bool double_quote_open_ = false;
    bool single_quote_open_ = false;

    void update_session_doc_memory(std::string_view text, bool replace_window);

    // Undo commit snapshot
    std::string last_commit_text_;
    uint32_t last_commit_char_count_ = 0;
    std::string last_raw_buffer_;
    int64_t last_commit_ts_ms_ = 0;

    // In-memory clipboard history (supplied by platform when clipboard_enabled == true)
    std::vector<std::string> clipboard_items_;
    SyncCursor sync_cursor_;
    ContextDecision active_context_;
    void update_active_context();

    size_t effective_page_size() const { return grid_expanded_ ? 25 : (config_.page_size == 0 ? 1 : config_.page_size); }
    void recompute_candidates();
    void populate_predictions(const std::string& prev_word);
    EngineResponse build_composing_response(bool consumed = true) const;
    EngineResponse build_prediction_response(bool consumed = true) const;
    EngineResponse finalize_commit(const std::string& text, const std::string& learn_pinyin, const std::string& learn_word, bool apply_spacing = true, bool typo_rescued = false, char punctuation = 0);
    EngineResponse handle_bracket_select(bool select_first_char);
    EngineResponse handle_undo_commit();
    EngineResponse handle_segment_step(int delta);
    void clear_session();
    EngineResponse select_candidate_impl(size_t index, char punctuation);
    EngineResponse commit_raw_impl(char punctuation);
    void load_config_file();
    void save_config_file() const;
    static std::string first_utf8_char(std::string_view s);
    static std::string last_utf8_char(std::string_view s);
    static uint32_t count_utf8_chars(std::string_view s);
};

} // namespace flowime
