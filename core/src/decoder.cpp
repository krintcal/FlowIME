#include "flowime/decoder.hpp"
#include "flowime/extensions.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace flowime {

namespace {

int64_t now_epoch_sec() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

bool is_pure_ascii_alpha_num(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (!std::isalnum(uc) && c != '-' && c != '_' && c != '.') return false;
    }
    return true;
}

bool has_uppercase_or_tech_shape(std::string_view word) {
    for (char c : word) {
        if (std::isupper(static_cast<unsigned char>(c))) return true;
    }
    return false;
}

// Check if a substring can be cleanly segmented into zero-penalty full Mandarin syllables (e.g. "beijing" = bei+jing)
bool can_segment_as_pure_pinyin(const SyllableDAG& dag, size_t start, size_t end) {
    if (start >= end || end > dag.length) return false;
    std::vector<uint8_t> reach(end - start + 1, 0);
    reach[0] = 1;
    for (size_t i = start; i < end; ++i) {
        if (!reach[i - start]) continue;
        for (const auto& e : dag.edges_from[i]) {
            if (!e.is_abbrev && e.penalty == 0.0 && !e.syllable.empty() && e.end <= end) {
                reach[e.end - start] = 1;
            }
        }
    }
    return reach[end - start] != 0;
}

bool is_allowed_inline_english(
    std::string_view lower_sub,
    const LexiconEntry& en_entry,
    bool is_full_span,
    bool user_typed_upper,
    const SyllableDAG& dag,
    size_t start,
    size_t end
) {
    auto is_short_tech_token = [](std::string_view s) -> bool {
        return (s == "mac" || s == "app" || s == "web" || s == "git" || s == "ios" ||
                s == "api" || s == "sdk" || s == "gpu" || s == "cpu" || s == "llm" ||
                s == "sql" || s == "pdf" || s == "cpp" || s == "css" || s == "vue" ||
                s == "npm" || s == "ssh" || s == "png" || s == "jpg" || s == "svg" ||
                s == "csv" || s == "xml" || s == "url" || s == "ide" || s == "cli" ||
                s == "ram" || s == "ssd" || s == "usb" || s == "vpn" || s == "dns" ||
                s == "cdn" || s == "doc" || s == "ppt" || s == "xls" || s == "zip" ||
                s == "dmg" || s == "pkg" || s == "exe" || s == "apk" || s == "ipa" ||
                s == "ok"  || s == "ui"  || s == "ux"  || s == "pr");
    };
    // Mid-sentence explicit 2-3 char tech tokens (e.g. "zhegeapi" -> 这个 API, "fageipdf" -> 发给 PDF)
    // are allowed even if technically splittable as vowel+syllable pinyin (like "a"+"pi").
    if (!is_full_span && lower_sub.size() >= 2 && lower_sub.size() <= 3 &&
        has_uppercase_or_tech_shape(en_entry.word) && is_short_tech_token(lower_sub)) {
        return true;
    }
    // If the substring is a valid zero-penalty Chinese pinyin sequence (like "ai", "he", "beijing", "xiaomi"),
    // keep it as Chinese unless the user explicitly typed an uppercase letter!
    if (!user_typed_upper && can_segment_as_pure_pinyin(dag, start, end)) {
        return false;
    }
    if (is_full_span) {
        if (user_typed_upper) return true;
        // For lowercase full-span inputs of length <= 4 (e.g. dd, ai, yes, bus, has),
        // defer to Step 3c so Chinese candidates (e.g. "也是" for "yes") keep #1 priority!
        return lower_sub.size() >= 5;
    }
    if (lower_sub.size() >= 5) return true;
    if (lower_sub.size() >= 4 && has_uppercase_or_tech_shape(en_entry.word)) return true;
    if (lower_sub.size() >= 2 && lower_sub.size() <= 3 && has_uppercase_or_tech_shape(en_entry.word)) {
        return (is_short_tech_token(lower_sub) || user_typed_upper);
    }
    return false;
}

std::string concat_with_optional_space(const std::string& left, const std::string& right, bool auto_space) {
    if (!auto_space || left.empty() || right.empty()) return left + right;
    uint32_t prev_cp = ExtensionEngine::last_utf8_codepoint(left);
    uint32_t next_cp = ExtensionEngine::first_utf8_codepoint(right);
    bool prev_cjk = ExtensionEngine::is_cjk_codepoint(prev_cp);
    bool prev_ascii = (prev_cp < 128 && ExtensionEngine::is_ascii_alnum(static_cast<char>(prev_cp)));
    bool next_cjk = ExtensionEngine::is_cjk_codepoint(next_cp);
    bool next_ascii = (next_cp < 128 && ExtensionEngine::is_ascii_alnum(static_cast<char>(next_cp)));
    if ((prev_cjk && next_ascii) || (prev_ascii && next_cjk)) {
        return left + " " + right;
    }
    return left + right;
}

} // namespace

LatticeDecoder::LatticeDecoder(const CompositeLexicon& lexicon, const UserDatabase& user_db)
    : lexicon_(lexicon), user_db_(user_db), reranker_(std::make_shared<HeuristicCoherenceReranker>()) {}

void LatticeDecoder::set_reranker(std::shared_ptr<IReranker> reranker) {
    reranker_ = std::move(reranker);
}

void LatticeDecoder::invalidate_cache() {
    cache_.raw_input.clear();
    cache_.lattice_from.clear();
    cache_.beams.clear();
    if (cache_.lattice_from.capacity() > 32) cache_.lattice_from.shrink_to_fit();
    if (cache_.beams.capacity() > 32) cache_.beams.shrink_to_fit();
}

uint64_t LatticeDecoder::compute_config_sig(const EngineConfig& cfg) {
    uint64_t sig = static_cast<uint64_t>(cfg.schema);
    sig = (sig << 16) ^ cfg.fuzzy_flags;
    sig = (sig << 1) ^ (cfg.english_mixed ? 1ULL : 0ULL);
    sig = (sig << 1) ^ (cfg.typo_correction ? 1ULL : 0ULL);
    sig = (sig << 1) ^ (cfg.auto_space ? 1ULL : 0ULL);
    sig = (sig << 1) ^ (cfg.reranker_enabled ? 1ULL : 0ULL);
    return sig;
}

