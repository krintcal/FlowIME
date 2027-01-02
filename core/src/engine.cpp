#include "flowime/engine.hpp"
#include "flowime/s2t.hpp"
#include "flowime/utf8_path.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace fs = std::filesystem;

namespace flowime {

namespace {

int64_t now_epoch_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool is_tech_passthrough_buffer(std::string_view buf) {
    if (buf.empty()) return false;
    auto starts = [&](std::string_view p) {
        if (buf.size() < p.size()) return false;
        for (size_t i = 0; i < p.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(buf[i])) != p[i]) return false;
        }
        return true;
    };
    if (starts("http:") || starts("https:") || starts("www.") ||
        starts("ftp:") || starts("ssh:") || starts("file:") || starts("mailto:") ||
        starts("~/") || starts("./")) {
        return true;
    }
    if (buf.find('@') != std::string_view::npos || buf.find("://") != std::string_view::npos) {
        return true;
    }
    return false;
}

bool would_enter_tech_passthrough(std::string_view buf, char ch) {
    if (buf.empty()) return false;
    std::string lower;
    lower.reserve(buf.size());
    for (char c : buf) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (ch == ':' && (lower == "http" || lower == "https" || lower == "ftp" || lower == "ssh" || lower == "file" || lower == "mailto")) {
        return true;
    }
    if (ch == '.' && lower == "www") return true;
    if (ch == '@' && !buf.empty()) return true;
    return false;
}

void normalize_config(EngineConfig& config) {
    if (config.schema > InputSchema::DoublePinyinSogou) config.schema = InputSchema::FullPinyin;
    config.fuzzy_flags &= (FUZZY_UAN_UANG << 1) - 1;
    config.page_size = std::clamp(config.page_size, uint32_t{3}, uint32_t{9});
    config.shift_mode = std::min(config.shift_mode, uint32_t{3});
    config.auto_sync_interval_minutes = std::clamp(config.auto_sync_interval_minutes, uint32_t{1}, uint32_t{1440});
    config.sync_dir.erase(std::remove_if(config.sync_dir.begin(), config.sync_dir.end(),
                                         [](unsigned char c) { return c == '\r' || c == '\n'; }),
                          config.sync_dir.end());
}

} // namespace

FlowEngine::FlowEngine() = default;

FlowEngine::~FlowEngine() {
    user_db_.close();
}

bool FlowEngine::initialize(const std::string& data_dir, const std::string& user_dir) {
    data_dir_ = data_dir;
    user_dir_ = user_dir;
    packs_dir_ = user_dir_ + "/packs";

    std::error_code ec;
    fs::create_directories(utf8_to_fs_path(user_dir_), ec);
    if (ec) return false;
    fs::create_directories(utf8_to_fs_path(packs_dir_), ec);
    if (ec) return false;

    load_config_file();

    std::string base_dict = data_dir_ + "/base.fdict";
    if (!fs::exists(utf8_to_fs_path(base_dict), ec)) {
        std::string mobile_dict = data_dir_ + "/mobile.fdict";
        if (fs::exists(utf8_to_fs_path(mobile_dict), ec)) base_dict = mobile_dict;
    }
    if (!lexicon_.load_system_dict(base_dict) || !user_db_.open(user_dir_ + "/user.db")) return false;

    const auto saved_packs = user_db_.load_saved_packs();
    if (!saved_packs) return false;
    for (const auto& pack : *saved_packs) {
        const auto saved = utf8_to_fs_path(pack.path);
        auto p = utf8_to_fs_path(packs_dir_) / saved.filename();
        if (!fs::is_regular_file(p, ec)) p = saved;
        if (fs::exists(p, ec)) {
            lexicon_.load_pack(pack.id, pack.name, fs_path_to_utf8(p), pack.enabled);
        }
    }

    decoder_ = std::make_unique<LatticeDecoder>(lexicon_, user_db_);
    return true;
}

std::string FlowEngine::first_utf8_char(std::string_view s) {
    if (s.empty()) return "";
    unsigned char c = static_cast<unsigned char>(s[0]);
    size_t len = 1;
    if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0) len = 4;
    return std::string(s.substr(0, std::min(len, s.size())));
}

std::string FlowEngine::last_utf8_char(std::string_view s) {
    if (s.empty()) return "";
    size_t i = s.size() - 1;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) --i;
    return std::string(s.substr(i));
}

uint32_t FlowEngine::count_utf8_chars(std::string_view s) {
    uint32_t n = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) ++n;
    }
    return n;
}

void FlowEngine::clear_session() {
    raw_buffer_.clear();
    raw_caret_pos_ = 0;
    committed_prefix_text_.clear();
    committed_prefix_pinyin_.clear();
    last_segment_word_.clear();
    all_candidates_.clear();
    page_index_ = 0;
    highlighted_in_page_ = 0;
    grid_expanded_ = false;
    prediction_mode_ = false;
    active_aux_hint_.clear();
    locked_spans_.clear();
    segment_edit_mode_ = false;
    edit_seg_index_ = 0;
    edit_seg_start_ = 0;
    edit_seg_end_ = 0;
}

