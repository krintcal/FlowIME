#include "flowime_c.h"
#include "flowime/engine.hpp"
#include <cstdlib>
#include <memory>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

using namespace flowime;

struct FlowEngineHandle {
    FlowEngine engine;
};

namespace {

class CallbackReranker final : public IReranker {
public:
    CallbackReranker(FlowRerankerFn fn, void* ud) : fn_(fn), ud_(ud) {}
    std::vector<double> score_candidates(std::string_view ctx, const std::vector<std::string>& cands) const override {
        std::vector<double> deltas(cands.size(), 0.0);
        if (!fn_ || cands.empty()) return deltas;
        std::string ctx_str(ctx);
        std::vector<const char*> ptrs;
        ptrs.reserve(cands.size());
        for (const auto& s : cands) ptrs.push_back(s.c_str());
        fn_(ud_, ctx_str.c_str(), ptrs.data(), ptrs.size(), deltas.data());
        return deltas;
    }
    std::string name() const override { return "ExternalCallbackReranker"; }
private:
    FlowRerankerFn fn_;
    void* ud_;
};

char* dup_str(const std::string& s) {
    char* p = static_cast<char*>(std::malloc(s.size() + 1));
    if (p) {
        std::memcpy(p, s.data(), s.size());
        p[s.size()] = '\0';
    }
    return p;
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    constexpr char hex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[(static_cast<unsigned char>(c) >> 4) & 0xf]);
                    out.push_back(hex[static_cast<unsigned char>(c) & 0xf]);
                } else {
                    out.push_back(c);
                }
                break;
        }
    }
    return out;
}

FlowResponseC* to_c_response(const EngineResponse& r) {
    auto* c = static_cast<FlowResponseC*>(std::calloc(1, sizeof(FlowResponseC)));
    if (!c) return nullptr;
    std::unique_ptr<FlowResponseC, decltype(&flow_response_free)> result(c, flow_response_free);
    c->consumed = r.consumed;
    c->composing = r.composing;
    c->prediction_mode = r.prediction_mode;
    c->chinese_mode = r.chinese_mode;
    c->delete_backward = r.delete_backward;

    if (r.commit_text.has_value()) c->commit_text = dup_str(*r.commit_text);
    if (r.mode_badge.has_value()) c->mode_badge = dup_str(*r.mode_badge);
    if (r.aux_hint.has_value()) c->aux_hint = dup_str(*r.aux_hint);

    if (r.preedit.has_value()) {
        c->preedit_display = dup_str(r.preedit->display_text);
        c->preedit_raw = dup_str(r.preedit->raw_text);
        c->preedit_caret = r.preedit->caret_pos;
    }

    if (r.candidates.has_value()) {
        const auto& page = *r.candidates;
        c->candidate_count = page.items.size();
        c->highlighted_index = page.highlighted_index;
        c->page_index = page.page_index;
        c->total_candidates = page.total_candidates;
        c->has_prev_page = page.has_prev_page;
        c->has_next_page = page.has_next_page;
        c->expanded_grid = page.expanded_grid;

        if (!page.items.empty()) {
            c->candidates = static_cast<FlowCandidateC*>(std::calloc(page.items.size(), sizeof(FlowCandidateC)));
            if (!c->candidates) return nullptr;
            for (size_t i = 0; i < page.items.size(); ++i) {
                c->candidates[i].text = dup_str(page.items[i].text);
                c->candidates[i].comment = page.items[i].comment.empty() ? nullptr : dup_str(page.items[i].comment);
                if (!c->candidates[i].text || (!page.items[i].comment.empty() && !c->candidates[i].comment)) return nullptr;
                c->candidates[i].source = static_cast<uint32_t>(page.items[i].source);
            }
        }
    }
    if ((r.commit_text && !c->commit_text) || (r.mode_badge && !c->mode_badge) ||
        (r.aux_hint && !c->aux_hint) || (r.preedit && (!c->preedit_display || !c->preedit_raw))) return nullptr;
    return result.release();
}

} // namespace

