#ifndef FLOWIME_C_H
#define FLOWIME_C_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
  #ifdef FLOWIME_BUILD_DLL
    #define FLOWIME_API __declspec(dllexport)
  #elif defined(FLOWIME_USE_DLL)
    #define FLOWIME_API __declspec(dllimport)
  #else
    #define FLOWIME_API
  #endif
#else
  #define FLOWIME_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FlowEngineHandle FlowEngineHandle;

enum {
    FLOW_MOD_SHIFT = 1u << 0,
    FLOW_MOD_CTRL  = 1u << 1,
    FLOW_MOD_ALT   = 1u << 2,
    FLOW_MOD_META  = 1u << 3,
};

typedef enum {
    FLOW_KEY_UNKNOWN = 0,
    FLOW_KEY_CHAR = 1,
    FLOW_KEY_BACKSPACE = 2,
    FLOW_KEY_DELETE = 3,
    FLOW_KEY_ENTER = 4,
    FLOW_KEY_SPACE = 5,
    FLOW_KEY_ESCAPE = 6,
    FLOW_KEY_TAB = 7,
    FLOW_KEY_LEFT = 8,
    FLOW_KEY_RIGHT = 9,
    FLOW_KEY_UP = 10,
    FLOW_KEY_DOWN = 11,
    FLOW_KEY_PAGE_UP = 12,
    FLOW_KEY_PAGE_DOWN = 13,
    FLOW_KEY_HOME = 14,
    FLOW_KEY_END = 15,
    FLOW_KEY_SHIFT_TOGGLE = 16,
    FLOW_KEY_UNDO_COMMIT = 17,
    FLOW_KEY_TOGGLE_EXPAND_GRID = 18,
    FLOW_KEY_CARET_LEFT = 19,
    FLOW_KEY_CARET_RIGHT = 20,
    FLOW_KEY_SEGMENT_LEFT = 21,
    FLOW_KEY_SEGMENT_RIGHT = 22,
    FLOW_KEY_TOGGLE_PUNCTUATION = 23,
    FLOW_KEY_TOGGLE_TRADITIONAL = 24,
} FlowKeyCode;

typedef struct {
    uint32_t schema;
    uint32_t fuzzy_flags;
    uint32_t page_size;
    bool chinese_mode;
    bool auto_space;
    bool smart_punctuation;
    bool auto_pair_quotes;
    bool english_mixed;
    bool emoji_suggestions;
    bool typo_correction;
    bool bracket_select;
    uint32_t shift_mode;
    bool clipboard_enabled;
    bool reranker_enabled;
    bool next_word_prediction;
    bool esc_auto_english;
    bool aux_code_enabled;
    bool comma_period_paging;
    bool chinese_punctuation;
    bool traditional_chinese;
} FlowConfigC;

typedef struct {
    const char* text;
    const char* comment;
    uint32_t source;
} FlowCandidateC;

typedef struct {
    bool consumed;
    bool composing;
    bool prediction_mode;
    bool chinese_mode;
    const char* commit_text;
    uint32_t delete_backward;
    const char* preedit_display;
    const char* preedit_raw;
    size_t preedit_caret;
    const char* mode_badge;
    const char* aux_hint;
    FlowCandidateC* candidates;
    size_t candidate_count;
    size_t highlighted_index;
    size_t page_index;
    size_t total_candidates;
    bool has_prev_page;
    bool has_next_page;
    bool expanded_grid;
} FlowResponseC;

typedef struct {
    bool success;
    uint64_t imported_count;
    uint64_t auto_annotated_count;
    uint64_t skipped_count;
    const char* output_path;
    const char* error_message;
} FlowImportResultC;

typedef void (*FlowRerankerFn)(
    void* user_data,
    const char* context_before,
    const char* const* candidates,
    size_t count,
    double* out_deltas
);

FLOWIME_API FlowEngineHandle* flow_engine_create(const char* data_dir, const char* user_dir);
FLOWIME_API void flow_engine_destroy(FlowEngineHandle* engine);

FLOWIME_API FlowResponseC* flow_engine_handle_key(FlowEngineHandle* engine, FlowKeyCode key_code, uint32_t modifiers, const char* text_utf8);
FLOWIME_API FlowResponseC* flow_engine_select_candidate(FlowEngineHandle* engine, size_t index_in_page);
FLOWIME_API FlowResponseC* flow_engine_page_delta(FlowEngineHandle* engine, int32_t delta);
FLOWIME_API FlowResponseC* flow_engine_toggle_expand_grid(FlowEngineHandle* engine);
FLOWIME_API FlowResponseC* flow_engine_commit_raw(FlowEngineHandle* engine);
FLOWIME_API FlowResponseC* flow_engine_reset(FlowEngineHandle* engine);
FLOWIME_API void flow_response_free(FlowResponseC* resp);