void FlowEngine::update_session_doc_memory(std::string_view text, bool replace_window) {
    auto trim_utf8_tail = [](std::string& s, size_t max_bytes) {
        if (s.size() <= max_bytes) return;
        size_t start = s.size() - max_bytes;
        while (start < s.size() && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) ++start;
        s.erase(0, start);
    };
    if (text.empty()) {
        if (replace_window) {
            session_doc_text_.clear();
            session_en_tokens_.clear();
        }
        return;
    }
    if (replace_window) {
        // Strictly scope ephemeral memory to the live surrounding window of the current field
        // so switching between same-app fields with shared prefixes (e.g. "Project SecretKey42" -> "Project ")
        // can never leak identifiers from the previous field.
        session_doc_text_.assign(text);
        trim_utf8_tail(session_doc_text_, 512);
        session_en_tokens_.clear();
    } else {
        session_doc_text_.append(text);
        trim_utf8_tail(session_doc_text_, 512);
    }

    const std::string_view scan_src = replace_window ? std::string_view(session_doc_text_) : text;
    // Extract rare/mixed ASCII identifiers (e.g. FlowIME, Antigravity, FastAPI, RTX4090, C++) from scan_src
    auto to_lower = [](std::string_view sv) {
        std::string out;
        out.reserve(sv.size());
        for (char ch : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        return out;
    };
    size_t i = 0;
    while (i < scan_src.size()) {
        unsigned char c = static_cast<unsigned char>(scan_src[i]);
        if (std::isalnum(c) || c == '_' || c == '+' || c == '#') {
            size_t j = i;
            bool has_alpha = false;
            size_t special_cnt = 0;
            while (j < scan_src.size()) {
                unsigned char cj = static_cast<unsigned char>(scan_src[j]);
                if (std::isalnum(cj) || cj == '_' || cj == '+' || cj == '#') {
                    if (std::isalpha(cj)) has_alpha = true;
                    if (std::isupper(cj) || std::isdigit(cj) || cj == '_' || cj == '+' || cj == '#') {
                        ++special_cnt;
                    }
                    ++j;
                } else {
                    break;
                }
            }
            const size_t len = j - i;
            const bool qualifies = (len >= 4 && special_cnt >= 1) || (len == 3 && special_cnt >= 2);
            if (has_alpha && qualifies && len <= 28) {
                std::string tok(scan_src.substr(i, len));
                std::string tok_low = to_lower(tok);
                session_en_tokens_.erase(
                    std::remove_if(session_en_tokens_.begin(), session_en_tokens_.end(),
                                   [&](const std::string& e) { return to_lower(e) == tok_low; }),
                    session_en_tokens_.end());
                session_en_tokens_.insert(session_en_tokens_.begin(), std::move(tok));
                if (session_en_tokens_.size() > 24) session_en_tokens_.resize(24);
            }
            i = j;
        } else {
            ++i;
        }
    }
}

void FlowEngine::set_context(const std::string& app_bundle_id, const std::string& surrounding_before) {
    // Only refresh surrounding_before_ when NOT mid-composition so browser/Electron marked pinyin
    // can never pollute surrounding_before_ and trigger a phantom leading auto-space!
    const bool idle = raw_buffer_.empty() && committed_prefix_text_.empty();
    const bool app_changed = !app_bundle_id.empty() && app_bundle_id != current_app_id_;
    if (app_changed) {
        current_app_id_ = app_bundle_id;
        sentence_context_.clear();
        session_doc_text_.clear();
        session_en_tokens_.clear();
        last_committed_prev2_word_.clear();
        last_committed_prev2_pinyin_.clear();
        last_committed_word_.clear();
        last_committed_pinyin_.clear();
        if (decoder_) decoder_->invalidate_cache();
        auto saved_mode = user_db_.get_app_chinese_mode(app_bundle_id);
        if (saved_mode.has_value()) config_.chinese_mode = *saved_mode;
    }
    if (idle) {
        if (!surrounding_before.empty()) {
            auto ends_with = [](std::string_view hay, std::string_view needle) -> bool {
                return !needle.empty() && hay.size() >= needle.size() &&
                       hay.compare(hay.size() - needle.size(), needle.size(), needle) == 0;
            };
            const bool still_continuous =
                (!last_committed_word_.empty() && ends_with(surrounding_before, last_committed_word_)) ||
                (!last_commit_text_.empty() && ends_with(surrounding_before, last_commit_text_));
            if (!still_continuous && (!last_committed_word_.empty() || !sentence_context_.empty())) {
                // Caret moved to existing text, pasted, backspaced, or switched input box inside the same app:
                // discard stale commit history so live surrounding_before_ drives context association!
                sentence_context_.clear();
                last_committed_prev2_word_.clear();
                last_committed_prev2_pinyin_.clear();
                last_committed_word_.clear();
                last_committed_pinyin_.clear();
                if (decoder_) decoder_->invalidate_cache();
            }
            update_session_doc_memory(surrounding_before, true);
        } else {
            update_session_doc_memory("", true);
        }
        if (surrounding_before != surrounding_before_) {
            surrounding_before_ = surrounding_before;
            if (decoder_) decoder_->invalidate_cache();
        }
    }
    update_active_context();
}

void FlowEngine::update_active_context() {
    ContextDecision next;
    if (config_.context_adaptive_packs) {
        std::string combined = surrounding_before_;
        if (!sentence_context_.empty()) {
            if (!combined.empty()) combined.push_back(' ');
            combined += sentence_context_;
        }
        next = ContextDomainRouter::evaluate(current_app_id_, combined);
    }
    const bool changed = (next.domain != active_context_.domain) ||
                         (next.boost_english_mixed != active_context_.boost_english_mixed) ||
                         (next.pack_boost != active_context_.pack_boost);
    active_context_ = std::move(next);
    if (changed) {
        lexicon_.set_active_domain(active_context_.domain, active_context_.pack_boost);
        if (decoder_) decoder_->invalidate_cache();
    }
}

void FlowEngine::set_context_adaptive(bool enabled) {
    config_.context_adaptive_packs = enabled;
    save_config_file();
    update_active_context();
}

void FlowEngine::set_chinese_mode(bool chinese, bool remember_for_app) {
    config_.chinese_mode = chinese;
    if (remember_for_app && !current_app_id_.empty()) {
        user_db_.set_app_chinese_mode(current_app_id_, chinese);
    }
    save_config_file();
}

void FlowEngine::set_config(const EngineConfig& cfg) {
    config_ = cfg;
    normalize_config(config_);
    save_config_file();
    if (decoder_) decoder_->invalidate_cache();
    if (!raw_buffer_.empty()) recompute_candidates();
}

void FlowEngine::set_clipboard_history(std::vector<std::string> items) {
    clipboard_items_ = std::move(items);
}

void FlowEngine::set_reranker(std::shared_ptr<IReranker> reranker) {
    if (decoder_) decoder_->set_reranker(std::move(reranker));
}

void FlowEngine::recompute_candidates() {
    all_candidates_.clear();
    page_index_ = 0;
    highlighted_in_page_ = 0;
    prediction_mode_ = false;
    active_aux_hint_.clear();

    if (raw_buffer_.empty()) return;

    // 0a. URL / Email / Path / Tech direct passthrough mode
    if (is_tech_passthrough_buffer(raw_buffer_)) {
        all_candidates_.push_back(CandidateItem{
            raw_buffer_, raw_buffer_, "直出", "", 200.0, raw_buffer_.size(), CandidateSource::Raw
        });
        active_aux_hint_ = "直出模式 · 空格/回车原样上屏";
        return;
    }

    // 0b. Clipboard history quick-paste mode ("jqb") when opted-in
    if (config_.clipboard_enabled && raw_buffer_ == "jqb" && !clipboard_items_.empty()) {
        for (size_t i = 0; i < std::min<size_t>(clipboard_items_.size(), 15); ++i) {
            const auto& clip = clipboard_items_[i];
            std::string preview = clip;
            std::replace(preview.begin(), preview.end(), '\n', ' ');
            if (preview.size() > 36) preview = preview.substr(0, 33) + "...";
            all_candidates_.push_back(CandidateItem{
                preview, clip, "剪贴板", "", 100.0 - static_cast<double>(i), raw_buffer_.size(), CandidateSource::Clipboard
            });
        }
    }

    // 1. v-mode
    if (config_.schema == InputSchema::FullPinyin && raw_buffer_[0] == 'v') {
        all_candidates_ = extensions_.handle_v_mode(std::string_view(raw_buffer_).substr(1));
        return;
    }

    // 2. u-mode
    if (config_.schema == InputSchema::FullPinyin && raw_buffer_[0] == 'u') {
        all_candidates_ = extensions_.handle_u_mode(std::string_view(raw_buffer_).substr(1));
        if (all_candidates_.empty()) {
            all_candidates_.push_back(CandidateItem{raw_buffer_, raw_buffer_, "拆字模式(如 uhuohuohuo→焱)", "", 0.0, raw_buffer_.size(), CandidateSource::ExtensionU});
        }
        return;
    }

    // 2b. Mid-sentence segment-level locking edit mode (McBopomofo-style)
    if (segment_edit_mode_ && edit_seg_start_ < edit_seg_end_ && edit_seg_end_ <= raw_buffer_.size()) {
        std::string seg_raw = raw_buffer_.substr(edit_seg_start_, edit_seg_end_ - edit_seg_start_);
        SyllableDAG seg_dag = pinyin_.build_dag(seg_raw, config_);
        auto seg_cands = decoder_->decode(seg_raw, seg_dag, config_, "");
        for (auto& c : seg_cands) {
            c.consumed_chars = seg_raw.size();
            all_candidates_.push_back(std::move(c));
        }
        active_aux_hint_ = "句内锁词 [" + seg_raw + "] · 选词锁定后自动重算整句";
        return;
    }

    // 2c. Semicolon radical auxiliary code split (e.g. "li;m" -> pinyin="li", aux="m")
    std::string decode_raw = raw_buffer_;
    std::string aux_filter;
    bool has_aux_semi = false;
    bool is_dp_semi_schema = (config_.schema == InputSchema::DoublePinyinMicrosoft ||
                              config_.schema == InputSchema::DoublePinyinSogou);
    if (config_.aux_code_enabled && !is_dp_semi_schema) {
        size_t semi = raw_buffer_.find(';');
        if (semi != std::string::npos && semi > 0) {
            has_aux_semi = true;
            decode_raw = raw_buffer_.substr(0, semi);
            aux_filter = raw_buffer_.substr(semi + 1);
        }
    }

    // 3. Normal Pinyin / Double Pinyin decoding via SyllableDAG + Incremental LatticeDecoder
    SyllableDAG dag = pinyin_.build_dag(decode_raw, config_);

    // Helper: extract unbroken clause after the last sentence/clause punctuation, then reverse-match 4..1 char words
    auto extract_unbroken_tail_words = [&](std::string_view text, std::string& out_p1, std::string& out_p2) {
        if (text.empty()) return;
        auto chars = PinyinAnnotator::split_utf8_chars(text);
        if (chars.empty()) return;
        auto is_clause_break = [](const std::string& ch) -> bool {
            if (ch.size() == 1) {
                unsigned char c = static_cast<unsigned char>(ch[0]);
                return std::ispunct(c) || std::isspace(c);
            }
            static const char* kBreaks[] = {"，","。","！","？","；","：","、","（","）","「","」","“","”","《","》","…"};
            for (const char* b : kBreaks) if (ch == b) return true;
            return false;
        };
        size_t start = chars.size();
        while (start > 0 && !is_clause_break(chars[start - 1])) --start;
        if (start >= chars.size()) return;

        auto match_word_ending_at = [&](size_t end_idx) -> std::pair<std::string, size_t> {
            size_t max_w = std::min<size_t>(4, end_idx - start);
            for (size_t wlen = max_w; wlen >= 2; --wlen) {
                std::string cand;
                for (size_t k = end_idx - wlen; k < end_idx; ++k) cand += chars[k];
                if (lexicon_.has_word(cand)) return {cand, end_idx - wlen};
            }
            return {chars[end_idx - 1], end_idx - 1};
        };

        auto [w1, pos1] = match_word_ending_at(chars.size());
        out_p1 = std::move(w1);
        if (pos1 > start) {
            auto [w2, pos2] = match_word_ending_at(pos1);
            (void)pos2;
            out_p2 = std::move(w2);
        }
    };

    std::string prev_ctx;
    std::string prev2_ctx;
    if (!last_segment_word_.empty()) {
        prev_ctx = last_segment_word_;
        prev2_ctx = last_committed_word_;
    } else {
        // Prefer live surrounding_before_ from the host input box when available so existing text
        // before the caret always participates in context association; fall back to sentence_context_
        // for hosts that do not expose surrounding text.
        const std::string& active_clause = !surrounding_before_.empty() ? surrounding_before_ : sentence_context_;
        std::string tail_p1, tail_p2;
        extract_unbroken_tail_words(active_clause, tail_p1, tail_p2);
        if (!last_committed_word_.empty()) {
            // Prefer longer lexicon word at the tail of unbroken clause (e.g. "粉红"+"色" -> "粉红色")
            prev_ctx = (tail_p1.size() > last_committed_word_.size()) ? tail_p1 : last_committed_word_;
            prev2_ctx = !last_committed_prev2_word_.empty() ? last_committed_prev2_word_ : tail_p2;
        } else {
            prev_ctx = tail_p1;
            prev2_ctx = tail_p2;
        }
    }

    EngineConfig decode_cfg = config_;
    if (config_.context_adaptive_packs && active_context_.boost_english_mixed) {
        decode_cfg.english_mixed = true;
    }
    auto decoded = decoder_->decode(decode_raw, dag, decode_cfg, prev_ctx, locked_spans_, prev2_ctx);

    // Apply semicolon auxiliary code filter & boost (rime-wanxiang style zero-paging disambiguation)
    if (has_aux_semi) {
        if (!aux_filter.empty()) {
            std::vector<CandidateItem> matched;
            std::vector<CandidateItem> rest;
            for (auto& c : decoded) {
                c.consumed_chars = raw_buffer_.size();
                if (aux_code_.matches_aux(c.text, aux_filter)) {
                    if (c.comment.empty()) c.comment = "形:" + aux_filter;
                    matched.push_back(std::move(c));
                } else {
                    rest.push_back(std::move(c));
                }
            }
            decoded.clear();
            for (auto& c : matched) decoded.push_back(std::move(c));
            for (auto& c : rest) decoded.push_back(std::move(c));
            active_aux_hint_ = "辅助码 ;" + aux_filter + " (" + aux_code_.describe_code(aux_filter) + ")";
        } else {
            for (auto& c : decoded) c.consumed_chars = raw_buffer_.size();
            active_aux_hint_ = "输入偏旁首字母筛选（m木 s水 h火 t土 r人 k口 c草 y言）";
        }
    } else if (!locked_spans_.empty()) {
        active_aux_hint_ = "已锁定 " + std::to_string(locked_spans_.size()) + " 处词段 · 空格上屏 / Shift+←→ 继续调词";
    }

    // 4. Custom Snippets recall
    std::vector<SnippetItem> snips;
    user_db_.lookup_snippets(raw_buffer_, snips);
    for (const auto& s : snips) {
        std::string expanded = s.is_dynamic ? extensions_.expand_snippet_template(s.expansion) : s.expansion;
        if (s.is_dynamic && !clipboard_items_.empty()) {
            size_t pos = 0;
            while ((pos = expanded.find("$clipboard", pos)) != std::string::npos) {
                expanded.replace(pos, 10, clipboard_items_.front());
                pos += clipboard_items_.front().size();
            }
        }
        CandidateItem ci;
        ci.text = expanded;
        ci.commit_text = expanded;
        ci.comment = s.is_dynamic ? "动态短语" : "短语";
        ci.score = 50.0 + s.priority;
        ci.consumed_chars = raw_buffer_.size();
        ci.source = CandidateSource::Snippet;
        all_candidates_.push_back(std::move(ci));
    }

    for (auto& c : decoded) all_candidates_.push_back(std::move(c));

    // 4b. Ephemeral in-box document recurrence boost (boosts 2+ char words already appearing in current input box)
    if (!has_aux_semi && !session_doc_text_.empty() && !all_candidates_.empty()) {
        size_t full_begin = 0;
        while (full_begin < all_candidates_.size() &&
               all_candidates_[full_begin].source == CandidateSource::Snippet) {
            ++full_begin;
        }
        size_t full_end = full_begin;
        while (full_end < all_candidates_.size() &&
               all_candidates_[full_end].consumed_chars == raw_buffer_.size() &&
               all_candidates_[full_end].source != CandidateSource::Raw) {
            ++full_end;
        }
        bool boosted_any = false;
        for (size_t i = full_begin; i < full_end; ++i) {
            auto& c = all_candidates_[i];
            if (c.text.size() >= 6 &&
                c.source != CandidateSource::English &&
                session_doc_text_.find(c.text) != std::string::npos) {
                c.score += 1.45;
                boosted_any = true;
            }
        }
        if (boosted_any && full_end > full_begin + 1) {
            std::stable_sort(all_candidates_.begin() + static_cast<ptrdiff_t>(full_begin),
                             all_candidates_.begin() + static_cast<ptrdiff_t>(full_end),
                             [](const CandidateItem& a, const CandidateItem& b) { return a.score > b.score; });
        }
    }

    // 4c. Ephemeral in-box rare/mixed ASCII identifier recall (e.g. FlowIME, Antigravity, FastAPI)
    // Preserve custom Snippet priority and never let a context ASCII token hijack valid Chinese pinyin (e.g. NiHao vs 你好)!
    if (!has_aux_semi && !session_en_tokens_.empty() && raw_buffer_.size() >= 3) {
        bool pure_ascii_q = true;
        bool has_explicit_upper = false;
        std::string q_low;
        q_low.reserve(raw_buffer_.size());
        for (char ch : raw_buffer_) {
            unsigned char uc = static_cast<unsigned char>(ch);
            if (!std::isalnum(uc) && ch != '_') { pure_ascii_q = false; break; }
            if (std::isupper(uc)) has_explicit_upper = true;
            q_low.push_back(static_cast<char>(std::tolower(uc)));
        }
        // Check if query cleanly segments as full zero-penalty Mandarin pinyin (e.g. "nihao" = ni+hao)
        bool is_pure_pinyin = false;
        if (pure_ascii_q && dag.length > 0) {
            std::vector<uint8_t> reach(dag.length + 1, 0);
            reach[0] = 1;
            for (size_t p = 0; p < dag.length; ++p) {
                if (!reach[p]) continue;
                for (const auto& e : dag.edges_from[p]) {
                    if (!e.is_abbrev && e.penalty == 0.0 && !e.syllable.empty() && e.end <= dag.length) {
                        reach[e.end] = 1;
                    }
                }
            }
            is_pure_pinyin = (reach[dag.length] != 0);
        }
        const bool allow_en_recall = decode_cfg.english_mixed || has_explicit_upper || !is_pure_pinyin;
        if (pure_ascii_q && allow_en_recall) {
            size_t snip_end = 0;
            while (snip_end < all_candidates_.size() &&
                   all_candidates_[snip_end].source == CandidateSource::Snippet) {
                ++snip_end;
            }
            for (const auto& tok : session_en_tokens_) {
                if (tok.size() < q_low.size()) continue;
                bool match = true;
                for (size_t k = 0; k < q_low.size(); ++k) {
                    if (std::tolower(static_cast<unsigned char>(tok[k])) != q_low[k]) {
                        match = false;
                        break;
                    }
                }
                if (!match) continue;
                bool dup = false;
                for (const auto& existing : all_candidates_) {
                    if (existing.text == tok) { dup = true; break; }
                }
                if (dup) continue;
                CandidateItem ci;
                ci.text = tok;
                ci.commit_text = tok;
                ci.comment = "上文词";
                ci.score = 10.0;
                ci.consumed_chars = raw_buffer_.size();
                ci.source = CandidateSource::English;
                const bool exact_tok = (tok.size() == q_low.size());
                const bool promote_top = exact_tok && (has_explicit_upper || !is_pure_pinyin);
                size_t pos = promote_top ? snip_end : std::min<size_t>(all_candidates_.size(), snip_end + 2);
                all_candidates_.insert(all_candidates_.begin() + static_cast<ptrdiff_t>(pos), std::move(ci));
                break;
            }
        }
    }

    // Double Pinyin reverse-lookup full-pinyin hint when no higher-priority hint is active
    if (active_aux_hint_.empty() && config_.schema != InputSchema::FullPinyin && !all_candidates_.empty()) {
        const auto& top = all_candidates_[0];
        if (!top.pinyin_key.empty() && top.source != CandidateSource::English && top.source != CandidateSource::Raw) {
            active_aux_hint_ = "全拼: " + top.pinyin_key;
        }
    }

    // 5. Emoji semantic recall
    if (config_.emoji_suggestions && !has_aux_semi && !all_candidates_.empty()) {
        std::string top_py = all_candidates_[0].pinyin_key;
        if (!top_py.empty()) {
            auto emojis = extensions_.lookup_emoji(top_py);
            for (auto& em : emojis) {
                em.consumed_chars = raw_buffer_.size();
                size_t insert_pos = std::min<size_t>(all_candidates_.size(), 3);
                all_candidates_.insert(all_candidates_.begin() + static_cast<ptrdiff_t>(insert_pos), std::move(em));
            }
        }
    }

    // 6. Optional Simplified -> Traditional Chinese output conversion
    if (config_.traditional_chinese) {
        for (auto& c : all_candidates_) {
            if (c.source == CandidateSource::English ||
                c.source == CandidateSource::Raw ||
                c.source == CandidateSource::Clipboard ||
                c.source == CandidateSource::ExtensionV) {
                continue;
            }
            c.text = S2TConverter::to_traditional(c.text);
            c.commit_text = S2TConverter::to_traditional(c.commit_text);
        }
    }
}

void FlowEngine::populate_predictions(const std::string& prev_word) {
    all_candidates_.clear();
    page_index_ = 0;
    highlighted_in_page_ = 0;
    grid_expanded_ = false;
    prediction_mode_ = false;

    if (prev_word.empty() || !config_.next_word_prediction || !config_.chinese_mode) return;

    int64_t now_sec = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();

    std::unordered_set<std::string> seen;
    // 1. Personal Bigram predictions first (learns user's own habits!)
    std::vector<std::pair<std::string, double>> user_next;
    user_db_.predict_next_words(prev_word, 5, user_next, now_sec);
    for (const auto& [w, sc] : user_next) {
        if (seen.insert(w).second) {
            all_candidates_.push_back(CandidateItem{
                w, w, "", "", 10.0 + sc, 0, CandidateSource::Prediction
            });
        }
    }

    // 2. System FDICT003 850k Bigram predictions
    std::vector<std::pair<std::string, float>> sys_next;
    lexicon_.predict_next_words(prev_word, 10, sys_next);
    for (const auto& [w, lp] : sys_next) {
        if (seen.insert(w).second) {
            all_candidates_.push_back(CandidateItem{
                w, w, "", "", static_cast<double>(lp), 0, CandidateSource::Prediction
            });
            if (all_candidates_.size() >= 10) break;
        }
    }

    if (!all_candidates_.empty()) {
        if (config_.traditional_chinese) {
            for (auto& c : all_candidates_) {
                c.text = S2TConverter::to_traditional(c.text);
                c.commit_text = S2TConverter::to_traditional(c.commit_text);
            }
        }
        prediction_mode_ = true;
    }
}

EngineResponse FlowEngine::build_prediction_response(bool consumed) const {
    EngineResponse resp;
    resp.consumed = consumed;
    resp.composing = false;
    resp.prediction_mode = prediction_mode_ && !all_candidates_.empty();
    resp.chinese_mode = config_.chinese_mode;
    if (!resp.prediction_mode) return resp;

    const size_t psize = effective_page_size();
    CandidatePage page;
    page.total_candidates = all_candidates_.size();
    page.page_index = page_index_;
    page.expanded_grid = false;
    size_t start = page_index_ * psize;
    size_t end = std::min(all_candidates_.size(), start + psize);
    for (size_t i = start; i < end; ++i) page.items.push_back(all_candidates_[i]);
    page.highlighted_index = page.items.empty() ? 0 : std::min(highlighted_in_page_, page.items.size() - 1);
    page.has_prev_page = page_index_ > 0;
    page.has_next_page = end < all_candidates_.size();
    resp.candidates = std::move(page);
    resp.aux_hint = "联想预测 · 数字选词 / Tab 上屏";
    return resp;
}

EngineResponse FlowEngine::build_composing_response(bool consumed) const {
    EngineResponse resp;
    resp.consumed = consumed;
    resp.chinese_mode = config_.chinese_mode;
    resp.composing = !raw_buffer_.empty() || !committed_prefix_text_.empty();
    if (!resp.composing) return resp;

    PreeditState pre;
    pre.raw_text = raw_buffer_;
    if (config_.clipboard_enabled && raw_buffer_ == "jqb" && !clipboard_items_.empty()) {
        pre.display_text = raw_buffer_;
        resp.aux_hint = "剪贴板历史 · 按数字粘贴";
        pre.caret_pos = pre.display_text.size();
    } else if (config_.schema == InputSchema::FullPinyin && !raw_buffer_.empty() && raw_buffer_[0] == 'v') {
        pre.display_text = committed_prefix_text_ + raw_buffer_;
        resp.aux_hint = "V模式 · 计算器/大写数字";
        pre.caret_pos = committed_prefix_text_.size() + raw_caret_pos_;
    } else if (config_.schema == InputSchema::FullPinyin && !raw_buffer_.empty() && raw_buffer_[0] == 'u') {
        pre.display_text = committed_prefix_text_ + raw_buffer_;
        resp.aux_hint = "U模式 · 拆字查读音";
        pre.caret_pos = committed_prefix_text_.size() + raw_caret_pos_;
    } else {
        std::string seg_source = raw_buffer_;
        std::string aux_suffix;
        bool is_dp_semi_schema = (config_.schema == InputSchema::DoublePinyinMicrosoft ||
                                  config_.schema == InputSchema::DoublePinyinSogou);
        if (config_.aux_code_enabled && !is_dp_semi_schema) {
            size_t semi = raw_buffer_.find(';');
            if (semi != std::string::npos && semi > 0) {
                seg_source = raw_buffer_.substr(0, semi);
                aux_suffix = raw_buffer_.substr(semi);
            }
        }
        SyllableDAG dag = pinyin_.build_dag(seg_source, config_);
        std::string seg = pinyin_.format_preedit(seg_source, dag) + aux_suffix;
        // Highlight active segment when in mid-sentence locking mode
        if (segment_edit_mode_ && edit_seg_start_ < edit_seg_end_ && edit_seg_end_ <= seg_source.size()) {
            std::string before = seg_source.substr(0, edit_seg_start_);
            std::string active = seg_source.substr(edit_seg_start_, edit_seg_end_ - edit_seg_start_);
            std::string after = seg_source.substr(edit_seg_end_);
            seg = before + "[" + active + "]" + after;
        }
        // Compute visual caret offset in segmented display string when editing mid-buffer
        size_t visual_caret = seg.size();
        if (!segment_edit_mode_ && raw_caret_pos_ < raw_buffer_.size()) {
            size_t raw_seen = 0;
            visual_caret = 0;
            for (size_t i = 0; i < seg.size(); ++i) {
                if (raw_seen == raw_caret_pos_) { visual_caret = i; break; }
                if (seg[i] != '\'') ++raw_seen;
                visual_caret = i + 1;
            }
            seg.insert(visual_caret, "|");
        }
        pre.display_text = committed_prefix_text_.empty() ? seg : (committed_prefix_text_ + " " + seg);
        pre.caret_pos = committed_prefix_text_.empty() ? visual_caret : (committed_prefix_text_.size() + 1 + visual_caret);
        if (!active_aux_hint_.empty()) {
            resp.aux_hint = active_aux_hint_;
        }
    }
    resp.preedit = std::move(pre);

    const size_t psize = effective_page_size();
    CandidatePage page;
    page.total_candidates = all_candidates_.size();
    page.page_index = page_index_;
    page.expanded_grid = grid_expanded_;
    size_t start = page_index_ * psize;
    size_t end = std::min(all_candidates_.size(), start + psize);
    for (size_t i = start; i < end; ++i) page.items.push_back(all_candidates_[i]);
    page.highlighted_index = page.items.empty() ? 0 : std::min(highlighted_in_page_, page.items.size() - 1);
    page.has_prev_page = page_index_ > 0;
    page.has_next_page = end < all_candidates_.size();
    resp.candidates = std::move(page);
    return resp;
}

EngineResponse FlowEngine::finalize_commit(
    const std::string& text,
    const std::string& learn_pinyin,
    const std::string& learn_word,
    bool apply_spacing,
    bool typo_rescued,
    char punctuation
) {
    std::string final_text = text;
    if (apply_spacing && config_.auto_space) {
        final_text = extensions_.apply_auto_space(surrounding_before_, final_text);
    }

    bool next_double = double_quote_open_;
    bool next_single = single_quote_open_;
    if (punctuation) {
        auto mapped = config_.chinese_punctuation
            ? extensions_.map_punctuation(punctuation, surrounding_before_ + final_text,
                  config_.smart_punctuation, config_.auto_pair_quotes, next_double, next_single)
            : std::nullopt;
        final_text += mapped.value_or(std::string(1, punctuation));
    }
    if (host_edit_ && !host_edit_(final_text, false)) {
        return prediction_mode_ ? build_prediction_response(false) : build_composing_response(false);
    }
    double_quote_open_ = next_double;
    single_quote_open_ = next_single;

    bool auto_phrase_created = false;
    if (!learn_pinyin.empty() && !learn_word.empty()) {
        uint32_t word_chars = count_utf8_chars(learn_word);
        if (word_chars >= 1 && word_chars <= 8) {
            user_db_.record_commit(learn_pinyin, learn_word);
        }
        // Train cross-commit personal bigram + dynamic auto-phrase creation (v0.4.0)
        if (!last_committed_word_.empty()) {
            double bg_freq = user_db_.record_bigram(last_committed_word_, learn_word);
            auto is_particle = [](std::string_view w) -> bool {
                return w == "的" || w == "了" || w == "吗" || w == "呢" || w == "吧" ||
                       w == "啊" || w == "呀" || w == "哦" || w == "嗯" || w == "个";
            };
            bool both_single = (count_utf8_chars(last_committed_word_) == 1 && count_utf8_chars(learn_word) == 1);
            double min_bg_freq = both_single ? 4.0 : 2.0;
            if (bg_freq >= min_bg_freq && !last_committed_pinyin_.empty() &&
                !is_particle(last_committed_word_) && !is_particle(learn_word)) {
                std::string combo_word = last_committed_word_ + learn_word;
                uint32_t combo_chars = count_utf8_chars(combo_word);
                bool pure_cjk = ExtensionEngine::is_cjk_codepoint(ExtensionEngine::first_utf8_codepoint(last_committed_word_)) &&
                                ExtensionEngine::is_cjk_codepoint(ExtensionEngine::last_utf8_codepoint(last_committed_word_)) &&
                                ExtensionEngine::is_cjk_codepoint(ExtensionEngine::first_utf8_codepoint(learn_word)) &&
                                ExtensionEngine::is_cjk_codepoint(ExtensionEngine::last_utf8_codepoint(learn_word));
                if (pure_cjk && combo_chars >= 2 && combo_chars <= 8) {
                    std::string combo_py = last_committed_pinyin_ + " " + learn_pinyin;
                    // Promote repeated consecutive pair into a learned phrase (single increment, no double-counting)
                    user_db_.record_commit(combo_py, combo_word);
                    auto_phrase_created = true;
                }
            }
            // 3-step sliding auto-phrase creation (e.g. typing 峰 -> 压 -> 差 separately twice automatically learns 峰压差!)
            if (!last_committed_prev2_word_.empty() && !last_committed_prev2_pinyin_.empty() && !last_committed_pinyin_.empty() &&
                !is_particle(last_committed_prev2_word_) && !is_particle(last_committed_word_) && !is_particle(learn_word)) {
                std::string tri_word = last_committed_prev2_word_ + last_committed_word_ + learn_word;
                uint32_t tri_chars = count_utf8_chars(tri_word);
                bool tri_cjk = ExtensionEngine::is_cjk_codepoint(ExtensionEngine::first_utf8_codepoint(last_committed_prev2_word_)) &&
                               ExtensionEngine::is_cjk_codepoint(ExtensionEngine::last_utf8_codepoint(last_committed_prev2_word_)) &&
                               ExtensionEngine::is_cjk_codepoint(ExtensionEngine::first_utf8_codepoint(last_committed_word_)) &&
                               ExtensionEngine::is_cjk_codepoint(ExtensionEngine::last_utf8_codepoint(learn_word));
                if (tri_cjk && tri_chars >= 3 && tri_chars <= 6) {
                    if (trigram_phrase_counts_.size() > 256) trigram_phrase_counts_.clear();
                    uint8_t cnt = ++trigram_phrase_counts_[tri_word];
                    if (cnt >= 2) {
                        std::string tri_py = last_committed_prev2_pinyin_ + " " + last_committed_pinyin_ + " " + learn_pinyin;
                        user_db_.record_commit(tri_py, tri_word);
                        auto_phrase_created = true;
                    }
                }
            }
        }
        last_committed_prev2_word_ = last_committed_word_;
        last_committed_prev2_pinyin_ = last_committed_pinyin_;
        last_committed_word_ = learn_word;
        last_committed_pinyin_ = learn_pinyin;
        if (decoder_) decoder_->invalidate_cache();
    } else if (!text.empty()) {
        last_committed_prev2_word_ = last_committed_word_;
        last_committed_prev2_pinyin_ = last_committed_pinyin_;
        last_committed_word_ = text;
        last_committed_pinyin_.clear();
    }

    // Record privacy-preserving aggregate local stats (char count only, zero raw text)
    uint32_t committed_chars = count_utf8_chars(final_text);
    if (committed_chars > 0) {
        user_db_.record_typing_stat(committed_chars, auto_phrase_created, typo_rescued);
    }

    // Save undo snapshot (within 6s user can undo commit back to composing buffer)
    last_commit_text_ = final_text;
    last_commit_char_count_ = count_utf8_chars(final_text);
    last_raw_buffer_ = raw_buffer_;
    last_commit_ts_ms_ = now_epoch_ms();

    surrounding_before_ += final_text;
    if (surrounding_before_.size() > 128) {
        size_t start = surrounding_before_.size() - 128;
        while (start < surrounding_before_.size() &&
               (static_cast<unsigned char>(surrounding_before_[start]) & 0xC0) == 0x80) {
            ++start;
        }
        surrounding_before_.erase(0, start);
    }
    update_session_doc_memory(final_text, false);
    // Accumulate unbroken clause context (up to 16 chars) until punctuation / app switch
    sentence_context_ += final_text;
    {
        auto sc_chars = PinyinAnnotator::split_utf8_chars(sentence_context_);
        if (sc_chars.size() > 16) {
            std::string trimmed_sc;
            for (size_t i = sc_chars.size() - 16; i < sc_chars.size(); ++i) trimmed_sc += sc_chars[i];
            sentence_context_ = std::move(trimmed_sc);
        }
    }

    std::string pred_anchor = last_committed_word_;
    clear_session();
    update_active_context();

    EngineResponse resp;
    resp.consumed = true;
    resp.composing = false;
    resp.chinese_mode = config_.chinese_mode;
    resp.commit_text = final_text;

    // v3.0 Post-commit Next-Word Prediction (reuses 850k Bigram + personal Bigrams)
    if (!punctuation && apply_spacing && config_.next_word_prediction && config_.chinese_mode && !pred_anchor.empty()) {
        // Only trigger predictions after Chinese words
        uint32_t last_cp = ExtensionEngine::last_utf8_codepoint(pred_anchor);
        if (ExtensionEngine::is_cjk_codepoint(last_cp)) {
            populate_predictions(pred_anchor);
            if (prediction_mode_ && !all_candidates_.empty()) {
                auto pred_resp = build_prediction_response(true);
                resp.prediction_mode = true;
                resp.candidates = std::move(pred_resp.candidates);
                resp.aux_hint = std::move(pred_resp.aux_hint);
            }
        }
    }
    return resp;
}

bool FlowEngine::can_undo() const {
    return raw_buffer_.empty() && committed_prefix_text_.empty() && last_commit_char_count_ != 0 &&
        !last_raw_buffer_.empty() && now_epoch_ms() - last_commit_ts_ms_ <= 6000;
}

EngineResponse FlowEngine::handle_undo_commit() {
    if (!can_undo()) {
        EngineResponse r;
        r.consumed = false;
        r.chinese_mode = config_.chinese_mode;
        return r;
    }

    if (host_edit_ && !host_edit_(last_commit_text_, true)) return build_composing_response(false);
    uint32_t del_count = last_commit_char_count_;
    std::string restore_raw = last_raw_buffer_;
    last_commit_char_count_ = 0;
    last_raw_buffer_.clear();
    last_commit_text_.clear();

    raw_buffer_ = std::move(restore_raw);
    raw_caret_pos_ = raw_buffer_.size();
    recompute_candidates();

    EngineResponse resp = build_composing_response(true);
    resp.delete_backward = del_count;
    resp.aux_hint = "已撤销上屏";
    return resp;
}

EngineResponse FlowEngine::select_candidate(size_t index_in_page) {
    return select_candidate_impl(index_in_page, 0);
}

EngineResponse FlowEngine::select_candidate_impl(size_t index_in_page, char punctuation) {
    const size_t psize = effective_page_size();
    size_t global_idx = page_index_ * psize + index_in_page;
    if (index_in_page >= psize || global_idx >= all_candidates_.size()) {
        return build_composing_response(true);
    }

    const CandidateItem chosen = all_candidates_[global_idx];

    // v3.0 Prediction mode commit: commit predicted word & chain into next prediction!
    if (prediction_mode_) {
        const auto previous = last_committed_word_;
        auto response = finalize_commit(chosen.commit_text, "", "", true);
        if (response.commit_text && !previous.empty()) user_db_.record_bigram(previous, chosen.commit_text);
        return response;
    }

    // v3.0 Mid-sentence segment lock commit: lock [edit_seg_start_, edit_seg_end_) and re-decode full sentence!
    if (segment_edit_mode_) {
        locked_spans_.erase(
            std::remove_if(locked_spans_.begin(), locked_spans_.end(), [&](const LockedSpan& ls) {
                return ls.start < edit_seg_end_ && ls.end > edit_seg_start_;
            }),
            locked_spans_.end()
        );
        locked_spans_.push_back(LockedSpan{
            edit_seg_start_, edit_seg_end_, chosen.commit_text, chosen.pinyin_key
        });
        segment_edit_mode_ = false;
        recompute_candidates();
        return build_composing_response(true);
    }

    size_t consumed = chosen.consumed_chars == 0 ? raw_buffer_.size() : std::min(chosen.consumed_chars, raw_buffer_.size());
    if (punctuation && consumed < raw_buffer_.size()) return commit_raw_impl(punctuation);

    std::string next_prefix_text = committed_prefix_text_ + chosen.commit_text;
    std::string next_prefix_py = committed_prefix_pinyin_;
    if (!chosen.pinyin_key.empty()) {
        if (!next_prefix_py.empty()) next_prefix_py.push_back(' ');
        next_prefix_py += chosen.pinyin_key;
    }

    bool learnable = (chosen.source != CandidateSource::Snippet &&
                      chosen.source != CandidateSource::Emoji &&
                      chosen.source != CandidateSource::ExtensionV &&
                      chosen.source != CandidateSource::ExtensionU &&
                      chosen.source != CandidateSource::English &&
                      chosen.source != CandidateSource::Clipboard &&
                      chosen.source != CandidateSource::Raw);

    if (!host_edit_ && learnable && !chosen.pinyin_key.empty()) {
        user_db_.record_commit(chosen.pinyin_key, chosen.commit_text);
        if (!last_segment_word_.empty()) {
            user_db_.record_bigram(last_segment_word_, chosen.commit_text);
        }
    }

    if (consumed >= raw_buffer_.size()) {
        bool apply_space = (chosen.source != CandidateSource::Clipboard && chosen.source != CandidateSource::Raw);
        return finalize_commit(
            next_prefix_text,
            learnable ? next_prefix_py : "",
            learnable ? next_prefix_text : "",
            apply_space,
            chosen.typo_corrected,
            punctuation
        );
    }

    committed_prefix_text_ = std::move(next_prefix_text);
    committed_prefix_pinyin_ = std::move(next_prefix_py);
    last_segment_word_ = chosen.commit_text;
    raw_buffer_.erase(0, consumed);
    while (!raw_buffer_.empty() && raw_buffer_[0] == '\'') raw_buffer_.erase(0, 1);
    raw_caret_pos_ = raw_buffer_.size();

    recompute_candidates();
    return build_composing_response(true);
}

EngineResponse FlowEngine::handle_bracket_select(bool select_first_char) {
    const size_t psize = effective_page_size();
    size_t global_idx = page_index_ * psize + highlighted_in_page_;
    if (global_idx >= all_candidates_.size()) return build_composing_response(true);
    const std::string& word = all_candidates_[global_idx].commit_text;
    std::string picked = select_first_char ? first_utf8_char(word) : last_utf8_char(word);
    if (picked.empty()) return build_composing_response(true);
    return finalize_commit(committed_prefix_text_ + picked, "", "", true);
}

EngineResponse FlowEngine::page_delta(int32_t delta) {
    if (all_candidates_.empty()) {
        return prediction_mode_ ? build_prediction_response(true) : build_composing_response(true);
    }
    const size_t psize = effective_page_size();
    size_t total_pages = (all_candidates_.size() + psize - 1) / psize;
    int64_t next_p = static_cast<int64_t>(page_index_) + delta;
    if (next_p < 0) next_p = 0;
    if (next_p >= static_cast<int64_t>(total_pages)) next_p = static_cast<int64_t>(total_pages - 1);
    page_index_ = static_cast<size_t>(next_p);
    highlighted_in_page_ = 0;
    return prediction_mode_ ? build_prediction_response(true) : build_composing_response(true);
}

EngineResponse FlowEngine::handle_segment_step(int delta) {
    if (raw_buffer_.empty()) return build_composing_response(true);
    SyllableDAG dag = pinyin_.build_dag(raw_buffer_, config_);
    if (dag.best_segments.size() < 2) return build_composing_response(true);

    if (!segment_edit_mode_) {
        segment_edit_mode_ = true;
        edit_seg_index_ = (delta < 0) ? (dag.best_segments.size() - 1) : 0;
    } else {
        int64_t next_idx = static_cast<int64_t>(edit_seg_index_) + delta;
        if (next_idx < 0) next_idx = static_cast<int64_t>(dag.best_segments.size()) - 1;
        if (next_idx >= static_cast<int64_t>(dag.best_segments.size())) next_idx = 0;
        edit_seg_index_ = static_cast<size_t>(next_idx);
    }
    edit_seg_start_ = dag.best_segments[edit_seg_index_].first;
    edit_seg_end_ = dag.best_segments[edit_seg_index_].second;
    recompute_candidates();
    return build_composing_response(true);
}

EngineResponse FlowEngine::toggle_expand_grid() {
    if (raw_buffer_.empty() && committed_prefix_text_.empty()) {
        return build_composing_response(false);
    }
    grid_expanded_ = !grid_expanded_;
    page_index_ = 0;
    highlighted_in_page_ = 0;
    return build_composing_response(true);
}

EngineResponse FlowEngine::commit_raw() {
    return commit_raw_impl(0);
}

EngineResponse FlowEngine::commit_raw_impl(char punctuation) {
    if (raw_buffer_.empty() && committed_prefix_text_.empty()) {
        EngineResponse r;
        r.consumed = false;
        r.chinese_mode = config_.chinese_mode;
        return r;
    }
    return finalize_commit(committed_prefix_text_ + raw_buffer_, "", "", false, false, punctuation);
}

void FlowEngine::reset_host_context() {
    clear_session();
    surrounding_before_.clear();
    sentence_context_.clear();
    session_doc_text_.clear();
    session_en_tokens_.clear();
    last_committed_word_.clear();
    last_committed_pinyin_.clear();
    last_committed_prev2_word_.clear();
    last_committed_prev2_pinyin_.clear();
    last_commit_text_.clear();
    last_raw_buffer_.clear();
    last_commit_char_count_ = 0;
    double_quote_open_ = false;
    single_quote_open_ = false;
    if (decoder_) decoder_->invalidate_cache();
}

EngineResponse FlowEngine::reset() {
    clear_session();
    EngineResponse r;
    r.consumed = false;
    r.composing = false;
    r.chinese_mode = config_.chinese_mode;
    return r;
}

EngineResponse FlowEngine::handle_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::ShiftToggle) {
        EngineResponse resp;
        if (!raw_buffer_.empty() || !committed_prefix_text_.empty()) {
            resp = commit_raw();
            if (!resp.commit_text) return resp;
        }
        set_chinese_mode(!config_.chinese_mode, true);
        resp.consumed = true;
        resp.chinese_mode = config_.chinese_mode;
        resp.mode_badge = config_.chinese_mode ? "中" : "EN";
        return resp;
    }

    if (ev.code == KeyCode::TogglePunctuation) {
        config_.chinese_punctuation = !config_.chinese_punctuation;
        save_config_file();
        EngineResponse resp = (!raw_buffer_.empty() || !committed_prefix_text_.empty())
                                  ? build_composing_response(true)
                                  : EngineResponse{};
        resp.consumed = true;
        resp.chinese_mode = config_.chinese_mode;
        resp.mode_badge = config_.chinese_punctuation ? "中标" : "英标";
        return resp;
    }

    if (ev.code == KeyCode::ToggleTraditional) {
        config_.traditional_chinese = !config_.traditional_chinese;
        save_config_file();
        if (!raw_buffer_.empty()) recompute_candidates();
        EngineResponse resp = (!raw_buffer_.empty() || !committed_prefix_text_.empty())
                                  ? build_composing_response(true)
                                  : EngineResponse{};
        resp.consumed = true;
        resp.chinese_mode = config_.chinese_mode;
        resp.mode_badge = config_.traditional_chinese ? "繁" : "简";
        return resp;
    }

    const bool composing = !raw_buffer_.empty() || !committed_prefix_text_.empty();

    // v3.0 Post-commit Next-Word Prediction mode handling (lightweight, non-intrusive)
    if (prediction_mode_ && !composing) {
        if (ev.code == KeyCode::Char && ev.text.size() == 1) {
            char ch = ev.text[0];
            if (ch >= '1' && ch <= '9') {
                size_t idx = static_cast<size_t>(ch - '1');
                if (idx < effective_page_size() && (page_index_ * effective_page_size() + idx) < all_candidates_.size()) {
                    return select_candidate(idx);
                }
            }
            if (ch == '-' || ch == '=') {
                return page_delta(ch == '-' ? -1 : 1);
            }
        }
        if (ev.code == KeyCode::Tab && !all_candidates_.empty()) {
            return select_candidate(highlighted_in_page_);
        }
        if (ev.code == KeyCode::Left) {
            if (highlighted_in_page_ > 0) --highlighted_in_page_;
            else if (page_index_ > 0) { --page_index_; highlighted_in_page_ = effective_page_size() - 1; }
            return build_prediction_response(true);
        }
        if (ev.code == KeyCode::Right) {
            const size_t psize = effective_page_size();
            const size_t start = page_index_ * psize;
            const size_t in_page = std::min<size_t>(psize, all_candidates_.size() > start ? all_candidates_.size() - start : 0);
            if (highlighted_in_page_ + 1 < in_page) ++highlighted_in_page_;
            else if (start + psize < all_candidates_.size()) { ++page_index_; highlighted_in_page_ = 0; }
            return build_prediction_response(true);
        }
        if (ev.code == KeyCode::PageUp) return page_delta(-1);
        if (ev.code == KeyCode::PageDown) return page_delta(1);
        if (ev.code == KeyCode::Escape) {
            clear_session();
            EngineResponse r;
            r.consumed = true;
            r.composing = false;
            r.prediction_mode = false;
            r.chinese_mode = config_.chinese_mode;
            return r;
        }
        // Any other key (letters, Space, Enter, Backspace, punctuation) dismisses prediction panel and proceeds normally!
        prediction_mode_ = false;
        all_candidates_.clear();
    }

    // Undo commit (when not currently composing)
    if (ev.code == KeyCode::UndoCommit && !composing) {
        return handle_undo_commit();
    }

    if (ev.code == KeyCode::ToggleExpandGrid && composing) {
        return toggle_expand_grid();
    }

    if ((ev.modifiers & MOD_META) != 0) {
        EngineResponse r;
        r.consumed = false;
        r.chinese_mode = config_.chinese_mode;
        return r;
    }

    if (!config_.chinese_mode && !composing) {
        if (ev.code == KeyCode::Char && !ev.text.empty()) {
            surrounding_before_ += ev.text;
            if (surrounding_before_.size() > 64) {
                surrounding_before_ = surrounding_before_.substr(surrounding_before_.size() - 64);
            }
        }
        EngineResponse r;
        r.consumed = false;
        r.chinese_mode = false;
        return r;
    }

    // Active composing controls
    if (composing) {
        if ((ev.code == KeyCode::Backspace || ev.code == KeyCode::Delete) &&
            ((ev.modifiers & MOD_CTRL) != 0 || (ev.modifiers & MOD_ALT) != 0)) {
            delete_candidate(highlighted_in_page_);
            return build_composing_response(true);
        }

        // In-preedit caret movement (Option+Left/Right or CaretLeft/CaretRight or Home/End)
        if (ev.code == KeyCode::SegmentLeft || (ev.code == KeyCode::Left && (ev.modifiers & MOD_SHIFT) != 0)) {
            return handle_segment_step(-1);
        }
        if (ev.code == KeyCode::SegmentRight || (ev.code == KeyCode::Right && (ev.modifiers & MOD_SHIFT) != 0)) {
            return handle_segment_step(1);
        }
        if (ev.code == KeyCode::CaretLeft || (ev.code == KeyCode::Left && (ev.modifiers & MOD_ALT) != 0)) {
            segment_edit_mode_ = false;
            if (raw_caret_pos_ > 0) --raw_caret_pos_;
            return build_composing_response(true);
        }
        if (ev.code == KeyCode::CaretRight || (ev.code == KeyCode::Right && (ev.modifiers & MOD_ALT) != 0)) {
            segment_edit_mode_ = false;
            if (raw_caret_pos_ < raw_buffer_.size()) ++raw_caret_pos_;
            return build_composing_response(true);
        }
        if (ev.code == KeyCode::Home) {
            raw_caret_pos_ = 0;
            return build_composing_response(true);
        }
        if (ev.code == KeyCode::End) {
            raw_caret_pos_ = raw_buffer_.size();
            return build_composing_response(true);
        }

        // Option+Down toggles 5x5 multi-row candidate grid
        if (ev.code == KeyCode::Down && (ev.modifiers & MOD_ALT) != 0) {
            return toggle_expand_grid();
        }

        const size_t psize = effective_page_size();
        const size_t start = page_index_ * psize;
        const size_t in_page = std::min<size_t>(psize, all_candidates_.size() > start ? all_candidates_.size() - start : 0);

        switch (ev.code) {
            case KeyCode::Backspace:
                if (raw_caret_pos_ > 0 && raw_caret_pos_ <= raw_buffer_.size()) {
                    raw_buffer_.erase(raw_caret_pos_ - 1, 1);
                    --raw_caret_pos_;
                    if (raw_buffer_.empty() && committed_prefix_text_.empty()) {
                        clear_session();
                        EngineResponse r;
                        r.consumed = true;
                        r.composing = false;
                        r.chinese_mode = config_.chinese_mode;
                        return r;
                    }
                    recompute_candidates();
                    return build_composing_response(true);
                } else if (!committed_prefix_text_.empty()) {
                    committed_prefix_text_.clear();
                    committed_prefix_pinyin_.clear();
                    last_segment_word_.clear();
                    if (raw_buffer_.empty()) {
                        clear_session();
                        EngineResponse r;
                        r.consumed = true;
                        r.composing = false;
                        r.chinese_mode = config_.chinese_mode;
                        return r;
                    }
                    recompute_candidates();
                    return build_composing_response(true);
                }
                break;

            case KeyCode::Delete:
                if (raw_caret_pos_ < raw_buffer_.size()) {
                    raw_buffer_.erase(raw_caret_pos_, 1);
                    if (raw_buffer_.empty() && committed_prefix_text_.empty()) {
                        clear_session();
                        EngineResponse r;
                        r.consumed = true;
                        r.composing = false;
                        r.chinese_mode = config_.chinese_mode;
                        return r;
                    }
                    recompute_candidates();
                    return build_composing_response(true);
                }
                break;

            case KeyCode::Escape:
                clear_session();
                {
                    EngineResponse r;
                    r.consumed = true;
                    r.composing = false;
                    r.chinese_mode = config_.chinese_mode;
                    return r;
                }

            case KeyCode::Enter:
                return commit_raw();

            case KeyCode::Space:
                if (!all_candidates_.empty()) return select_candidate(highlighted_in_page_);
                return commit_raw();

            case KeyCode::Left:
                if (!grid_expanded_ && (raw_caret_pos_ < raw_buffer_.size() || (highlighted_in_page_ == 0 && page_index_ == 0))) {
                    // Move caret left inside the pinyin preedit so the user can insert missed letters!
                    segment_edit_mode_ = false;
                    if (raw_caret_pos_ > 0) --raw_caret_pos_;
                } else if (highlighted_in_page_ > 0) {
                    --highlighted_in_page_;
                } else if (page_index_ > 0) {
                    --page_index_;
                    highlighted_in_page_ = psize - 1;
                }
                return build_composing_response(true);

            case KeyCode::Up:
                if (grid_expanded_) {
                    if (highlighted_in_page_ >= 5) highlighted_in_page_ -= 5;
                    else if (page_index_ > 0) { --page_index_; highlighted_in_page_ = psize - 1; }
                } else {
                    if (highlighted_in_page_ > 0) --highlighted_in_page_;
                    else if (page_index_ > 0) { --page_index_; highlighted_in_page_ = psize - 1; }
                }
                return build_composing_response(true);

            case KeyCode::Right:
                if (!grid_expanded_ && raw_caret_pos_ < raw_buffer_.size()) {
                    // Continue moving caret right inside the pinyin preedit while editing mid-word!
                    segment_edit_mode_ = false;
                    ++raw_caret_pos_;
                    return build_composing_response(true);
                }
                [[fallthrough]];
            case KeyCode::Tab:
                if (highlighted_in_page_ + 1 < in_page) ++highlighted_in_page_;
                else if (start + psize < all_candidates_.size()) { ++page_index_; highlighted_in_page_ = 0; }
                return build_composing_response(true);

            case KeyCode::Down:
                if (grid_expanded_) {
                    if (highlighted_in_page_ + 5 < in_page) highlighted_in_page_ += 5;
                    else if (start + psize < all_candidates_.size()) { ++page_index_; highlighted_in_page_ = 0; }
                } else {
                    if (highlighted_in_page_ + 1 < in_page) ++highlighted_in_page_;
                    else if (start + psize < all_candidates_.size()) { ++page_index_; highlighted_in_page_ = 0; }
                }
                return build_composing_response(true);

            case KeyCode::PageUp:
                return page_delta(-1);

            case KeyCode::PageDown:
                return page_delta(1);

            default:
                break;
        }
    }

    // Printable character handling
    if (ev.code == KeyCode::Char && ev.text.size() == 1) {
        char ch = ev.text[0];

        // Tech / URL / Email direct passthrough handling (e.g. https://github.com, user@gmail.com, www.apple.com)
        bool in_tech_mode = composing && (is_tech_passthrough_buffer(raw_buffer_) || would_enter_tech_passthrough(raw_buffer_, ch));
        if (in_tech_mode && ch > 0x20 && ch < 0x7F) {
            if (raw_caret_pos_ > raw_buffer_.size()) raw_caret_pos_ = raw_buffer_.size();
            raw_buffer_.insert(raw_caret_pos_, 1, ch);
            ++raw_caret_pos_;
            recompute_candidates();
            return build_composing_response(true);
        }

        bool in_v_mode = composing && config_.schema == InputSchema::FullPinyin && !raw_buffer_.empty() && raw_buffer_[0] == 'v';
        if (in_v_mode) {
            if (std::isalnum(static_cast<unsigned char>(ch)) ||
                ch == '+' || ch == '-' || ch == '*' || ch == '/' ||
                ch == '(' || ch == ')' || ch == '.' || ch == '^' || ch == '%') {
                raw_buffer_.insert(raw_caret_pos_, 1, ch);
                ++raw_caret_pos_;
                recompute_candidates();
                return build_composing_response(true);
            }
        }

        if (composing && ch >= '1' && ch <= '9') {
            size_t idx = static_cast<size_t>(ch - '1');
            if (idx < effective_page_size()) return select_candidate(idx);
        }

        if (composing && (ch == '-' || ch == '=')) {
            return page_delta(ch == '-' ? -1 : 1);
        }

        if (composing && config_.comma_period_paging && (ch == ',' || ch == '.')) {
            return page_delta(ch == ',' ? -1 : 1);
        }

        if (composing && config_.bracket_select && (ch == '[' || ch == ']')) {
            return handle_bracket_select(ch == '[');
        }

        bool is_dp_semi = (ch == ';' && (config_.schema == InputSchema::DoublePinyinMicrosoft || config_.schema == InputSchema::DoublePinyinSogou));
        bool is_aux_semi = (ch == ';' && composing && config_.aux_code_enabled && !is_dp_semi &&
                            !raw_buffer_.empty() && raw_buffer_.find(';') == std::string::npos);
        if (std::isalpha(static_cast<unsigned char>(ch)) || (composing && ch == '\'') || (composing && is_dp_semi) || is_aux_semi) {
            segment_edit_mode_ = false;
            if (raw_caret_pos_ > raw_buffer_.size()) raw_caret_pos_ = raw_buffer_.size();
            raw_buffer_.insert(raw_caret_pos_, 1, ch);
            ++raw_caret_pos_;
            // Drop any locked spans overlapping or after the edited caret position
            if (!locked_spans_.empty()) {
                locked_spans_.erase(
                    std::remove_if(locked_spans_.begin(), locked_spans_.end(), [&](const LockedSpan& ls) {
                        return ls.end >= raw_caret_pos_;
                    }),
                    locked_spans_.end()
                );
            }
            recompute_candidates();
            return build_composing_response(true);
        }

        if (composing && std::ispunct(static_cast<unsigned char>(ch))) {
            if (!all_candidates_.empty() && !segment_edit_mode_) {
                return select_candidate_impl(highlighted_in_page_, ch);
            }
            return commit_raw_impl(ch);
        }

        if (!composing && std::ispunct(static_cast<unsigned char>(ch))) {
            if (!config_.chinese_punctuation) {
                surrounding_before_.push_back(ch);
                sentence_context_.clear();
                last_committed_prev2_word_.clear();
                last_committed_word_.clear();
                last_committed_pinyin_.clear();
                EngineResponse r;
                r.consumed = false;
                r.chinese_mode = config_.chinese_mode;
                return r;
            }
            const bool old_double = double_quote_open_;
            const bool old_single = single_quote_open_;
            auto mapped = extensions_.map_punctuation(
                ch, surrounding_before_, config_.smart_punctuation, config_.auto_pair_quotes,
                double_quote_open_, single_quote_open_
            );
            if (mapped.has_value()) {
                if (host_edit_ && !host_edit_(*mapped, false)) {
                    double_quote_open_ = old_double;
                    single_quote_open_ = old_single;
                    return build_composing_response(false);
                }
                surrounding_before_ += *mapped;
                sentence_context_.clear();
                last_committed_prev2_word_.clear();
                last_committed_word_.clear();
                last_committed_pinyin_.clear();
                EngineResponse resp;
                resp.consumed = true;
                resp.composing = false;
                resp.chinese_mode = config_.chinese_mode;
                resp.commit_text = *mapped;
                return resp;
            }
        }
    }

    EngineResponse r;
    r.consumed = false;
    r.chinese_mode = config_.chinese_mode;
    return r;
}

