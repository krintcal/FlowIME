#include "flowime/lexicon.hpp"
#include "flowime/context_router.hpp"
#include "flowime/pinyin.hpp"
#include "flowime/utf8_path.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace flowime {

namespace {

constexpr char kMagic[8] = {'F','D','I','C','T','0','0','3'};
constexpr uint32_t kVersion = 3;
constexpr float kQuantScale = 2000.0f;

inline int16_t quantize_f16(float v) {
    if (!std::isfinite(v)) throw std::invalid_argument("Non-finite dictionary weight");
    const double scaled = std::round(std::clamp(static_cast<double>(v) * kQuantScale, -32767.0, 32767.0));
    return static_cast<int16_t>(scaled);
}

inline float dequantize_f16(int16_t q) {
    return static_cast<float>(q) / kQuantScale;
}

struct FDictHeader {
    char magic[8];
    uint32_t version;
    uint32_t reserved;
    uint64_t entry_count;
    uint64_t initials_count;
    uint64_t unigram_lm_count;
    uint64_t bigram_count;
    uint64_t trigram_count;
    uint64_t english_count;
    uint64_t reverse_count;
    uint64_t entries_offset;
    uint64_t initials_offset;
    uint64_t unigram_keys_offset;
    uint64_t unigram_vals_offset;
    uint64_t bigram_keys_offset;
    uint64_t bigram_vals_offset;
    uint64_t trigram_keys_offset;
    uint64_t trigram_vals_offset;
    uint64_t english_offset;
    uint64_t reverse_offset;
    uint64_t string_pool_offset;
    uint64_t string_pool_size;
};

struct FDictEntry {
    uint32_t pinyin_off;
    uint32_t word_off;
    uint16_t pinyin_len;
    uint16_t word_len;
    int16_t weight_q;
    uint16_t pad;
};

struct FDictInitialEntry {
    uint32_t initials_off;
    uint32_t entry_index;
    uint16_t initials_len;
    int16_t weight_q;
};

struct HashPairKey {
    uint64_t k1;
    uint64_t k2;
};

struct QuantLPBow {
    int16_t lp_q;
    int16_t bow_q;
};

struct FDictEnglish {
    uint32_t lower_off;
    uint32_t display_off;
    uint16_t lower_len;
    uint16_t display_len;
    int16_t weight_q;
    uint16_t pad;
};

struct FDictReverse {
    uint64_t word_hash;
    uint32_t entry_index;
    int16_t weight_q;
    uint16_t pad;
};

static_assert(sizeof(FDictEntry) == 16);
static_assert(sizeof(FDictInitialEntry) == 12);
static_assert(sizeof(HashPairKey) == 16);
static_assert(sizeof(QuantLPBow) == 4);
static_assert(sizeof(FDictEnglish) == 16);
static_assert(sizeof(FDictReverse) == 16);

bool validate_fdict(const FDictHeader& h, const uint8_t* base, size_t size) {
    uint64_t end = sizeof(FDictHeader);
    auto section = [&](uint64_t offset, uint64_t count, size_t width) {
        if (offset < end || offset % 8 != 0 || offset > size ||
            count > (size - offset) / width) return false;
        end = offset + count * width;
        return true;
    };
    if (h.entry_count > UINT32_MAX || h.string_pool_size > UINT32_MAX ||
        !section(h.entries_offset, h.entry_count, sizeof(FDictEntry)) ||
        !section(h.initials_offset, h.initials_count, sizeof(FDictInitialEntry)) ||
        !section(h.unigram_keys_offset, h.unigram_lm_count, sizeof(uint64_t)) ||
        !section(h.unigram_vals_offset, h.unigram_lm_count, sizeof(QuantLPBow)) ||
        !section(h.bigram_keys_offset, h.bigram_count, sizeof(HashPairKey)) ||
        !section(h.bigram_vals_offset, h.bigram_count, sizeof(QuantLPBow)) ||
        !section(h.trigram_keys_offset, h.trigram_count, sizeof(HashPairKey)) ||
        !section(h.trigram_vals_offset, h.trigram_count, sizeof(int16_t)) ||
        !section(h.english_offset, h.english_count, sizeof(FDictEnglish)) ||
        !section(h.reverse_offset, h.reverse_count, sizeof(FDictReverse)) ||
        !section(h.string_pool_offset, h.string_pool_size, 1)) return false;

    auto slice = [&](uint32_t offset, uint16_t length) {
        return offset <= h.string_pool_size && length <= h.string_pool_size - offset;
    };
    const auto* entries = reinterpret_cast<const FDictEntry*>(base + h.entries_offset);
    for (uint64_t i = 0; i < h.entry_count; ++i) {
        const auto& e = entries[i];
        if (!slice(e.pinyin_off, e.pinyin_len) || !slice(e.word_off, e.word_len)) return false;
    }
    const auto* initials = reinterpret_cast<const FDictInitialEntry*>(base + h.initials_offset);
    for (uint64_t i = 0; i < h.initials_count; ++i) {
        if (initials[i].entry_index >= h.entry_count ||
            !slice(initials[i].initials_off, initials[i].initials_len)) return false;
    }
    const auto* english = reinterpret_cast<const FDictEnglish*>(base + h.english_offset);
    for (uint64_t i = 0; i < h.english_count; ++i) {
        const auto& e = english[i];
        if (!slice(e.lower_off, e.lower_len) || !slice(e.display_off, e.display_len)) return false;
    }
    const auto* reverse = reinterpret_cast<const FDictReverse*>(base + h.reverse_offset);
    for (uint64_t i = 0; i < h.reverse_count; ++i) {
        if (reverse[i].entry_index >= h.entry_count) return false;
    }
    return true;
}

inline std::string_view pool_sv(const char* pool, uint32_t off, uint16_t len) {
    return std::string_view(pool + off, len);
}

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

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

bool is_ascii_pinyin_like(std::string_view s) {
    if (s.empty()) return false;
    bool has_alpha = false;
    for (char c : s) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalpha(uc)) {
            has_alpha = true;
        } else if (c != ' ' && c != '\'' && c != '-' && !std::isdigit(uc)) {
            return false;
        }
    }
    return has_alpha;
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string utf16le_to_utf8(const uint8_t* data, size_t byte_len) {
    std::string out;
    out.reserve(byte_len);
    for (size_t i = 0; i + 1 < byte_len; i += 2) {
        uint16_t u1 = static_cast<uint16_t>(data[i] | (data[i + 1] << 8));
        if (u1 == 0) break;
        if (u1 >= 0xD800 && u1 <= 0xDBFF && i + 3 < byte_len) {
            uint16_t u2 = static_cast<uint16_t>(data[i + 2] | (data[i + 3] << 8));
            if (u2 >= 0xDC00 && u2 <= 0xDFFF) {
                uint32_t cp = 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00));
                append_utf8(out, cp);
                i += 2;
                continue;
            }
        }
        append_utf8(out, u1 >= 0xD800 && u1 <= 0xDFFF ? 0xFFFDu : u1);
    }
    return out;
}

uint16_t read_u16le(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

float calibrate_raw_weight(float raw_w) {
    if (raw_w <= 0.0f) return raw_w;
    // Calibrate user-pack / THUOCL / Sogou frequencies onto a realistic [-4.6, -2.1] scale
    // so curated domain words compete fairly with Rime-Ice general vocabulary.
    double lp = std::log10((static_cast<double>(raw_w) + 50.0) / 1.0e7);
    if (lp < -4.8) lp = -4.8;
    if (lp > -2.1) lp = -2.1;
    return static_cast<float>(lp);
}

float parse_text_weight(const std::string& text, float fallback) {
    try {
        const float raw = std::stof(text);
        return std::isfinite(raw) ? calibrate_raw_weight(raw) : raw;
    } catch (const std::out_of_range&) {
        return std::numeric_limits<float>::quiet_NaN();
    } catch (const std::invalid_argument&) {
        return fallback;
    }
}

} // namespace

uint64_t BinaryDictionary::fnv1a_64(std::string_view s) {
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : s) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash;
}

uint64_t BinaryDictionary::hash_pair(std::string_view a, std::string_view b) {
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : a) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    hash ^= 0x1Fu;
    hash *= 1099511628211ULL;
    for (unsigned char c : b) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash;
}

BinaryDictionary::~BinaryDictionary() {
    unload();
}

