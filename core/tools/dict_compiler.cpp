#include "flowime/lexicon.hpp"
#include "flowime/pinyin.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;
using namespace flowime;

namespace {

std::string trim(std::string_view s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return std::string(s.substr(b, e - b));
}

bool contains_cjk(std::string_view s) {
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0xE4 && c <= 0xE9 && i + 2 < s.size()) return true;
    }
    return false;
}

bool is_ascii_pinyin(std::string_view s) {
    if (s.empty()) return false;
    bool alpha = false;
    for (char c : s) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalpha(uc)) alpha = true;
        else if (c != ' ' && c != '\'' && c != '-') return false;
    }
    return alpha;
}

std::string strip_tone_pinyin(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c < 0x80) {
            if ((c >= 'a' && c <= 'z') || c == ' ') out.push_back(static_cast<char>(c));
            else if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
            ++i;
            continue;
        }
        uint32_t cp = 0;
        size_t adv = 1;
        if ((c & 0xE0) == 0xC0 && i + 1 < raw.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(raw[i + 1]) & 0x3F);
            adv = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < raw.size()) {
            cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(raw[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(raw[i + 2]) & 0x3F);
            adv = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < raw.size()) {
            adv = 4;
        }
        switch (cp) {
            case 0x0101: case 0x00E1: case 0x01CE: case 0x00E0: out.push_back('a'); break;
            case 0x0113: case 0x00E9: case 0x011B: case 0x00E8: case 0x00EA: out.push_back('e'); break;
            case 0x012B: case 0x00ED: case 0x01D0: case 0x00EC: out.push_back('i'); break;
            case 0x014D: case 0x00F3: case 0x01D2: case 0x00F2: out.push_back('o'); break;
            case 0x016B: case 0x00FA: case 0x01D4: case 0x00F9: out.push_back('u'); break;
            case 0x01D6: case 0x01D8: case 0x01DA: case 0x01DC: case 0x00FC: out.push_back('v'); break;
            case 0x0144: case 0x0148: case 0x01F9: out.push_back('n'); break;
            case 0x1E3F: out.push_back('m'); break;
            default: break;
        }
        i += adv;
    }
    return PinyinProcessor::normalize_pinyin(out);
}

std::vector<std::string> split_utf8_chars(std::string_view text) {
    std::vector<std::string> chars;
    for (size_t i = 0; i < text.size(); ) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        size_t len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (i + len > text.size()) break;
        chars.emplace_back(text.substr(i, len));
        i += len;
    }
    return chars;
}

float freq_to_log10(double freq) {
    if (freq <= 0.0) return -6.8f;
    double lp = std::log10((freq + 1.0) / 5.0e8);
    if (lp < -8.5) lp = -8.5;
    if (lp > -1.2) lp = -1.2;
    return static_cast<float>(lp);
}