// ---------- Lexicon, Personal Dict, Snippets, Sync ----------

ImportResult FlowEngine::import_lexicon(const std::string& source_path, const std::string& pack_name, bool as_pack) {
    ImportResult res;
    std::vector<std::shared_ptr<BinaryDictionary>> dicts;
    auto sys_dict = std::make_shared<BinaryDictionary>();
    if (!sys_dict->load(data_dir_ + "/base.fdict", true)) {
        res.error_message = "Cannot load base.fdict";
        return res;
    }
    dicts.push_back(sys_dict);
    PinyinAnnotator annotator(dicts);

    std::vector<RawDictEntry> entries;
    std::string err;
    if (!LexiconImporter::parse_file(source_path, annotator, entries, res.auto_annotated_count, res.skipped_count, err)) {
        res.success = false;
        res.error_message = err;
        return res;
    }

    res.imported_count = entries.size();
    if (as_pack) {
        std::string safe_name = pack_name.empty() ? fs_path_to_utf8(utf8_to_fs_path(source_path).stem()) : pack_name;
        auto out_path = temporary_sibling(utf8_to_fs_path(packs_dir_) / "pack");
        out_path += ".fpack";
        const auto pack_id = fs_path_to_utf8(out_path.stem());
        const auto out_file = fs_path_to_utf8(out_path);
        const auto tmp = temporary_sibling(out_path);
        std::error_code ec;

        BinaryDictionary validated;
        if (!BinaryDictionary::compile_to_file(fs_path_to_utf8(tmp), entries, {}) ||
            !validated.load(fs_path_to_utf8(tmp), false)) {
            fs::remove(tmp, ec);
            res.success = false;
            res.error_message = "编译词库包失败: " + out_file;
            return res;
        }
        validated.unload();
        fs::rename(tmp, out_path, ec);
        if (ec || !lexicon_.load_pack(pack_id, safe_name, out_file, true)) {
            fs::remove(ec ? tmp : out_path, ec);
            res.success = false;
            res.error_message = "热加载词库包失败";
            return res;
        }
        if (!user_db_.save_pack_state(PackInfo{pack_id, safe_name, out_file, entries.size(), true, false})) {
            lexicon_.remove_pack(pack_id);
            fs::remove(out_path, ec);
            res.error_message = "Cannot save pack metadata";
            return res;
        }
        res.output_path = out_file;
        res.success = true;
    } else {
        for (const auto& e : entries) {
            if (!user_db_.add_user_word(e.pinyin, e.word, false)) {
                res.error_message = "Cannot write user dictionary";
                return res;
            }
        }
        res.success = true;
    }
    if (decoder_) decoder_->invalidate_cache();
    return res;
}