bool BinaryDictionary::load(const std::string& path, bool is_system) {
    unload();
    void* mem = nullptr;
    size_t sz = 0;

#ifdef _WIN32
    auto wpath = utf8_to_fs_path(path);
    HANDLE hFile = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart < static_cast<LONGLONG>(sizeof(FDictHeader)) ||
        static_cast<uint64_t>(fileSize.QuadPart) > std::numeric_limits<size_t>::max()) {
        CloseHandle(hFile);
        return false;
    }
    sz = static_cast<size_t>(fileSize.QuadPart);
    HANDLE hMap = CreateFileMappingW(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!hMap) {
        CloseHandle(hFile);
        return false;
    }
    mem = MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 0);
    if (!mem) {
        CloseHandle(hMap);
        CloseHandle(hFile);
        return false;
    }
    win_file_handle_ = hFile;
    win_map_handle_ = hMap;
#else
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;

    struct stat st{};
    if (::fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(sizeof(FDictHeader)) ||
        static_cast<uint64_t>(st.st_size) > std::numeric_limits<size_t>::max()) {
        ::close(fd);
        return false;
    }

    sz = static_cast<size_t>(st.st_size);
    mem = ::mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mem == MAP_FAILED) {
        ::close(fd);
        return false;
    }
    // Tell XNU/OS VM that FDICT binary searches are random-access so it doesn't fault
    // unnecessary 64KB-256KB sequential read-ahead pages into resident memory (RSS).
    ::madvise(mem, sz, MADV_RANDOM);
    fd_ = fd;
#endif

    const auto* hdr = reinterpret_cast<const FDictHeader*>(mem);
    if (std::memcmp(hdr->magic, kMagic, 8) != 0 || hdr->version != kVersion ||
        !validate_fdict(*hdr, static_cast<const uint8_t*>(mem), sz)) {
        mapped_data_ = mem;
        mapped_size_ = sz;
        unload();
        return false;
    }

    mapped_data_ = mem;
    mapped_size_ = sz;
    path_ = path;
    is_system_ = is_system;

    entry_count_ = hdr->entry_count;
    initials_count_ = hdr->initials_count;
    unigram_lm_count_ = hdr->unigram_lm_count;
    bigram_count_ = hdr->bigram_count;
    trigram_count_ = hdr->trigram_count;
    en_count_ = hdr->english_count;
    reverse_count_ = hdr->reverse_count;

    const auto* base = reinterpret_cast<const uint8_t*>(mem);
    entries_ptr_ = base + hdr->entries_offset;
    initials_index_ptr_ = base + hdr->initials_offset;
    unigram_keys_ptr_ = base + hdr->unigram_keys_offset;
    unigram_vals_ptr_ = base + hdr->unigram_vals_offset;
    bigram_keys_ptr_ = base + hdr->bigram_keys_offset;
    bigram_vals_ptr_ = base + hdr->bigram_vals_offset;
    trigram_keys_ptr_ = base + hdr->trigram_keys_offset;
    trigram_vals_ptr_ = base + hdr->trigram_vals_offset;
    english_ptr_ = base + hdr->english_offset;
    reverse_ptr_ = base + hdr->reverse_offset;
    string_pool_ = reinterpret_cast<const char*>(base + hdr->string_pool_offset);
    string_pool_size_ = static_cast<size_t>(hdr->string_pool_size);

    // For UserPacks (non-system extension packs), build a compact lexicographically sorted word index
    // (~4 bytes/entry, ~396 KB for 99k pack) so post-commit Next-Word Prediction works automatically
    // for every specialty pack without changing the FDICT003 binary format!
    sorted_word_indices_.clear();
    if (!is_system_ && entry_count_ > 0 && entry_count_ <= 500000) {
        const auto* entries = reinterpret_cast<const FDictEntry*>(entries_ptr_);
        sorted_word_indices_.resize(static_cast<size_t>(entry_count_));
        for (uint32_t i = 0; i < static_cast<uint32_t>(entry_count_); ++i) {
            sorted_word_indices_[i] = i;
        }
        std::sort(sorted_word_indices_.begin(), sorted_word_indices_.end(), [&](uint32_t a, uint32_t b) {
            auto wa = pool_sv(string_pool_, entries[a].word_off, entries[a].word_len);
            auto wb = pool_sv(string_pool_, entries[b].word_off, entries[b].word_len);
            if (wa != wb) return wa < wb;
            return entries[a].weight_q > entries[b].weight_q;
        });
    }
    return true;
}

void BinaryDictionary::unload() {
    sorted_word_indices_.clear();
    sorted_word_indices_.shrink_to_fit();
#ifdef _WIN32
    if (mapped_data_ != nullptr) {
        UnmapViewOfFile(mapped_data_);
        mapped_data_ = nullptr;
        mapped_size_ = 0;
    }
    if (win_map_handle_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(win_map_handle_));
        win_map_handle_ = nullptr;
    }
    if (win_file_handle_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(win_file_handle_));
        win_file_handle_ = nullptr;
    }
#else
    if (mapped_data_ != nullptr) {
        ::munmap(mapped_data_, mapped_size_);
        mapped_data_ = nullptr;
        mapped_size_ = 0;
    }
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
#endif
    entry_count_ = 0;
    initials_count_ = 0;
    unigram_lm_count_ = 0;
    bigram_count_ = 0;
    trigram_count_ = 0;
    en_count_ = 0;
    reverse_count_ = 0;
    string_pool_ = nullptr;
}