extern "C" {

FlowEngineHandle* flow_engine_create(const char* data_dir, const char* user_dir) try {
    if (!data_dir || !*data_dir || !user_dir || !*user_dir) return nullptr;
    auto h = std::make_unique<FlowEngineHandle>();
    return h->engine.initialize(data_dir, user_dir) ? h.release() : nullptr;
} catch (...) {
    return {};
}

void flow_engine_destroy(FlowEngineHandle* h) try { delete h; } catch (...) { }

FlowResponseC* flow_engine_handle_key(FlowEngineHandle* h, FlowKeyCode key_code, uint32_t modifiers, const char* text_utf8) try {
    if (!h) return nullptr;
    KeyEvent ev;
    ev.code = static_cast<KeyCode>(key_code);
    ev.modifiers = modifiers;
    if (text_utf8) ev.text = text_utf8;
    return to_c_response(h->engine.handle_key(ev));
} catch (...) {
    return {};
}

FlowResponseC* flow_engine_select_candidate(FlowEngineHandle* h, size_t index_in_page) try {
    return h ? to_c_response(h->engine.select_candidate(index_in_page)) : nullptr;
} catch (...) {
    return {};
}

FlowResponseC* flow_engine_page_delta(FlowEngineHandle* h, int32_t delta) try {
    return h ? to_c_response(h->engine.page_delta(delta)) : nullptr;
} catch (...) {
    return {};
}

FlowResponseC* flow_engine_toggle_expand_grid(FlowEngineHandle* h) try {
    return h ? to_c_response(h->engine.toggle_expand_grid()) : nullptr;
} catch (...) {
    return {};
}

FlowResponseC* flow_engine_commit_raw(FlowEngineHandle* h) try {
    return h ? to_c_response(h->engine.commit_raw()) : nullptr;
} catch (...) {
    return {};
}

FlowResponseC* flow_engine_reset(FlowEngineHandle* h) try {
    return h ? to_c_response(h->engine.reset()) : nullptr;
} catch (...) {
    return {};
}

void flow_response_free(FlowResponseC* resp) try {
    if (!resp) return;
    std::free(const_cast<char*>(resp->commit_text));
    std::free(const_cast<char*>(resp->preedit_display));
    std::free(const_cast<char*>(resp->preedit_raw));
    std::free(const_cast<char*>(resp->mode_badge));
    std::free(const_cast<char*>(resp->aux_hint));
    if (resp->candidates) {
        for (size_t i = 0; i < resp->candidate_count; ++i) {
            std::free(const_cast<char*>(resp->candidates[i].text));
            std::free(const_cast<char*>(resp->candidates[i].comment));
        }
        std::free(resp->candidates);
    }
    std::free(resp);
} catch (...) {
}

void flow_engine_set_context(FlowEngineHandle* h, const char* app_bundle_id, const char* surrounding_before) try {
    if (h) h->engine.set_context(app_bundle_id ? app_bundle_id : "", surrounding_before ? surrounding_before : "");
} catch (...) {
}

bool flow_engine_get_chinese_mode(FlowEngineHandle* h) try {
    return h ? h->engine.is_chinese_mode() : true;
} catch (...) {
    return {};
}

void flow_engine_set_chinese_mode(FlowEngineHandle* h, bool chinese_mode, bool remember_for_app) try {
    if (h) h->engine.set_chinese_mode(chinese_mode, remember_for_app);
} catch (...) {
}

FlowConfigC flow_engine_get_config(FlowEngineHandle* h) try {
    FlowConfigC out{};
    if (!h) return out;
    auto cfg = h->engine.get_config();
    out.schema = static_cast<uint32_t>(cfg.schema);
    out.fuzzy_flags = cfg.fuzzy_flags;
    out.page_size = cfg.page_size;
    out.chinese_mode = cfg.chinese_mode;
    out.auto_space = cfg.auto_space;
    out.smart_punctuation = cfg.smart_punctuation;
    out.auto_pair_quotes = cfg.auto_pair_quotes;
    out.english_mixed = cfg.english_mixed;
    out.emoji_suggestions = cfg.emoji_suggestions;
    out.typo_correction = cfg.typo_correction;
    out.bracket_select = cfg.bracket_select;
    out.shift_mode = cfg.shift_mode;
    out.clipboard_enabled = cfg.clipboard_enabled;
    out.reranker_enabled = cfg.reranker_enabled;
    out.next_word_prediction = cfg.next_word_prediction;
    out.esc_auto_english = cfg.esc_auto_english;
    out.aux_code_enabled = cfg.aux_code_enabled;
    out.comma_period_paging = cfg.comma_period_paging;
    out.chinese_punctuation = cfg.chinese_punctuation;
    out.traditional_chinese = cfg.traditional_chinese;
    return out;
} catch (...) {
    return {};
}

void flow_engine_set_config(FlowEngineHandle* h, FlowConfigC c) try {
    if (!h) return;
    EngineConfig cfg = h->engine.get_config();
    cfg.schema = static_cast<InputSchema>(c.schema);
    cfg.fuzzy_flags = c.fuzzy_flags;
    cfg.page_size = c.page_size;
    cfg.chinese_mode = c.chinese_mode;
    cfg.auto_space = c.auto_space;
    cfg.smart_punctuation = c.smart_punctuation;
    cfg.auto_pair_quotes = c.auto_pair_quotes;
    cfg.english_mixed = c.english_mixed;
    cfg.emoji_suggestions = c.emoji_suggestions;
    cfg.typo_correction = c.typo_correction;
    cfg.bracket_select = c.bracket_select;
    cfg.shift_mode = c.shift_mode;
    cfg.clipboard_enabled = c.clipboard_enabled;
    cfg.reranker_enabled = c.reranker_enabled;
    cfg.next_word_prediction = c.next_word_prediction;
    cfg.esc_auto_english = c.esc_auto_english;
    cfg.aux_code_enabled = c.aux_code_enabled;
    cfg.comma_period_paging = c.comma_period_paging;
    cfg.chinese_punctuation = c.chinese_punctuation;
    cfg.traditional_chinese = c.traditional_chinese;
    h->engine.set_config(cfg);
} catch (...) {
}

FlowImportResultC* flow_engine_import_lexicon(FlowEngineHandle* h, const char* source_path, const char* pack_name, bool as_pack) try {
    if (!h) return nullptr;
    auto res = h->engine.import_lexicon(source_path ? source_path : "", pack_name ? pack_name : "", as_pack);
    auto* c = static_cast<FlowImportResultC*>(std::calloc(1, sizeof(FlowImportResultC)));
    if (!c) return nullptr;
    std::unique_ptr<FlowImportResultC, decltype(&flow_import_result_free)> result(c, flow_import_result_free);
    c->success = res.success;
    c->imported_count = res.imported_count;
    c->auto_annotated_count = res.auto_annotated_count;
    c->skipped_count = res.skipped_count;
    c->output_path = dup_str(res.output_path);
    c->error_message = dup_str(res.error_message);
    if (!c->output_path || !c->error_message) return nullptr;
    return result.release();
} catch (...) {
    return {};
}

void flow_import_result_free(FlowImportResultC* result) try {
    if (!result) return;
    std::free(const_cast<char*>(result->output_path));
    std::free(const_cast<char*>(result->error_message));
    std::free(result);
} catch (...) {
}

bool flow_engine_add_user_word(FlowEngineHandle* h, const char* word_utf8, const char* pinyin_optional) try {
    return (h && word_utf8) ? h->engine.add_user_word(word_utf8, pinyin_optional ? pinyin_optional : "") : false;
} catch (...) {
    return {};
}

bool flow_engine_set_user_word_pinned(FlowEngineHandle* h, const char* pinyin, const char* word, bool pinned) try {
    return (h && pinyin && word) ? h->engine.set_user_word_pinned(pinyin, word, pinned) : false;
} catch (...) {
    return {};
}

bool flow_engine_delete_user_word(FlowEngineHandle* h, const char* pinyin, const char* word) try {
    return (h && pinyin && word) ? h->engine.delete_user_word(pinyin, word) : false;
} catch (...) {
    return {};
}

bool flow_engine_delete_candidate(FlowEngineHandle* h, size_t index_in_page) try {
    return h ? h->engine.delete_candidate(index_in_page) : false;
} catch (...) {
    return {};
}

bool flow_engine_pin_candidate(FlowEngineHandle* h, size_t index_in_page) try {
    return h ? h->engine.pin_candidate(index_in_page) : false;
} catch (...) {
    return {};
}

bool flow_engine_unblock_word(FlowEngineHandle* h, const char* pinyin, const char* word) try {
    return (h && pinyin && word) ? h->engine.unblock_word(pinyin, word) : false;
} catch (...) {
    return {};
}

char* flow_engine_search_user_words_json(FlowEngineHandle* h, const char* query, size_t limit) try {
    if (!h) return dup_str("[]");
    auto list = h->engine.search_user_words(query ? query : "", limit > 0 ? limit : 200);
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"pinyin\":\"" << json_escape(list[i].pinyin)
            << "\",\"word\":\"" << json_escape(list[i].word)
            << "\",\"freq\":" << list[i].freq
            << ",\"lastUsed\":" << list[i].last_used
            << ",\"pinned\":" << (list[i].pinned ? "true" : "false") << "}";
    }
    oss << "]";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

char* flow_engine_list_blocked_words_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("[]");
    auto list = h->engine.list_blocked_words();
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"pinyin\":\"" << json_escape(list[i].pinyin)
            << "\",\"word\":\"" << json_escape(list[i].word) << "\"}";
    }
    oss << "]";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

