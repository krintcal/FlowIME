#include "flowime/user_db.hpp"
#include "flowime/lexicon.hpp"
#include "flowime/pinyin.hpp"
#include "flowime/utf8_path.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <random>
#include <sqlite3.h>
#include <sstream>

namespace fs = std::filesystem;

namespace flowime {

namespace {

int64_t now_epoch_sec() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string today_ymd_string() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &tt);
#else
    localtime_r(&tt, &tm_val);
#endif
    char buf[16] = {};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday);
    return std::string(buf);
}

std::string json_esc(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

} // namespace

UserDatabase::UserDatabase() = default;

UserDatabase::~UserDatabase() {
    close();
}

uint64_t UserDatabase::bigram_key(std::string_view prev, std::string_view curr) {
    return BinaryDictionary::hash_pair(prev, curr);
}

bool UserDatabase::open(const std::string& db_path) {
    close();
    std::error_code ec;
    const fs::path db_fs_path = utf8_to_fs_path(db_path);
    const bool file_existed = fs::exists(db_fs_path, ec) && fs::file_size(db_fs_path, ec) > 0;

    if (sqlite3_open(db_path.c_str(), &db_) != SQLITE_OK) {
        if (db_) { sqlite3_close(db_); db_ = nullptr; }
        return false;
    }

    constexpr int kCurrentSchemaVersion = 3;
    int existing_ver = 0;
    {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, "PRAGMA user_version;", -1, &st, nullptr) == SQLITE_OK) {
            if (sqlite3_step(st) == SQLITE_ROW) {
                existing_ver = sqlite3_column_int(st, 0);
            }
            sqlite3_finalize(st);
        }
    }

    // Before migrating an existing older database, take a lossless backup snapshot (keep latest 3)
    if (file_existed && existing_ver < kCurrentSchemaVersion) {
        fs::path src = db_fs_path;
        fs::path bak_dir = src.parent_path() / "backups";
        fs::create_directories(bak_dir, ec);
        fs::path bak_file = bak_dir / utf8_to_fs_path(fs_path_to_utf8(src.filename()) + ".v" + std::to_string(existing_ver) + ".bak");
        fs::copy_file(src, bak_file, fs::copy_options::overwrite_existing, ec);
        // Prune older snapshots beyond 3
        std::vector<fs::directory_entry> baks;
        for (const auto& entry : fs::directory_iterator(bak_dir, ec)) {
            if (entry.is_regular_file(ec) && entry.path().extension() == ".bak") {
                baks.push_back(entry);
            }
        }
        if (baks.size() > 3) {
            std::sort(baks.begin(), baks.end(), [](const auto& a, const auto& b) {
                std::error_code e1, e2;
                return a.last_write_time(e1) > b.last_write_time(e2);
            });
            for (size_t i = 3; i < baks.size(); ++i) {
                fs::remove(baks[i].path(), ec);
            }
        }
    }

    sqlite3_exec(db_, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA busy_timeout=3000; PRAGMA cache_size=-512; PRAGMA temp_store=MEMORY;", nullptr, nullptr, nullptr);
    init_schema();
    if (existing_ver < kCurrentSchemaVersion) {
        // Idempotent column migrations for legacy v0.1-v0.3 databases missing newer columns
        sqlite3_exec(db_, "ALTER TABLE user_words ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
        sqlite3_exec(db_, "ALTER TABLE snippets ADD COLUMN is_dynamic INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
        sqlite3_exec(db_, "ALTER TABLE snippets ADD COLUMN priority INTEGER NOT NULL DEFAULT 100;", nullptr, nullptr, nullptr);
        std::string ver_sql = "PRAGMA user_version = " + std::to_string(kCurrentSchemaVersion) + ";";
        sqlite3_exec(db_, ver_sql.c_str(), nullptr, nullptr, nullptr);
    }
    init_device_id();
    load_caches_from_db();
    seed_default_snippets();

    stop_worker_ = false;
    worker_ = std::thread(&UserDatabase::worker_loop, this);
    return true;
}

void UserDatabase::close() {
    if (worker_.joinable()) {
        {
            std::lock_guard lk(queue_mu_);
            stop_worker_ = true;
        }
        queue_cv_.notify_all();
        worker_.join();
    }
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

void UserDatabase::init_schema() {
    const char* sql = R"SQL(
        CREATE TABLE IF NOT EXISTS meta (
            k TEXT PRIMARY KEY,
            v TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS user_words (
            pinyin TEXT NOT NULL,
            word TEXT NOT NULL,
            freq REAL NOT NULL DEFAULT 1.0,
            last_used INTEGER NOT NULL DEFAULT 0,
            pinned INTEGER NOT NULL DEFAULT 0,
            PRIMARY KEY (pinyin, word)
        );
        CREATE TABLE IF NOT EXISTS user_bigrams (
            prev_word TEXT NOT NULL,
            curr_word TEXT NOT NULL,
            freq REAL NOT NULL DEFAULT 1.0,
            last_used INTEGER NOT NULL DEFAULT 0,
            PRIMARY KEY (prev_word, curr_word)
        );
        CREATE TABLE IF NOT EXISTS blocked_words (
            pinyin TEXT NOT NULL,
            word TEXT NOT NULL,
            PRIMARY KEY (pinyin, word)
        );
        CREATE TABLE IF NOT EXISTS snippets (
            code TEXT NOT NULL,
            expansion TEXT NOT NULL,
            is_dynamic INTEGER NOT NULL DEFAULT 0,
            priority INTEGER NOT NULL DEFAULT 100,
            PRIMARY KEY (code, expansion)
        );
        CREATE TABLE IF NOT EXISTS app_modes (
            bundle_id TEXT PRIMARY KEY,
            chinese_mode INTEGER NOT NULL DEFAULT 1
        );
        CREATE TABLE IF NOT EXISTS packs (
            pack_id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            path TEXT NOT NULL,
            entry_count INTEGER NOT NULL DEFAULT 0,
            enabled INTEGER NOT NULL DEFAULT 1
        );
        CREATE TABLE IF NOT EXISTS sync_log (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            op TEXT NOT NULL,
            payload TEXT NOT NULL,
            ts INTEGER NOT NULL
        );
    )SQL";
    sqlite3_exec(db_, sql, nullptr, nullptr, nullptr);
}

void UserDatabase::init_device_id() {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT v FROM meta WHERE k='device_id';", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            device_id_ = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        }
        sqlite3_finalize(stmt);
    }
    if (device_id_.empty()) {
        std::random_device rd;
        std::mt19937_64 gen(rd());
        std::ostringstream oss;
        oss << "dev_" << std::hex << gen();
        device_id_ = oss.str();
        if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO meta(k, v) VALUES('device_id', ?);", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, device_id_.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }
}

void UserDatabase::load_caches_from_db() {
    std::unique_lock lk(cache_mu_);
    by_pinyin_.clear();
    by_initials_.clear();
    user_bigrams_.clear();
    blocked_set_.clear();
    blocked_hashes_.clear();
    snippets_by_code_.clear();
    app_modes_.clear();

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT pinyin, word, freq, last_used, pinned FROM user_words;", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            UserWordEntry e;
            e.pinyin = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            e.word = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            e.freq = sqlite3_column_double(stmt, 2);
            e.last_used = sqlite3_column_int64(stmt, 3);
            e.pinned = sqlite3_column_int(stmt, 4) != 0;
            upsert_memory_word(e);
        }
        sqlite3_finalize(stmt);
    }

    if (sqlite3_prepare_v2(db_, "SELECT prev_word, curr_word, freq, last_used FROM user_bigrams;", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            UserBigramEntry b;
            b.prev_word = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            b.curr_word = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            b.freq = sqlite3_column_double(stmt, 2);
            b.last_used = sqlite3_column_int64(stmt, 3);
            user_bigrams_[bigram_key(b.prev_word, b.curr_word)] = std::move(b);
        }
        sqlite3_finalize(stmt);
    }

    if (sqlite3_prepare_v2(db_, "SELECT pinyin, word FROM blocked_words;", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string py = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            std::string wd = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            blocked_set_.insert(py + "\t" + wd);
            blocked_hashes_.insert(bigram_key(py, wd));
        }
        sqlite3_finalize(stmt);
    }
    has_user_words_.store(!by_pinyin_.empty(), std::memory_order_relaxed);
    has_bigrams_.store(!user_bigrams_.empty(), std::memory_order_relaxed);
    has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);

    if (sqlite3_prepare_v2(db_, "SELECT code, expansion, is_dynamic, priority FROM snippets;", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            SnippetItem s;
            s.code = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            s.expansion = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            s.is_dynamic = sqlite3_column_int(stmt, 2) != 0;
            s.priority = sqlite3_column_int(stmt, 3);
            snippets_by_code_[s.code].push_back(std::move(s));
        }
        sqlite3_finalize(stmt);
    }

    if (sqlite3_prepare_v2(db_, "SELECT bundle_id, chinese_mode FROM app_modes;", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string bid = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            bool cn = sqlite3_column_int(stmt, 1) != 0;
            app_modes_[bid] = cn;
        }
        sqlite3_finalize(stmt);
    }

    typing_stats_ = TypingStats{};
    typing_stats_.today_date = today_ymd_string();
    if (sqlite3_prepare_v2(db_, "SELECT v FROM meta WHERE k='typing_stats';", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const char* raw = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            if (raw) {
                std::istringstream iss(raw);
                std::string saved_date;
                uint64_t tc = 0, tod = 0, cm = 0, ap = 0, tr = 0;
                if (iss >> tc >> tod >> cm >> ap >> tr >> saved_date) {
                    typing_stats_.total_chars = tc;
                    typing_stats_.total_commits = cm;
                    typing_stats_.auto_phrases = ap;
                    typing_stats_.typo_rescues = tr;
                    typing_stats_.today_chars = (saved_date == typing_stats_.today_date) ? tod : 0;
                }
            }
        }
        sqlite3_finalize(stmt);
    }
}