std::vector<CandidateItem> LatticeDecoder::decode(
    std::string_view raw_input,
    const SyllableDAG& dag,
    const EngineConfig& config,
    std::string_view prev_context_char,
    const std::vector<LockedSpan>& locked_spans,
    std::string_view prev2_context
) const {
    const size_t n = dag.length;
    if (n == 0) return {};

    const int64_t now_sec = now_epoch_sec();
    const uint64_t cfg_sig = compute_config_sig(config);
    const std::string init_ctx = prev_context_char.empty() ? "<s>" : std::string(prev_context_char);
    const std::string init_prev2_ctx = std::string(prev2_context);

    // Step 0: Determine reusable prefix from Incremental Session Cache
    // Lookback of 36 bytes covers up to 10-syllable phrases
    // Bypass cache when mid-sentence locked spans are active so Trigram re-optimizes the whole sentence!
    constexpr size_t kSafetyLookback = 36;
    size_t reuse_lattice_until = 0;
    size_t reuse_beam_until = 0;

    if (locked_spans.empty() &&
        !cache_.raw_input.empty() &&
        cache_.config_sig == cfg_sig &&
        cache_.prev_context == init_ctx &&
        cache_.prev2_context == init_prev2_ctx &&
        cache_.lattice_from.size() > cache_.raw_input.size()) {
        size_t lcp = 0;
        size_t lim = std::min(raw_input.size(), cache_.raw_input.size());
        while (lcp < lim && raw_input[lcp] == cache_.raw_input[lcp]) ++lcp;
        if (lcp > kSafetyLookback) {
            reuse_lattice_until = lcp - kSafetyLookback;
            reuse_beam_until = reuse_lattice_until;
        }
    }

    constexpr size_t kMaxSpanSyllables = 10;
    constexpr size_t kMaxExpandedPathsStart0 = 128;
    constexpr size_t kMaxExpandedPathsMid = 36;

    struct SpanPart {
        char text[8] = {};
        uint8_t len = 0;
        bool is_abbrev = false;
        std::string_view sv() const noexcept { return std::string_view(text, len); }
    };

    auto make_span_part = [](std::string_view s, bool is_abbr) -> SpanPart {
        SpanPart p;
        size_t ncopy = std::min<size_t>(s.size(), 8);
        for (size_t i = 0; i < ncopy; ++i) p.text[i] = s[i];
        p.len = static_cast<uint8_t>(ncopy);
        p.is_abbrev = is_abbr;
        return p;
    };

    struct SpanKey {
        size_t start;
        size_t end;
        std::string_view key;
        bool is_initials;
        double penalty;
        const std::array<SpanPart, kMaxSpanSyllables>& parts;
        uint8_t part_count;
    };

    // Verify that every candidate returned from lookup_initials actually matches every full syllable
    // in a mixed span (e.g. "ye's" matches "ye shi" 也是, rejects "yin su" 因素;
    // "s+huan+sai" rejects "she hui shang" 社会上!).
    auto matches_span_parts = [](std::string_view cand_pinyin,
                                 const std::array<SpanPart, kMaxSpanSyllables>& parts,
                                 uint8_t part_count) -> bool {
        if (part_count == 0) return true;
        size_t idx = 0;
        size_t pos = 0;
        while (pos < cand_pinyin.size()) {
            while (pos < cand_pinyin.size() && cand_pinyin[pos] == ' ') ++pos;
            if (pos >= cand_pinyin.size()) break;
            size_t end = pos;
            while (end < cand_pinyin.size() && cand_pinyin[end] != ' ') ++end;
            if (idx >= part_count) return false;
            std::string_view syl = cand_pinyin.substr(pos, end - pos);
            const auto& part = parts[idx];
            std::string_view psv = part.sv();
            if (part.is_abbrev || part.len == 1) {
                if (syl.size() < psv.size() || syl.compare(0, psv.size(), psv) != 0) {
                    return false;
                }
            } else {
                if (syl != psv) return false;
            }
            ++idx;
            pos = end;
        }
        return idx == part_count;
    };

    std::vector<std::vector<LatticeNode>> lattice_from(n + 1);
    for (size_t i = 0; i < reuse_lattice_until; ++i) {
        for (const auto& node : cache_.lattice_from[i]) {
            if (node.end <= n) lattice_from[i].push_back(node);
        }
    }

    std::vector<LexiconEntry> dict_buf;
    std::vector<UserWordEntry> user_buf;
    dict_buf.reserve(64);
    user_buf.reserve(16);

    // Hoisted reusable scratch containers eliminate hundreds of per-span heap allocs per keystroke
    std::unordered_set<uint64_t> emitted_hashes;
    emitted_hashes.reserve(64);
    std::unordered_map<std::string_view, double> user_boost_map;
    auto hash_word_sv = [](std::string_view sv) noexcept -> uint64_t {
        uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : sv) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    };

    const bool input_is_pure_pinyin = (n >= 2) && can_segment_as_pure_pinyin(dag, 0, n);
    auto sys_dict_for_span = lexicon_.get_system_dict();

    auto add_nodes_for_span = [&](const SpanKey& sk) {
        // Critical anti-split guard: when input >= 3 chars cleanly segments as valid full pinyin
        // (e.g. "henrichang", "zuomanren"), NEVER allow initial-letter abbrev edges to split
        // valid -n/-g syllables into "he + n (和你)" or "ma + n (吗你)" / "re + n (惹你)"!
        if (sk.is_initials && input_is_pure_pinyin && n >= 3) {
            return;
        }
        dict_buf.clear();
        user_buf.clear();

        bool has_mixed_full = false;
        if (sk.is_initials) {
            for (uint8_t pi = 0; pi < sk.part_count; ++pi) {
                if (!sk.parts[pi].is_abbrev) { has_mixed_full = true; break; }
            }
        }

        size_t dict_limit = (sk.start == 0)
            ? ((sk.end == n && sk.penalty == 0.0) ? ((sk.part_count == 1) ? 512 : 220) : 20)
            : 10;
        if (sk.is_initials) {
            if (has_mixed_full) {
                dict_limit = (sk.start == 0 || sk.end == n) ? 128 : 48;
            } else {
                dict_limit = (sk.start == 0) ? 48 : 8;
            }
        }

        if (!sk.is_initials) {
            lexicon_.lookup_exact(sk.key, dict_limit, dict_buf);
            user_db_.lookup_exact(sk.key, 8, user_buf);
        } else {
            lexicon_.lookup_initials(sk.key, dict_limit, dict_buf);
            user_db_.lookup_initials(sk.key, has_mixed_full ? 24 : 6, user_buf);
        }
        if (dict_buf.empty() && user_buf.empty()) return;

        emitted_hashes.clear();
        const bool has_user_hits = !user_buf.empty();
        // Any candidate spanning the ENTIRE input (0..n) — including single-letter ("l"->了, "d"->打) and
        // abbrev ("mm"->明明) inputs — is a standalone target, NOT a sub-word splitting a longer phrase,
        // so it gets full personal habit memory! Only strict sub-spans (start > 0 || end < n) are tightly capped.
        const bool is_full_exact_span = (sk.start == 0 && sk.end == n);

        // Strictly monotonic asymptotic curve: NEVER saturates (freq=100 always beats freq=10 on standalone inputs like "l"->了 vs 来),
        // while staying strictly bounded on sub-spans (< +0.20 for single chars) so frequent single chars can NEVER split exact words!
        auto smooth_cap = [](double x, double cap, double k) -> double {
            return (x <= 0.0) ? 0.0 : (cap * x / (x + k));
        };
        auto cap_user_boost = [&](double raw_boost, size_t word_bytes, bool pinned) -> double {
            double freq_part = pinned ? std::max(0.0, raw_boost - 6.0) : raw_boost;
            bool is_single_char = (word_bytes <= 4);
            double capped_freq = 0.0;
            if (is_full_exact_span) {
                // Standalone full-input candidate (0..n): use full logarithmic personal frequency directly
                // so freq=100 ALWAYS decisively beats freq=10 (e.g. "l" -> 了 over 来, "d" -> 打, "mm" -> 明明).
                return pinned ? (freq_part + 6.0) : freq_part;
            } else {
                capped_freq = is_single_char
                    ? smooth_cap(freq_part, 0.20, 3.0)
                    : smooth_cap(freq_part, 1.35, 3.0);
                return pinned ? (capped_freq + 1.80) : capped_freq;
            }
        };

        std::unordered_map<std::string_view, bool> user_pinned_map;
        if (has_user_hits) {
            user_boost_map.clear();
            for (const auto& uw : user_buf) {
                if (user_db_.is_blocked(uw.pinyin, uw.word)) continue;
                if (sk.is_initials && !matches_span_parts(uw.pinyin, sk.parts, sk.part_count)) continue;
                double raw_b = user_db_.compute_boost(uw, now_sec);
                user_boost_map[uw.word] = cap_user_boost(raw_b, uw.word.size(), uw.pinned);
                if (uw.pinned) user_pinned_map[uw.word] = true;
            }
        }

        auto effective_abbrev_weight = [&](const LexiconEntry& de) -> double {
            double w = static_cast<double>(de.weight);
            if (!sk.is_initials) return w;
            if (de.source == CandidateSource::SystemDict) {
                // Normalize occasional Rime-Ice news-corpus outliers (> -2.40, e.g. 制度 -1.97, 改革 -2.05, 监督 -2.17)
                // on abbreviation/mixed queries so they compete fairly with everyday words at -2.999.
                if (w > -2.40) w = -3.000;
                // Break Rime-Ice's flat [-3.005, -2.996] frequency plateau using a bounded ARPA unigram tie-breaker
                // (resolves 办公室>本公司, 不断>不得, 宝宝>并不, 知道>制度 while preserving modern Rime-Ice ordering).
                if (sys_dict_for_span && w >= -3.005 && w <= -2.996) {
                    float uni_lp = 0.0f, uni_bow = 0.0f;
                    double u = sys_dict_for_span->lookup_unigram_lm(de.word, uni_lp, uni_bow)
                                   ? static_cast<double>(uni_lp)
                                   : -6.0;
                    w += 0.003 * (u + 4.5);
                }
            } else if (de.source == CandidateSource::UserPack) {
                if (de.word.size() < 9) w -= 1.50;
                else if (de.word.size() < 12) w -= 0.95;
            }
            return w;
        };

        if (sk.is_initials && dict_buf.size() > 1) {
            // Merge duplicate words across SystemDict and UserPack for 3+ char entries by keeping the
            // higher effective weight (so high-freq medical pack terms like 心肌梗死/冠心病/肺栓塞
            // aren't shadowed by lower-weight SystemDict duplicates, while obscure 12000-weight pack
            // entries stay cleanly below everyday SystemDict words).
            std::unordered_map<std::string_view, size_t> best_idx;
            best_idx.reserve(dict_buf.size());
            std::vector<LexiconEntry> merged;
            merged.reserve(dict_buf.size());
            for (const auto& de : dict_buf) {
                if (user_db_.is_blocked(de.pinyin, de.word)) continue;
                if (!matches_span_parts(de.pinyin, sk.parts, sk.part_count)) continue;
                auto it = best_idx.find(de.word);
                if (it == best_idx.end()) {
                    best_idx[de.word] = merged.size();
                    merged.push_back(de);
                } else {
                    auto& prev = merged[it->second];
                    if (effective_abbrev_weight(de) > effective_abbrev_weight(prev)) {
                        prev = de;
                    }
                }
            }
            dict_buf = std::move(merged);
            std::sort(dict_buf.begin(), dict_buf.end(), [&](const LexiconEntry& a, const LexiconEntry& b) {
                return effective_abbrev_weight(a) > effective_abbrev_weight(b);
            });
        }

        // Emit SystemDict / UserPack FIRST so real calibrated dictionary unigram scores are NEVER shadowed
        // by a hardcoded UserLearned weight; merge bounded user_boost directly onto the real dictionary node!
        size_t kept_dict = 0;
        size_t max_keep = (sk.start == 0) ? (sk.is_initials ? 24 : 16) : 8;
        for (const auto& de : dict_buf) {
            if (user_db_.is_blocked(de.pinyin, de.word)) continue;
            if (sk.is_initials && !matches_span_parts(de.pinyin, sk.parts, sk.part_count)) continue;
            if (!emitted_hashes.insert(hash_word_sv(de.word)).second) continue;
            double base_w = sk.is_initials ? effective_abbrev_weight(de) : static_cast<double>(de.weight);
            double extra = -sk.penalty;
            bool is_pinned = false;
            if (has_user_hits) {
                auto ubit = user_boost_map.find(de.word);
                if (ubit != user_boost_map.end()) {
                    extra += ubit->second;
                    is_pinned = (user_pinned_map.find(de.word) != user_pinned_map.end());
                }
            }
            if (de.source == CandidateSource::UserPack) {
                if (!sk.is_initials) {
                    // Full-pinyin specialty-pack domain boost for 3+ char terms; dampen 2-char pack words
                    // so rare medical 2-char words never hijack everyday words.
                    if (de.word.size() >= 12) extra += 2.35;
                    else if (de.word.size() >= 9) extra += 1.05;
                    else extra -= 1.10;
                } else if (has_mixed_full && de.word.size() >= 12) {
                    // Mixed full+abbrev 4+ char specialty terms (e.g. chaoshengxdt -> 超声心动图)
                    extra += 2.35;
                }
            }
            if (sk.is_initials && input_is_pure_pinyin && sk.part_count >= 3) {
                // When input cleanly segments as valid full pinyin (e.g. huxi, paomo, fashao, beijing),
                // heavily penalize 3-6 char initial-letter abbreviation matches so 2-syllable words never jump to 4-5 char phrases!
                extra -= 2.8;
            }
            // Context-compound boost ONLY for full-span candidates (sk.start == 0 && sk.end == n) so partial prefixes
            // (e.g. 保存+下=保存下, 详+细=详细) can NEVER hijack multi-syllable words like 下载!
            // Also supports 1-char full-span completion when it completes a 3+ char lexicon word (>= 9 UTF-8 bytes,
            // e.g. 粉红+色=粉红色, 心肺复+苏=心肺复苏, 人工智+能=人工智能, 中华人民共和+国=中华人民共和国).
            if (sk.start == 0 && sk.end == n && de.word.size() >= 3 && init_ctx != "<s>") {
                const bool is_multi_char = (de.word.size() >= 6);
                bool from_pack = false;
                std::string compound;
                compound.reserve(init_ctx.size() + de.word.size());
                compound.append(init_ctx);
                compound.append(de.word);
                if ((is_multi_char || compound.size() >= 9) && lexicon_.has_word(compound, &from_pack)) {
                    extra += from_pack ? 3.4 : 2.4;
                } else if (!init_prev2_ctx.empty()) {
                    std::string compound3;
                    compound3.reserve(init_prev2_ctx.size() + compound.size());
                    compound3.append(init_prev2_ctx);
                    compound3.append(compound);
                    if ((is_multi_char || compound3.size() >= 9) && lexicon_.has_word(compound3, &from_pack)) {
                        extra += from_pack ? 3.2 : 2.2;
                    }
                }
            }
            // Hard non-positive log-prob clamp for sub-word nodes (prevents positive-score word-splitting!)
            if (!is_full_exact_span && !is_pinned && (base_w + extra > -0.35)) {
                extra = -0.35 - base_w;
            }
            lattice_from[sk.start].push_back(LatticeNode{
                sk.start, sk.end, de.word, de.pinyin, base_w, extra, de.source
            });
            if (++kept_dict >= max_keep && sk.is_initials) break;
        }

        // Emit User-Only words (custom names, auto-created phrases not in SystemDict) AFTER dict_buf.
        // Use a conservative base unigram (-5.6 multi-char / -6.0 single-char) BELOW real dictionary words
        // so an accidental non-dictionary commit (e.g. 利尿级 freq=2.9) NEVER outranks a real dictionary word (利尿剂 -4.72),
        // while genuine repeated custom phrases (e.g. 峰压差 vs 风压差 -6.74) still win cleanly!
        if (has_user_hits) {
            for (const auto& uw : user_buf) {
                if (user_db_.is_blocked(uw.pinyin, uw.word)) continue;
                if (sk.is_initials && !matches_span_parts(uw.pinyin, sk.parts, sk.part_count)) continue;
                if (!emitted_hashes.insert(hash_word_sv(uw.word)).second) continue;
                double base_uni = (uw.word.size() >= 6) ? -5.6 : -6.0;
                double extra = user_boost_map[uw.word] - sk.penalty;
                if (!is_full_exact_span && !uw.pinned && (base_uni + extra > -0.35)) {
                    extra = -0.35 - base_uni;
                }
                lattice_from[sk.start].push_back(LatticeNode{
                    sk.start, sk.end, uw.word, uw.pinyin, base_uni, extra, CandidateSource::UserLearned
                });
            }
        }
    };

    // Fast 64-bit FNV-1a hash for zero-allocation span deduplication in hot loop
    auto hash_span_sig = [](size_t end_pos, bool is_abbrev, std::string_view full_key) -> uint64_t {
        uint64_t h = 14695981039346656037ULL;
        h ^= static_cast<uint64_t>(end_pos); h *= 1099511628211ULL;
        h ^= is_abbrev ? 1ULL : 0ULL; h *= 1099511628211ULL;
        for (unsigned char c : full_key) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    };

    // Precompute which positions begin a 2+-char zero-penalty full syllable (e.g. "chao", "sheng")
    // so long mixed inputs (e.g. "chaoshengxdt") don't waste PQ budget splitting "chao" into "c+h+a+o"!
    std::vector<bool> pos_has_multi_full(n, false);
    for (size_t i = 0; i < n; ++i) {
        for (const auto& se : dag.edges_from[i]) {
            if (!se.is_abbrev && se.penalty == 0.0 && !se.syllable.empty() && (se.end - i) >= 2) {
                pos_has_multi_full[i] = true;
                break;
            }
        }
    }

    // Step 1: Build Lattice from reuse_lattice_until..n
    std::unordered_set<uint64_t> visited_span;
    visited_span.reserve(128);
    for (size_t start = reuse_lattice_until; start < n; ++start) {
        if (!dag.edges_from[start].empty()) {
            struct SearchFrame {
                size_t pos;
                size_t depth;
                std::string full_key;
                std::string init_key;
                bool has_abbrev;
                uint8_t abbrev_count = 0;
                double penalty;
                std::array<SpanPart, kMaxSpanSyllables> parts{};
                uint8_t part_count = 0;
            };

            auto cmp = [](const SearchFrame& a, const SearchFrame& b) {
                // A* priority (penalty - 0.12 * pos): zero-penalty full paths reach the end immediately,
                // and deep mixed/typo paths (e.g. guanzuhangdongmaizaoy, jiazhuangxiangongnengkangj)
                // pop BEFORE shallow dead-end typo prefixes can starve the expansion budget!
                double fa = a.penalty - 0.12 * static_cast<double>(a.pos);
                double fb = b.penalty - 0.12 * static_cast<double>(b.pos);
                if (fa != fb) return fa > fb;
                if (a.has_abbrev != b.has_abbrev) return a.has_abbrev;
                return a.depth > b.depth;
            };

            std::priority_queue<SearchFrame, std::vector<SearchFrame>, decltype(cmp)> pq(cmp);
            pq.push(SearchFrame{start, 0, "", "", false, 0, 0.0, {}, 0});
            size_t paths_explored = 0;
            visited_span.clear();

            const size_t max_paths_here = (start == 0) ? kMaxExpandedPathsStart0 : kMaxExpandedPathsMid;
            const bool start_has_multi_full = pos_has_multi_full[start];
            while (!pq.empty() && paths_explored < max_paths_here) {
                SearchFrame cur = std::move(const_cast<SearchFrame&>(pq.top()));
                pq.pop();

                // Lookup on pop so ALL zero-penalty full-syllable spans (depth 1..8, e.g. 急性肺血栓栓塞症)
                // are guaranteed to be evaluated before ANY typo/abbrev paths consume the expansion budget!
                if (cur.depth > 0) {
                    ++paths_explored;
                    add_nodes_for_span(SpanKey{
                        start, cur.pos, cur.has_abbrev ? std::string_view(cur.init_key) : std::string_view(cur.full_key),
                        cur.has_abbrev, cur.penalty, cur.parts, cur.part_count
                    });
                }

                if (cur.depth >= kMaxSpanSyllables || cur.pos >= n) continue;

                for (const auto& e : dag.edges_from[cur.pos]) {
                    if (e.syllable.empty()) {
                        pq.push(SearchFrame{e.end, cur.depth, cur.full_key, cur.init_key, cur.has_abbrev, cur.abbrev_count, cur.penalty, cur.parts, cur.part_count});
                        continue;
                    }

                    bool next_abbrev = cur.has_abbrev || e.is_abbrev;
                    uint8_t next_abbrev_cnt = cur.abbrev_count + (e.is_abbrev ? 1 : 0);
                    if (next_abbrev && input_is_pure_pinyin && n >= 3) continue;
                    // On long inputs (n >= 6), never split an intact 2+-char full syllable (like "chao"/"sheng")
                    // into single-letter abbrevs ("c+h+a+o"); reserve abbrev edges for actual consonant/short abbrevs ("x+d+t")!
                    if (e.is_abbrev && n >= 6 && pos_has_multi_full[cur.pos]) continue;
                    double next_pen = cur.penalty + e.penalty;

                    // Prune combinatorial multi-typo explosions on full-syllable paths (<= 4.4 allows up to 2 typos like weixingshurifa),
                    // while allowing mixed full+abbrev spans up to kMaxSpanSyllables (e.g. 7-8 char medical terms with 1-3 trailing abbrevs)!
                    if (!next_abbrev && next_pen > 4.4) continue;
                    if (next_abbrev && start == 0 && (next_abbrev_cnt > 6 || next_pen > 20.5)) continue;
                    // Allow pure 2-3 letter abbrev spans at start > 0 (e.g. "mk"->命苦 in "haomk", "xdt"->心动图 in "chaoshengxdt")
                    // ONLY when start doesn't already begin a 2+-char zero-penalty full syllable, PLUS allow clean
                    // trailing full+abbrev words ending at e.end == n (e.g. "fei'b"->肺病 in "manxingzusexingfeib",
                    // "xia'w"->下午 in "jintianxiaw", "xiong't"->胸痛 in "huanzhechuxianxiongt"), keeping P99 latency < 2ms!
                    if (next_abbrev && start > 0) {
                        bool is_trailing_mixed = (e.end == n && e.is_abbrev && !cur.has_abbrev &&
                                                  cur.penalty == 0.0 && cur.depth >= 1 && cur.depth <= 3);
                        if (!is_trailing_mixed) {
                            if (cur.depth >= 3 || next_pen > 8.6) continue;
                            if (cur.depth >= 1 && (start_has_multi_full || !cur.has_abbrev || !e.is_abbrev)) continue;
                        }
                    }

                    std::string next_full;
                    next_full.reserve(cur.full_key.size() + 1 + e.syllable.size());
                    next_full.append(cur.full_key);
                    if (!next_full.empty()) next_full.push_back(' ');
                    next_full.append(e.syllable);

                    uint64_t dedup_sig = hash_span_sig(e.end, next_abbrev, next_full);
                    if (!visited_span.insert(dedup_sig).second) continue;

                    std::string next_init;
                    next_init.reserve(cur.init_key.size() + 2);
                    next_init.append(cur.init_key);
                    if (!next_init.empty()) next_init.push_back(' ');
                    next_init.push_back(e.syllable[0]);

                    SearchFrame nf;
                    nf.pos = e.end;
                    nf.depth = cur.depth + 1;
                    nf.full_key = std::move(next_full);
                    nf.init_key = std::move(next_init);
                    nf.has_abbrev = next_abbrev;
                    nf.abbrev_count = next_abbrev_cnt;
                    nf.penalty = next_pen;
                    nf.parts = cur.parts;
                    nf.part_count = cur.part_count;
                    if (nf.part_count < kMaxSpanSyllables) {
                        nf.parts[nf.part_count++] = make_span_part(e.syllable, e.is_abbrev);
                    }
                    pq.push(std::move(nf));
                }
            }
        } // end if (!dag.edges_from[start].empty())

        // Step 1b: Sentence-level CN-EN Mixed Decoding — inject exact English dictionary tokens as Lattice nodes!
        // Runs even when dag.edges_from[start] is empty (crucial for English words starting with i/u/v like iOS, iPad, VSCode, VPN, UI)!
        if (config.english_mixed && config.schema == InputSchema::FullPinyin) {
            size_t max_en_len = std::min<size_t>(16, n - start);
            for (size_t elen = 2; elen <= max_en_len; ++elen) {
                std::string_view sub(dag.normalized_input.data() + start, elen);
                if (sub.find('\'') != std::string_view::npos) break;
                LexiconEntry en_entry;
                if (lexicon_.lookup_english_exact(sub, en_entry)) {
                    bool is_full_span = (start == 0 && elen == n);
                    bool typed_upper = (start < raw_input.size() && std::isupper(static_cast<unsigned char>(raw_input[start])));
                    if (is_allowed_inline_english(sub, en_entry, is_full_span, typed_upper, dag, start, start + elen)) {
                        std::string disp = (sub == "cpp" && en_entry.word == "CPP") ? "C++" : en_entry.word;
                        if (typed_upper && !disp.empty()) {
                            disp[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(disp[0])));
                        }
                        double en_uni = has_uppercase_or_tech_shape(en_entry.word) ? -2.2 : -3.4;
                        if (elen >= 5) en_uni += 0.55;
                        lattice_from[start].push_back(LatticeNode{
                            start, start + elen, disp, "", en_uni, 0.25, CandidateSource::English
                        });
                    }
                }
            }
        }
    }

    // Step 1c: Enforce McBopomofo-style Mid-Sentence Locked Spans so Trigram re-optimizes around locked words
    if (!locked_spans.empty()) {
        for (const auto& ls : locked_spans) {
            if (ls.start >= ls.end || ls.end > n || ls.word.empty()) continue;
            // Remove any lattice node overlapping [ls.start, ls.end)
            for (size_t pos = 0; pos < ls.end; ++pos) {
                auto& nodes = lattice_from[pos];
                nodes.erase(
                    std::remove_if(nodes.begin(), nodes.end(), [&](const LatticeNode& nd) {
                        return nd.start < ls.end && nd.end > ls.start;
                    }),
                    nodes.end()
                );
            }
            lattice_from[ls.start].push_back(LatticeNode{
                ls.start, ls.end, ls.word, ls.pinyin_key, -1.0, 25.0, CandidateSource::UserLearned
            });
        }
    }

    // Step 2: Top-K Trigram/Bigram Beam Search with Sliced L1-Cache N-gram Scoring
    constexpr size_t kBeamWidth = 16;
    std::vector<std::vector<BeamState>> beams(n + 1);
    auto sys_dict = lexicon_.get_system_dict();
    std::unordered_set<uint64_t> seen_hist;
    seen_hist.reserve(32);
    std::vector<BinaryDictionary::PrecompNodeLM> node_lms;
    node_lms.reserve(64);

    auto extend_beam = [&](const BeamState& st, const auto& node, size_t pos,
                           NgramScoreResult ng, double user_bg) {
        double boundary_pen = (st.word_count > 0) ? -0.55 : 0.0;
        double hit_bonus = 0.0;
        if (st.word_count == 0 && init_ctx != "<s>") {
            // Stronger cross-commit context continuity before punctuation
            hit_bonus = (ng.level == NgramHitLevel::Trigram) ? 1.15
                      : (ng.level == NgramHitLevel::Bigram ? 0.75 : 0.0);
        } else {
            hit_bonus = (ng.level == NgramHitLevel::Trigram) ? 0.50
                      : (ng.level == NgramHitLevel::Bigram ? 0.30 : 0.0);
        }

        double pack_cont = (st.last_from_pack && node.source == CandidateSource::UserPack && node.word.size() >= 9) ? 0.75 : 0.0;
        // Penalize splitting a valid syllable across a medial vowel without an explicit apostrophe
        // (e.g. splitting "xia" into "xi" + "a" -> 细啊 inside "xiazai")
        double vowel_split_pen = 0.0;
        if (pos > 0 && st.word_count > 0 && !node.pinyin_key.empty()) {
            char prev_ch = dag.normalized_input[pos - 1];
            char curr_ch = node.pinyin_key[0];
            if ((prev_ch == 'i' || prev_ch == 'u' || prev_ch == 'a' || prev_ch == 'o' || prev_ch == 'e') &&
                (curr_ch == 'a' || curr_ch == 'o' || curr_ch == 'e')) {
                vowel_split_pen = -1.8;
            }
        }

        BeamState next;
        next.pos = node.end;
        next.score = st.score + static_cast<double>(ng.log_prob) + node.extra_bonus + user_bg + boundary_pen + hit_bonus + pack_cont + vowel_split_pen;
        next.text = concat_with_optional_space(st.text, node.word, config.auto_space);
        next.pinyin_key = st.pinyin_key.empty() ? node.pinyin_key
                                                : (node.pinyin_key.empty() ? st.pinyin_key : (st.pinyin_key + " " + node.pinyin_key));
        next.prev2_word = st.last_word;
        next.last_word = node.word;
        next.word_count = st.word_count + 1;
        next.last_from_pack = (node.source == CandidateSource::UserPack && node.word.size() >= 9);
        return next;
    };

    if (reuse_beam_until > 0 && cache_.beams.size() > reuse_beam_until) {
        for (size_t i = 0; i <= reuse_beam_until; ++i) {
            beams[i] = cache_.beams[i];
        }
        // Replay every edge crossing the cutoff with the same scoring as the main beam.
        for (size_t pos = 0; pos < reuse_beam_until; ++pos) {
            const auto& nodes = lattice_from[pos];
            if (beams[pos].empty() || dag.normalized_input[pos] == '\'' ||
                std::none_of(nodes.begin(), nodes.end(), [&](const auto& node) {
                    return node.end > reuse_beam_until;
                })) continue;
            node_lms.resize(nodes.size());
            if (sys_dict) {
                for (size_t j = 0; j < nodes.size(); ++j) {
                    if (nodes[j].end > reuse_beam_until) {
                        node_lms[j] = sys_dict->prepare_node_lm(nodes[j].word, static_cast<float>(nodes[j].unigram_score));
                    }
                }
            }
            for (const auto& st : beams[pos]) {
                const auto ctx = sys_dict ? sys_dict->prepare_ngram_context(st.prev2_word, st.last_word)
                                          : BinaryDictionary::NgramContextSlice{};
                size_t full_span_count = 0;
                for (size_t j = 0; j < nodes.size(); ++j) {
                    const auto& node = nodes[j];
                    if (node.end <= reuse_beam_until || (pos == 0 && node.end == n && ++full_span_count > 12)) continue;
                    const auto ng = sys_dict
                        ? sys_dict->score_ngram_sliced(ctx, node_lms[j])
                        : NgramScoreResult{static_cast<float>(node.unigram_score), NgramHitLevel::Fallback};
                    const double user_bg = user_db_.lookup_user_bigram_boost(st.last_word, node.word, now_sec);
                    beams[node.end].push_back(extend_beam(st, node, pos, ng, user_bg));
                }
            }
        }
    } else {
        beams[0].push_back(BeamState{0, 0.0, "", "", init_prev2_ctx, init_ctx, 0});
    }

    for (size_t pos = reuse_beam_until; pos < n; ++pos) {
        if (beams[pos].empty()) continue;

        auto& beam = beams[pos];
        std::sort(beam.begin(), beam.end(), [](const BeamState& a, const BeamState& b) {
            return a.score > b.score;
        });
        std::vector<BeamState> pruned;
        pruned.reserve(std::min(beam.size(), kBeamWidth));
        seen_hist.clear();
        for (auto& st : beam) {
            uint64_t h = BinaryDictionary::hash_pair(st.prev2_word, st.last_word);
            if (seen_hist.insert(h).second) {
                pruned.push_back(std::move(st));
                if (pruned.size() >= kBeamWidth) break;
            }
        }
        beam = std::move(pruned);

        if (dag.normalized_input[pos] == '\'') {
            for (const auto& st : beam) {
                BeamState next = st;
                next.pos = pos + 1;
                beams[pos + 1].push_back(std::move(next));
            }
            continue;
        }

        const auto& nodes = lattice_from[pos];
        if (nodes.empty()) continue;

        // Precompute unigram LM & word_hash ONCE per node (instead of kBeamWidth times!)
        node_lms.resize(nodes.size());
        if (sys_dict) {
            for (size_t j = 0; j < nodes.size(); ++j) {
                node_lms[j] = sys_dict->prepare_node_lm(nodes[j].word, static_cast<float>(nodes[j].unigram_score));
            }
        }

        size_t full_span_beam_count = 0;
        for (const auto& st : beam) {
            full_span_beam_count = 0;
            BinaryDictionary::NgramContextSlice ctx_slice;
            if (sys_dict) {
                ctx_slice = sys_dict->prepare_ngram_context(st.prev2_word, st.last_word);
            }
            for (size_t j = 0; j < nodes.size(); ++j) {
                const auto& node = nodes[j];
                // Step 3a collects ALL 220 exact full-span matches directly; cap Beam Search at top 12 full-span nodes for speed!
                if (pos == 0 && node.end == n && ++full_span_beam_count > 12) continue;
                NgramScoreResult ng = sys_dict
                    ? sys_dict->score_ngram_sliced(ctx_slice, node_lms[j])
                    : NgramScoreResult{static_cast<float>(node.unigram_score), NgramHitLevel::Fallback};
                double user_bg = user_db_.lookup_user_bigram_boost(st.last_word, node.word, now_sec);
                beams[node.end].push_back(extend_beam(st, node, pos, ng, user_bg));
            }
        }
    }

    // Update incremental session cache ONLY when input is long enough for future reuse (n >= kSafetyLookback)
    // Avoids deep-copying lattice_from & beams on short/medium inputs (< 36 chars), saving both CPU and ~4MB heap RAM!
    if (locked_spans.empty() && n >= kSafetyLookback) {
        cache_.raw_input = std::string(raw_input);
        cache_.prev_context = init_ctx;
        cache_.prev2_context = init_prev2_ctx;
        cache_.config_sig = cfg_sig;
        cache_.lattice_from = lattice_from;
        cache_.beams = beams;
    }

    // Step 3: Collect, Rerank & Fuse Multi-Source Candidates
    std::vector<CandidateItem> results;
    std::unordered_set<std::string> seen_text;

    auto push_candidate = [&](CandidateItem item) {
        if (item.text.empty()) return;
        if (!seen_text.insert(item.text).second) return;
        results.push_back(std::move(item));
    };

    std::vector<CandidateItem> top_full;

    // 3a. Exact full-span dictionary matches (preserve Rime-Ice 2026 ordering; do NOT let legacy ARPA unigram re-shuffle!)
    bool has_zero_pen_exact_cn = false;
    double best_zero_pen_cn_score = -1e9;
    for (const auto& node : lattice_from[0]) {
        if (node.end == n && node.extra_bonus >= -0.5 &&
            node.source != CandidateSource::English && node.source != CandidateSource::Raw) {
            has_zero_pen_exact_cn = true;
            double zsc = node.unigram_score + node.extra_bonus + 0.35;
            if (zsc > best_zero_pen_cn_score) best_zero_pen_cn_score = zsc;
        }
    }

    bool has_exact_full_cn = false;
    double best_exact_cn_score = -1e9;
    for (const auto& node : lattice_from[0]) {
        if (node.end == n) {
            double ctx_bg_bonus = 0.0;
            if (init_ctx != "<s>") {
                NgramScoreResult ng = lexicon_.score_ngram(init_prev2_ctx, init_ctx, node.word, static_cast<float>(node.unigram_score));
                if (ng.level == NgramHitLevel::Trigram) {
                    ctx_bg_bonus = 1.15;
                } else if (ng.level == NgramHitLevel::Bigram) {
                    ctx_bg_bonus = 0.75;
                }
            }
            double user_bg = user_db_.lookup_user_bigram_boost(init_ctx, node.word, now_sec);
            double sc = node.unigram_score + node.extra_bonus + user_bg + ctx_bg_bonus + 0.35;
            // If a strong zero-penalty exact phrase already exists (e.g. 输入法), skip weaker typo-only full matches
            // so clean prefix phrases (输入) stay at #2 — but KEEP typo recoveries that genuinely beat obscure words
            // (e.g. pengyu -> 朋友 beats 彭玉, zhida -> 知道 beats 之大, jintan -> 今天 beats 金坛)!
            if (has_zero_pen_exact_cn && node.extra_bonus <= -1.5 && sc < best_zero_pen_cn_score - 0.10 &&
                node.source != CandidateSource::English && node.source != CandidateSource::Raw) {
                continue;
            }
            if (node.source != CandidateSource::English && node.source != CandidateSource::Raw) {
                has_exact_full_cn = true;
                if (sc > best_exact_cn_score) best_exact_cn_score = sc;
            }
            bool is_typo = (node.extra_bonus <= -1.5 && node.source != CandidateSource::English && node.source != CandidateSource::Raw);
            top_full.push_back(CandidateItem{
                node.word, node.word, node.source == CandidateSource::English ? "EN" : "", node.pinyin_key, sc, n, node.source, is_typo
            });
        }
    }

    // 3b. Full-sentence Viterbi hypotheses (provide rich N-best full sentences for 4+ char inputs!)
    auto& final_beam = beams[n];
    std::sort(final_beam.begin(), final_beam.end(), [](const BeamState& a, const BeamState& b) {
        return a.score > b.score;
    });
    if (!final_beam.empty()) {
        double best_beam_sc = final_beam[0].score;
        bool is_long_input = (n >= 7);
        size_t beam_cap = (!locked_spans.empty()) ? 5
                        : (is_long_input ? (has_exact_full_cn ? 3 : 4) : (has_exact_full_cn ? 1 : 2));
        double score_window = is_long_input ? 1.6 : 0.65;
        size_t best_word_count = final_beam[0].word_count;
        size_t added_beams = 0;
        std::unordered_set<std::string> seen_beam_text;
        for (size_t i = 0; i < final_beam.size() && added_beams < beam_cap; ++i) {
            const auto& st = final_beam[i];
            if (!seen_beam_text.insert(st.text).second) continue;
            // Suppress chopped-up nonsensical multi-word compositions when a cleaner shorter-word-count sentence already won
            if (added_beams > 0 && st.word_count > best_word_count + 2 && st.score < best_beam_sc - 0.8) {
                continue;
            }
            // For short inputs with exact dictionary phrase(s) (e.g. 输入法/可能/怎么),
            // only allow a multi-word Beam composition if it genuinely beats the top exact phrase!
            if (!is_long_input && has_exact_full_cn && locked_spans.empty() && st.word_count > 1 && st.score <= best_exact_cn_score) {
                continue;
            }
            if (added_beams > 0 && st.score < best_beam_sc - score_window) {
                break;
            }
            top_full.push_back(CandidateItem{
                st.text, st.text, "", st.pinyin_key, st.score, n,
                st.word_count > 1 ? CandidateSource::Sentence : CandidateSource::SystemDict
            });
            ++added_beams;
        }
    }

    // 3c. English exact & prefix candidates (polite Chinese-first ranking unless explicitly uppercase / non-pinyin)
    if (config.english_mixed && raw_input.size() >= 2 && is_pure_ascii_alpha_num(raw_input)) {
        bool has_explicit_upper = false;
        bool has_digit = false;
        for (char c : raw_input) {
            unsigned char uc = static_cast<unsigned char>(c);
            if (std::isupper(uc)) has_explicit_upper = true;
            if (std::isdigit(uc)) has_digit = true;
        }

        // Gather existing Chinese candidate score anchors so English never hijacks 2-letter abbrevs (e.g. dd -> DDoS)
        std::vector<double> cn_scores;
        for (const auto& c : top_full) {
            if (c.source != CandidateSource::English && c.source != CandidateSource::Raw) {
                cn_scores.push_back(c.score);
            }
        }
        std::sort(cn_scores.begin(), cn_scores.end(), std::greater<double>());
        bool has_chinese = !cn_scores.empty();
        double top_cn = has_chinese ? cn_scores[0] : -20.0;
        double third_cn = has_chinese ? cn_scores[std::min<size_t>(cn_scores.size() - 1, 2)] : -20.0;
        double fourth_cn = has_chinese ? cn_scores[std::min<size_t>(cn_scores.size() - 1, 3)] : -20.0;
        bool pure_pinyin = (n > 0) && can_segment_as_pure_pinyin(dag, 0, n);

        std::string lower_raw = to_lower_ascii(raw_input);
        std::vector<LexiconEntry> en_matches;
        lexicon_.lookup_english_prefix(lower_raw, 5, en_matches);
        int prefix_emitted = 0;
        for (const auto& em : en_matches) {
            std::string display = em.word;
            if (!raw_input.empty() && std::isupper(static_cast<unsigned char>(raw_input[0])) && !display.empty()) {
                display[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(display[0])));
            }
            bool exact_en = (to_lower_ascii(em.word) == lower_raw);

            // Never suggest English prefix completions (e.g. dd -> DDoS) on 2-letter lowercase input
            if (!exact_en && !has_explicit_upper && !has_digit && raw_input.size() < 3) {
                continue;
            }
            if (!exact_en && has_chinese && !has_explicit_upper && !has_digit && prefix_emitted >= 2) {
                continue;
            }

            double en_score = -10.0;
            if (has_explicit_upper || has_digit || !has_chinese) {
                en_score = exact_en ? -1.5 : -6.5;
            } else if (exact_en) {
                if (pure_pinyin) {
                    // Pure-pinyin lowercase words (you, women, he, me, man, can, ai):
                    // NEVER steal slot #2 from common Chinese homophones (又/由/游); place politely at #5+
                    en_score = fourth_cn - 0.05;
                } else if (raw_input.size() <= 4) {
                    // Non-pinyin 2-4 char lowercase (yes, bus, has, mac): Chinese #1, exact English #2 (or #4 for 2-char)
                    if (raw_input.size() <= 2) {
                        en_score = third_cn - 0.05;
                    } else if (cn_scores.size() >= 2) {
                        double mid = 0.5 * (cn_scores[0] + cn_scores[1]);
                        en_score = (mid < cn_scores[0] - 1e-4) ? mid : (cn_scores[0] - 0.01);
                    } else {
                        en_score = top_cn - 0.1;
                    }
                } else {
                    // 5+ char non-pinyin exact English (python, macos, github, swift, docker)
                    en_score = std::max(-2.0, top_cn + 1.5);
                }
            } else {
                // 3+ char prefix completion when Chinese exists: never outrank top 3 Chinese candidates
                en_score = std::min(-10.0, third_cn - 2.0);
                ++prefix_emitted;
            }

            top_full.push_back(CandidateItem{
                display, display, "EN", "", en_score, n, CandidateSource::English
            });
        }
    }

    std::sort(top_full.begin(), top_full.end(), [](const CandidateItem& a, const CandidateItem& b) {
        return a.score > b.score;
    });

    // Deduplicate top_full before optional neural/coherence reranking
    std::vector<CandidateItem> dedup_full;
    std::unordered_set<std::string> seen_full;
    for (auto& c : top_full) {
        if (seen_full.insert(c.text).second) dedup_full.push_back(std::move(c));
    }

    // 3d. Pluggable On-Device Reranker Hook (for long inputs >= 6 chars, Top-8 candidates, 4ms budget guard)
    if (config.reranker_enabled && reranker_ && n >= 6 && dedup_full.size() >= 2) {
        size_t k = std::min<size_t>(dedup_full.size(), 8);
        std::vector<std::string> texts;
        texts.reserve(k);
        for (size_t i = 0; i < k; ++i) texts.push_back(dedup_full[i].text);

        auto t0 = std::chrono::steady_clock::now();
        auto deltas = reranker_->score_candidates(prev_context_char, texts);
        auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
        if (elapsed_us <= 4000 && deltas.size() == k) {
            for (size_t i = 0; i < k; ++i) {
                    const double score = dedup_full[i].score + deltas[i];
                    if (std::isfinite(score)) dedup_full[i].score = score;
                }
            std::sort(dedup_full.begin(), dedup_full.begin() + static_cast<ptrdiff_t>(k),
                      [](const CandidateItem& a, const CandidateItem& b) { return a.score > b.score; });
        }
    }

    for (auto& c : dedup_full) push_candidate(std::move(c));

    // 3e. Longest-prefix phrase candidates (prefer clean full-pinyin prefixes over noisy abbrev prefixes!)
    std::vector<LatticeNode> prefix_nodes;
    for (const auto& node : lattice_from[0]) {
        if (node.end < n && node.end > 0 && node.extra_bonus >= -1.2) {
            prefix_nodes.push_back(node);
        }
    }
    if (prefix_nodes.empty()) {
        for (const auto& node : lattice_from[0]) {
            if (node.end < n && node.end > 0) prefix_nodes.push_back(node);
        }
    }
    std::sort(prefix_nodes.begin(), prefix_nodes.end(), [](const LatticeNode& a, const LatticeNode& b) {
        if (a.end != b.end) return a.end > b.end;
        return (a.unigram_score + a.extra_bonus) > (b.unigram_score + b.extra_bonus);
    });
    for (size_t i = 0; i < std::min<size_t>(prefix_nodes.size(), 60); ++i) {
        const auto& pn = prefix_nodes[i];
        push_candidate(CandidateItem{
            pn.word, pn.word, "", pn.pinyin_key, pn.unigram_score + pn.extra_bonus - 2.0, pn.end, pn.source
        });
    }

    if (results.empty() || (config.english_mixed && raw_input.size() >= 2)) {
        push_candidate(CandidateItem{
            std::string(raw_input), std::string(raw_input), "", "", -100.0, n, CandidateSource::Raw
        });
    }

    return results;
}

} // namespace flowime