bool FlowEngine::add_user_word(const std::string& word, const std::string& pinyin_optional) {
    if (word.empty()) return false;
    std::string py = PinyinProcessor::normalize_pinyin(pinyin_optional);
    if (py.empty()) py = lexicon_.annotate_pinyin(word);
    if (py.empty()) return false;
    if (decoder_) decoder_->invalidate_cache();
    return user_db_.add_user_word(py, word, true);
}

bool FlowEngine::set_user_word_pinned(const std::string& pinyin, const std::string& word, bool pinned) {
    if (decoder_) decoder_->invalidate_cache();
    return user_db_.set_user_word_pinned(pinyin, word, pinned);
}

bool FlowEngine::delete_user_word(const std::string& pinyin, const std::string& word) {
    if (decoder_) decoder_->invalidate_cache();
    return user_db_.delete_user_word(pinyin, word);
}

bool FlowEngine::delete_candidate(size_t index_in_page) {
    const size_t psize = effective_page_size();
    size_t global_idx = page_index_ * psize + index_in_page;
    if (index_in_page >= psize || global_idx >= all_candidates_.size()) return false;
    const auto& c = all_candidates_[global_idx];
    if (c.pinyin_key.empty() || c.text.empty()) return false;
    if (!user_db_.block_word(c.pinyin_key, c.text)) return false;
    if (decoder_) decoder_->invalidate_cache();
    recompute_candidates();
    return true;
}