void UserDatabase::seed_default_snippets() {
    bool empty = false;
    {
        std::shared_lock lk(cache_mu_);
        empty = snippets_by_code_.empty();
    }
    if (!empty) return;

    upsert_snippet(SnippetItem{"rq", "$date", true, 120});
    upsert_snippet(SnippetItem{"sj", "$time", true, 120});
    upsert_snippet(SnippetItem{"xq", "$weekday", true, 110});
    upsert_snippet(SnippetItem{"dt", "$datetime", true, 110});

    set_app_chinese_mode("com.apple.Terminal", false);
    set_app_chinese_mode("com.googlecode.iterm2", false);
    set_app_chinese_mode("dev.warp.Warp-Stable", false);
    set_app_chinese_mode("com.microsoft.VSCode", false);
    set_app_chinese_mode("com.apple.dt.Xcode", false);
}

void UserDatabase::upsert_memory_word(const UserWordEntry& entry) {
    auto update_vec = [&](std::vector<UserWordEntry>& vec) {
        for (auto& existing : vec) {
            if (existing.word == entry.word && existing.pinyin == entry.pinyin) {
                existing = entry;
                return;
            }
        }
        vec.push_back(entry);
    };
    update_vec(by_pinyin_[entry.pinyin]);
    std::string ini = PinyinProcessor::to_initials(entry.pinyin);
    if (!ini.empty()) update_vec(by_initials_[ini]);
    has_user_words_.store(true, std::memory_order_relaxed);
}