char* flow_engine_export_backup_json(FlowEngineHandle* h) try {
    return h ? dup_str(h->engine.export_user_backup_json()) : dup_str("{}");
} catch (...) {
    return {};
}

uint64_t flow_engine_prune_stale_user_words(FlowEngineHandle* h, int64_t older_than_days) try {
    return h ? h->engine.prune_stale_user_words(older_than_days) : 0;
} catch (...) {
    return {};
}

bool flow_engine_set_pack_enabled(FlowEngineHandle* h, const char* pack_id, bool enabled) try {
    return (h && pack_id) ? h->engine.set_pack_enabled(pack_id, enabled) : false;
} catch (...) {
    return {};
}

bool flow_engine_remove_pack(FlowEngineHandle* h, const char* pack_id) try {
    return (h && pack_id) ? h->engine.remove_pack(pack_id) : false;
} catch (...) {
    return {};
}

char* flow_engine_list_packs_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("[]");
    auto packs = h->engine.list_packs();
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < packs.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"id\":\"" << json_escape(packs[i].id)
            << "\",\"name\":\"" << json_escape(packs[i].name)
            << "\",\"path\":\"" << json_escape(packs[i].path)
            << "\",\"entryCount\":" << packs[i].entry_count
            << ",\"enabled\":" << (packs[i].enabled ? "true" : "false")
            << ",\"isSystem\":" << (packs[i].is_system ? "true" : "false")
            << ",\"domainTag\":\"" << json_escape(packs[i].domain_tag) << "\"}";
    }
    oss << "]";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