bool FlowEngine::pin_candidate(size_t index_in_page) {
    const size_t psize = effective_page_size();
    size_t global_idx = page_index_ * psize + index_in_page;
    if (index_in_page >= psize || global_idx >= all_candidates_.size()) return false;
    const auto& c = all_candidates_[global_idx];
    if (c.pinyin_key.empty() || c.text.empty()) return false;
    if (!user_db_.add_user_word(c.pinyin_key, c.text, true)) return false;
    if (decoder_) decoder_->invalidate_cache();
    recompute_candidates();
    return true;
}

bool FlowEngine::unblock_word(const std::string& pinyin, const std::string& word) {
    if (decoder_) decoder_->invalidate_cache();
    return user_db_.unblock_word(pinyin, word);
}

std::vector<UserWordEntry> FlowEngine::search_user_words(const std::string& query, size_t limit) const {
    return user_db_.search_user_words(query, limit);
}

std::vector<BlockedWordEntry> FlowEngine::list_blocked_words() const {
    return user_db_.list_blocked_words();
}

std::string FlowEngine::export_user_backup_json() const {
    return user_db_.export_backup_json();
}

uint64_t FlowEngine::prune_stale_user_words(int64_t older_than_days) {
    uint64_t n = user_db_.prune_stale_words(older_than_days, 1.5);
    if (n > 0 && decoder_) decoder_->invalidate_cache();
    return n;
}