void UserDatabase::remove_memory_word(const std::string& pinyin, const std::string& word) {
    auto erase_from = [&](auto& m, const std::string& key) {
        auto it = m.find(key);
        if (it == m.end()) return;
        auto& v = it->second;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const UserWordEntry& e) {
            return e.word == word && e.pinyin == pinyin;
        }), v.end());
        if (v.empty()) m.erase(it);
    };
    erase_from(by_pinyin_, pinyin);
    std::string ini = PinyinProcessor::to_initials(pinyin);
    if (!ini.empty()) erase_from(by_initials_, ini);
    has_user_words_.store(!by_pinyin_.empty(), std::memory_order_relaxed);
}

double UserDatabase::compute_boost(const UserWordEntry& entry, int64_t now_sec) const {
    constexpr double kLambda = 0.693147 / (14.0 * 86400.0);
    double dt = static_cast<double>(std::max<int64_t>(0, now_sec - entry.last_used));
    double decayed = entry.freq * std::exp(-kLambda * dt);
    // Uncapped smooth logarithmic strength (bounded asymptotically in LatticeDecoder so freq=100 ALWAYS beats freq=10!)
    double boost = std::log(1.0 + decayed) * 1.15;
    if (entry.pinned) boost += 6.0;
    return boost;
}

void UserDatabase::lookup_exact(std::string_view pinyin, size_t max_results, std::vector<UserWordEntry>& out) const {
    if (!has_user_words_.load(std::memory_order_relaxed)) return;
    std::shared_lock lk(cache_mu_);
    auto it = by_pinyin_.find(pinyin);
    if (it == by_pinyin_.end()) return;
    int64_t now = now_epoch_sec();
    auto list = it->second;
    std::sort(list.begin(), list.end(), [&](const UserWordEntry& a, const UserWordEntry& b) {
        return compute_boost(a, now) > compute_boost(b, now);
    });
    for (size_t i = 0; i < std::min(list.size(), max_results); ++i) out.push_back(std::move(list[i]));
}

void UserDatabase::lookup_initials(std::string_view initials, size_t max_results, std::vector<UserWordEntry>& out) const {
    if (!has_user_words_.load(std::memory_order_relaxed)) return;
    std::shared_lock lk(cache_mu_);
    auto it = by_initials_.find(initials);
    if (it == by_initials_.end()) return;
    int64_t now = now_epoch_sec();
    auto list = it->second;
    std::sort(list.begin(), list.end(), [&](const UserWordEntry& a, const UserWordEntry& b) {
        return compute_boost(a, now) > compute_boost(b, now);
    });
    for (size_t i = 0; i < std::min(list.size(), max_results); ++i) out.push_back(std::move(list[i]));
}

bool UserDatabase::is_blocked(std::string_view pinyin, std::string_view word) const {
    if (!has_blocked_.load(std::memory_order_relaxed)) return false;
    std::shared_lock lk(cache_mu_);
    return blocked_hashes_.find(bigram_key(pinyin, word)) != blocked_hashes_.end();
}

double UserDatabase::record_bigram(const std::string& prev_word, const std::string& curr_word) {
    if (prev_word.empty() || curr_word.empty() || prev_word == "<s>") return 0.0;
    int64_t now = now_epoch_sec();
    uint64_t k = bigram_key(prev_word, curr_word);
    double next_freq = 1.0;

    {
        std::unique_lock lk(cache_mu_);
        auto it = user_bigrams_.find(k);
        if (it != user_bigrams_.end()) {
            constexpr double kLambda = 0.693147 / (30.0 * 86400.0);
            double dt = static_cast<double>(std::max<int64_t>(0, now - it->second.last_used));
            next_freq = it->second.freq * std::exp(-kLambda * dt) + 1.0;
            it->second.freq = next_freq;
            it->second.last_used = now;
        } else {
            user_bigrams_[k] = UserBigramEntry{prev_word, curr_word, 1.0, now};
        }
        has_bigrams_.store(true, std::memory_order_relaxed);
    }

    WriteTask t;
    t.kind = WriteTask::Kind::RecordBigram;
    t.s1 = prev_word;
    t.s2 = curr_word;
    t.d1 = next_freq;
    t.i1 = now;
    enqueue(std::move(t));
    return next_freq;
}