bool flow_engine_upsert_snippet(FlowEngineHandle* h, const char* code, const char* expansion, bool is_dynamic) try {
    return (h && code && expansion) ? h->engine.upsert_snippet(SnippetItem{code, expansion, is_dynamic, 100}) : false;
} catch (...) {
    return {};
}

bool flow_engine_delete_snippet(FlowEngineHandle* h, const char* code, const char* expansion) try {
    return (h && code && expansion) ? h->engine.delete_snippet(code, expansion) : false;
} catch (...) {
    return {};
}

char* flow_engine_list_snippets_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("[]");
    auto list = h->engine.list_snippets();
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"code\":\"" << json_escape(list[i].code)
            << "\",\"expansion\":\"" << json_escape(list[i].expansion)
            << "\",\"isDynamic\":" << (list[i].is_dynamic ? "true" : "false")
            << ",\"priority\":" << list[i].priority << "}";
    }
    oss << "]";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

char* flow_engine_list_app_modes_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("[]");
    auto list = h->engine.list_app_modes();
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"bundleId\":\"" << json_escape(list[i].first)
            << "\",\"chineseMode\":" << (list[i].second ? "true" : "false") << "}";
    }
    oss << "]";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

void flow_engine_set_app_mode_rule(FlowEngineHandle* h, const char* bundle_id, bool chinese_mode) try {
    if (h && bundle_id) h->engine.set_app_mode_rule(bundle_id, chinese_mode);
} catch (...) {
}