bool FlowEngine::set_pack_enabled(const std::string& pack_id, bool enabled) {
    for (auto pack : lexicon_.list_packs()) {
        if (pack.id != pack_id || pack.is_system) continue;
        pack.enabled = enabled;
        if (!user_db_.save_pack_state(pack) || !lexicon_.set_pack_enabled(pack_id, enabled)) return false;
        if (decoder_) decoder_->invalidate_cache();
        return true;
    }
    return false;
}

bool FlowEngine::remove_pack(const std::string& pack_id) {
    for (const auto& pack : lexicon_.list_packs()) {
        if (pack.id != pack_id || pack.is_system) continue;
        if (!user_db_.delete_pack_state(pack_id) || !lexicon_.remove_pack(pack_id)) return false;
        if (decoder_) decoder_->invalidate_cache();
        std::error_code ec;
        fs::remove(utf8_to_fs_path(pack.path), ec);
        return !ec;
    }
    return false;
}

std::vector<PackInfo> FlowEngine::list_packs() const { return lexicon_.list_packs(); }
bool FlowEngine::upsert_snippet(const SnippetItem& item) { return user_db_.upsert_snippet(item); }
bool FlowEngine::delete_snippet(const std::string& code, const std::string& expansion) { return user_db_.delete_snippet(code, expansion); }
std::vector<SnippetItem> FlowEngine::list_snippets() const { return user_db_.list_snippets(); }
std::vector<std::pair<std::string, bool>> FlowEngine::list_app_modes() const { return user_db_.list_app_modes(); }
void FlowEngine::set_app_mode_rule(const std::string& bundle_id, bool chinese_mode) { user_db_.set_app_chinese_mode(bundle_id, chinese_mode); }
void FlowEngine::delete_app_mode_rule(const std::string& bundle_id) { user_db_.delete_app_chinese_mode(bundle_id); }