double UserDatabase::lookup_user_bigram_boost(std::string_view prev_word, std::string_view curr_word, int64_t now_sec) const {
    if (prev_word.empty() || curr_word.empty() || !has_bigrams_.load(std::memory_order_relaxed)) return 0.0;
    std::shared_lock lk(cache_mu_);
    auto it = user_bigrams_.find(bigram_key(prev_word, curr_word));
    if (it == user_bigrams_.end()) return 0.0;
    constexpr double kLambda = 0.693147 / (30.0 * 86400.0);
    double dt = static_cast<double>(std::max<int64_t>(0, now_sec - it->second.last_used));
    double decayed = it->second.freq * std::exp(-kLambda * dt);
    double boost = std::log(1.0 + decayed) * 1.15;
    // Cap 1-char-to-1-char user bigram boosts tightly so unrelated single-char commits never glue over real words
    double cap = (prev_word.size() <= 4 && curr_word.size() <= 4) ? 0.25 : 2.2;
    return std::min(boost, cap);
}

void UserDatabase::predict_next_words(
    std::string_view prev_word,
    size_t max_results,
    std::vector<std::pair<std::string, double>>& out,
    int64_t now_sec
) const {
    if (prev_word.empty() || max_results == 0) return;
    std::shared_lock lk(cache_mu_);
    constexpr double kLambda = 0.693147 / (30.0 * 86400.0);
    std::vector<std::pair<std::string, double>> matches;
    for (const auto& [k, bg] : user_bigrams_) {
        if (bg.prev_word == prev_word && !bg.curr_word.empty() && bg.curr_word != prev_word) {
            double dt = static_cast<double>(std::max<int64_t>(0, now_sec - bg.last_used));
            double sc = bg.freq * std::exp(-kLambda * dt);
            matches.emplace_back(bg.curr_word, sc);
        }
    }
    std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) {
        return a.second > b.second;
    });
    for (size_t i = 0; i < std::min(matches.size(), max_results); ++i) {
        out.push_back(std::move(matches[i]));
    }
}

void UserDatabase::record_commit(const std::string& raw_pinyin, const std::string& word) {
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return;

    int64_t now = now_epoch_sec();
    UserWordEntry updated{word, py, 1.0, now, false};

    {
        std::unique_lock lk(cache_mu_);
        blocked_set_.erase(py + "\t" + word);
        blocked_hashes_.erase(bigram_key(py, word));
        has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);
        auto it = by_pinyin_.find(py);
        if (it != by_pinyin_.end()) {
            for (const auto& e : it->second) {
                if (e.word == word) {
                    constexpr double kLambda = 0.693147 / (14.0 * 86400.0);
                    double dt = static_cast<double>(std::max<int64_t>(0, now - e.last_used));
                    updated.freq = e.freq * std::exp(-kLambda * dt) + 1.0;
                    updated.pinned = e.pinned;
                    break;
                }
            }
        }
        upsert_memory_word(updated);
    }

    WriteTask t;
    t.kind = WriteTask::Kind::RecordCommit;
    t.s1 = py; t.s2 = word; t.d1 = updated.freq; t.i1 = now; t.b1 = updated.pinned;
    enqueue(std::move(t));
}

bool UserDatabase::add_user_word(const std::string& raw_pinyin, const std::string& word, bool pinned) {
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return false;

    int64_t now = now_epoch_sec();
    UserWordEntry entry{word, py, 5.0, now, pinned};
    {
        std::unique_lock lk(cache_mu_);
        blocked_set_.erase(py + "\t" + word);
        blocked_hashes_.erase(bigram_key(py, word));
        has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);
        upsert_memory_word(entry);
    }

    WriteTask t;
    t.kind = WriteTask::Kind::AddWord;
    t.s1 = py; t.s2 = word; t.d1 = entry.freq; t.i1 = now; t.b1 = pinned;
    enqueue(std::move(t));
    return true;
}

bool UserDatabase::set_user_word_pinned(const std::string& raw_pinyin, const std::string& word, bool pinned) {
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return false;
    int64_t now = now_epoch_sec();
    {
        std::unique_lock lk(cache_mu_);
        auto it = by_pinyin_.find(py);
        if (it != by_pinyin_.end()) {
            for (auto& e : it->second) {
                if (e.word == word) {
                    e.pinned = pinned;
                    e.last_used = now;
                    upsert_memory_word(e);
                    break;
                }
            }
        }
    }
    WriteTask t;
    t.kind = WriteTask::Kind::SetPinned;
    t.s1 = py; t.s2 = word; t.b1 = pinned; t.i1 = now;
    enqueue(std::move(t));
    return true;
}

bool UserDatabase::delete_user_word(const std::string& raw_pinyin, const std::string& word) {
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return false;
    {
        std::unique_lock lk(cache_mu_);
        remove_memory_word(py, word);
    }
    WriteTask t;
    t.kind = WriteTask::Kind::DeleteWord;
    t.s1 = py; t.s2 = word; t.i1 = now_epoch_sec();
    enqueue(std::move(t));
    return true;
}