void flow_engine_delete_app_mode_rule(FlowEngineHandle* h, const char* bundle_id) try {
    if (h && bundle_id) h->engine.delete_app_mode_rule(bundle_id);
} catch (...) {
}

char* flow_engine_get_stats_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("{}");
    uint64_t entries = 0, unigrams = 0, bigrams = 0, trigrams = 0, english = 0;
    h->engine.get_lm_stats(entries, unigrams, bigrams, trigrams, english);
    std::ostringstream oss;
    oss << "{\"entries\":" << entries
        << ",\"unigrams\":" << unigrams
        << ",\"bigrams\":" << bigrams
        << ",\"trigrams\":" << trigrams
        << ",\"english\":" << english << "}";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

char* flow_engine_get_typing_stats_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("{\"totalChars\":0,\"todayChars\":0,\"totalCommits\":0,\"autoPhrases\":0,\"typoRescues\":0,\"todayDate\":\"\"}");
    auto st = h->engine.get_typing_stats();
    std::ostringstream oss;
    oss << "{\"totalChars\":" << st.total_chars
        << ",\"todayChars\":" << st.today_chars
        << ",\"totalCommits\":" << st.total_commits
        << ",\"autoPhrases\":" << st.auto_phrases
        << ",\"typoRescues\":" << st.typo_rescues
        << ",\"todayDate\":\"" << json_escape(st.today_date) << "\"}";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

void flow_engine_reset_typing_stats(FlowEngineHandle* h) try {
    if (h) h->engine.reset_typing_stats();
} catch (...) {
}