void FlowEngine::get_lm_stats(uint64_t& entries, uint64_t& unigrams, uint64_t& bigrams, uint64_t& trigrams, uint64_t& english) const {
    lexicon_.get_lm_stats(entries, unigrams, bigrams, trigrams, english);
}

TypingStats FlowEngine::get_typing_stats() const {
    return user_db_.get_typing_stats();
}

void FlowEngine::reset_typing_stats() {
    user_db_.reset_typing_stats();
}

SyncReport FlowEngine::sync_with_directory(const std::string& sync_dir) {
    const std::string target = sync_dir.empty() ? config_.sync_dir : sync_dir;
    auto rep = CrdtSyncEngine::sync_with_directory(user_db_, target);
    if (decoder_) decoder_->invalidate_cache();
    if (rep.success) {
        sync_cursor_.initialized = true;
        sync_cursor_.last_sync_dir = target;
        sync_cursor_.last_dirty_gen = user_db_.dirty_generation();
    }
    return rep;
}

SyncReport FlowEngine::sync_if_needed(const std::string& sync_dir) {
    const std::string target = sync_dir.empty() ? config_.sync_dir : sync_dir;
    auto rep = CrdtSyncEngine::sync_if_needed(user_db_, target, sync_cursor_);
    if (rep.success && !rep.skipped && decoder_) decoder_->invalidate_cache();
    return rep;
}