uint64_t UserDatabase::prune_stale_words(int64_t older_than_days, double max_freq) {
    int64_t now = now_epoch_sec();
    int64_t cutoff = now - std::max<int64_t>(0, older_than_days) * 86400;
    std::vector<std::pair<std::string, std::string>> to_delete;
    {
        std::shared_lock lk(cache_mu_);
        for (const auto& [py, vec] : by_pinyin_) {
            for (const auto& e : vec) {
                if (!e.pinned && e.freq <= max_freq && e.last_used <= cutoff) {
                    to_delete.emplace_back(e.pinyin, e.word);
                }
            }
        }
    }
    for (const auto& [py, wd] : to_delete) {
        delete_user_word(py, wd);
    }
    return static_cast<uint64_t>(to_delete.size());
}

bool UserDatabase::block_word(const std::string& raw_pinyin, const std::string& word) {
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (word.empty()) return false;
    {
        std::unique_lock lk(cache_mu_);
        blocked_set_.insert(py + "\t" + word);
        blocked_hashes_.insert(bigram_key(py, word));
        has_blocked_.store(true, std::memory_order_relaxed);
        remove_memory_word(py, word);
    }
    WriteTask t;
    t.kind = WriteTask::Kind::BlockWord;
    t.s1 = py; t.s2 = word; t.i1 = now_epoch_sec();
    enqueue(std::move(t));
    return true;
}

bool UserDatabase::unblock_word(const std::string& raw_pinyin, const std::string& word) {
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (word.empty()) return false;
    {
        std::unique_lock lk(cache_mu_);
        blocked_set_.erase(py + "\t" + word);
        blocked_hashes_.erase(bigram_key(py, word));
        has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);
    }
    WriteTask t;
    t.kind = WriteTask::Kind::UnblockWord;
    t.s1 = py; t.s2 = word; t.i1 = now_epoch_sec();
    enqueue(std::move(t));
    return true;
}