char* flow_engine_sync_directory_json(FlowEngineHandle* h, const char* sync_dir) try {
    if (!h) return dup_str("{\"success\":false,\"skipped\":false,\"exportedOps\":0,\"importedOps\":0,\"syncFilePath\":\"\",\"message\":\"引擎未初始化\"}");
    auto rep = h->engine.sync_with_directory(sync_dir ? sync_dir : "");
    std::ostringstream oss;
    oss << "{\"success\":" << (rep.success ? "true" : "false")
        << ",\"skipped\":" << (rep.skipped ? "true" : "false")
        << ",\"exportedOps\":" << rep.exported_ops
        << ",\"importedOps\":" << rep.imported_ops
        << ",\"syncFilePath\":\"" << json_escape(rep.sync_file_path)
        << "\",\"message\":\"" << json_escape(rep.message) << "\"}";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

char* flow_engine_sync_if_needed_json(FlowEngineHandle* h, const char* sync_dir) try {
    if (!h) return dup_str("{\"success\":false,\"skipped\":false,\"exportedOps\":0,\"importedOps\":0,\"syncFilePath\":\"\",\"message\":\"引擎未初始化\"}");
    auto rep = h->engine.sync_if_needed(sync_dir ? sync_dir : "");
    std::ostringstream oss;
    oss << "{\"success\":" << (rep.success ? "true" : "false")
        << ",\"skipped\":" << (rep.skipped ? "true" : "false")
        << ",\"exportedOps\":" << rep.exported_ops
        << ",\"importedOps\":" << rep.imported_ops
        << ",\"syncFilePath\":\"" << json_escape(rep.sync_file_path)
        << "\",\"message\":\"" << json_escape(rep.message) << "\"}";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

char* flow_engine_get_sync_config_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("{\"syncDir\":\"\",\"autoSyncEnabled\":false,\"intervalMinutes\":5}");
    auto cfg = h->engine.get_config();
    std::ostringstream oss;
    oss << "{\"syncDir\":\"" << json_escape(cfg.sync_dir)
        << "\",\"autoSyncEnabled\":" << (cfg.auto_sync_enabled ? "true" : "false")
        << ",\"intervalMinutes\":" << cfg.auto_sync_interval_minutes << "}";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

void flow_engine_set_sync_config(FlowEngineHandle* h, const char* sync_dir, bool auto_sync_enabled, uint32_t interval_minutes) try {
    if (h) h->engine.set_sync_config(sync_dir ? sync_dir : "", auto_sync_enabled, interval_minutes);
} catch (...) {
}

void flow_engine_predict_next_keys(FlowEngineHandle* h, float* out_probs_26) try {
    if (!out_probs_26) return;
    if (!h) {
        for (int i = 0; i < 26; ++i) out_probs_26[i] = 0.0f;
        return;
    }
    h->engine.predict_next_keys(out_probs_26);
} catch (...) {
}

char* flow_engine_get_active_context_json(FlowEngineHandle* h) try {
    if (!h) return dup_str("{\"domain\":\"general\",\"label\":\"通用语境\",\"packBoost\":0,\"boostEnglishMixed\":false,\"enabled\":false}");
    auto ctx = h->engine.get_active_context();
    auto cfg = h->engine.get_config();
    std::ostringstream oss;
    oss << "{\"domain\":\"" << json_escape(ctx.domain_tag)
        << "\",\"label\":\"" << json_escape(ctx.label)
        << "\",\"packBoost\":" << ctx.pack_boost
        << ",\"boostEnglishMixed\":" << (ctx.boost_english_mixed ? "true" : "false")
        << ",\"enabled\":" << (cfg.context_adaptive_packs ? "true" : "false") << "}";
    return dup_str(oss.str());
} catch (...) {
    return {};
}

bool flow_engine_get_context_adaptive(FlowEngineHandle* h) try {
    return h ? h->engine.get_config().context_adaptive_packs : true;
} catch (...) {
    return true;
}

void flow_engine_set_context_adaptive(FlowEngineHandle* h, bool enabled) try {
    if (h) h->engine.set_context_adaptive(enabled);
} catch (...) {
}

void flow_engine_set_clipboard_history(FlowEngineHandle* h, const char* const* items, size_t count) try {
    if (!h) return;
    std::vector<std::string> vec;
    vec.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        if (items && items[i]) vec.emplace_back(items[i]);
    }
    h->engine.set_clipboard_history(std::move(vec));
} catch (...) {
}

void flow_engine_register_reranker(FlowEngineHandle* h, FlowRerankerFn fn, void* user_data) try {
    if (!h) return;
    if (fn) h->engine.set_reranker(std::make_shared<CallbackReranker>(fn, user_data));
    else h->engine.set_reranker(std::make_shared<HeuristicCoherenceReranker>());
} catch (...) {
}

void flow_engine_reload_from_disk(FlowEngineHandle* h) try { if (h) h->engine.reload_from_disk(); } catch (...) { }

void flow_engine_flush(FlowEngineHandle* h) try { if (h) h->engine.flush(); } catch (...) { }

bool flow_engine_set_host_edit(FlowEngineHandle* h, FlowHostEditFn edit, void* context) try {
    if (!h) return false;
    if (edit) {
        h->engine.set_host_edit([=](const std::string& text, bool undo) {
            return edit(context, text.c_str(), undo);
        });
    } else h->engine.set_host_edit({});
    return true;
} catch (...) {
    return false;
}
void flow_engine_reset_host_context(FlowEngineHandle* h) try { if (h) h->engine.reset_host_context(); } catch (...) { }

bool flow_database_backup(const char* source, const char* destination) try {
    return source && destination && UserDatabase::backup_file(source, destination);
} catch (...) {
    return false;
}
bool flow_engine_flush_checked(FlowEngineHandle* h) try {
    return h && h->engine.flush();
} catch (...) {
    return false;
}
bool flow_engine_can_undo(FlowEngineHandle* h) try {
    return h && h->engine.can_undo();
} catch (...) {
    return false;
}
bool flow_engine_has_external_db_changes(FlowEngineHandle* h) try { return h && h->engine.has_external_db_changes(); } catch (...) { return {}; }

void flow_engine_set_session_chinese_mode(FlowEngineHandle* h, bool chinese) try {
    if (h) h->engine.set_session_chinese_mode(chinese);
} catch (...) {
}

void flow_string_free(char* str) try { std::free(str); } catch (...) { }

} // extern "C"