void FlowEngine::set_sync_config(const std::string& sync_dir, bool auto_sync_enabled, uint32_t interval_minutes) {
    config_.sync_dir = sync_dir;
    config_.auto_sync_enabled = auto_sync_enabled;
    config_.auto_sync_interval_minutes = interval_minutes;
    normalize_config(config_);
    save_config_file();
}

void FlowEngine::predict_next_keys(float out_probs[26]) const {
    pinyin_.predict_next_keys(raw_buffer_, config_, out_probs);
}

void FlowEngine::reload_from_disk() {
    load_config_file();
    if (decoder_) decoder_->invalidate_cache();
    if (!user_db_.reload_from_disk()) return;
    const auto saved_packs = user_db_.load_saved_packs();
    if (!saved_packs) return;
    std::error_code ec;
    for (const auto& p : lexicon_.list_packs()) {
        if (!p.is_system) lexicon_.remove_pack(p.id);
    }
    for (const auto& pack : *saved_packs) {
        const auto saved = utf8_to_fs_path(pack.path);
        auto p = utf8_to_fs_path(packs_dir_) / saved.filename();
        if (!fs::is_regular_file(p, ec)) p = saved;
        if (fs::exists(p, ec)) lexicon_.load_pack(pack.id, pack.name, fs_path_to_utf8(p), pack.enabled);
    }
}

bool FlowEngine::flush() { return user_db_.flush(); }

void FlowEngine::load_config_file() {
    std::ifstream ifs(utf8_to_fs_path(user_dir_ + "/config.ini"));
    if (!ifs.is_open()) return;
    EngineConfig previous = config_;
    config_ = EngineConfig{};
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "sync_dir") {
            config_.sync_dir = v;
            continue;
        }
        uint32_t number = 0;
        const auto [ptr, error] = std::from_chars(v.data(), v.data() + v.size(), number);
        if (error != std::errc{} || ptr != v.data() + v.size()) continue;
        if (k == "schema") config_.schema = static_cast<InputSchema>(number);
        else if (k == "fuzzy_flags") config_.fuzzy_flags = number;
        else if (k == "page_size") config_.page_size = number;
        else if (k == "shift_mode") config_.shift_mode = number;
        else if (k == "auto_sync_interval_minutes") config_.auto_sync_interval_minutes = number;
        else if (number <= 1) {
            if (k == "chinese_mode") config_.chinese_mode = (number == 1);
            else if (k == "auto_space") config_.auto_space = (number == 1);
            else if (k == "smart_punctuation") config_.smart_punctuation = (number == 1);
            else if (k == "auto_pair_quotes") config_.auto_pair_quotes = (number == 1);
            else if (k == "english_mixed") config_.english_mixed = (number == 1);
            else if (k == "emoji_suggestions") config_.emoji_suggestions = (number == 1);
            else if (k == "typo_correction") config_.typo_correction = (number == 1);
            else if (k == "bracket_select") config_.bracket_select = (number == 1);
            else if (k == "clipboard_enabled") config_.clipboard_enabled = (number == 1);
            else if (k == "reranker_enabled") config_.reranker_enabled = (number == 1);
            else if (k == "next_word_prediction") config_.next_word_prediction = (number == 1);
            else if (k == "esc_auto_english") config_.esc_auto_english = (number == 1);
            else if (k == "aux_code_enabled") config_.aux_code_enabled = (number == 1);
            else if (k == "comma_period_paging") config_.comma_period_paging = (number == 1);
            else if (k == "chinese_punctuation") config_.chinese_punctuation = (number == 1);
            else if (k == "traditional_chinese") config_.traditional_chinese = (number == 1);
            else if (k == "auto_sync_enabled") config_.auto_sync_enabled = (number == 1);
            else if (k == "context_adaptive_packs") config_.context_adaptive_packs = (number == 1);
        }
    }
    if (ifs.bad()) config_ = previous;
    normalize_config(config_);
}

void FlowEngine::save_config_file() const {
    if (user_dir_.empty()) return;
    const auto path = utf8_to_fs_path(user_dir_ + "/config.ini");
    const auto tmp = temporary_sibling(path);
    std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return;
    ofs << "schema=" << static_cast<uint32_t>(config_.schema) << "\n"
        << "fuzzy_flags=" << config_.fuzzy_flags << "\n"
        << "page_size=" << config_.page_size << "\n"
        << "chinese_mode=" << (config_.chinese_mode ? 1 : 0) << "\n"
        << "auto_space=" << (config_.auto_space ? 1 : 0) << "\n"
        << "smart_punctuation=" << (config_.smart_punctuation ? 1 : 0) << "\n"
        << "auto_pair_quotes=" << (config_.auto_pair_quotes ? 1 : 0) << "\n"
        << "english_mixed=" << (config_.english_mixed ? 1 : 0) << "\n"
        << "emoji_suggestions=" << (config_.emoji_suggestions ? 1 : 0) << "\n"
        << "typo_correction=" << (config_.typo_correction ? 1 : 0) << "\n"
        << "bracket_select=" << (config_.bracket_select ? 1 : 0) << "\n"
        << "shift_mode=" << config_.shift_mode << "\n"
        << "clipboard_enabled=" << (config_.clipboard_enabled ? 1 : 0) << "\n"
        << "reranker_enabled=" << (config_.reranker_enabled ? 1 : 0) << "\n"
        << "next_word_prediction=" << (config_.next_word_prediction ? 1 : 0) << "\n"
        << "esc_auto_english=" << (config_.esc_auto_english ? 1 : 0) << "\n"
        << "aux_code_enabled=" << (config_.aux_code_enabled ? 1 : 0) << "\n"
        << "comma_period_paging=" << (config_.comma_period_paging ? 1 : 0) << "\n"
        << "chinese_punctuation=" << (config_.chinese_punctuation ? 1 : 0) << "\n"
        << "traditional_chinese=" << (config_.traditional_chinese ? 1 : 0) << "\n"
        << "sync_dir=" << config_.sync_dir << "\n"
        << "auto_sync_enabled=" << (config_.auto_sync_enabled ? 1 : 0) << "\n"
        << "auto_sync_interval_minutes=" << config_.auto_sync_interval_minutes << "\n"
        << "context_adaptive_packs=" << (config_.context_adaptive_packs ? 1 : 0) << "\n";
    ofs.close();
    std::error_code ec;
    if (ofs) fs::rename(tmp, path, ec);
    if (!ofs || ec) fs::remove(tmp, ec);
}

} // namespace flowime