void BinaryDictionary::lookup_exact(std::string_view pinyin, size_t max_results, std::vector<LexiconEntry>& out) const {
    if (!mapped_data_ || entry_count_ == 0 || pinyin.empty()) return;
    const auto* entries = reinterpret_cast<const FDictEntry*>(entries_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(entry_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        auto mid_py = pool_sv(string_pool_, entries[mid].pinyin_off, entries[mid].pinyin_len);
        if (mid_py < pinyin) lo = mid + 1;
        else hi = mid;
    }

    size_t added = 0;
    for (size_t i = lo; i < static_cast<size_t>(entry_count_) && added < max_results; ++i) {
        auto py = pool_sv(string_pool_, entries[i].pinyin_off, entries[i].pinyin_len);
        if (py != pinyin) break;
        auto wd = pool_sv(string_pool_, entries[i].word_off, entries[i].word_len);
        out.push_back(LexiconEntry{
            std::string(wd),
            std::string(py),
            dequantize_f16(entries[i].weight_q),
            is_system_ ? CandidateSource::SystemDict : CandidateSource::UserPack
        });
        ++added;
    }
}

void BinaryDictionary::lookup_initials(std::string_view initials, size_t max_results, std::vector<LexiconEntry>& out) const {
    if (!mapped_data_ || initials_count_ == 0 || initials.empty()) return;
    const auto* idx = reinterpret_cast<const FDictInitialEntry*>(initials_index_ptr_);
    const auto* entries = reinterpret_cast<const FDictEntry*>(entries_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(initials_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        auto mid_ini = pool_sv(string_pool_, idx[mid].initials_off, idx[mid].initials_len);
        if (mid_ini < initials) lo = mid + 1;
        else hi = mid;
    }

    size_t added = 0;
    for (size_t i = lo; i < static_cast<size_t>(initials_count_) && added < max_results; ++i) {
        auto ini = pool_sv(string_pool_, idx[i].initials_off, idx[i].initials_len);
        if (ini != initials) break;
        const auto& e = entries[idx[i].entry_index];
        auto py = pool_sv(string_pool_, e.pinyin_off, e.pinyin_len);
        auto wd = pool_sv(string_pool_, e.word_off, e.word_len);
        out.push_back(LexiconEntry{
            std::string(wd),
            std::string(py),
            dequantize_f16(e.weight_q),
            is_system_ ? CandidateSource::SystemDict : CandidateSource::UserPack
        });
        ++added;
    }
}

void BinaryDictionary::lookup_english_prefix(std::string_view prefix_lower, size_t max_results, std::vector<LexiconEntry>& out) const {
    if (!mapped_data_ || en_count_ == 0 || prefix_lower.empty()) return;
    const auto* en = reinterpret_cast<const FDictEnglish*>(english_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(en_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        auto mid_lo = pool_sv(string_pool_, en[mid].lower_off, en[mid].lower_len);
        if (mid_lo < prefix_lower) lo = mid + 1;
        else hi = mid;
    }

    std::vector<LexiconEntry> matches;
    for (size_t i = lo; i < static_cast<size_t>(en_count_) && matches.size() < 64; ++i) {
        auto lw = pool_sv(string_pool_, en[i].lower_off, en[i].lower_len);
        if (lw.size() < prefix_lower.size() || lw.compare(0, prefix_lower.size(), prefix_lower) != 0) break;
        auto disp = pool_sv(string_pool_, en[i].display_off, en[i].display_len);
        matches.push_back(LexiconEntry{
            std::string(disp), "", dequantize_f16(en[i].weight_q), CandidateSource::English
        });
    }
    std::sort(matches.begin(), matches.end(), [&](const LexiconEntry& a, const LexiconEntry& b) {
        bool ae = to_lower_ascii(a.word) == prefix_lower;
        bool be = to_lower_ascii(b.word) == prefix_lower;
        if (ae != be) return ae;
        return a.weight > b.weight;
    });
    for (size_t i = 0; i < std::min(matches.size(), max_results); ++i) {
        out.push_back(std::move(matches[i]));
    }
}

bool BinaryDictionary::lookup_english_exact(std::string_view lower_word, LexiconEntry& out) const {
    if (!mapped_data_ || en_count_ == 0 || lower_word.empty()) return false;
    const auto* en = reinterpret_cast<const FDictEnglish*>(english_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(en_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        auto mid_lo = pool_sv(string_pool_, en[mid].lower_off, en[mid].lower_len);
        if (mid_lo < lower_word) lo = mid + 1;
        else hi = mid;
    }
    if (lo < static_cast<size_t>(en_count_)) {
        auto lw = pool_sv(string_pool_, en[lo].lower_off, en[lo].lower_len);
        if (lw == lower_word) {
            auto disp = pool_sv(string_pool_, en[lo].display_off, en[lo].display_len);
            out = LexiconEntry{std::string(disp), "", dequantize_f16(en[lo].weight_q), CandidateSource::English};
            return true;
        }
    }
    return false;
}

bool BinaryDictionary::lookup_unigram_lm(std::string_view word, float& out_log_prob, float& out_bow) const {
    if (!mapped_data_ || unigram_lm_count_ == 0 || word.empty()) return false;
    uint64_t wh = fnv1a_64(word);
    const auto* keys = reinterpret_cast<const uint64_t*>(unigram_keys_ptr_);
    const auto* vals = reinterpret_cast<const QuantLPBow*>(unigram_vals_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(unigram_lm_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (keys[mid] < wh) lo = mid + 1;
        else hi = mid;
    }
    if (lo < static_cast<size_t>(unigram_lm_count_) && keys[lo] == wh) {
        out_log_prob = dequantize_f16(vals[lo].lp_q);
        out_bow = dequantize_f16(vals[lo].bow_q);
        return true;
    }
    return false;
}

bool BinaryDictionary::lookup_bigram(std::string_view prev_word, std::string_view curr_word, float& out_log_prob, float* out_bow) const {
    if (!mapped_data_ || bigram_count_ == 0 || prev_word.empty() || curr_word.empty()) return false;
    uint64_t ph = fnv1a_64(prev_word);
    uint64_t ch = fnv1a_64(curr_word);
    const auto* keys = reinterpret_cast<const HashPairKey*>(bigram_keys_ptr_);
    const auto* vals = reinterpret_cast<const QuantLPBow*>(bigram_vals_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(bigram_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (keys[mid].k1 < ph || (keys[mid].k1 == ph && keys[mid].k2 < ch)) lo = mid + 1;
        else hi = mid;
    }
    if (lo < static_cast<size_t>(bigram_count_) && keys[lo].k1 == ph && keys[lo].k2 == ch) {
        out_log_prob = dequantize_f16(vals[lo].lp_q);
        if (out_bow) *out_bow = dequantize_f16(vals[lo].bow_q);
        return true;
    }
    return false;
}

bool BinaryDictionary::lookup_trigram(std::string_view prev2_word, std::string_view prev1_word, std::string_view curr_word, float& out_log_prob) const {
    if (!mapped_data_ || trigram_count_ == 0 || prev2_word.empty() || prev1_word.empty() || curr_word.empty()) return false;
    uint64_t ctx2 = hash_pair(prev2_word, prev1_word);
    uint64_t ch = fnv1a_64(curr_word);
    const auto* keys = reinterpret_cast<const HashPairKey*>(trigram_keys_ptr_);
    const auto* vals = reinterpret_cast<const int16_t*>(trigram_vals_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(trigram_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (keys[mid].k1 < ctx2 || (keys[mid].k1 == ctx2 && keys[mid].k2 < ch)) lo = mid + 1;
        else hi = mid;
    }
    if (lo < static_cast<size_t>(trigram_count_) && keys[lo].k1 == ctx2 && keys[lo].k2 == ch) {
        out_log_prob = dequantize_f16(vals[lo]);
        return true;
    }
    return false;
}

NgramScoreResult BinaryDictionary::score_ngram(
    std::string_view prev2_word,
    std::string_view prev1_word,
    std::string_view curr_word,
    float fallback_unigram
) const {
    float lp = 0.0f;

    if (!prev2_word.empty() && !prev1_word.empty() && lookup_trigram(prev2_word, prev1_word, curr_word, lp)) {
        return NgramScoreResult{lp, NgramHitLevel::Trigram};
    }

    if (!prev1_word.empty() && lookup_bigram(prev1_word, curr_word, lp, nullptr)) {
        float bg_bow = 0.0f;
        if (!prev2_word.empty()) {
            float dummy = 0.0f;
            if (!lookup_bigram(prev2_word, prev1_word, dummy, &bg_bow)) bg_bow = 0.0f;
        }
        return NgramScoreResult{lp + bg_bow, NgramHitLevel::Bigram};
    }

    float uni_lp = fallback_unigram;
    float dummy_bow = 0.0f;
    bool hit_uni = lookup_unigram_lm(curr_word, uni_lp, dummy_bow);
    if (hit_uni) {
        // Prioritize modern 2026 Rime-Ice frequencies (72%) over legacy 2010s ARPA unigram (28%)
        uni_lp = 0.72f * fallback_unigram + 0.28f * uni_lp;
    }

    float ctx_bow = 0.0f;
    if (!prev1_word.empty() && prev1_word != "<s>") {
        float p_lp = 0.0f;
        if (!lookup_unigram_lm(prev1_word, p_lp, ctx_bow)) ctx_bow = -0.45f;
        if (!prev2_word.empty()) {
            float bg_lp = 0.0f, bg_bow = 0.0f;
            if (lookup_bigram(prev2_word, prev1_word, bg_lp, &bg_bow)) ctx_bow += bg_bow;
        }
    }

    return NgramScoreResult{uni_lp + ctx_bow, hit_uni ? NgramHitLevel::Unigram : NgramHitLevel::Fallback};
}

BinaryDictionary::NgramContextSlice BinaryDictionary::prepare_ngram_context(
    std::string_view prev2_word,
    std::string_view prev1_word
) const {
    NgramContextSlice ctx;
    if (!mapped_data_ || prev1_word.empty()) return ctx;

    // 1. Pre-locate contiguous trigram slice [tg_lo, tg_hi) for (prev2_word, prev1_word)
    if (!prev2_word.empty() && trigram_count_ > 0) {
        uint64_t ctx2 = hash_pair(prev2_word, prev1_word);
        const auto* tg_keys = reinterpret_cast<const HashPairKey*>(trigram_keys_ptr_);
        size_t lo = 0, hi = static_cast<size_t>(trigram_count_);
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (tg_keys[mid].k1 < ctx2) lo = mid + 1;
            else hi = mid;
        }
        size_t end = lo;
        while (end < static_cast<size_t>(trigram_count_) && tg_keys[end].k1 == ctx2) ++end;
        ctx.tg_lo = lo;
        ctx.tg_hi = end;
    }

    // 2. Pre-locate contiguous bigram slice [bg_lo, bg_hi) for prev1_word
    if (bigram_count_ > 0) {
        uint64_t ph = fnv1a_64(prev1_word);
        const auto* bg_keys = reinterpret_cast<const HashPairKey*>(bigram_keys_ptr_);
        size_t lo = 0, hi = static_cast<size_t>(bigram_count_);
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (bg_keys[mid].k1 < ph) lo = mid + 1;
            else hi = mid;
        }
        size_t hi2 = static_cast<size_t>(bigram_count_);
        size_t lo2 = lo;
        while (lo2 < hi2) {
            size_t mid = lo2 + (hi2 - lo2) / 2;
            if (bg_keys[mid].k1 <= ph) lo2 = mid + 1;
            else hi2 = mid;
        }
        ctx.bg_lo = lo;
        ctx.bg_hi = lo2;
    }

    // 3. Precompute bigram backoff (prev2, prev1) and unigram backoff (prev1) ONCE per beam state
    if (!prev2_word.empty()) {
        float dummy = 0.0f;
        if (!lookup_bigram(prev2_word, prev1_word, dummy, &ctx.bg_bow)) ctx.bg_bow = 0.0f;
    }
    if (prev1_word != "<s>") {
        float p_lp = 0.0f;
        if (!lookup_unigram_lm(prev1_word, p_lp, ctx.ctx_bow)) ctx.ctx_bow = -0.45f;
        ctx.ctx_bow += ctx.bg_bow;
    }
    return ctx;
}

BinaryDictionary::PrecompNodeLM BinaryDictionary::prepare_node_lm(
    std::string_view curr_word,
    float fallback_unigram
) const {
    PrecompNodeLM res;
    res.word_hash = curr_word.empty() ? 0 : fnv1a_64(curr_word);
    res.blended_uni_lp = fallback_unigram;
    if (!mapped_data_ || unigram_lm_count_ == 0 || res.word_hash == 0) return res;

    const auto* keys = reinterpret_cast<const uint64_t*>(unigram_keys_ptr_);
    const auto* vals = reinterpret_cast<const QuantLPBow*>(unigram_vals_ptr_);
    size_t lo = 0, hi = static_cast<size_t>(unigram_lm_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (keys[mid] < res.word_hash) lo = mid + 1;
        else hi = mid;
    }
    if (lo < static_cast<size_t>(unigram_lm_count_) && keys[lo] == res.word_hash) {
        res.hit_uni = true;
        res.blended_uni_lp = 0.72f * fallback_unigram + 0.28f * dequantize_f16(vals[lo].lp_q);
    }
    return res;
}

NgramScoreResult BinaryDictionary::score_ngram_sliced(
    const NgramContextSlice& ctx,
    const PrecompNodeLM& node_lm
) const {
    uint64_t ch = node_lm.word_hash;
    if (ch != 0) {
        if (ctx.tg_lo < ctx.tg_hi) {
            const auto* tg_keys = reinterpret_cast<const HashPairKey*>(trigram_keys_ptr_);
            const auto* tg_vals = reinterpret_cast<const int16_t*>(trigram_vals_ptr_);
            size_t lo = ctx.tg_lo, hi = ctx.tg_hi;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if (tg_keys[mid].k2 < ch) lo = mid + 1;
                else hi = mid;
            }
            if (lo < ctx.tg_hi && tg_keys[lo].k2 == ch) {
                return NgramScoreResult{dequantize_f16(tg_vals[lo]), NgramHitLevel::Trigram};
            }
        }
        if (ctx.bg_lo < ctx.bg_hi) {
            const auto* bg_keys = reinterpret_cast<const HashPairKey*>(bigram_keys_ptr_);
            const auto* bg_vals = reinterpret_cast<const QuantLPBow*>(bigram_vals_ptr_);
            size_t lo = ctx.bg_lo, hi = ctx.bg_hi;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if (bg_keys[mid].k2 < ch) lo = mid + 1;
                else hi = mid;
            }
            if (lo < ctx.bg_hi && bg_keys[lo].k2 == ch) {
                return NgramScoreResult{dequantize_f16(bg_vals[lo].lp_q) + ctx.bg_bow, NgramHitLevel::Bigram};
            }
        }
    }
    return NgramScoreResult{node_lm.blended_uni_lp + ctx.ctx_bow, node_lm.hit_uni ? NgramHitLevel::Unigram : NgramHitLevel::Fallback};
}

bool BinaryDictionary::has_word(std::string_view word) const {
    if (!mapped_data_ || reverse_count_ == 0 || word.empty()) return false;
    uint64_t wh = fnv1a_64(word);
    const auto* rev = reinterpret_cast<const FDictReverse*>(reverse_ptr_);
    const auto* entries = reinterpret_cast<const FDictEntry*>(entries_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(reverse_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (rev[mid].word_hash < wh) lo = mid + 1;
        else hi = mid;
    }
    for (size_t i = lo; i < static_cast<size_t>(reverse_count_) && rev[i].word_hash == wh; ++i) {
        const auto& e = entries[rev[i].entry_index];
        if (pool_sv(string_pool_, e.word_off, e.word_len) == word) {
            return true;
        }
    }
    return false;
}

bool BinaryDictionary::lookup_word_pinyin(std::string_view word, std::string& out_pinyin) const {
    if (!mapped_data_ || reverse_count_ == 0) return false;
    uint64_t wh = fnv1a_64(word);
    const auto* rev = reinterpret_cast<const FDictReverse*>(reverse_ptr_);
    const auto* entries = reinterpret_cast<const FDictEntry*>(entries_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(reverse_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (rev[mid].word_hash < wh) lo = mid + 1;
        else hi = mid;
    }
    bool found = false;
    int16_t best_w = std::numeric_limits<int16_t>::min();
    for (size_t i = lo; i < static_cast<size_t>(reverse_count_) && rev[i].word_hash == wh; ++i) {
        const auto& e = entries[rev[i].entry_index];
        if (pool_sv(string_pool_, e.word_off, e.word_len) == word) {
            // Pick the highest-frequency standard pronunciation instead of alphabetically-first polyphone (e.g. 血 -> xue, not xie!)
            if (!found || e.weight_q > best_w) {
                best_w = e.weight_q;
                out_pinyin = std::string(pool_sv(string_pool_, e.pinyin_off, e.pinyin_len));
                found = true;
            }
        }
    }
    return found;
}

void BinaryDictionary::predict_next_words(
    std::string_view prev_word,
    size_t max_results,
    std::vector<std::pair<std::string, float>>& out
) const {
    if (!mapped_data_ || bigram_count_ == 0 || reverse_count_ == 0 || prev_word.empty() || max_results == 0) {
        return;
    }
    uint64_t ph = fnv1a_64(prev_word);
    const auto* keys = reinterpret_cast<const HashPairKey*>(bigram_keys_ptr_);
    const auto* vals = reinterpret_cast<const QuantLPBow*>(bigram_vals_ptr_);

    size_t lo = 0, hi = static_cast<size_t>(bigram_count_);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (keys[mid].k1 < ph) lo = mid + 1;
        else hi = mid;
    }
    if (lo >= static_cast<size_t>(bigram_count_) || keys[lo].k1 != ph) return;

    struct CandHash {
        uint64_t k2;
        float lp;
    };
    std::vector<CandHash> bucket;
    for (size_t i = lo; i < static_cast<size_t>(bigram_count_) && keys[i].k1 == ph; ++i) {
        bucket.push_back(CandHash{keys[i].k2, dequantize_f16(vals[i].lp_q)});
        if (bucket.size() >= 256) break;
    }
    if (bucket.empty()) return;

    const auto* rev = reinterpret_cast<const FDictReverse*>(reverse_ptr_);
    const auto* entries = reinterpret_cast<const FDictEntry*>(entries_ptr_);

    std::unordered_set<std::string> seen;
    std::vector<std::pair<std::string, float>> resolved;
    size_t scan_lim = std::min<size_t>(bucket.size(), max_results * 6);
    std::partial_sort(bucket.begin(), bucket.begin() + static_cast<ptrdiff_t>(scan_lim), bucket.end(),
                      [](const CandHash& a, const CandHash& b) { return a.lp > b.lp; });

    for (size_t i = 0; i < scan_lim && resolved.size() < max_results * 3; ++i) {
        uint64_t wh = bucket[i].k2;
        size_t rlo = 0, rhi = static_cast<size_t>(reverse_count_);
        while (rlo < rhi) {
            size_t mid = rlo + (rhi - rlo) / 2;
            if (rev[mid].word_hash < wh) rlo = mid + 1;
            else rhi = mid;
        }
        if (rlo < static_cast<size_t>(reverse_count_) && rev[rlo].word_hash == wh) {
            const auto& e = entries[rev[rlo].entry_index];
            auto wsv = pool_sv(string_pool_, e.word_off, e.word_len);
            if (wsv.empty() || wsv == "<s>" || wsv == "</s>" || wsv == prev_word) continue;
            if (wsv.size() == 1 && static_cast<unsigned char>(wsv[0]) < 128) continue;
            std::string w(wsv);
            if (seen.insert(w).second) {
                // Favor meaningful 2+ char phrases (e.g. 上午/下午/天气) over bare 1-char particles (的/是/在)
                float adj_lp = bucket[i].lp + (w.size() >= 6 ? 0.75f : 0.0f);
                resolved.emplace_back(std::move(w), adj_lp);
            }
        }
    }
    std::sort(resolved.begin(), resolved.end(), [](const auto& a, const auto& b) {
        return a.second > b.second;
    });
    for (size_t i = 0; i < std::min(resolved.size(), max_results); ++i) {
        out.push_back(std::move(resolved[i]));
    }
}

void BinaryDictionary::predict_prefix_continuations(
    std::string_view prev_word,
    size_t max_results,
    std::vector<std::pair<std::string, float>>& out
) const {
    // Require 2+ CJK chars (>= 6 UTF-8 bytes) so single-char particles never spam domain predictions
    if (!mapped_data_ || sorted_word_indices_.empty() || prev_word.size() < 6 || max_results == 0) {
        return;
    }
    const auto* entries = reinterpret_cast<const FDictEntry*>(entries_ptr_);

    size_t lo = 0, hi = sorted_word_indices_.size();
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const auto& e = entries[sorted_word_indices_[mid]];
        auto wsv = pool_sv(string_pool_, e.word_off, e.word_len);
        if (wsv < prev_word) lo = mid + 1;
        else hi = mid;
    }

    std::unordered_set<std::string> seen;
    std::vector<std::pair<std::string, float>> cands;
    constexpr size_t kMaxScan = 256;
    for (size_t i = lo, scanned = 0; i < sorted_word_indices_.size() && scanned < kMaxScan; ++i, ++scanned) {
        const auto& e = entries[sorted_word_indices_[i]];
        auto wsv = pool_sv(string_pool_, e.word_off, e.word_len);
        if (wsv.size() < prev_word.size() || wsv.compare(0, prev_word.size(), prev_word) != 0) break;
        if (wsv.size() <= prev_word.size()) continue;
        std::string_view suffix = wsv.substr(prev_word.size());
        if (suffix.size() < 3) continue; // at least 1 CJK char
        std::string s(suffix);
        if (seen.insert(s).second) {
            float w = dequantize_f16(e.weight_q) + (suffix.size() >= 6 ? 0.45f : 0.0f);
            cands.emplace_back(std::move(s), w);
        }
    }
    std::sort(cands.begin(), cands.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    for (size_t i = 0; i < std::min(cands.size(), max_results); ++i) {
        out.push_back(std::move(cands[i]));
    }
}

bool BinaryDictionary::compile_to_file(
    const std::string& output_path,
    std::vector<RawDictEntry> entries,
    std::vector<RawBigramEntry> bigrams,
    std::vector<std::pair<std::string, float>> english_words,
    std::vector<RawUnigramLM> unigram_lms,
    std::vector<RawTrigramEntry> trigrams,
    CompileOptions opts
) try {
    std::unordered_map<std::string, RawDictEntry> dedup;
    dedup.reserve(entries.size());
    for (auto& e : entries) {
        e.pinyin = PinyinProcessor::normalize_pinyin(e.pinyin);
        if (!std::isfinite(e.weight) || e.word.size() > UINT16_MAX || e.pinyin.size() > UINT16_MAX) return false;
        if (e.word.empty() || e.pinyin.empty()) continue;
        std::string key;
        key.reserve(e.pinyin.size() + 1 + e.word.size());
        key.append(e.pinyin);
        key.push_back('\t');
        key.append(e.word);
        auto it = dedup.find(key);
        if (it == dedup.end()) {
            dedup.emplace(std::move(key), std::move(e));
        } else if (e.weight > it->second.weight) {
            it->second.weight = e.weight;
        }
    }

    std::vector<RawDictEntry> clean_entries;
    clean_entries.reserve(dedup.size());
    for (auto& [k, v] : dedup) clean_entries.push_back(std::move(v));
    dedup.clear();

    std::sort(clean_entries.begin(), clean_entries.end(), [](const RawDictEntry& a, const RawDictEntry& b) {
        if (a.pinyin != b.pinyin) return a.pinyin < b.pinyin;
        if (a.weight != b.weight) return a.weight > b.weight;
        return a.word < b.word;
    });

    if (clean_entries.size() > UINT32_MAX) return false;
    std::string string_pool;
    string_pool.reserve(clean_entries.size() * 14);
    std::unordered_map<std::string, uint32_t> str_offsets;
    str_offsets.reserve(clean_entries.size() * 2);
    auto intern = [&](const std::string& s) -> uint32_t {
        auto it = str_offsets.find(s);
        if (it != str_offsets.end()) return it->second;
        if (s.size() > UINT32_MAX - string_pool.size()) throw std::length_error("Dictionary string pool exceeds format limits");
        uint32_t off = static_cast<uint32_t>(string_pool.size());
        string_pool.append(s);
        str_offsets.emplace(s, off);
        return off;
    };

    std::vector<FDictEntry> bin_entries;
    std::vector<FDictReverse> bin_reverse;
    bin_entries.reserve(clean_entries.size());
    if (opts.build_reverse_index) bin_reverse.reserve(clean_entries.size());

    // Select top-K entries by weight for selective initials indexing
    std::vector<uint32_t> indices_for_initials;
    indices_for_initials.reserve(clean_entries.size());
    for (uint32_t i = 0; i < clean_entries.size(); ++i) {
        const auto& e = clean_entries[i];
        uint32_t py_off = intern(e.pinyin);
        uint32_t wd_off = intern(e.word);
        int16_t wq = quantize_f16(e.weight);

        bin_entries.push_back(FDictEntry{
            py_off, wd_off,
            static_cast<uint16_t>(e.pinyin.size()),
            static_cast<uint16_t>(e.word.size()),
            wq, 0
        });
        if (opts.build_reverse_index) {
            bin_reverse.push_back(FDictReverse{fnv1a_64(e.word), i, wq, 0});
        }
        indices_for_initials.push_back(i);
    }

    if (indices_for_initials.size() > opts.max_initials_entries) {
        std::nth_element(
            indices_for_initials.begin(),
            indices_for_initials.begin() + static_cast<ptrdiff_t>(opts.max_initials_entries),
            indices_for_initials.end(),
            [&](uint32_t a, uint32_t b) { return clean_entries[a].weight > clean_entries[b].weight; }
        );
        indices_for_initials.resize(opts.max_initials_entries);
    }

    std::vector<FDictInitialEntry> bin_initials;
    bin_initials.reserve(indices_for_initials.size());
    for (uint32_t idx : indices_for_initials) {
        const auto& e = clean_entries[idx];
        std::string ini = PinyinProcessor::to_initials(e.pinyin);
        if (ini.size() > UINT16_MAX) return false;
        uint32_t ini_off = intern(ini);
        bin_initials.push_back(FDictInitialEntry{
            ini_off, idx, static_cast<uint16_t>(ini.size()), quantize_f16(e.weight)
        });
    }

    std::sort(bin_initials.begin(), bin_initials.end(), [&](const FDictInitialEntry& a, const FDictInitialEntry& b) {
        auto sa = pool_sv(string_pool.data(), a.initials_off, a.initials_len);
        auto sb = pool_sv(string_pool.data(), b.initials_off, b.initials_len);
        if (sa != sb) return sa < sb;
        return a.weight_q > b.weight_q;
    });

    std::sort(bin_reverse.begin(), bin_reverse.end(), [](const FDictReverse& a, const FDictReverse& b) {
        if (a.word_hash != b.word_hash) return a.word_hash < b.word_hash;
        return a.weight_q > b.weight_q;
    });

    // Compile Unigram LM SoA
    struct UniRec { uint64_t h; int16_t lp; int16_t bow; };
    std::vector<UniRec> uni_recs;
    uni_recs.reserve(unigram_lms.size());
    for (const auto& u : unigram_lms) {
        if (!u.word.empty()) uni_recs.push_back(UniRec{fnv1a_64(u.word), quantize_f16(u.log_prob), quantize_f16(u.bow)});
    }
    std::sort(uni_recs.begin(), uni_recs.end(), [](const UniRec& a, const UniRec& b) {
        if (a.h != b.h) return a.h < b.h;
        return a.lp > b.lp;
    });
    uni_recs.erase(std::unique(uni_recs.begin(), uni_recs.end(), [](const UniRec& a, const UniRec& b) { return a.h == b.h; }), uni_recs.end());
    std::vector<uint64_t> uni_keys;
    std::vector<QuantLPBow> uni_vals;
    uni_keys.reserve(uni_recs.size());
    uni_vals.reserve(uni_recs.size());
    for (const auto& r : uni_recs) {
        uni_keys.push_back(r.h);
        uni_vals.push_back(QuantLPBow{r.lp, r.bow});
    }
    uni_recs.clear();

    // Compile Bigram SoA
    struct BgRec { uint64_t p; uint64_t c; int16_t lp; int16_t bow; };
    std::vector<BgRec> bg_recs;
    bg_recs.reserve(bigrams.size());
    for (const auto& bg : bigrams) {
        if (!bg.prev_word.empty() && !bg.curr_word.empty()) {
            bg_recs.push_back(BgRec{fnv1a_64(bg.prev_word), fnv1a_64(bg.curr_word), quantize_f16(bg.log_prob), quantize_f16(bg.bow)});
        }
    }
    std::sort(bg_recs.begin(), bg_recs.end(), [](const BgRec& a, const BgRec& b) {
        if (a.p != b.p) return a.p < b.p;
        if (a.c != b.c) return a.c < b.c;
        return a.lp > b.lp;
    });
    bg_recs.erase(std::unique(bg_recs.begin(), bg_recs.end(), [](const BgRec& a, const BgRec& b) { return a.p == b.p && a.c == b.c; }), bg_recs.end());
    std::vector<HashPairKey> bg_keys;
    std::vector<QuantLPBow> bg_vals;
    bg_keys.reserve(bg_recs.size());
    bg_vals.reserve(bg_recs.size());
    for (const auto& r : bg_recs) {
        bg_keys.push_back(HashPairKey{r.p, r.c});
        bg_vals.push_back(QuantLPBow{r.lp, r.bow});
    }
    bg_recs.clear();

    // Compile Trigram SoA
    struct TgRec { uint64_t ctx; uint64_t c; int16_t lp; };
    std::vector<TgRec> tg_recs;
    tg_recs.reserve(trigrams.size());
    for (const auto& tg : trigrams) {
        if (!tg.prev2_word.empty() && !tg.prev1_word.empty() && !tg.curr_word.empty()) {
            tg_recs.push_back(TgRec{hash_pair(tg.prev2_word, tg.prev1_word), fnv1a_64(tg.curr_word), quantize_f16(tg.log_prob)});
        }
    }
    std::sort(tg_recs.begin(), tg_recs.end(), [](const TgRec& a, const TgRec& b) {
        if (a.ctx != b.ctx) return a.ctx < b.ctx;
        if (a.c != b.c) return a.c < b.c;
        return a.lp > b.lp;
    });
    tg_recs.erase(std::unique(tg_recs.begin(), tg_recs.end(), [](const TgRec& a, const TgRec& b) { return a.ctx == b.ctx && a.c == b.c; }), tg_recs.end());
    std::vector<HashPairKey> tg_keys;
    std::vector<int16_t> tg_vals;
    tg_keys.reserve(tg_recs.size());
    tg_vals.reserve(tg_recs.size());
    for (const auto& r : tg_recs) {
        tg_keys.push_back(HashPairKey{r.ctx, r.c});
        tg_vals.push_back(r.lp);
    }
    tg_recs.clear();

    // Compile English table
    std::vector<FDictEnglish> bin_english;
    std::unordered_map<std::string, std::pair<std::string, float>> en_dedup;
    en_dedup.reserve(english_words.size());
    for (const auto& [word, w] : english_words) {
        if (word.empty()) continue;
        if (!std::isfinite(w)) return false;
        std::string lw = to_lower_ascii(word);
        auto it = en_dedup.find(lw);
        if (it == en_dedup.end() || w > it->second.second) en_dedup[lw] = {word, w};
    }
    bin_english.reserve(en_dedup.size());
    for (const auto& [lw, pair] : en_dedup) {
        if (lw.size() > UINT16_MAX || pair.first.size() > UINT16_MAX) return false;
        bin_english.push_back(FDictEnglish{
            intern(lw), intern(pair.first),
            static_cast<uint16_t>(lw.size()),
            static_cast<uint16_t>(pair.first.size()),
            quantize_f16(pair.second), 0
        });
    }
    std::sort(bin_english.begin(), bin_english.end(), [&](const FDictEnglish& a, const FDictEnglish& b) {
        auto sa = pool_sv(string_pool.data(), a.lower_off, a.lower_len);
        auto sb = pool_sv(string_pool.data(), b.lower_off, b.lower_len);
        if (sa != sb) return sa < sb;
        return a.weight_q > b.weight_q;
    });

    auto align8 = [](uint64_t x) -> uint64_t { return (x + 7ULL) & ~7ULL; };

    FDictHeader hdr{};
    std::memcpy(hdr.magic, kMagic, 8);
    hdr.version = kVersion;
    hdr.entry_count = bin_entries.size();
    hdr.initials_count = bin_initials.size();
    hdr.unigram_lm_count = uni_keys.size();
    hdr.bigram_count = bg_keys.size();
    hdr.trigram_count = tg_keys.size();
    hdr.english_count = bin_english.size();
    hdr.reverse_count = bin_reverse.size();

    uint64_t offset = align8(sizeof(FDictHeader));
    hdr.entries_offset = offset;      offset = align8(offset + bin_entries.size() * sizeof(FDictEntry));
    hdr.initials_offset = offset;     offset = align8(offset + bin_initials.size() * sizeof(FDictInitialEntry));
    hdr.unigram_keys_offset = offset; offset = align8(offset + uni_keys.size() * sizeof(uint64_t));
    hdr.unigram_vals_offset = offset; offset = align8(offset + uni_vals.size() * sizeof(QuantLPBow));
    hdr.bigram_keys_offset = offset;  offset = align8(offset + bg_keys.size() * sizeof(HashPairKey));
    hdr.bigram_vals_offset = offset;  offset = align8(offset + bg_vals.size() * sizeof(QuantLPBow));
    hdr.trigram_keys_offset = offset; offset = align8(offset + tg_keys.size() * sizeof(HashPairKey));
    hdr.trigram_vals_offset = offset; offset = align8(offset + tg_vals.size() * sizeof(int16_t));
    hdr.english_offset = offset;      offset = align8(offset + bin_english.size() * sizeof(FDictEnglish));
    hdr.reverse_offset = offset;      offset = align8(offset + bin_reverse.size() * sizeof(FDictReverse));
    hdr.string_pool_offset = offset;
    hdr.string_pool_size = string_pool.size();

    std::ofstream ofs(utf8_to_fs_path(output_path), std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;

    auto write_padded = [&](uint64_t target_off, const void* data, size_t bytes) {
        uint64_t cur = static_cast<uint64_t>(ofs.tellp());
        while (cur < target_off) { char zero = 0; ofs.write(&zero, 1); ++cur; }
        if (bytes > 0) ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(bytes));
    };

    ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
    write_padded(hdr.entries_offset, bin_entries.data(), bin_entries.size() * sizeof(FDictEntry));
    write_padded(hdr.initials_offset, bin_initials.data(), bin_initials.size() * sizeof(FDictInitialEntry));
    write_padded(hdr.unigram_keys_offset, uni_keys.data(), uni_keys.size() * sizeof(uint64_t));
    write_padded(hdr.unigram_vals_offset, uni_vals.data(), uni_vals.size() * sizeof(QuantLPBow));
    write_padded(hdr.bigram_keys_offset, bg_keys.data(), bg_keys.size() * sizeof(HashPairKey));
    write_padded(hdr.bigram_vals_offset, bg_vals.data(), bg_vals.size() * sizeof(QuantLPBow));
    write_padded(hdr.trigram_keys_offset, tg_keys.data(), tg_keys.size() * sizeof(HashPairKey));
    write_padded(hdr.trigram_vals_offset, tg_vals.data(), tg_vals.size() * sizeof(int16_t));
    write_padded(hdr.english_offset, bin_english.data(), bin_english.size() * sizeof(FDictEnglish));
    write_padded(hdr.reverse_offset, bin_reverse.data(), bin_reverse.size() * sizeof(FDictReverse));
    write_padded(hdr.string_pool_offset, string_pool.data(), string_pool.size());

    ofs.close();
    return static_cast<bool>(ofs);
} catch (const std::invalid_argument&) {
    return false;
} catch (const std::length_error&) {
    return false;
}

// ---------- PinyinAnnotator ----------

PinyinAnnotator::PinyinAnnotator(const std::vector<std::shared_ptr<BinaryDictionary>>& dicts)
    : dicts_(dicts) {}

std::vector<std::string> PinyinAnnotator::split_utf8_chars(std::string_view text) {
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

std::string PinyinAnnotator::annotate(std::string_view chinese_text) const {
    auto lookup_any = [&](std::string_view w, std::string& out_py) -> bool {
        for (const auto& d : dicts_) {
            if (d && d->lookup_word_pinyin(w, out_py)) return true;
        }
        return false;
    };

    std::string whole_py;
    if (lookup_any(chinese_text, whole_py)) return whole_py;

    auto chars = split_utf8_chars(chinese_text);
    if (chars.empty()) return "";

    // Standard written/medical default readings for equal-weight polyphones when falling back to 1-char lookup
    static const std::unordered_map<std::string_view, std::string_view> kSingleCharDefaultPy = {
        {"血", "xue"}, {"塞", "se"},  {"重", "zhong"}, {"长", "chang"}, {"行", "xing"},
        {"降", "jiang"},{"率", "lv"},  {"秘", "mi"},    {"粘", "nian"},  {"颤", "chan"},
        {"度", "du"},  {"调", "tiao"},{"传", "chuan"}, {"正", "zheng"}, {"中", "zhong"},
        {"分", "fen"}, {"发", "fa"},  {"间", "jian"},  {"量", "liang"}, {"数", "shu"},
        {"切", "qie"}, {"结", "jie"}, {"解", "jie"},   {"压", "ya"},    {"差", "cha"},
        {"干", "gan"}, {"冠", "guan"},{"脉", "mai"},   {"脏", "zang"},  {"颈", "jing"},
        {"晕", "yun"}, {"吐", "tu"},  {"咽", "yan"},   {"便", "bian"},  {"尿", "niao"},
        {"创", "chuang"},{"供", "gong"},{"难", "nan"}, {"强", "qiang"}, {"空", "kong"},
        {"系", "xi"},  {"相", "xiang"},{"应", "ying"}, {"与", "yu"},    {"为", "wei"},
        {"着", "zhe"}, {"得", "de"},  {"地", "di"},    {"和", "he"},    {"了", "le"},
        {"曲", "qu"},  {"低", "di"},  {"性", "xing"},  {"型", "xing"},  {"气", "qi"},
        {"氧", "yang"},{"痰", "tan"}, {"泡", "pao"},   {"沫", "mo"},    {"粉", "fen"},
    };

    std::string result;
    size_t i = 0;
    while (i < chars.size()) {
        bool matched = false;
        size_t max_w = std::min<size_t>(4, chars.size() - i);
        for (size_t wlen = max_w; wlen >= 1; --wlen) {
            std::string sub;
            for (size_t k = 0; k < wlen; ++k) sub += chars[i + k];
            std::string py;
            if (wlen == 1) {
                auto it = kSingleCharDefaultPy.find(sub);
                if (it != kSingleCharDefaultPy.end()) {
                    py = std::string(it->second);
                }
            }
            if (!py.empty() || lookup_any(sub, py)) {
                if (!result.empty()) result.push_back(' ');
                result += py;
                i += wlen;
                matched = true;
                break;
            }
        }
        if (!matched) return "";
    }
    return result;
}

// ---------- LexiconImporter ----------

bool LexiconImporter::parse_file(
    const std::string& source_path,
    const PinyinAnnotator& annotator,
    std::vector<RawDictEntry>& out_entries,
    uint64_t& out_auto_annotated,
    uint64_t& out_skipped,
    std::string& out_error
) {
    out_entries.clear();
    out_auto_annotated = 0;
    out_skipped = 0;
    out_error.clear();

    std::string lower_path = to_lower_ascii(source_path);
    if (lower_path.size() >= 5 && lower_path.compare(lower_path.size() - 5, 5, ".scel") == 0) {
        return parse_scel(source_path, out_entries, out_skipped, out_error);
    }
    bool is_rime = (lower_path.size() >= 10 && lower_path.compare(lower_path.size() - 10, 10, ".dict.yaml") == 0) ||
                   (lower_path.size() >= 5 && lower_path.compare(lower_path.size() - 5, 5, ".yaml") == 0);
    return parse_text_or_rime(source_path, is_rime, annotator, out_entries, out_auto_annotated, out_skipped, out_error);
}

bool LexiconImporter::parse_scel(
    const std::string& path,
    std::vector<RawDictEntry>& out_entries,
    uint64_t& out_skipped,
    std::string& out_error
) {
    std::ifstream ifs(utf8_to_fs_path(path), std::ios::binary);
    if (!ifs.is_open()) { out_error = "无法打开 .scel 文件: " + path; return false; }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (buf.size() < 0x2628 || !(buf[0] == 0x40 && buf[1] == 0x15 && buf[2] == 0x00 && buf[3] == 0x00)) {
        out_error = "无效的搜狗 .scel 文件";
        return false;
    }

    std::unordered_map<uint16_t, std::string> py_table;
    size_t pos = 0x1544;
    while (pos + 4 <= 0x2628 && pos + 4 <= buf.size()) {
        uint16_t idx = read_u16le(buf.data() + pos);
        uint16_t len = read_u16le(buf.data() + pos + 2);
        if (len == 0 || len > 64) break;
        pos += 4;
        if (pos + len > buf.size()) break;
        py_table[idx] = PinyinProcessor::normalize_pinyin(utf16le_to_utf8(buf.data() + pos, len));
        pos += len;
    }

    pos = 0x2628;
    while (pos + 4 <= buf.size()) {
        uint16_t same_count = read_u16le(buf.data() + pos);
        uint16_t py_idx_bytes = read_u16le(buf.data() + pos + 2);
        pos += 4;
        if (pos + py_idx_bytes > buf.size()) break;

        std::string pinyin;
        bool valid_py = true;
        for (size_t k = 0; k + 1 < py_idx_bytes; k += 2) {
            auto it = py_table.find(read_u16le(buf.data() + pos + k));
            if (it == py_table.end() || it->second.empty()) { valid_py = false; break; }
            if (!pinyin.empty()) pinyin.push_back(' ');
            pinyin += it->second;
        }
        pos += py_idx_bytes;

        for (uint16_t c = 0; c < same_count && pos + 2 <= buf.size(); ++c) {
            uint16_t word_bytes = read_u16le(buf.data() + pos);
            pos += 2;
            if (pos + word_bytes > buf.size()) break;
            std::string word = utf16le_to_utf8(buf.data() + pos, word_bytes);
            pos += word_bytes;
            if (pos + 2 > buf.size()) break;
            uint16_t ext_len = read_u16le(buf.data() + pos);
            pos += 2;
            uint16_t freq = (ext_len >= 2 && pos + 2 <= buf.size()) ? read_u16le(buf.data() + pos) : 100;
            pos += ext_len;
            if (valid_py && !word.empty()) {
                out_entries.push_back(RawDictEntry{word, pinyin, calibrate_raw_weight(static_cast<float>(freq) * 100.0f)});
            } else {
                ++out_skipped;
            }
        }
    }
    return !out_entries.empty();
}

bool LexiconImporter::parse_text_or_rime(
    const std::string& path,
    bool is_rime_yaml,
    const PinyinAnnotator& annotator,
    std::vector<RawDictEntry>& out_entries,
    uint64_t& out_auto_annotated,
    uint64_t& out_skipped,
    std::string& out_error
) {
    std::ifstream ifs(utf8_to_fs_path(path));
    if (!ifs.is_open()) { out_error = "无法打开词库文件: " + path; return false; }

    bool in_yaml_header = is_rime_yaml;
    std::string line;
    while (std::getline(ifs, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        if (in_yaml_header) {
            if (trimmed == "...") in_yaml_header = false;
            continue;
        }

        std::vector<std::string> cols;
        if (trimmed.find('\t') != std::string::npos) {
            std::stringstream ss(trimmed);
            std::string item;
            while (std::getline(ss, item, '\t')) cols.push_back(trim(item));
        } else if (trimmed.find(',') != std::string::npos) {
            std::stringstream ss(trimmed);
            std::string item;
            while (std::getline(ss, item, ',')) cols.push_back(trim(item));
        } else {
            cols.push_back(trimmed);
        }
        if (cols.empty()) continue;

        std::string word, pinyin;
        float weight = -4.2f;

        if (cols.size() == 1) {
            word = cols[0];
            if (!contains_cjk(word)) { ++out_skipped; continue; }
            pinyin = annotator.annotate(word);
            if (pinyin.empty()) { ++out_skipped; continue; }
            ++out_auto_annotated;
        } else if (contains_cjk(cols[0])) {
            word = cols[0];
            if (is_ascii_pinyin_like(cols[1])) {
                pinyin = PinyinProcessor::normalize_pinyin(cols[1]);
                if (cols.size() >= 3) { weight = parse_text_weight(cols[2], weight); }
            } else {
                pinyin = annotator.annotate(word);
                if (pinyin.empty()) { ++out_skipped; continue; }
                ++out_auto_annotated;
                weight = parse_text_weight(cols[1], weight);
            }
        } else if (is_ascii_pinyin_like(cols[0]) && contains_cjk(cols[1])) {
            pinyin = PinyinProcessor::normalize_pinyin(cols[0]);
            word = cols[1];
            if (cols.size() >= 3) { weight = parse_text_weight(cols[2], weight); }
        } else {
            ++out_skipped;
            continue;
        }

        if (std::isfinite(weight) && !word.empty() && !pinyin.empty()) out_entries.push_back(RawDictEntry{word, pinyin, weight});
        else ++out_skipped;
    }

    if (out_entries.empty()) { out_error = "未解析出有效词条"; return false; }
    return true;
}

// ---------- CompositeLexicon ----------

bool CompositeLexicon::load_system_dict(const std::string& path) {
    auto dict = std::make_shared<BinaryDictionary>();
    if (!dict->load(path, true)) return false;
    std::unique_lock lk(mu_);
    system_dict_ = std::move(dict);
    return true;
}

bool CompositeLexicon::load_pack(const std::string& id, const std::string& name, const std::string& path, bool enabled) {
    auto dict = std::make_shared<BinaryDictionary>();
    if (!dict->load(path, false)) return false;
    const std::string domain_tag = ContextDomainRouter::infer_pack_domain(name, path);
    std::unique_lock lk(mu_);
    for (auto& p : packs_) {
        if (p.info.id == id) {
            p.info.name = name;
            p.info.path = path;
            p.info.entry_count = dict->entry_count();
            p.info.enabled = enabled;
            p.info.domain_tag = domain_tag;
            p.dict = std::move(dict);
            return true;
        }
    }
    packs_.push_back(LoadedPack{PackInfo{id, name, path, dict->entry_count(), enabled, false, domain_tag}, std::move(dict)});
    return true;
}

void CompositeLexicon::set_active_domain(ContextDomain domain, double boost) {
    std::unique_lock lk(mu_);
    active_domain_ = domain;
    active_domain_tag_ = ContextDomainRouter::domain_to_tag(domain);
    active_domain_boost_ = boost;
}

ContextDomain CompositeLexicon::active_domain() const {
    std::shared_lock lk(mu_);
    return active_domain_;
}

bool CompositeLexicon::set_pack_enabled(const std::string& id, bool enabled) {
    std::unique_lock lk(mu_);
    for (auto& p : packs_) {
        if (p.info.id == id) { p.info.enabled = enabled; return true; }
    }
    return false;
}

bool CompositeLexicon::remove_pack(const std::string& id) {
    std::unique_lock lk(mu_);
    auto it = std::remove_if(packs_.begin(), packs_.end(), [&](const LoadedPack& p) { return p.info.id == id; });
    if (it == packs_.end()) return false;
    packs_.erase(it, packs_.end());
    return true;
}

std::vector<PackInfo> CompositeLexicon::list_packs() const {
    std::shared_lock lk(mu_);
    std::vector<PackInfo> out;
    if (system_dict_) {
        out.push_back(PackInfo{"system_base", "系统基础词库 + 3-gram 模型", system_dict_->path(), system_dict_->entry_count(), true, true});
    }
    for (const auto& p : packs_) out.push_back(p.info);
    return out;
}

void CompositeLexicon::get_lm_stats(uint64_t& entries, uint64_t& unigrams, uint64_t& bigrams, uint64_t& trigrams, uint64_t& english) const {
    std::shared_lock lk(mu_);
    entries = unigrams = bigrams = trigrams = english = 0;
    if (system_dict_) {
        entries += system_dict_->entry_count();
        unigrams = system_dict_->unigram_lm_count();
        bigrams = system_dict_->bigram_count();
        trigrams = system_dict_->trigram_count();
        english = system_dict_->english_count();
    }
    for (const auto& p : packs_) {
        if (p.info.enabled && p.dict) entries += p.dict->entry_count();
    }
}

void CompositeLexicon::lookup_exact(std::string_view pinyin, size_t max_results, std::vector<LexiconEntry>& out) const {
    std::shared_lock lk(mu_);
    for (const auto& p : packs_) {
        if (!p.info.enabled || !p.dict) continue;
        const size_t before = out.size();
        p.dict->lookup_exact(pinyin, max_results, out);
        if (active_domain_boost_ > 0.0 && p.info.domain_tag == active_domain_tag_) {
            for (size_t i = before; i < out.size(); ++i) {
                out[i].weight += static_cast<float>(active_domain_boost_);
            }
        }
    }
    if (system_dict_) system_dict_->lookup_exact(pinyin, max_results, out);
}

void CompositeLexicon::lookup_initials(std::string_view initials, size_t max_results, std::vector<LexiconEntry>& out) const {
    std::shared_lock lk(mu_);
    // Query system_dict_ FIRST for initials so 2-char everyday abbrevs (sm/bj/gz/sz/xx/ws)
    // are NEVER crowded out by specialty pack entries; for 3+ char or mixed full+abbrev queries
    // (initials.size() >= 5 or max_results >= 32), give UserPacks a generous 48-entry budget!
    if (system_dict_) system_dict_->lookup_initials(initials, max_results, out);
    size_t pack_cap = (initials.size() >= 5 || max_results >= 32) ? std::min<size_t>(max_results, 48) : std::min<size_t>(max_results, 8);
    for (const auto& p : packs_) {
        if (!p.info.enabled || !p.dict) continue;
        const size_t before = out.size();
        p.dict->lookup_initials(initials, pack_cap, out);
        if (active_domain_boost_ > 0.0 && p.info.domain_tag == active_domain_tag_) {
            for (size_t i = before; i < out.size(); ++i) {
                out[i].weight += static_cast<float>(active_domain_boost_);
            }
        }
    }
}

void CompositeLexicon::lookup_english_prefix(std::string_view prefix_lower, size_t max_results, std::vector<LexiconEntry>& out) const {
    std::shared_lock lk(mu_);
    if (system_dict_) system_dict_->lookup_english_prefix(prefix_lower, max_results, out);
}

bool CompositeLexicon::lookup_english_exact(std::string_view lower_word, LexiconEntry& out) const {
    std::shared_lock lk(mu_);
    return system_dict_ ? system_dict_->lookup_english_exact(lower_word, out) : false;
}

NgramScoreResult CompositeLexicon::score_ngram(std::string_view prev2_word, std::string_view prev1_word, std::string_view curr_word, float fallback_unigram) const {
    std::shared_lock lk(mu_);
    return system_dict_ ? system_dict_->score_ngram(prev2_word, prev1_word, curr_word, fallback_unigram)
                        : NgramScoreResult{fallback_unigram, NgramHitLevel::Fallback};
}

bool CompositeLexicon::has_word(std::string_view word, bool* from_pack) const {
    if (from_pack) *from_pack = false;
    if (word.empty()) return false;
    std::shared_lock lk(mu_);
    for (const auto& p : packs_) {
        if (p.info.enabled && p.dict && p.dict->has_word(word)) {
            if (from_pack) *from_pack = true;
            return true;
        }
    }
    return system_dict_ ? system_dict_->has_word(word) : false;
}

void CompositeLexicon::predict_next_words(std::string_view prev_word, size_t max_results, std::vector<std::pair<std::string, float>>& out) const {
    std::shared_lock lk(mu_);
    std::unordered_set<std::string> seen;
    // 1. Extension pack prefix continuations (e.g. 粉红色 -> 泡沫痰, 急性 -> 心肌梗死 / 肝衰竭 / 肺栓塞)
    std::vector<std::pair<std::string, float>> pack_hits;
    for (const auto& p : packs_) {
        if (p.info.enabled && p.dict) {
            const size_t before = pack_hits.size();
            p.dict->predict_prefix_continuations(prev_word, max_results, pack_hits);
            if (active_domain_boost_ > 0.0 && p.info.domain_tag == active_domain_tag_) {
                for (size_t i = before; i < pack_hits.size(); ++i) {
                    pack_hits[i].second += static_cast<float>(active_domain_boost_);
                }
            }
        }
    }
    if (pack_hits.size() > 1) {
        std::sort(pack_hits.begin(), pack_hits.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    }
    size_t pack_budget = std::min<size_t>(pack_hits.size(), std::max<size_t>(4, max_results / 2));
    for (size_t i = 0; i < pack_hits.size() && out.size() < pack_budget; ++i) {
        if (seen.insert(pack_hits[i].first).second) {
            out.emplace_back(std::move(pack_hits[i].first), pack_hits[i].second + 0.5f);
        }
    }
    // 2. System FDICT003 Bigram predictions
    if (system_dict_ && out.size() < max_results) {
        std::vector<std::pair<std::string, float>> sys_hits;
        system_dict_->predict_next_words(prev_word, max_results, sys_hits);
        for (auto& kv : sys_hits) {
            if (out.size() >= max_results) break;
            if (seen.insert(kv.first).second) {
                out.push_back(std::move(kv));
            }
        }
    }
}

std::string CompositeLexicon::annotate_pinyin(std::string_view chinese_text) const {
    std::shared_lock lk(mu_);
    std::vector<std::shared_ptr<BinaryDictionary>> dicts;
    if (system_dict_) dicts.push_back(system_dict_);
    for (const auto& p : packs_) if (p.info.enabled && p.dict) dicts.push_back(p.dict);
    PinyinAnnotator annotator(dicts);
    return annotator.annotate(chinese_text);
}

} // namespace flowime