std::vector<UserWordEntry> UserDatabase::search_user_words(std::string_view query, size_t limit) const {
    std::shared_lock lk(cache_mu_);
    std::vector<UserWordEntry> out;
    for (const auto& [py, list] : by_pinyin_) {
        for (const auto& e : list) {
            if (query.empty() || e.word.find(query) != std::string::npos || e.pinyin.find(query) != std::string::npos) {
                out.push_back(e);
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const UserWordEntry& a, const UserWordEntry& b) {
        if (a.pinned != b.pinned) return a.pinned;
        if (a.freq != b.freq) return a.freq > b.freq;
        return a.last_used > b.last_used;
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<BlockedWordEntry> UserDatabase::list_blocked_words() const {
    std::shared_lock lk(cache_mu_);
    std::vector<BlockedWordEntry> out;
    out.reserve(blocked_set_.size());
    for (const auto& k : blocked_set_) {
        auto tab = k.find('\t');
        if (tab != std::string::npos) {
            out.push_back(BlockedWordEntry{k.substr(0, tab), k.substr(tab + 1)});
        }
    }
    std::sort(out.begin(), out.end(), [](const BlockedWordEntry& a, const BlockedWordEntry& b) {
        return a.word < b.word;
    });
    return out;
}

std::string UserDatabase::export_backup_json() const {
    std::shared_lock lk(cache_mu_);
    std::ostringstream oss;
    oss << "{\"version\":2,\"deviceId\":\"" << json_esc(device_id_) << "\",\"userWords\":[";
    bool first = true;
    for (const auto& [py, list] : by_pinyin_) {
        for (const auto& e : list) {
            if (!first) oss << ",";
            first = false;
            oss << "{\"pinyin\":\"" << json_esc(e.pinyin) << "\",\"word\":\"" << json_esc(e.word)
                << "\",\"freq\":" << e.freq << ",\"lastUsed\":" << e.last_used
                << ",\"pinned\":" << (e.pinned ? "true" : "false") << "}";
        }
    }
    oss << "],\"userBigrams\":[";
    first = true;
    for (const auto& [k, b] : user_bigrams_) {
        if (!first) oss << ",";
        first = false;
        oss << "{\"prev\":\"" << json_esc(b.prev_word) << "\",\"curr\":\"" << json_esc(b.curr_word)
            << "\",\"freq\":" << b.freq << ",\"lastUsed\":" << b.last_used << "}";
    }
    oss << "],\"snippets\":[";
    first = true;
    for (const auto& [c, list] : snippets_by_code_) {
        for (const auto& s : list) {
            if (!first) oss << ",";
            first = false;
            oss << "{\"code\":\"" << json_esc(s.code) << "\",\"expansion\":\"" << json_esc(s.expansion)
                << "\",\"isDynamic\":" << (s.is_dynamic ? "true" : "false") << "}";
        }
    }
    oss << "]}";
    return oss.str();
}

void UserDatabase::lookup_snippets(std::string_view code, std::vector<SnippetItem>& out) const {
    std::shared_lock lk(cache_mu_);
    auto it = snippets_by_code_.find(std::string(code));
    if (it == snippets_by_code_.end()) return;
    for (const auto& s : it->second) out.push_back(s);
}

bool UserDatabase::upsert_snippet(const SnippetItem& item) {
    if (item.code.empty() || item.expansion.empty()) return false;
    {
        std::unique_lock lk(cache_mu_);
        auto& vec = snippets_by_code_[item.code];
        bool found = false;
        for (auto& existing : vec) {
            if (existing.expansion == item.expansion) { existing = item; found = true; break; }
        }
        if (!found) vec.push_back(item);
    }
    WriteTask t;
    t.kind = WriteTask::Kind::UpsertSnippet;
    t.s1 = item.code; t.s2 = item.expansion; t.b1 = item.is_dynamic; t.i1 = item.priority;
    enqueue(std::move(t));
    return true;
}

bool UserDatabase::delete_snippet(const std::string& code, const std::string& expansion) {
    {
        std::unique_lock lk(cache_mu_);
        auto it = snippets_by_code_.find(code);
        if (it != snippets_by_code_.end()) {
            auto& v = it->second;
            v.erase(std::remove_if(v.begin(), v.end(), [&](const SnippetItem& s) { return s.expansion == expansion; }), v.end());
            if (v.empty()) snippets_by_code_.erase(it);
        }
    }
    WriteTask t;
    t.kind = WriteTask::Kind::DeleteSnippet;
    t.s1 = code; t.s2 = expansion;
    enqueue(std::move(t));
    return true;
}

std::vector<SnippetItem> UserDatabase::list_snippets() const {
    std::shared_lock lk(cache_mu_);
    std::vector<SnippetItem> out;
    for (const auto& [code, list] : snippets_by_code_) {
        for (const auto& s : list) out.push_back(s);
    }
    std::sort(out.begin(), out.end(), [](const SnippetItem& a, const SnippetItem& b) {
        if (a.code != b.code) return a.code < b.code;
        return a.priority > b.priority;
    });
    return out;
}

std::optional<bool> UserDatabase::get_app_chinese_mode(const std::string& bundle_id) const {
    std::shared_lock lk(cache_mu_);
    auto it = app_modes_.find(bundle_id);
    if (it == app_modes_.end()) return std::nullopt;
    return it->second;
}

void UserDatabase::set_app_chinese_mode(const std::string& bundle_id, bool chinese_mode) {
    if (bundle_id.empty()) return;
    {
        std::unique_lock lk(cache_mu_);
        app_modes_[bundle_id] = chinese_mode;
    }
    WriteTask t;
    t.kind = WriteTask::Kind::SetAppMode;
    t.s1 = bundle_id; t.b1 = chinese_mode;
    enqueue(std::move(t));
}

void UserDatabase::delete_app_chinese_mode(const std::string& bundle_id) {
    if (bundle_id.empty()) return;
    {
        std::unique_lock lk(cache_mu_);
        app_modes_.erase(bundle_id);
    }
    WriteTask t;
    t.kind = WriteTask::Kind::DeleteAppMode;
    t.s1 = bundle_id;
    enqueue(std::move(t));
}

std::vector<std::pair<std::string, bool>> UserDatabase::list_app_modes() const {
    std::shared_lock lk(cache_mu_);
    std::vector<std::pair<std::string, bool>> out;
    out.reserve(app_modes_.size());
    for (const auto& [k, v] : app_modes_) out.emplace_back(k, v);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

void UserDatabase::save_pack_state(const PackInfo& info) {
    WriteTask t;
    t.kind = WriteTask::Kind::SavePack;
    t.s1 = info.id; t.s2 = info.name; t.s3 = info.path; t.i1 = static_cast<int64_t>(info.entry_count); t.b1 = info.enabled;
    enqueue(std::move(t));
}

void UserDatabase::delete_pack_state(const std::string& pack_id) {
    WriteTask t;
    t.kind = WriteTask::Kind::DeletePack;
    t.s1 = pack_id;
    enqueue(std::move(t));
}

std::vector<PackInfo> UserDatabase::load_saved_packs() const {
    std::lock_guard<std::mutex> db_lk(db_mu_);
    std::vector<PackInfo> out;
    if (!db_) return out;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT pack_id, name, path, entry_count, enabled FROM packs;", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            PackInfo p;
            p.id = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            p.name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            p.path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
            p.entry_count = static_cast<uint64_t>(sqlite3_column_int64(stmt, 3));
            p.enabled = sqlite3_column_int(stmt, 4) != 0;
            out.push_back(std::move(p));
        }
        sqlite3_finalize(stmt);
    }
    return out;
}

std::vector<CrdtOp> UserDatabase::snapshot_all_crdt_ops() const {
    std::shared_lock lk(cache_mu_);
    std::vector<CrdtOp> ops;
    int64_t now = now_epoch_sec();

    for (const auto& [py, list] : by_pinyin_) {
        for (const auto& e : list) {
            ops.push_back(CrdtOp{device_id_, e.last_used > 0 ? e.last_used : now, "UPSERT_WORD", e.pinyin, e.word, e.freq, e.pinned});
        }
    }
    for (const auto& [k, b] : user_bigrams_) {
        ops.push_back(CrdtOp{device_id_, b.last_used > 0 ? b.last_used : now, "UPSERT_BIGRAM", b.prev_word, b.curr_word, b.freq, false});
    }
    for (const auto& bk : blocked_set_) {
        auto tab = bk.find('\t');
        if (tab != std::string::npos) {
            ops.push_back(CrdtOp{device_id_, now, "BLOCK_WORD", bk.substr(0, tab), bk.substr(tab + 1), 0.0, false});
        }
    }
    for (const auto& [code, list] : snippets_by_code_) {
        for (const auto& s : list) {
            ops.push_back(CrdtOp{device_id_, now, "UPSERT_SNIPPET", s.code, s.expansion, static_cast<double>(s.priority), s.is_dynamic});
        }
    }
    for (const auto& [bid, cn] : app_modes_) {
        ops.push_back(CrdtOp{device_id_, now, "SET_APP_MODE", bid, "", 0.0, cn});
    }
    return ops;
}

uint64_t UserDatabase::apply_crdt_ops(const std::vector<CrdtOp>& ops) {
    uint64_t applied = 0;
    for (const auto& op : ops) {
        if (op.device_id == device_id_) continue;

        if (op.op == "UPSERT_WORD") {
            bool changed = false;
            UserWordEntry merged{op.k2, PinyinProcessor::normalize_pinyin(op.k1), op.d1, op.ts, op.b1};
            {
                std::unique_lock lk(cache_mu_);
                auto it = by_pinyin_.find(merged.pinyin);
                bool exists = false;
                if (it != by_pinyin_.end()) {
                    for (const auto& e : it->second) {
                        if (e.word == merged.word) {
                            exists = true;
                            // CRDT G-Counter max-freq + LWW pinned/timestamp
                            double max_f = std::max(e.freq, merged.freq);
                            bool pin = (merged.last_used >= e.last_used) ? merged.pinned : e.pinned;
                            int64_t max_ts = std::max(e.last_used, merged.last_used);
                            if (max_f > e.freq + 1e-6 || pin != e.pinned || max_ts > e.last_used) {
                                merged.freq = max_f;
                                merged.pinned = pin;
                                merged.last_used = max_ts;
                                upsert_memory_word(merged);
                                changed = true;
                            }
                            break;
                        }
                    }
                }
                if (!exists) {
                    upsert_memory_word(merged);
                    changed = true;
                }
            }
            if (changed) {
                WriteTask t;
                t.kind = WriteTask::Kind::AddWord;
                t.s1 = merged.pinyin; t.s2 = merged.word; t.d1 = merged.freq; t.i1 = merged.last_used; t.b1 = merged.pinned;
                enqueue(std::move(t));
                ++applied;
            }
        } else if (op.op == "UPSERT_BIGRAM") {
            uint64_t bk = bigram_key(op.k1, op.k2);
            bool changed = false;
            double merged_f = op.d1;
            int64_t merged_ts = op.ts;
            {
                std::unique_lock lk(cache_mu_);
                auto it = user_bigrams_.find(bk);
                if (it == user_bigrams_.end()) {
                    user_bigrams_[bk] = UserBigramEntry{op.k1, op.k2, op.d1, op.ts};
                    has_bigrams_.store(true, std::memory_order_relaxed);
                    changed = true;
                } else if (op.d1 > it->second.freq + 1e-6 || op.ts > it->second.last_used) {
                    merged_f = std::max(it->second.freq, op.d1);
                    merged_ts = std::max(it->second.last_used, op.ts);
                    it->second.freq = merged_f;
                    it->second.last_used = merged_ts;
                    changed = true;
                }
            }
            if (changed) {
                WriteTask t;
                t.kind = WriteTask::Kind::RecordBigram;
                t.s1 = op.k1; t.s2 = op.k2; t.d1 = merged_f; t.i1 = merged_ts;
                enqueue(std::move(t));
                ++applied;
            }
        } else if (op.op == "BLOCK_WORD") {
            if (!is_blocked(op.k1, op.k2)) {
                block_word(op.k1, op.k2);
                ++applied;
            }
        } else if (op.op == "UPSERT_SNIPPET") {
            bool already = false;
            {
                std::shared_lock lk(cache_mu_);
                auto it = snippets_by_code_.find(op.k1);
                if (it != snippets_by_code_.end()) {
                    for (const auto& s : it->second) if (s.expansion == op.k2) already = true;
                }
            }
            if (!already) {
                upsert_snippet(SnippetItem{op.k1, op.k2, op.b1, static_cast<int32_t>(op.d1)});
                ++applied;
            }
        } else if (op.op == "SET_APP_MODE") {
            auto cur = get_app_chinese_mode(op.k1);
            if (!cur.has_value() || *cur != op.b1) {
                set_app_chinese_mode(op.k1, op.b1);
                ++applied;
            }
        }
    }
    flush();
    return applied;
}

void UserDatabase::reload_from_disk() {
    flush();
    std::lock_guard<std::mutex> db_lk(db_mu_);
    if (!db_) return;
    load_caches_from_db();
}

void UserDatabase::enqueue(WriteTask task) {
    {
        std::lock_guard lk(queue_mu_);
        write_queue_.push(std::move(task));
    }
    queue_cv_.notify_one();
}

void UserDatabase::flush() {
    std::unique_lock lk(queue_mu_);
    flush_cv_.wait(lk, [&] { return write_queue_.empty() && !worker_busy_; });
}

void UserDatabase::worker_loop() {
    while (true) {
        WriteTask task;
        {
            std::unique_lock lk(queue_mu_);
            queue_cv_.wait(lk, [&] { return stop_worker_ || !write_queue_.empty(); });
            if (stop_worker_ && write_queue_.empty()) break;
            task = std::move(write_queue_.front());
            write_queue_.pop();
            worker_busy_ = true;
        }
        execute_task(task);
        {
            std::lock_guard lk(queue_mu_);
            worker_busy_ = false;
            if (write_queue_.empty()) flush_cv_.notify_all();
        }
    }
}

void UserDatabase::record_typing_stat(uint64_t chars_delta, bool auto_phrase_created, bool typo_rescued) {
    if (chars_delta == 0 && !auto_phrase_created && !typo_rescued) return;
    std::string today = today_ymd_string();
    std::string serialized;
    {
        std::unique_lock lk(cache_mu_);
        if (typing_stats_.today_date != today) {
            typing_stats_.today_date = today;
            typing_stats_.today_chars = 0;
        }
        typing_stats_.total_chars += chars_delta;
        typing_stats_.today_chars += chars_delta;
        if (chars_delta > 0) typing_stats_.total_commits += 1;
        if (auto_phrase_created) typing_stats_.auto_phrases += 1;
        if (typo_rescued) typing_stats_.typo_rescues += 1;

        std::ostringstream oss;
        oss << typing_stats_.total_chars << " " << typing_stats_.today_chars << " "
            << typing_stats_.total_commits << " " << typing_stats_.auto_phrases << " "
            << typing_stats_.typo_rescues << " " << typing_stats_.today_date;
        serialized = oss.str();
    }
    WriteTask t;
    t.kind = WriteTask::Kind::SaveTypingStats;
    t.s1 = std::move(serialized);
    enqueue(std::move(t));
}

TypingStats UserDatabase::get_typing_stats() const {
    std::shared_lock lk(cache_mu_);
    TypingStats out = typing_stats_;
    std::string today = today_ymd_string();
    if (out.today_date != today) {
        out.today_date = today;
        out.today_chars = 0;
    }
    return out;
}

void UserDatabase::reset_typing_stats() {
    std::string today = today_ymd_string();
    {
        std::unique_lock lk(cache_mu_);
        typing_stats_ = TypingStats{};
        typing_stats_.today_date = today;
    }
    WriteTask t;
    t.kind = WriteTask::Kind::SaveTypingStats;
    t.s1 = "0 0 0 0 0 " + today;
    enqueue(std::move(t));
}

void UserDatabase::execute_task(const WriteTask& task) {
    std::lock_guard<std::mutex> db_lk(db_mu_);
    if (!db_) return;
    sqlite3_stmt* stmt = nullptr;

    switch (task.kind) {
        case WriteTask::Kind::RecordCommit:
        case WriteTask::Kind::AddWord: {
            const char* sql = "INSERT OR REPLACE INTO user_words(pinyin, word, freq, last_used, pinned) VALUES(?,?,?,?,?);";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_double(stmt, 3, task.d1);
                sqlite3_bind_int64(stmt, 4, task.i1);
                sqlite3_bind_int(stmt, 5, task.b1 ? 1 : 0);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::SetPinned: {
            const char* sql = "UPDATE user_words SET pinned=?, last_used=? WHERE pinyin=? AND word=?;";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_int(stmt, 1, task.b1 ? 1 : 0);
                sqlite3_bind_int64(stmt, 2, task.i1);
                sqlite3_bind_text(stmt, 3, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 4, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::DeleteWord: {
            const char* sql = "DELETE FROM user_words WHERE pinyin=? AND word=?;";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::RecordBigram: {
            const char* sql = "INSERT OR REPLACE INTO user_bigrams(prev_word, curr_word, freq, last_used) VALUES(?,?,?,?);";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_double(stmt, 3, task.d1);
                sqlite3_bind_int64(stmt, 4, task.i1);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::BlockWord: {
            const char* sql = "INSERT OR REPLACE INTO blocked_words(pinyin, word) VALUES(?,?);";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            const char* del_sql = "DELETE FROM user_words WHERE pinyin=? AND word=?;";
            if (sqlite3_prepare_v2(db_, del_sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::UnblockWord: {
            const char* sql = "DELETE FROM blocked_words WHERE pinyin=? AND word=?;";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::UpsertSnippet: {
            const char* sql = "INSERT OR REPLACE INTO snippets(code, expansion, is_dynamic, priority) VALUES(?,?,?,?);";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 3, task.b1 ? 1 : 0);
                sqlite3_bind_int(stmt, 4, static_cast<int>(task.i1));
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::DeleteSnippet: {
            const char* sql = "DELETE FROM snippets WHERE code=? AND expansion=?;";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::SetAppMode: {
            const char* sql = "INSERT OR REPLACE INTO app_modes(bundle_id, chinese_mode) VALUES(?,?);";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 2, task.b1 ? 1 : 0);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::DeleteAppMode: {
            const char* sql = "DELETE FROM app_modes WHERE bundle_id=?;";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::SavePack: {
            const char* sql = "INSERT OR REPLACE INTO packs(pack_id, name, path, entry_count, enabled) VALUES(?,?,?,?,?);";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, task.s2.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 3, task.s3.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int64(stmt, 4, task.i1);
                sqlite3_bind_int(stmt, 5, task.b1 ? 1 : 0);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::DeletePack: {
            const char* sql = "DELETE FROM packs WHERE pack_id=?;";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
        case WriteTask::Kind::SaveTypingStats: {
            const char* sql = "INSERT OR REPLACE INTO meta(k, v) VALUES('typing_stats', ?);";
            if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, task.s1.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            break;
        }
    }
}

} // namespace flowime