FLOWIME_API void flow_engine_set_context(FlowEngineHandle* engine, const char* app_bundle_id, const char* surrounding_before);
FLOWIME_API bool flow_engine_get_chinese_mode(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_set_chinese_mode(FlowEngineHandle* engine, bool chinese_mode, bool remember_for_app);

FLOWIME_API FlowConfigC flow_engine_get_config(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_set_config(FlowEngineHandle* engine, FlowConfigC config);

FLOWIME_API FlowImportResultC* flow_engine_import_lexicon(FlowEngineHandle* engine, const char* source_path, const char* pack_name, bool as_pack);
FLOWIME_API void flow_import_result_free(FlowImportResultC* result);

FLOWIME_API bool flow_engine_add_user_word(FlowEngineHandle* engine, const char* word_utf8, const char* pinyin_optional);
FLOWIME_API bool flow_engine_set_user_word_pinned(FlowEngineHandle* engine, const char* pinyin, const char* word, bool pinned);
FLOWIME_API bool flow_engine_delete_user_word(FlowEngineHandle* engine, const char* pinyin, const char* word);
FLOWIME_API bool flow_engine_delete_candidate(FlowEngineHandle* engine, size_t index_in_page);
FLOWIME_API bool flow_engine_pin_candidate(FlowEngineHandle* engine, size_t index_in_page);
FLOWIME_API bool flow_engine_unblock_word(FlowEngineHandle* engine, const char* pinyin, const char* word);
FLOWIME_API char* flow_engine_search_user_words_json(FlowEngineHandle* engine, const char* query, size_t limit);
FLOWIME_API char* flow_engine_list_blocked_words_json(FlowEngineHandle* engine);
FLOWIME_API char* flow_engine_export_backup_json(FlowEngineHandle* engine);
FLOWIME_API uint64_t flow_engine_prune_stale_user_words(FlowEngineHandle* engine, int64_t older_than_days);

FLOWIME_API bool flow_engine_set_pack_enabled(FlowEngineHandle* engine, const char* pack_id, bool enabled);
FLOWIME_API bool flow_engine_remove_pack(FlowEngineHandle* engine, const char* pack_id);
FLOWIME_API char* flow_engine_list_packs_json(FlowEngineHandle* engine);

FLOWIME_API bool flow_engine_upsert_snippet(FlowEngineHandle* engine, const char* code, const char* expansion, bool is_dynamic);
FLOWIME_API bool flow_engine_delete_snippet(FlowEngineHandle* engine, const char* code, const char* expansion);
FLOWIME_API char* flow_engine_list_snippets_json(FlowEngineHandle* engine);

FLOWIME_API char* flow_engine_list_app_modes_json(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_set_app_mode_rule(FlowEngineHandle* engine, const char* bundle_id, bool chinese_mode);
FLOWIME_API void flow_engine_delete_app_mode_rule(FlowEngineHandle* engine, const char* bundle_id);
FLOWIME_API char* flow_engine_get_stats_json(FlowEngineHandle* engine);
FLOWIME_API char* flow_engine_get_typing_stats_json(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_reset_typing_stats(FlowEngineHandle* engine);
FLOWIME_API char* flow_engine_sync_directory_json(FlowEngineHandle* engine, const char* sync_dir);
FLOWIME_API char* flow_engine_sync_if_needed_json(FlowEngineHandle* engine, const char* sync_dir);
FLOWIME_API char* flow_engine_get_sync_config_json(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_set_sync_config(FlowEngineHandle* engine, const char* sync_dir, bool auto_sync_enabled, uint32_t interval_minutes);
FLOWIME_API void flow_engine_predict_next_keys(FlowEngineHandle* engine, float* out_probs_26);
FLOWIME_API char* flow_engine_get_active_context_json(FlowEngineHandle* engine);
FLOWIME_API bool flow_engine_get_context_adaptive(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_set_context_adaptive(FlowEngineHandle* engine, bool enabled);
FLOWIME_API void flow_engine_set_clipboard_history(FlowEngineHandle* engine, const char* const* items, size_t count);
FLOWIME_API void flow_engine_register_reranker(FlowEngineHandle* engine, FlowRerankerFn fn, void* user_data);
FLOWIME_API void flow_engine_reload_from_disk(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_flush(FlowEngineHandle* engine);

// Optional native host edit. For undo, text is the exact previously inserted UTF-8.
typedef bool (*FlowHostEditFn)(void* context, const char* text, bool undo);
FLOWIME_API bool flow_engine_set_host_edit(FlowEngineHandle* engine, FlowHostEditFn edit, void* context);
FLOWIME_API void flow_engine_reset_host_context(FlowEngineHandle* engine);
FLOWIME_API bool flow_database_backup(const char* source_path, const char* destination_path);
FLOWIME_API bool flow_engine_flush_checked(FlowEngineHandle* engine);
FLOWIME_API bool flow_engine_can_undo(FlowEngineHandle* engine);
FLOWIME_API bool flow_engine_has_external_db_changes(FlowEngineHandle* engine);
FLOWIME_API void flow_engine_set_session_chinese_mode(FlowEngineHandle* engine, bool chinese_mode);

FLOWIME_API void flow_string_free(char* str);

#ifdef __cplusplus
}
#endif

#endif // FLOWIME_C_H