void print_usage() {
    std::cout << "FlowIME Lexicon & Language Model Compiler (dict_compiler)\n"
              << "Usage:\n"
              << "  dict_compiler build <entries.tsv> <bigrams.tsv> <english.tsv> <output.fdict>\n"
              << "  dict_compiler build-full --rime-dir <dir> [--extra-entries <tsv>] [--extra-english <tsv>]\n"
              << "                           [--arpa <lm_sc.arpa>] [--max-bigrams N] [--max-trigrams N] --out <base.fdict>\n"
              << "  dict_compiler import <base.fdict> <source(.txt|.tsv|.dict.yaml|.scel)> <output.fpack>\n"
              << "  dict_compiler inspect <dict.fdict> [pinyin_query]\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }
    std::string cmd = argv[1];

    if (cmd == "build" && argc == 6) {
        std::string entries_path = argv[2];
        std::string bigrams_path = argv[3];
        std::string english_path = argv[4];
        std::string out_path = argv[5];

        std::vector<RawDictEntry> entries;
        std::vector<RawBigramEntry> bigrams;
        std::vector<std::pair<std::string, float>> english;

        {
            std::ifstream ifs(entries_path);
            if (!ifs.is_open()) {
                std::cerr << "Failed to open entries: " << entries_path << "\n";
                return 1;
            }
            std::string line;
            while (std::getline(ifs, line)) {
                if (line.empty() || line[0] == '#') continue;
                std::stringstream ss(line);
                std::string word, py, ws;
                if (std::getline(ss, word, '\t') && std::getline(ss, py, '\t')) {
                    float w = -3.0f;
                    if (std::getline(ss, ws, '\t') && !ws.empty()) {
                        try { w = std::stof(ws); } catch (...) {}
                    }
                    entries.push_back(RawDictEntry{word, py, w});
                }
            }
        }

        if (bigrams_path != "-") {
            std::ifstream ifs(bigrams_path);
            std::string line;
            while (std::getline(ifs, line)) {
                if (line.empty() || line[0] == '#') continue;
                std::stringstream ss(line);
                std::string p, c, ws;
                if (std::getline(ss, p, '\t') && std::getline(ss, c, '\t') && std::getline(ss, ws, '\t')) {
                    try {
                        bigrams.push_back(RawBigramEntry{p, c, std::stof(ws), 0.0f});
                    } catch (...) {}
                }
            }
        }

        if (english_path != "-") {
            std::ifstream ifs(english_path);
            std::string line;
            while (std::getline(ifs, line)) {
                if (line.empty() || line[0] == '#') continue;
                std::stringstream ss(line);
                std::string word, ws;
                if (std::getline(ss, word, '\t')) {
                    float w = -2.0f;
                    if (std::getline(ss, ws, '\t') && !ws.empty()) {
                        try { w = std::stof(ws); } catch (...) {}
                    }
                    english.emplace_back(word, w);
                }
            }
        }

        if (!BinaryDictionary::compile_to_file(out_path, std::move(entries), std::move(bigrams), std::move(english))) {
            std::cerr << "Compilation failed!\n";
            return 1;
        }
        BinaryDictionary verify;
        verify.load(out_path, true);
        std::cout << "Built " << out_path << " successfully: "
                  << verify.entry_count() << " entries, "
                  << verify.bigram_count() << " bigrams.\n";
        return 0;
    }

    if (cmd == "build-full") {
        std::string rime_dir, wanxiang_dir, extra_entries, extra_english, arpa_path, out_path;
        std::string profile = "desktop";
        size_t max_bigrams = 850000;
        size_t max_trigrams = 400000;
        size_t max_initials = 450000;
        bool explicit_bg = false, explicit_tg = false;

        for (int i = 2; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--rime-dir" && i + 1 < argc) rime_dir = argv[++i];
            else if (arg == "--wanxiang-dir" && i + 1 < argc) wanxiang_dir = argv[++i];
            else if (arg == "--extra-entries" && i + 1 < argc) extra_entries = argv[++i];
            else if (arg == "--extra-english" && i + 1 < argc) extra_english = argv[++i];
            else if (arg == "--arpa" && i + 1 < argc) arpa_path = argv[++i];
            else if (arg == "--profile" && i + 1 < argc) profile = argv[++i];
            else if (arg == "--max-bigrams" && i + 1 < argc) { max_bigrams = std::stoull(argv[++i]); explicit_bg = true; }
            else if (arg == "--max-trigrams" && i + 1 < argc) { max_trigrams = std::stoull(argv[++i]); explicit_tg = true; }
            else if (arg == "--out" && i + 1 < argc) out_path = argv[++i];
        }

        const bool is_mobile = (profile == "mobile");
        if (is_mobile) {
            if (!explicit_bg) max_bigrams = 320000;
            if (!explicit_tg) max_trigrams = 120000;
            max_initials = 160000;
        } else {
            // Desktop budget: 2.6M unified Rime-Ice + Wanxiang lexicon + 1.2M Bigrams + 500k Trigrams + 450k Initials index
            if (!explicit_bg) max_bigrams = 1200000;
            if (!explicit_tg) max_trigrams = 500000;
            max_initials = 450000;
        }

        if (rime_dir.empty() || out_path.empty()) {
            print_usage();
            return 1;
        }

        auto t_start = std::chrono::steady_clock::now();

        // In-memory G2P lookup table (word/char -> (best_pinyin, best_weight))
        std::unordered_map<std::string, std::pair<std::string, float>> g2p_table;
        g2p_table.reserve(150000);

        std::vector<RawDictEntry> entries;
        entries.reserve(is_mobile ? 600000 : 2700000);
        std::unordered_set<std::string> vocab_words;
        vocab_words.reserve(is_mobile ? 600000 : 2700000);
        vocab_words.insert("<s>");
        vocab_words.insert("</s>");

        auto register_g2p = [&](const std::string& w, const std::string& py, float score) {
            auto it = g2p_table.find(w);
            if (it == g2p_table.end() || score > it->second.second) {
                g2p_table[w] = {py, score};
            }
        };

        auto annotate_word = [&](std::string_view word) -> std::string {
            auto it_whole = g2p_table.find(std::string(word));
            if (it_whole != g2p_table.end()) return it_whole->second.first;
            auto chars = split_utf8_chars(word);
            if (chars.empty()) return "";
            std::string res;
            size_t i = 0;
            while (i < chars.size()) {
                bool ok = false;
                size_t max_w = std::min<size_t>(4, chars.size() - i);
                for (size_t wlen = max_w; wlen >= 1; --wlen) {
                    std::string sub;
                    for (size_t k = 0; k < wlen; ++k) sub += chars[i + k];
                    auto it = g2p_table.find(sub);
                    if (it != g2p_table.end()) {
                        if (!res.empty()) res.push_back(' ');
                        res += it->second.first;
                        i += wlen;
                        ok = true;
                        break;
                    }
                }
                if (!ok) return "";
            }
            return res;
        };

        auto load_rime_yaml = [&](const std::string& file_path, float default_weight, bool allow_g2p) {
            std::ifstream ifs(file_path);
            if (!ifs.is_open()) {
                std::cout << "  [skip] not found: " << file_path << "\n";
                return;
            }
            bool in_header = true;
            std::string line;
            size_t loaded = 0, annotated = 0;
            while (std::getline(ifs, line)) {
                std::string t = trim(line);
                if (t.empty() || t[0] == '#') continue;
                if (in_header) {
                    if (t == "...") in_header = false;
                    continue;
                }
                std::vector<std::string> cols;
                size_t start = 0;
                while (true) {
                    size_t tab = t.find('\t', start);
                    if (tab == std::string::npos) {
                        cols.push_back(trim(std::string_view(t).substr(start)));
                        break;
                    }
                    cols.push_back(trim(std::string_view(t).substr(start, tab - start)));
                    start = tab + 1;
                }
                if (cols.empty() || !contains_cjk(cols[0])) continue;

                std::string word = cols[0];
                std::string py;
                float weight = default_weight;

                if (cols.size() >= 2 && is_ascii_pinyin(cols[1])) {
                    py = PinyinProcessor::normalize_pinyin(cols[1]);
                    if (cols.size() >= 3 && !cols[2].empty()) {
                        try {
                            double raw_f = std::stod(cols[2]);
                            if (!std::isfinite(raw_f)) continue;
                            // Rime-Ice ext.dict.yaml assigns flat freq=100 to all 339k modern 3+ char words;
                            // preserve default_weight (-5.4) so real modern words beat noisy char-by-char compositions!
                            weight = (allow_g2p && raw_f <= 100.0) ? default_weight : freq_to_log10(raw_f);
                        } catch (...) {}
                    }
                } else {
                    if (!allow_g2p) continue;
                    py = annotate_word(word);
                    if (py.empty()) continue;
                    ++annotated;
                    if (cols.size() >= 2 && !cols[1].empty()) {
                        try {
                            double raw_f = std::stod(cols[1]);
                            if (!std::isfinite(raw_f)) continue;
                            weight = (raw_f <= 100.0) ? default_weight : freq_to_log10(raw_f);
                        } catch (...) {}
                    }
                }

                if (!py.empty()) {
                    entries.push_back(RawDictEntry{word, py, weight});
                    vocab_words.insert(word);
                    if (!allow_g2p) register_g2p(word, py, weight);
                    ++loaded;
                }
            }
            std::cout << "  [rime] " << fs::path(file_path).filename().string()
                      << ": +" << loaded << " entries (auto-annotated: " << annotated << ")\n";
        };

        std::cout << "==> Loading Rime-Ice dictionaries (profile=" << profile << ") from " << rime_dir << "...\n";
        load_rime_yaml(rime_dir + "/cn_dicts/8105.dict.yaml", -5.2f, false);
        load_rime_yaml(rime_dir + "/cn_dicts/base.dict.yaml", -4.8f, false);
        if (!is_mobile) {
            load_rime_yaml(rime_dir + "/cn_dicts/ext.dict.yaml", -6.15f, true);

            // Track already-loaded (word, pinyin) pairs so Wanxiang + Tencent strictly fill gaps without duplicating or disturbing base weights!
            std::unordered_set<std::string> seen_pairs;
            seen_pairs.reserve(entries.size() * 2 + 100000);
            for (const auto& e : entries) {
                seen_pairs.insert(e.word + "\t" + e.pinyin);
            }

            // Layer 2 & 3: Wanxiang (amzxyz/rime_wanxiang) — 51K full GBK+Ext-A~G single chars + 1.65M frequency-calibrated modern words & place names
            if (!wanxiang_dir.empty() && fs::exists(wanxiang_dir)) {
                std::cout << "==> Merging Wanxiang Chinese dictionaries from " << wanxiang_dir << "...\n";

                auto load_wanxiang_zi = [&](const std::string& file_path) {
                    std::ifstream ifs(file_path);
                    if (!ifs.is_open()) return;
                    bool in_header = true;
                    std::string line;
                    std::unordered_map<std::string, double> zi_best_freq;
                    zi_best_freq.reserve(60000);
                    while (std::getline(ifs, line)) {
                        std::string t = trim(line);
                        if (t.empty() || t[0] == '#') continue;
                        if (in_header) { if (t == "...") in_header = false; continue; }
                        size_t t1 = t.find('\t');
                        if (t1 == std::string::npos) continue;
                        std::string word = trim(std::string_view(t).substr(0, t1));
                        if (!contains_cjk(word)) continue;
                        size_t t2 = t.find('\t', t1 + 1);
                        std::string raw_py = trim(std::string_view(t).substr(t1 + 1, t2 == std::string::npos ? std::string::npos : t2 - t1 - 1));
                        std::string py = strip_tone_pinyin(raw_py);
                        if (py.empty() || py.find(' ') != std::string::npos) continue;
                        double rf = 1.0;
                        if (t2 != std::string::npos) {
                            try { rf = std::stod(trim(std::string_view(t).substr(t2 + 1))); } catch (...) {}
                        }
                        if (!std::isfinite(rf)) continue;
                        std::string pk = word + "\t" + py;
                        auto it = zi_best_freq.find(pk);
                        if (it == zi_best_freq.end() || rf > it->second) zi_best_freq[pk] = rf;
                    }
                    size_t added = 0;
                    for (const auto& [pk, rf] : zi_best_freq) {
                        if (!seen_pairs.insert(pk).second) continue;
                        size_t tab = pk.find('\t');
                        std::string word = pk.substr(0, tab);
                        std::string py = pk.substr(tab + 1);
                        float w = (rf >= 10.0) ? -8.20f : -8.80f;
                        entries.push_back(RawDictEntry{word, py, w});
                        vocab_words.insert(word);
                        register_g2p(word, py, w);
                        ++added;
                    }
                    std::cout << "  [wanxiang] zi.dict.yaml: +" << added << " rare/GBK/Ext-A~G single chars\n";
                };

                auto load_wanxiang_words = [&](const std::string& file_path, size_t min_chars, float min_w, float max_w) {
                    std::ifstream ifs(file_path);
                    if (!ifs.is_open()) return;
                    bool in_header = true;
                    std::string line;
                    size_t added = 0;
                    while (std::getline(ifs, line)) {
                        std::string t = trim(line);
                        if (t.empty() || t[0] == '#') continue;
                        if (in_header) { if (t == "...") in_header = false; continue; }
                        size_t t1 = t.find('\t');
                        if (t1 == std::string::npos) continue;
                        std::string word = trim(std::string_view(t).substr(0, t1));
                        if (!contains_cjk(word)) continue;
                        size_t nchars = split_utf8_chars(word).size();
                        if (nchars < min_chars || nchars > 12) continue;
                        size_t t2 = t.find('\t', t1 + 1);
                        std::string raw_py = trim(std::string_view(t).substr(t1 + 1, t2 == std::string::npos ? std::string::npos : t2 - t1 - 1));
                        std::string py = strip_tone_pinyin(raw_py);
                        if (py.empty()) continue;
                        std::string pk = word + "\t" + py;
                        if (!seen_pairs.insert(pk).second) continue;
                        double rf = 10.0;
                        if (t2 != std::string::npos) {
                            try { rf = std::stod(trim(std::string_view(t).substr(t2 + 1))); } catch (...) {}
                        }
                        if (!std::isfinite(rf)) continue;
                        float w = freq_to_log10(std::max(1.0, rf * 25.0));
                        if (nchars == 2 && rf < 15.0) w = std::min(w, -7.15f);
                        w = std::max(min_w, std::min(max_w, w));
                        entries.push_back(RawDictEntry{word, py, w});
                        vocab_words.insert(word);
                        ++added;
                    }
                    std::cout << "  [wanxiang] " << fs::path(file_path).filename().string() << ": +" << added << " unique entries\n";
                };

                load_wanxiang_zi(wanxiang_dir + "/zi.dict.yaml");
                load_wanxiang_words(wanxiang_dir + "/jichu.dict.yaml", 2, -7.15f, -5.85f);
                load_wanxiang_words(wanxiang_dir + "/duoyin.dict.yaml", 2, -6.50f, -5.60f);
                load_wanxiang_words(wanxiang_dir + "/cuoyin.dict.yaml", 2, -6.60f, -5.80f);
                load_wanxiang_words(wanxiang_dir + "/diming.dict.yaml", 3, -6.90f, -6.30f);
            }

            // Fill any remaining 3+ char idioms/phrases from Rime-Ice tencent.dict.yaml without duplicating Wanxiang!
            {
                std::ifstream ifs(rime_dir + "/cn_dicts/tencent.dict.yaml");
                if (ifs.is_open()) {
                    bool in_header = true;
                    std::string line;
                    size_t added = 0;
                    while (std::getline(ifs, line)) {
                        std::string t = trim(line);
                        if (t.empty() || t[0] == '#') continue;
                        if (in_header) { if (t == "...") in_header = false; continue; }
                        size_t t1 = t.find('\t');
                        std::string word = (t1 == std::string::npos) ? t : trim(std::string_view(t).substr(0, t1));
                        if (!contains_cjk(word)) continue;
                        std::string py = annotate_word(word);
                        if (py.empty()) continue;
                        std::string pk = word + "\t" + py;
                        if (!seen_pairs.insert(pk).second) continue;
                        entries.push_back(RawDictEntry{word, py, -6.85f});
                        vocab_words.insert(word);
                        ++added;
                    }
                    std::cout << "  [rime] tencent.dict.yaml: +" << added << " additional unique entries\n";
                }
            }
        } else {
            // Mobile profile: prune base.dict to top 320k highest-frequency entries for <35MB total footprint
            if (entries.size() > 320000) {
                std::nth_element(entries.begin(), entries.begin() + 320000, entries.end(),
                                 [](const RawDictEntry& a, const RawDictEntry& b) { return a.weight > b.weight; });
                entries.resize(320000);
                vocab_words.clear();
                vocab_words.insert("<s>");
                vocab_words.insert("</s>");
                for (const auto& e : entries) vocab_words.insert(e.word);
            }
        }

        // Optional curated starter entries: ONLY add entries NOT already covered by Rime-Ice 2026
        // (prevents synthetic starter weights from corrupting Rime-Ice's real corpus frequencies!)
        if (!extra_entries.empty() && fs::exists(extra_entries)) {
            std::unordered_set<std::string> existing_pairs;
            existing_pairs.reserve(entries.size());
            for (const auto& e : entries) {
                existing_pairs.insert(e.word + "\t" + e.pinyin);
            }
            std::ifstream ifs(extra_entries);
            std::string line;
            size_t c = 0;
            while (std::getline(ifs, line)) {
                if (line.empty() || line[0] == '#') continue;
                std::stringstream ss(line);
                std::string word, py, ws;
                if (std::getline(ss, word, '\t') && std::getline(ss, py, '\t')) {
                    std::string norm_py = PinyinProcessor::normalize_pinyin(py);
                    if (existing_pairs.find(word + "\t" + norm_py) != existing_pairs.end()) {
                        continue;
                    }
                    float w = -4.6f;
                    if (std::getline(ss, ws, '\t') && !ws.empty()) {
                        try { w = std::stof(ws); } catch (...) {}
                    }
                    w = std::min(w, -4.2f);
                    entries.push_back(RawDictEntry{word, norm_py, w});
                    existing_pairs.insert(word + "\t" + norm_py);
                    vocab_words.insert(word);
                    ++c;
                }
            }
            std::cout << "  [extra] merged " << c << " missing/override entries (preserved Rime-Ice 2026 weights).\n";
        }

        // Everyday conversational frequency calibration (fixes notorious 8105/base corpus quirks like 级>几, 此>>词, 派>排, 答不出来>打不出来)
        {
            static const std::unordered_map<std::string, float> kDailyOverrides = {
                {"几\tji", -1.95f}, {"机\tji", -2.05f}, {"记\tji", -2.15f}, {"及\tji", -2.20f},
                {"级\tji", -2.35f}, {"集\tji", -2.40f},
                {"词\tci", -2.10f}, {"次\tci", -2.12f}, {"此\tci", -2.25f},
                {"排\tpai", -2.30f}, {"拍\tpai", -2.35f}, {"派\tpai", -2.45f},
                {"打不出来\tda bu chu lai", -4.85f},
                {"等等\tdeng deng", -2.85f},
                {"微信输入法\twei xin shu ru fa", -3.20f},
                {"搜狗输入法\tsou gou shu ru fa", -3.30f},
                {"是的\tshi de", -2.95f},
                {"好的\thao de", -2.90f},
                {"真的\tzhen de", -2.95f},
                {"差不多\tcha bu duo", -3.20f},
                {"没问题\tmei wen ti", -3.15f},
                {"不好意思\tbu hao yi si", -3.10f},
                {"没关系\tmei guan xi", -3.15f},
                {"确实\tque shi", -3.10f},
            };
            for (auto& e : entries) {
                auto it = kDailyOverrides.find(e.word + "\t" + e.pinyin);
                if (it != kDailyOverrides.end()) {
                    e.weight = it->second;
                }
            }
        }

        // Load English vocabulary (Rime-Ice en_dicts + curated tech terms)
        std::vector<std::pair<std::string, float>> english;
        auto load_en_yaml = [&](const std::string& file_path) {
            std::ifstream ifs(file_path);
            if (!ifs.is_open()) return;
            bool in_header = true;
            std::string line;
            size_t loaded = 0;
            while (std::getline(ifs, line)) {
                std::string t = trim(line);
                if (t.empty() || t[0] == '#') continue;
                if (in_header) {
                    if (t == "...") in_header = false;
                    continue;
                }
                size_t tab = t.find('\t');
                std::string word = (tab == std::string::npos) ? t : trim(std::string_view(t).substr(0, tab));
                if (word.size() < 2 || word.size() > 32) continue;
                bool pure_ascii = true;
                for (unsigned char ch : word) {
                    if (ch >= 128 || ch == ' ') { pure_ascii = false; break; }
                }
                if (!pure_ascii) continue;
                english.emplace_back(word, -3.5f);
                ++loaded;
            }
            std::cout << "  [en] " << fs::path(file_path).filename().string() << ": +" << loaded << " words\n";
        };
        load_en_yaml(rime_dir + "/en_dicts/en.dict.yaml");
        load_en_yaml(rime_dir + "/en_dicts/en_ext.dict.yaml");
        if (!extra_english.empty() && fs::exists(extra_english)) {
            std::ifstream ifs(extra_english);
            std::string line;
            while (std::getline(ifs, line)) {
                if (line.empty() || line[0] == '#') continue;
                std::stringstream ss(line);
                std::string w, ws;
                if (std::getline(ss, w, '\t')) {
                    float sc = -1.5f;
                    if (std::getline(ss, ws, '\t') && !ws.empty()) {
                        try { sc = std::stof(ws); } catch (...) {}
                    }
                    english.emplace_back(w, sc);
                }
            }
        }

        // Stream ARPA Bigram / Trigram language model
        std::vector<RawUnigramLM> unigram_lms;
        std::vector<RawBigramEntry> bigrams;
        std::vector<RawTrigramEntry> trigrams;
        std::unordered_map<std::string, float> arpa_unigram_scores;

        if (!arpa_path.empty() && fs::exists(arpa_path)) {
            std::cout << "==> Streaming ARPA language model: " << arpa_path << "...\n";
            std::ifstream ifs(arpa_path);
            std::string line;
            int section = 0; // 1=1-grams, 2=2-grams, 3=3-grams
            unigram_lms.reserve(250000);
            bigrams.reserve(std::min<size_t>(max_bigrams * 2, 2000000));
            trigrams.reserve(std::min<size_t>(max_trigrams * 2, 1200000));

            while (std::getline(ifs, line)) {
                if (line.empty()) continue;
                if (line[0] == '\\') {
                    if (line.rfind("\\1-grams:", 0) == 0) section = 1;
                    else if (line.rfind("\\2-grams:", 0) == 0) section = 2;
                    else if (line.rfind("\\3-grams:", 0) == 0) section = 3;
                    else if (line.rfind("\\end\\", 0) == 0) break;
                    else section = 0;
                    continue;
                }
                if (section == 0) continue;

                // Fast tab/space tokenization
                const char* p = line.c_str();
                char* endptr = nullptr;
                float lp = std::strtof(p, &endptr);
                if (endptr == p) continue;
                while (*endptr == '\t' || *endptr == ' ') ++endptr;

                // Split ngram tokens before optional tab+bow
                const char* tab2 = std::strchr(endptr, '\t');
                std::string_view ngram_sv = tab2 ? std::string_view(endptr, static_cast<size_t>(tab2 - endptr))
                                                 : std::string_view(endptr);
                while (!ngram_sv.empty() && (ngram_sv.back() == '\r' || ngram_sv.back() == '\n' || ngram_sv.back() == ' ')) {
                    ngram_sv.remove_suffix(1);
                }
                float bow = 0.0f;
                if (tab2) {
                    bow = std::strtof(tab2 + 1, nullptr);
                }

                if (section == 1) {
                    std::string w(ngram_sv);
                    if (vocab_words.find(w) != vocab_words.end()) {
                        unigram_lms.push_back(RawUnigramLM{w, lp, bow});
                        arpa_unigram_scores[w] = lp;
                    }
                } else if (section == 2) {
                    size_t sp = ngram_sv.find(' ');
                    if (sp == std::string_view::npos) continue;
                    std::string w1(ngram_sv.substr(0, sp));
                    std::string w2(ngram_sv.substr(sp + 1));
                    if (vocab_words.find(w1) != vocab_words.end() && vocab_words.find(w2) != vocab_words.end()) {
                        bigrams.push_back(RawBigramEntry{std::move(w1), std::move(w2), lp, bow});
                    }
                } else if (section == 3) {
                    size_t sp1 = ngram_sv.find(' ');
                    if (sp1 == std::string_view::npos) continue;
                    size_t sp2 = ngram_sv.find(' ', sp1 + 1);
                    if (sp2 == std::string_view::npos) continue;
                    std::string w1(ngram_sv.substr(0, sp1));
                    std::string w2(ngram_sv.substr(sp1 + 1, sp2 - sp1 - 1));
                    std::string w3(ngram_sv.substr(sp2 + 1));
                    if (vocab_words.find(w1) != vocab_words.end() &&
                        vocab_words.find(w2) != vocab_words.end() &&
                        vocab_words.find(w3) != vocab_words.end()) {
                        trigrams.push_back(RawTrigramEntry{std::move(w1), std::move(w2), std::move(w3), lp});
                    }
                }
            }

            std::cout << "  [arpa] raw matched: " << unigram_lms.size() << " unigrams, "
                      << bigrams.size() << " bigrams, " << trigrams.size() << " trigrams\n";

            // Prune tail by JOINT log-probability (uni(w1) + logP(w2|w1)) instead of raw conditional log_prob!
            // Conditional pruning keeps hapax rare pairs with P(w2|w1)~1.0 while evicting everyday high-freq collocations.
            auto uni_lp = [&](const std::string& w) -> float {
                auto it = arpa_unigram_scores.find(w);
                return (it != arpa_unigram_scores.end()) ? it->second : -7.5f;
            };
            if (bigrams.size() > max_bigrams) {
                std::vector<std::pair<float, size_t>> scored;
                scored.reserve(bigrams.size());
                for (size_t i = 0; i < bigrams.size(); ++i) {
                    scored.emplace_back(uni_lp(bigrams[i].prev_word) + bigrams[i].log_prob, i);
                }
                std::nth_element(scored.begin(), scored.begin() + static_cast<ptrdiff_t>(max_bigrams), scored.end(),
                                 [](const auto& a, const auto& b) { return a.first > b.first; });
                std::vector<RawBigramEntry> kept;
                kept.reserve(max_bigrams);
                for (size_t i = 0; i < max_bigrams; ++i) kept.push_back(std::move(bigrams[scored[i].second]));
                bigrams = std::move(kept);
            }
            if (trigrams.size() > max_trigrams) {
                std::vector<std::pair<float, size_t>> scored;
                scored.reserve(trigrams.size());
                for (size_t i = 0; i < trigrams.size(); ++i) {
                    scored.emplace_back(uni_lp(trigrams[i].prev2_word) + uni_lp(trigrams[i].prev1_word) + trigrams[i].log_prob, i);
                }
                std::nth_element(scored.begin(), scored.begin() + static_cast<ptrdiff_t>(max_trigrams), scored.end(),
                                 [](const auto& a, const auto& b) { return a.first > b.first; });
                std::vector<RawTrigramEntry> kept;
                kept.reserve(max_trigrams);
                for (size_t i = 0; i < max_trigrams; ++i) kept.push_back(std::move(trigrams[scored[i].second]));
                trigrams = std::move(kept);
            }

            // Enrich low-default entries (e.g., tencent) with ARPA unigram probabilities where available
            for (auto& e : entries) {
                if (e.weight <= -6.4f) {
                    auto it = arpa_unigram_scores.find(e.word);
                    if (it != arpa_unigram_scores.end() && it->second > e.weight) {
                        e.weight = it->second;
                    }
                }
            }
        }

        // Modern conversational & productivity Bigram calibration (bridges legacy news ARPA gaps)
        {
            static const std::pair<const char*, const char*> kModernBigrams[] = {
                {"早上", "九点"}, {"早上", "八点"}, {"早上", "七点"}, {"早上", "十点"},
                {"明天", "早上"}, {"明天", "下午"}, {"明天", "晚上"}, {"今天", "晚上"},
                {"下午", "有"}, {"有", "会议"}, {"八点", "半"}, {"九点", "半"},
                {"今天", "天气"}, {"数据库", "表格"}, {"数据库", "查询"}, {"数据库", "索引"},
                {"微信", "输入法"}, {"搜狗", "输入法"}, {"系统", "设置"}, {"项目", "进度"},
                {"需求", "评审"}, {"版本", "发布"}, {"人工", "智能"}, {"新能源", "汽车"},
                {"确实", "是"}, {"不用", "客气"}, {"不用", "担心"}, {"不好意思", "我"},
                {"没关系", "下次"}, {"真的", "没办法"}, {"真的", "好累"}, {"真的", "忙死了"},
                {"真的", "很喜欢"}, {"这个", "方案"}, {"这个", "词库"}, {"这个", "价格"},
                {"这个", "东西"}, {"已经", "发给你"}, {"帮", "看一下"}, {"等一下", "我"},
                {"刚才", "是不是"}, {"差不多", "可以"}, {"什么时候", "出发"}, {"怎么", "用"}
            };
            for (const auto& [w1, w2] : kModernBigrams) {
                bigrams.push_back(RawBigramEntry{w1, w2, -1.15f, 0.0f});
            }
        }

        std::cout << "==> Compiling FDICT003 quantized binary package (" << profile << ") -> " << out_path << "...\n";
        CompileOptions copts;
        copts.max_initials_entries = max_initials;
        copts.build_reverse_index = !is_mobile; // Save ~8MB on mobile while preserving full lookup
        if (!BinaryDictionary::compile_to_file(
                out_path, std::move(entries), std::move(bigrams),
                std::move(english), std::move(unigram_lms), std::move(trigrams), copts)) {
            std::cerr << "Failed to compile FDICT003!\n";
            return 1;
        }

        BinaryDictionary verify;
        verify.load(out_path, true);
        auto t_end = std::chrono::steady_clock::now();
        double sec = std::chrono::duration<double>(t_end - t_start).count();
        auto fsize_mb = static_cast<double>(fs::file_size(out_path)) / (1024.0 * 1024.0);
        std::cout << "✅ Built " << out_path << " [" << profile << "] in " << sec << "s (" << fsize_mb << " MB):\n"
                  << "   Entries:    " << verify.entry_count() << " (initials idx: " << verify.initials_count() << ")\n"
                  << "   Unigram LM: " << verify.unigram_lm_count() << "\n"
                  << "   Bigrams:    " << verify.bigram_count() << "\n"
                  << "   Trigrams:   " << verify.trigram_count() << "\n"
                  << "   English:    " << verify.english_count() << "\n";
        return 0;
    }

    if (cmd == "import" && argc == 5) {
        std::string base_path = argv[2];
        std::string src_path = argv[3];
        std::string out_path = argv[4];

        auto base = std::make_shared<BinaryDictionary>();
        base->load(base_path, true);
        std::vector<std::shared_ptr<BinaryDictionary>> dicts = {base};
        PinyinAnnotator annotator(dicts);

        std::vector<RawDictEntry> entries;
        uint64_t auto_ann = 0, skipped = 0;
        std::string err;
        if (!LexiconImporter::parse_file(src_path, annotator, entries, auto_ann, skipped, err)) {
            std::cerr << "Import failed: " << err << "\n";
            return 1;
        }
        if (!BinaryDictionary::compile_to_file(out_path, entries, {})) {
            std::cerr << "Failed to write pack: " << out_path << "\n";
            return 1;
        }
        std::cout << "Imported " << entries.size() << " entries (auto-annotated: "
                  << auto_ann << ", skipped: " << skipped << ") -> " << out_path << "\n";
        return 0;
    }

    if (cmd == "inspect" && argc >= 3) {
        BinaryDictionary dict;
        if (!dict.load(argv[2], true)) {
            std::cerr << "Failed to load: " << argv[2] << "\n";
            return 1;
        }
        std::cout << "Dictionary (FDICT002): " << argv[2] << "\n"
                  << "  Entries:    " << dict.entry_count() << "\n"
                  << "  Unigram LM: " << dict.unigram_lm_count() << "\n"
                  << "  Bigrams:    " << dict.bigram_count() << "\n"
                  << "  Trigrams:   " << dict.trigram_count() << "\n"
                  << "  English:    " << dict.english_count() << "\n";
        if (argc >= 4) {
            std::vector<LexiconEntry> res;
            dict.lookup_exact(PinyinProcessor::normalize_pinyin(argv[3]), 15, res);
            std::cout << "Query [" << argv[3] << "] (" << res.size() << " results):\n";
            for (const auto& e : res) {
                std::cout << "  " << e.word << " (" << e.pinyin << ") score=" << e.weight << "\n";
            }
        }
        return 0;
    }

    print_usage();
    return 1;
}
