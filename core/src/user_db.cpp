#include "flowime/user_db.hpp"
#include "flowime/lexicon.hpp"
#include "flowime/pinyin.hpp"
#include "flowime/utf8_path.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>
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

using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_finalize(stmt);
        stmt = nullptr;
    }
    return Statement(stmt, sqlite3_finalize);
}

std::string column_text(sqlite3_stmt* stmt, int column) {
    const auto* text = sqlite3_column_text(stmt, column);
    if (!text) return {};
    return std::string(reinterpret_cast<const char*>(text), static_cast<size_t>(sqlite3_column_bytes(stmt, column)));
}

bool exec_sql(sqlite3* db, const char* sql) {
    return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

int read_pragma(sqlite3* db, const char* sql) {
    auto stmt = prepare(db, sql);
    return stmt && sqlite3_step(stmt.get()) == SQLITE_ROW ? sqlite3_column_int(stmt.get(), 0) : -1;
}

bool ensure_column(sqlite3* db, const char* table, const char* column, const char* alter) {
    int rc = sqlite3_table_column_metadata(db, nullptr, table, column, nullptr, nullptr,
                                           nullptr, nullptr, nullptr);
    return rc == SQLITE_OK || (rc == SQLITE_ERROR && exec_sql(db, alter));
}

bool backup_database(sqlite3* source, const std::string& path) {
    sqlite3* dst = nullptr;
    int rc = sqlite3_open(path.c_str(), &dst);
    if (rc == SQLITE_OK) {
        sqlite3_busy_timeout(dst, 3000);
        auto* backup = sqlite3_backup_init(dst, "main", source, "main");
        if (backup) {
            rc = sqlite3_backup_step(backup, -1);
            int finish = sqlite3_backup_finish(backup);
            if (rc == SQLITE_DONE) rc = finish;
            if (rc == SQLITE_OK) {
                rc = sqlite3_exec(dst, "PRAGMA journal_mode=DELETE;", nullptr, nullptr, nullptr);
            }
        } else rc = sqlite3_errcode(dst);
    }
    int closed = sqlite3_close(dst);
    return rc == SQLITE_OK && closed == SQLITE_OK;
}

bool valid_timestamp(int64_t ts) {
    return ts >= 0 && ts <= now_epoch_sec() + 86400;
}

bool valid_frequency(double freq) {
    return std::isfinite(freq) && freq > 0.0 && freq <= 1.0e12;
}

void decayed_increment(sqlite3_context* ctx, int, sqlite3_value** args) {
    const double age = std::max(0.0, sqlite3_value_double(args[2]) - sqlite3_value_double(args[1]));
    double freq = sqlite3_value_double(args[0]);
    if (!valid_frequency(freq)) freq = 0.0;
    sqlite3_result_double(ctx, std::min(1.0e12, freq * std::exp(-0.693147 * age /
        (sqlite3_value_double(args[3]) * 86400.0)) + 1.0));
}

} // namespace

bool valid_crdt_op(const CrdtOp& op) {
    if (op.device_id.empty() || op.ts == 0 || !valid_timestamp(op.ts) || !std::isfinite(op.d1)) return false;
    if (op.op == "UPSERT_WORD" || op.op == "UPSERT_BIGRAM") {
        return !op.k1.empty() && !op.k2.empty() && valid_frequency(op.d1);
    }
    if (op.op == "DELETE_WORD") return !op.k1.empty() && !op.k2.empty();
    if (op.op == "UPSERT_SNIPPET") {
        return !op.k1.empty() && !op.k2.empty() && op.d1 >= INT32_MIN &&
            op.d1 <= INT32_MAX && std::trunc(op.d1) == op.d1;
    }
    if (op.op == "DELETE_SNIPPET") return !op.k1.empty() && !op.k2.empty();
    if (op.op == "BLOCK_WORD" || op.op == "UNBLOCK_WORD") return !op.k2.empty();
    return (op.op == "SET_APP_MODE" || op.op == "DELETE_APP_MODE") && !op.k1.empty();
}

UserDatabase::UserDatabase() = default;

UserDatabase::~UserDatabase() {
    close();
}

uint64_t UserDatabase::bigram_key(std::string_view prev, std::string_view curr) {
    return BinaryDictionary::hash_pair(prev, curr);
}

std::string UserDatabase::tombstone_key(std::string_view op, std::string_view k1, std::string_view k2) {
    std::string key;
    key.reserve(op.size() + k1.size() + k2.size() + 2);
    key.append(op);
    key.push_back('\t');
    key.append(k1);
    key.push_back('\t');
    key.append(k2);
    return key;
}

bool UserDatabase::backup_file(const std::string& source, const std::string& destination) {
    if (source.empty() || destination.empty()) return false;
    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(source.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    return rc == SQLITE_OK && sqlite3_busy_timeout(db.get(), 3000) == SQLITE_OK &&
        backup_database(db.get(), destination);
}

bool UserDatabase::open(const std::string& db_path) {
    close();
    device_id_.clear();
    std::error_code ec;
    const fs::path path = utf8_to_fs_path(db_path);
    const bool existed = fs::exists(path, ec);
    if (ec || db_path.empty()) return false;

    auto fail = [&] {
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    };
    if (sqlite3_open(db_path.c_str(), &db_) != SQLITE_OK) return fail();
    if (sqlite3_busy_timeout(db_, 3000) != SQLITE_OK) return fail();

    if (!exec_sql(db_, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA cache_size=-512; PRAGMA temp_store=MEMORY;") ||
        sqlite3_create_function_v2(db_, "flowime_increment", 4, SQLITE_UTF8 | SQLITE_DETERMINISTIC,
                                   nullptr, decayed_increment, nullptr, nullptr, nullptr) != SQLITE_OK ||
        !exec_sql(db_, "BEGIN IMMEDIATE;")) return fail();

    constexpr int schema_version = 4;
    const int version = read_pragma(db_, "PRAGMA user_version;");
    if (version < 0 || version > schema_version) return fail();
    if (existed && version < schema_version && fs::file_size(path, ec) > 0) {
        if (ec) return fail();
        const auto backup_dir = path.parent_path() / "backups";
        fs::create_directories(backup_dir, ec);
        if (ec) return fail();
        auto backup = backup_dir / path.filename();
        backup += ".v" + std::to_string(version) + ".bak";
        auto tmp = temporary_sibling(backup);
        // The write lock prevents a competing upgrade while the read connection takes the snapshot.
        if (backup_file(db_path, fs_path_to_utf8(tmp))) fs::rename(tmp, backup, ec);
        else ec = std::make_error_code(std::errc::io_error);
        if (ec) {
            std::error_code cleanup;
            fs::remove(tmp, cleanup);
            return fail();
        }
    }

    if (!init_schema() ||
        !ensure_column(db_, "user_words", "pinned", "ALTER TABLE user_words ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0;") ||
        !ensure_column(db_, "snippets", "is_dynamic", "ALTER TABLE snippets ADD COLUMN is_dynamic INTEGER NOT NULL DEFAULT 0;") ||
        !ensure_column(db_, "snippets", "priority", "ALTER TABLE snippets ADD COLUMN priority INTEGER NOT NULL DEFAULT 100;") ||
        !ensure_column(db_, "snippets", "updated_at", "ALTER TABLE snippets ADD COLUMN updated_at INTEGER NOT NULL DEFAULT 0;") ||
        !ensure_column(db_, "blocked_words", "updated_at", "ALTER TABLE blocked_words ADD COLUMN updated_at INTEGER NOT NULL DEFAULT 0;") ||
        !ensure_column(db_, "app_modes", "updated_at", "ALTER TABLE app_modes ADD COLUMN updated_at INTEGER NOT NULL DEFAULT 0;") ||
        !init_device_id() ||
        (version < schema_version && !exec_sql(db_, "PRAGMA user_version=4;")) ||
        !exec_sql(db_, "COMMIT;")) {
        exec_sql(db_, "ROLLBACK;");
        return fail();
    }
    data_version_ = read_pragma(db_, "PRAGMA data_version;");
    if (data_version_ < 0 || !load_caches_from_db()) return fail();
    stop_worker_ = false;
    write_failed_ = false;
    cache_needs_reload_.store(false);
    worker_ = std::thread(&UserDatabase::worker_loop, this);
    ready_.store(true);
    if (!seed_default_snippets()) { close(); return false; }
    return true;
}

void UserDatabase::close() {
    std::lock_guard mutation(mutation_mu_);
    ready_.store(false);
    if (worker_.joinable()) {
        {
            std::lock_guard lk(queue_mu_);
            stop_worker_ = true;
        }
        queue_cv_.notify_all();
        worker_.join();
    }
    std::lock_guard db_lock(db_mu_);
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool UserDatabase::init_schema() {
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
            updated_at INTEGER NOT NULL DEFAULT 0,
            PRIMARY KEY (pinyin, word)
        );
        CREATE TABLE IF NOT EXISTS snippets (
            code TEXT NOT NULL,
            expansion TEXT NOT NULL,
            is_dynamic INTEGER NOT NULL DEFAULT 0,
            priority INTEGER NOT NULL DEFAULT 100,
            updated_at INTEGER NOT NULL DEFAULT 0,
            PRIMARY KEY (code, expansion)
        );
        CREATE TABLE IF NOT EXISTS app_modes (
            bundle_id TEXT PRIMARY KEY,
            chinese_mode INTEGER NOT NULL DEFAULT 1,
            updated_at INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS packs (
            pack_id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            path TEXT NOT NULL,
            entry_count INTEGER NOT NULL DEFAULT 0,
            enabled INTEGER NOT NULL DEFAULT 1
        );
        CREATE TABLE IF NOT EXISTS crdt_tombstones (
            op TEXT NOT NULL,
            k1 TEXT NOT NULL,
            k2 TEXT NOT NULL,
            deleted_at INTEGER NOT NULL,
            PRIMARY KEY (op, k1, k2)
        );
        CREATE TABLE IF NOT EXISTS sync_log (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            op TEXT NOT NULL,
            payload TEXT NOT NULL,
            ts INTEGER NOT NULL
        );
    )SQL";
    return exec_sql(db_, sql);
}

bool UserDatabase::init_device_id() {
    auto stmt = prepare(db_, "SELECT v FROM meta WHERE k='device_id';");
    if (!stmt) return false;
    int step = sqlite3_step(stmt.get());
    if (step == SQLITE_ROW) {
        const auto* value = sqlite3_column_text(stmt.get(), 0);
        if (!value) return false;
        device_id_ = reinterpret_cast<const char*>(value);
    } else if (step != SQLITE_DONE) return false;

    if (!device_id_.empty()) return device_id_.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
    std::random_device random;
    std::mt19937_64 gen(random());
    std::ostringstream id;
    id << "dev_" << std::hex << gen();
    device_id_ = id.str();
    stmt = prepare(db_, "INSERT OR REPLACE INTO meta(k, v) VALUES('device_id', ?);");
    return stmt && sqlite3_bind_text(stmt.get(), 1, device_id_.c_str(), -1, SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_step(stmt.get()) == SQLITE_DONE;
}

bool UserDatabase::load_caches_from_db() {
    decltype(by_pinyin_) words;
    decltype(by_initials_) initials;
    decltype(user_bigrams_) bigrams;
    decltype(blocked_set_) blocked;
    decltype(blocked_hashes_) blocked_hashes;
    decltype(blocked_ts_) blocked_ts;
    decltype(snippets_by_code_) snippets;
    decltype(snippet_ts_) snippet_ts;
    decltype(app_modes_) app_modes;
    decltype(app_mode_ts_) app_mode_ts;
    decltype(tombstones_) tombstones;
    TypingStats stats{};
    stats.today_date = today_ymd_string();

    auto read = [&](const char* sql, auto row) {
        auto stmt = prepare(db_, sql);
        if (!stmt) return false;
        int rc;
        while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) row(stmt.get());
        return rc == SQLITE_DONE;
    };
    if (!read("SELECT pinyin, word, freq, last_used, pinned FROM user_words;", [&](sqlite3_stmt* stmt) {
            UserWordEntry e{column_text(stmt, 1), column_text(stmt, 0), sqlite3_column_double(stmt, 2),
                            sqlite3_column_int64(stmt, 3), sqlite3_column_int(stmt, 4) != 0};
            if (!e.word.empty() && !e.pinyin.empty() && valid_frequency(e.freq) && valid_timestamp(e.last_used)) {
                words[e.pinyin].push_back(e);
                const auto abbreviated = PinyinProcessor::to_initials(e.pinyin);
                if (!abbreviated.empty()) initials[abbreviated].push_back(std::move(e));
            }
        }) ||
        !read("SELECT prev_word, curr_word, freq, last_used FROM user_bigrams;", [&](sqlite3_stmt* stmt) {
            UserBigramEntry b{column_text(stmt, 0), column_text(stmt, 1), sqlite3_column_double(stmt, 2),
                              sqlite3_column_int64(stmt, 3)};
            if (!b.prev_word.empty() && !b.curr_word.empty() && valid_frequency(b.freq) && valid_timestamp(b.last_used)) {
                bigrams[bigram_key(b.prev_word, b.curr_word)] = std::move(b);
            }
        }) ||
        !read("SELECT pinyin, word, updated_at FROM blocked_words;", [&](sqlite3_stmt* stmt) {
            const auto py = column_text(stmt, 0);
            const auto word = column_text(stmt, 1);
            const int64_t ts = sqlite3_column_int64(stmt, 2);
            const auto key = py + "\t" + word;
            blocked.insert(key);
            blocked_hashes.insert(bigram_key(py, word));
            blocked_ts[key] = ts > 0 ? ts : 1;
        }) ||
        !read("SELECT code, expansion, is_dynamic, priority, updated_at FROM snippets;", [&](sqlite3_stmt* stmt) {
            SnippetItem item{column_text(stmt, 0), column_text(stmt, 1), sqlite3_column_int(stmt, 2) != 0,
                             sqlite3_column_int(stmt, 3)};
            const int64_t ts = sqlite3_column_int64(stmt, 4);
            snippet_ts[item.code + "\t" + item.expansion] = ts > 0 ? ts : 1;
            snippets[item.code].push_back(std::move(item));
        }) ||
        !read("SELECT bundle_id, chinese_mode, updated_at FROM app_modes;", [&](sqlite3_stmt* stmt) {
            const auto bid = column_text(stmt, 0);
            app_modes[bid] = sqlite3_column_int(stmt, 1) != 0;
            const int64_t ts = sqlite3_column_int64(stmt, 2);
            app_mode_ts[bid] = ts > 0 ? ts : 1;
        }) ||
        !read("SELECT op, k1, k2, deleted_at FROM crdt_tombstones;", [&](sqlite3_stmt* stmt) {
            const auto op = column_text(stmt, 0);
            const auto k1 = column_text(stmt, 1);
            const auto k2 = column_text(stmt, 2);
            const int64_t ts = sqlite3_column_int64(stmt, 3);
            if (!op.empty() && valid_timestamp(ts) && ts > 0) {
                tombstones[tombstone_key(op, k1, k2)] = ts;
            }
        }) ||
        !read("SELECT v FROM meta WHERE k='typing_stats';", [&](sqlite3_stmt* stmt) {
            std::istringstream input(column_text(stmt, 0));
            TypingStats saved{};
            if (input >> saved.total_chars >> saved.today_chars >> saved.total_commits >>
                saved.auto_phrases >> saved.typo_rescues >> saved.today_date) {
                if (saved.today_date != stats.today_date) saved.today_chars = 0;
                saved.today_date = stats.today_date;
                stats = std::move(saved);
            }
        })) return false;

    std::unique_lock lk(cache_mu_);
    by_pinyin_.swap(words);
    by_initials_.swap(initials);
    user_bigrams_.swap(bigrams);
    blocked_set_.swap(blocked);
    blocked_hashes_.swap(blocked_hashes);
    blocked_ts_.swap(blocked_ts);
    snippets_by_code_.swap(snippets);
    snippet_ts_.swap(snippet_ts);
    app_modes_.swap(app_modes);
    app_mode_ts_.swap(app_mode_ts);
    tombstones_.swap(tombstones);
    typing_stats_ = std::move(stats);
    has_user_words_.store(!by_pinyin_.empty(), std::memory_order_relaxed);
    has_bigrams_.store(!user_bigrams_.empty(), std::memory_order_relaxed);
    has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);
    return true;
}

bool UserDatabase::seed_default_snippets() {
    {
        std::shared_lock lk(cache_mu_);
        if (!snippets_by_code_.empty()) return true;
    }
    return upsert_snippet(SnippetItem{"rq", "$date", true, 120}) &&
        upsert_snippet(SnippetItem{"sj", "$time", true, 120}) &&
        upsert_snippet(SnippetItem{"xq", "$weekday", true, 110}) &&
        upsert_snippet(SnippetItem{"dt", "$datetime", true, 110}) &&
        set_app_chinese_mode("com.apple.Terminal", false) &&
        set_app_chinese_mode("com.googlecode.iterm2", false) &&
        set_app_chinese_mode("dev.warp.Warp-Stable", false) &&
        set_app_chinese_mode("com.microsoft.VSCode", false) &&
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
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return 0.0;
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
            next_freq = std::min(1.0e12, it->second.freq * std::exp(-kLambda * dt) + 1.0);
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
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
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
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return;
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return;

    int64_t now = now_epoch_sec();
    UserWordEntry updated{word, py, 1.0, now, false};

    {
        std::unique_lock lk(cache_mu_);
        if (blocked_hashes_.contains(bigram_key(py, word))) return;
        auto it = by_pinyin_.find(py);
        if (it != by_pinyin_.end()) {
            for (const auto& e : it->second) {
                if (e.word == word) {
                    constexpr double kLambda = 0.693147 / (14.0 * 86400.0);
                    double dt = static_cast<double>(std::max<int64_t>(0, now - e.last_used));
                    updated.freq = std::min(1.0e12, e.freq * std::exp(-kLambda * dt) + 1.0);
                    updated.pinned = e.pinned;
                    break;
                }
            }
        }
        upsert_memory_word(updated);
        tombstones_.erase(tombstone_key("DELETE_WORD", py, word));
    }

    WriteTask t;
    t.kind = WriteTask::Kind::RecordCommit;
    t.s1 = py; t.s2 = word; t.d1 = updated.freq; t.i1 = now; t.b1 = updated.pinned;
    enqueue(std::move(t));
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
}

bool UserDatabase::add_user_word(const std::string& raw_pinyin, const std::string& word, bool pinned) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return false;

    int64_t now = now_epoch_sec();
    UserWordEntry entry{word, py, 5.0, now, pinned};
    WriteTask t;
    t.kind = WriteTask::Kind::AddWord;
    t.s1 = py; t.s2 = word; t.d1 = entry.freq; t.i1 = now; t.b1 = pinned;
    if (!flush() || !execute_task(t)) return false;
    {
        std::unique_lock lk(cache_mu_);
        const auto bk = py + "\t" + word;
        blocked_set_.erase(bk);
        blocked_hashes_.erase(bigram_key(py, word));
        blocked_ts_.erase(bk);
        has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);
        tombstones_.erase(tombstone_key("DELETE_WORD", py, word));
        upsert_memory_word(entry);
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);

    return true;
}

bool UserDatabase::set_user_word_pinned(const std::string& raw_pinyin, const std::string& word, bool pinned) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return false;
    int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::SetPinned;
    t.s1 = py; t.s2 = word; t.b1 = pinned; t.i1 = now;
    if (!flush() || !execute_task(t)) return false;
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
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

bool UserDatabase::delete_user_word(const std::string& raw_pinyin, const std::string& word) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (py.empty() || word.empty()) return false;
    const int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::DeleteWord;
    t.s1 = py; t.s2 = word; t.i1 = now;
    if (!flush() || !execute_task(t)) return false;
    {
        std::unique_lock lk(cache_mu_);
        remove_memory_word(py, word);
        auto& ts = tombstones_[tombstone_key("DELETE_WORD", py, word)];
        if (now > ts) ts = now;
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

uint64_t UserDatabase::prune_stale_words(int64_t older_than_days, double max_freq) {
    int64_t now = now_epoch_sec();
    if (!std::isfinite(max_freq) || older_than_days > now / 86400) return 0;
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
    uint64_t deleted = 0;
    for (const auto& [py, wd] : to_delete) {
        if (delete_user_word(py, wd)) ++deleted;
    }
    return deleted;
}

bool UserDatabase::block_word(const std::string& raw_pinyin, const std::string& word) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (word.empty()) return false;
    const int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::BlockWord;
    t.s1 = py; t.s2 = word; t.i1 = now;
    if (!flush() || !execute_task(t)) return false;
    {
        std::unique_lock lk(cache_mu_);
        const auto bk = py + "\t" + word;
        blocked_set_.insert(bk);
        blocked_hashes_.insert(bigram_key(py, word));
        blocked_ts_[bk] = now;
        has_blocked_.store(true, std::memory_order_relaxed);
        tombstones_.erase(tombstone_key("UNBLOCK_WORD", py, word));
        remove_memory_word(py, word);
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

bool UserDatabase::unblock_word(const std::string& raw_pinyin, const std::string& word) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    std::string py = PinyinProcessor::normalize_pinyin(raw_pinyin);
    if (word.empty()) return false;
    const int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::UnblockWord;
    t.s1 = py; t.s2 = word; t.i1 = now;
    if (!flush() || !execute_task(t)) return false;
    {
        std::unique_lock lk(cache_mu_);
        const auto bk = py + "\t" + word;
        blocked_set_.erase(bk);
        blocked_hashes_.erase(bigram_key(py, word));
        blocked_ts_.erase(bk);
        has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);
        auto& ts = tombstones_[tombstone_key("UNBLOCK_WORD", py, word)];
        if (now > ts) ts = now;
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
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
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    if (item.code.empty() || item.expansion.empty()) return false;
    const int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::UpsertSnippet;
    t.s1 = item.code; t.s2 = item.expansion; t.b1 = item.is_dynamic; t.i1 = item.priority; t.i2 = now;
    if (!flush() || !execute_task(t)) return false;
    {
        std::unique_lock lk(cache_mu_);
        auto& vec = snippets_by_code_[item.code];
        bool found = false;
        for (auto& existing : vec) {
            if (existing.expansion == item.expansion) { existing = item; found = true; break; }
        }
        if (!found) vec.push_back(item);
        snippet_ts_[item.code + "\t" + item.expansion] = now;
        tombstones_.erase(tombstone_key("DELETE_SNIPPET", item.code, item.expansion));
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

bool UserDatabase::delete_snippet(const std::string& code, const std::string& expansion) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    const int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::DeleteSnippet;
    t.s1 = code; t.s2 = expansion; t.i1 = now;
    if (!flush() || !execute_task(t)) return false;
    {
        std::unique_lock lk(cache_mu_);
        auto it = snippets_by_code_.find(code);
        if (it != snippets_by_code_.end()) {
            auto& v = it->second;
            v.erase(std::remove_if(v.begin(), v.end(), [&](const SnippetItem& s) { return s.expansion == expansion; }), v.end());
            if (v.empty()) snippets_by_code_.erase(it);
        }
        snippet_ts_.erase(code + "\t" + expansion);
        auto& ts = tombstones_[tombstone_key("DELETE_SNIPPET", code, expansion)];
        if (now > ts) ts = now;
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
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

bool UserDatabase::set_app_chinese_mode(const std::string& bundle_id, bool chinese_mode) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    if (bundle_id.empty()) return false;
    const int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::SetAppMode;
    t.s1 = bundle_id; t.b1 = chinese_mode; t.i1 = now;
    if (!flush() || !execute_task(t)) return false;
    {
        std::unique_lock lk(cache_mu_);
        app_modes_[bundle_id] = chinese_mode;
        app_mode_ts_[bundle_id] = now;
        tombstones_.erase(tombstone_key("DELETE_APP_MODE", bundle_id, ""));
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void UserDatabase::delete_app_chinese_mode(const std::string& bundle_id) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return;
    if (bundle_id.empty()) return;
    const int64_t now = now_epoch_sec();
    WriteTask t;
    t.kind = WriteTask::Kind::DeleteAppMode;
    t.s1 = bundle_id; t.i1 = now;
    if (!flush() || !execute_task(t)) return;
    {
        std::unique_lock lk(cache_mu_);
        app_modes_.erase(bundle_id);
        app_mode_ts_.erase(bundle_id);
        auto& ts = tombstones_[tombstone_key("DELETE_APP_MODE", bundle_id, "")];
        if (now > ts) ts = now;
    }
    dirty_generation_.fetch_add(1, std::memory_order_relaxed);
}

std::vector<std::pair<std::string, bool>> UserDatabase::list_app_modes() const {
    std::shared_lock lk(cache_mu_);
    std::vector<std::pair<std::string, bool>> out;
    out.reserve(app_modes_.size());
    for (const auto& [k, v] : app_modes_) out.emplace_back(k, v);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

bool UserDatabase::save_pack_state(const PackInfo& info) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    WriteTask t;
    t.kind = WriteTask::Kind::SavePack;
    t.s1 = info.id; t.s2 = info.name; t.s3 = info.path; t.i1 = static_cast<int64_t>(info.entry_count); t.b1 = info.enabled;
    return flush() && execute_task(t);
}

bool UserDatabase::delete_pack_state(const std::string& pack_id) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return false;
    WriteTask t;
    t.kind = WriteTask::Kind::DeletePack;
    t.s1 = pack_id;
    return flush() && execute_task(t);
}

std::optional<std::vector<PackInfo>> UserDatabase::load_saved_packs() const {
    std::lock_guard lk(db_mu_);
    if (!db_) return std::nullopt;
    auto stmt = prepare(db_, "SELECT pack_id, name, path, entry_count, enabled FROM packs;");
    if (!stmt) return std::nullopt;
    std::vector<PackInfo> packs;
    int rc;
    while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
        const auto count = sqlite3_column_int64(stmt.get(), 3);
        if (count < 0) continue;
        packs.push_back(PackInfo{column_text(stmt.get(), 0), column_text(stmt.get(), 1),
                                 column_text(stmt.get(), 2), static_cast<uint64_t>(count),
                                 sqlite3_column_int(stmt.get(), 4) != 0, false});
    }
    if (rc != SQLITE_DONE) return std::nullopt;
    return packs;
}

std::vector<CrdtOp> UserDatabase::snapshot_all_crdt_ops() const {
    std::shared_lock lk(cache_mu_);
    std::vector<CrdtOp> ops;
    const int64_t now = now_epoch_sec();
    const int64_t tombstone_cutoff = now - 180LL * 86400LL;

    for (const auto& [py, list] : by_pinyin_) {
        for (const auto& e : list) {
            ops.push_back(CrdtOp{device_id_, e.last_used > 0 ? e.last_used : 1, "UPSERT_WORD", e.pinyin, e.word, e.freq, e.pinned});
        }
    }
    for (const auto& [k, b] : user_bigrams_) {
        ops.push_back(CrdtOp{device_id_, b.last_used > 0 ? b.last_used : 1, "UPSERT_BIGRAM", b.prev_word, b.curr_word, b.freq, false});
    }
    for (const auto& bk : blocked_set_) {
        auto tab = bk.find('\t');
        if (tab != std::string::npos) {
            auto ts_it = blocked_ts_.find(bk);
            int64_t ts = (ts_it != blocked_ts_.end() && ts_it->second > 0) ? ts_it->second : 1;
            ops.push_back(CrdtOp{device_id_, ts, "BLOCK_WORD", bk.substr(0, tab), bk.substr(tab + 1), 0.0, false});
        }
    }
    for (const auto& [code, list] : snippets_by_code_) {
        for (const auto& s : list) {
            auto ts_it = snippet_ts_.find(s.code + "\t" + s.expansion);
            int64_t ts = (ts_it != snippet_ts_.end() && ts_it->second > 0) ? ts_it->second : 1;
            ops.push_back(CrdtOp{device_id_, ts, "UPSERT_SNIPPET", s.code, s.expansion, static_cast<double>(s.priority), s.is_dynamic});
        }
    }
    for (const auto& [bid, cn] : app_modes_) {
        auto ts_it = app_mode_ts_.find(bid);
        int64_t ts = (ts_it != app_mode_ts_.end() && ts_it->second > 0) ? ts_it->second : 1;
        ops.push_back(CrdtOp{device_id_, ts, "SET_APP_MODE", bid, "", 0.0, cn});
    }
    for (const auto& [tkey, deleted_at] : tombstones_) {
        if (deleted_at < tombstone_cutoff || deleted_at <= 0) continue;
        size_t t1 = tkey.find('\t');
        if (t1 == std::string::npos) continue;
        size_t t2 = tkey.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;
        ops.push_back(CrdtOp{
            device_id_, deleted_at,
            tkey.substr(0, t1),
            tkey.substr(t1 + 1, t2 - t1 - 1),
            tkey.substr(t2 + 1),
            0.0, false
        });
    }
    return ops;
}

std::optional<uint64_t> UserDatabase::apply_crdt_ops(const std::vector<CrdtOp>& ops) {
    if (!ready_ || !flush()) return std::nullopt;
    uint64_t applied = 0;
    bool ok = true;

    auto get_tombstone_ts = [&](std::string_view kind, std::string_view k1, std::string_view k2) -> int64_t {
        std::shared_lock lk(cache_mu_);
        auto it = tombstones_.find(tombstone_key(kind, k1, k2));
        return it == tombstones_.end() ? 0 : it->second;
    };

    auto get_word_ts = [&](const std::string& py, const std::string& word) -> std::optional<int64_t> {
        std::shared_lock lk(cache_mu_);
        auto it = by_pinyin_.find(py);
        if (it == by_pinyin_.end()) return std::nullopt;
        for (const auto& e : it->second) {
            if (e.word == word) return e.last_used;
        }
        return std::nullopt;
    };

    // Process deletions first or sort by timestamp ascending so LWW converges regardless of peer file order
    std::vector<const CrdtOp*> ordered;
    ordered.reserve(ops.size());
    for (const auto& op : ops) {
        if (!valid_crdt_op(op) || op.device_id == device_id_) continue;
        ordered.push_back(&op);
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const CrdtOp* a, const CrdtOp* b) {
        if (a->ts != b->ts) return a->ts < b->ts;
        // On equal timestamp, deletion wins deterministically across all replicas
        const bool a_del = a->op.rfind("DELETE_", 0) == 0 || a->op == "UNBLOCK_WORD";
        const bool b_del = b->op.rfind("DELETE_", 0) == 0 || b->op == "UNBLOCK_WORD";
        return a_del < b_del;
    });

    for (const CrdtOp* op_ptr : ordered) {
        const auto& op = *op_ptr;
        if (op.op == "UPSERT_WORD") {
            const std::string py = PinyinProcessor::normalize_pinyin(op.k1);
            if (py.empty()) continue;
            if (get_tombstone_ts("DELETE_WORD", py, op.k2) >= op.ts) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::MergeWord;
            task.s1 = py;
            task.s2 = op.k2;
            task.d1 = op.d1;
            task.i1 = op.ts;
            task.b1 = op.b1;
            std::lock_guard mutation(mutation_mu_);
            bool changed = false;
            ok = flush() && execute_task(task, &changed);
            if (ok && changed) {
                std::unique_lock lk(cache_mu_);
                tombstones_.erase(tombstone_key("DELETE_WORD", py, op.k2));
                ++applied;
            }
        } else if (op.op == "DELETE_WORD") {
            const std::string py = PinyinProcessor::normalize_pinyin(op.k1);
            if (py.empty()) continue;
            auto local_ts = get_word_ts(py, op.k2);
            if (local_ts.has_value() && *local_ts > op.ts) continue;
            if (!local_ts.has_value() && get_tombstone_ts("DELETE_WORD", py, op.k2) >= op.ts) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::DeleteWord;
            task.s1 = py;
            task.s2 = op.k2;
            task.i1 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            bool changed = false;
            ok = flush() && execute_task(task, &changed);
            if (ok) {
                std::unique_lock lk(cache_mu_);
                remove_memory_word(py, op.k2);
                auto& ts = tombstones_[tombstone_key("DELETE_WORD", py, op.k2)];
                if (op.ts > ts) ts = op.ts;
                if (local_ts.has_value() || changed) ++applied;
            }
        } else if (op.op == "UPSERT_BIGRAM") {
            WriteTask task;
            task.kind = WriteTask::Kind::MergeBigram;
            task.s1 = op.k1;
            task.s2 = op.k2;
            task.d1 = op.d1;
            task.i1 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            bool changed = false;
            ok = flush() && execute_task(task, &changed);
            if (changed) ++applied;
        } else if (op.op == "BLOCK_WORD") {
            const std::string py = PinyinProcessor::normalize_pinyin(op.k1);
            if (get_tombstone_ts("UNBLOCK_WORD", py, op.k2) >= op.ts) continue;
            int64_t existing_ts = 0;
            {
                std::shared_lock lk(cache_mu_);
                auto it = blocked_ts_.find(py + "\t" + op.k2);
                if (it != blocked_ts_.end()) existing_ts = it->second;
            }
            if (existing_ts >= op.ts) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::BlockWord;
            task.s1 = py;
            task.s2 = op.k2;
            task.i1 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            ok = flush() && execute_task(task);
            if (ok) {
                std::unique_lock lk(cache_mu_);
                const auto bk = py + "\t" + op.k2;
                blocked_set_.insert(bk);
                blocked_hashes_.insert(bigram_key(py, op.k2));
                blocked_ts_[bk] = op.ts;
                has_blocked_.store(true, std::memory_order_relaxed);
                tombstones_.erase(tombstone_key("UNBLOCK_WORD", py, op.k2));
                remove_memory_word(py, op.k2);
                ++applied;
            }
        } else if (op.op == "UNBLOCK_WORD") {
            const std::string py = PinyinProcessor::normalize_pinyin(op.k1);
            int64_t existing_ts = 0;
            bool was_blocked = false;
            {
                std::shared_lock lk(cache_mu_);
                const auto bk = py + "\t" + op.k2;
                was_blocked = blocked_set_.count(bk) > 0;
                auto it = blocked_ts_.find(bk);
                if (it != blocked_ts_.end()) existing_ts = it->second;
            }
            if (was_blocked && existing_ts > op.ts) continue;
            if (!was_blocked && get_tombstone_ts("UNBLOCK_WORD", py, op.k2) >= op.ts) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::UnblockWord;
            task.s1 = py;
            task.s2 = op.k2;
            task.i1 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            ok = flush() && execute_task(task);
            if (ok) {
                std::unique_lock lk(cache_mu_);
                const auto bk = py + "\t" + op.k2;
                blocked_set_.erase(bk);
                blocked_hashes_.erase(bigram_key(py, op.k2));
                blocked_ts_.erase(bk);
                has_blocked_.store(!blocked_set_.empty(), std::memory_order_relaxed);
                auto& ts = tombstones_[tombstone_key("UNBLOCK_WORD", py, op.k2)];
                if (op.ts > ts) ts = op.ts;
                if (was_blocked) ++applied;
            }
        } else if (op.op == "UPSERT_SNIPPET") {
            if (get_tombstone_ts("DELETE_SNIPPET", op.k1, op.k2) >= op.ts) continue;
            int64_t existing_ts = 0;
            {
                std::shared_lock lk(cache_mu_);
                auto it = snippet_ts_.find(op.k1 + "\t" + op.k2);
                if (it != snippet_ts_.end()) existing_ts = it->second;
            }
            if (existing_ts >= op.ts) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::UpsertSnippet;
            task.s1 = op.k1;
            task.s2 = op.k2;
            task.b1 = op.b1;
            task.i1 = static_cast<int32_t>(op.d1);
            task.i2 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            ok = flush() && execute_task(task);
            if (ok) {
                std::unique_lock lk(cache_mu_);
                SnippetItem item{op.k1, op.k2, op.b1, static_cast<int32_t>(op.d1)};
                auto& vec = snippets_by_code_[op.k1];
                bool found = false;
                for (auto& existing : vec) {
                    if (existing.expansion == op.k2) { existing = item; found = true; break; }
                }
                if (!found) vec.push_back(item);
                snippet_ts_[op.k1 + "\t" + op.k2] = op.ts;
                tombstones_.erase(tombstone_key("DELETE_SNIPPET", op.k1, op.k2));
                ++applied;
            }
        } else if (op.op == "DELETE_SNIPPET") {
            int64_t existing_ts = 0;
            bool had_snippet = false;
            {
                std::shared_lock lk(cache_mu_);
                auto it = snippet_ts_.find(op.k1 + "\t" + op.k2);
                if (it != snippet_ts_.end()) { had_snippet = true; existing_ts = it->second; }
            }
            if (had_snippet && existing_ts > op.ts) continue;
            if (!had_snippet && get_tombstone_ts("DELETE_SNIPPET", op.k1, op.k2) >= op.ts) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::DeleteSnippet;
            task.s1 = op.k1;
            task.s2 = op.k2;
            task.i1 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            ok = flush() && execute_task(task);
            if (ok) {
                std::unique_lock lk(cache_mu_);
                auto it = snippets_by_code_.find(op.k1);
                if (it != snippets_by_code_.end()) {
                    auto& v = it->second;
                    v.erase(std::remove_if(v.begin(), v.end(), [&](const SnippetItem& s) { return s.expansion == op.k2; }), v.end());
                    if (v.empty()) snippets_by_code_.erase(it);
                }
                snippet_ts_.erase(op.k1 + "\t" + op.k2);
                auto& ts = tombstones_[tombstone_key("DELETE_SNIPPET", op.k1, op.k2)];
                if (op.ts > ts) ts = op.ts;
                if (had_snippet) ++applied;
            }
        } else if (op.op == "SET_APP_MODE") {
            if (get_tombstone_ts("DELETE_APP_MODE", op.k1, "") >= op.ts) continue;
            int64_t existing_ts = 0;
            bool had_mode = false;
            bool same_val = false;
            {
                std::shared_lock lk(cache_mu_);
                auto it = app_modes_.find(op.k1);
                if (it != app_modes_.end()) { had_mode = true; same_val = (it->second == op.b1); }
                auto tit = app_mode_ts_.find(op.k1);
                if (tit != app_mode_ts_.end()) existing_ts = tit->second;
            }
            if (had_mode && (existing_ts > op.ts || (existing_ts == op.ts && same_val))) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::SetAppMode;
            task.s1 = op.k1;
            task.b1 = op.b1;
            task.i1 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            ok = flush() && execute_task(task);
            if (ok) {
                std::unique_lock lk(cache_mu_);
                app_modes_[op.k1] = op.b1;
                app_mode_ts_[op.k1] = op.ts;
                tombstones_.erase(tombstone_key("DELETE_APP_MODE", op.k1, ""));
                if (!had_mode || !same_val) ++applied;
            }
        } else if (op.op == "DELETE_APP_MODE") {
            int64_t existing_ts = 0;
            bool had_mode = false;
            {
                std::shared_lock lk(cache_mu_);
                had_mode = app_modes_.count(op.k1) > 0;
                auto tit = app_mode_ts_.find(op.k1);
                if (tit != app_mode_ts_.end()) existing_ts = tit->second;
            }
            if (had_mode && existing_ts > op.ts) continue;
            if (!had_mode && get_tombstone_ts("DELETE_APP_MODE", op.k1, "") >= op.ts) continue;
            WriteTask task;
            task.kind = WriteTask::Kind::DeleteAppMode;
            task.s1 = op.k1;
            task.i1 = op.ts;
            std::lock_guard mutation(mutation_mu_);
            ok = flush() && execute_task(task);
            if (ok) {
                std::unique_lock lk(cache_mu_);
                app_modes_.erase(op.k1);
                app_mode_ts_.erase(op.k1);
                auto& ts = tombstones_[tombstone_key("DELETE_APP_MODE", op.k1, "")];
                if (op.ts > ts) ts = op.ts;
                if (had_mode) ++applied;
            }
        }
        if (!ok) break;
    }
    if (applied > 0) dirty_generation_.fetch_add(1, std::memory_order_relaxed);
    if (!reload_from_disk() || !ok) return std::nullopt;
    return applied;
}

bool UserDatabase::has_external_changes() {
    if (cache_needs_reload_.load()) return true;
    std::lock_guard lk(db_mu_);
    if (!db_) return false;
    const int version = read_pragma(db_, "PRAGMA data_version;");
    return version >= 0 && version != data_version_;
}

bool UserDatabase::reload_from_disk() {
    std::lock_guard mutation(mutation_mu_);
    const bool flushed = flush();
    std::lock_guard lk(db_mu_);
    if (!db_) return false;
    const int version = read_pragma(db_, "PRAGMA data_version;");
    if (version < 0 || !load_caches_from_db()) return false;
    data_version_ = version;
    cache_needs_reload_.store(false);
    return flushed;
}

void UserDatabase::enqueue(WriteTask task) {
    {
        std::lock_guard lk(queue_mu_);
        if (!ready_ || stop_worker_) return;
        write_queue_.push(std::move(task));
    }
    queue_cv_.notify_one();
}

bool UserDatabase::flush() {
    std::unique_lock lk(queue_mu_);
    if (!ready_) return false;
    flush_cv_.wait(lk, [&] { return write_queue_.empty() && !worker_busy_; });
    return !std::exchange(write_failed_, false);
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
        bool ok = false;
        try { ok = execute_task(task); }
        catch (...) { }
        if (!ok) cache_needs_reload_.store(true);
        {
            std::lock_guard lk(queue_mu_);
            write_failed_ = write_failed_ || !ok;
            worker_busy_ = false;
            if (write_queue_.empty()) flush_cv_.notify_all();
        }
    }
}

void UserDatabase::record_typing_stat(uint64_t chars_delta, bool auto_phrase_created, bool typo_rescued) {
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return;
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
    std::lock_guard mutation(mutation_mu_);
    if (!ready_) return;
    std::string today = today_ymd_string();
    WriteTask t;
    t.kind = WriteTask::Kind::SaveTypingStats;
    t.s1 = "0 0 0 0 0 " + today;
    if (!flush() || !execute_task(t)) return;
    {
        std::unique_lock lk(cache_mu_);
        typing_stats_ = TypingStats{};
        typing_stats_.today_date = today;
    }
}

bool UserDatabase::execute_task(const WriteTask& task, bool* changed) {
    std::lock_guard db_lk(db_mu_);
    if (!db_) return false;
    auto write = [&](const char* sql, const auto&... args) {
        auto stmt = prepare(db_, sql);
        if (!stmt) return false;
        int i = 0;
        auto bind = [&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            ++i;
            if constexpr (std::is_same_v<T, std::string>) {
                return sqlite3_bind_text64(stmt.get(), i, value.data(), value.size(), SQLITE_TRANSIENT, SQLITE_UTF8);
            } else if constexpr (std::is_same_v<T, double>) {
                return sqlite3_bind_double(stmt.get(), i, value);
            } else {
                return sqlite3_bind_int64(stmt.get(), i, value);
            }
        };
        if (!((bind(args) == SQLITE_OK) && ...) || sqlite3_step(stmt.get()) != SQLITE_DONE) return false;
        if (changed) *changed = sqlite3_changes(db_) > 0;
        return true;
    };
    auto transaction = [&](auto action) {
        if (!exec_sql(db_, "BEGIN IMMEDIATE;")) return false;
        if (action() && exec_sql(db_, "COMMIT;")) return true;
        exec_sql(db_, "ROLLBACK;");
        return false;
    };
    const auto& a = task.s1;
    const auto& b = task.s2;
    const auto timestamp = task.i1;
    const auto flag = task.b1 ? 1 : 0;
    constexpr auto unblock = "DELETE FROM blocked_words WHERE pinyin=? AND word=?;";
    constexpr auto erase_word = "DELETE FROM user_words WHERE pinyin=? AND word=?;";
    constexpr auto upsert_tomb =
        "INSERT INTO crdt_tombstones(op,k1,k2,deleted_at) VALUES(?,?,?,?) "
        "ON CONFLICT(op,k1,k2) DO UPDATE SET deleted_at=max(deleted_at,excluded.deleted_at) "
        "WHERE excluded.deleted_at>deleted_at;";
    constexpr auto clear_tomb =
        "DELETE FROM crdt_tombstones WHERE op=? AND k1=? AND k2=? AND deleted_at<=?;";
    switch (task.kind) {
        case WriteTask::Kind::RecordCommit:
            return transaction([&] {
                return write(clear_tomb, std::string("DELETE_WORD"), a, b, timestamp) &&
                    write("INSERT INTO user_words(pinyin,word,freq,last_used,pinned) "
                          "SELECT ?,?,1,?,0 WHERE NOT EXISTS (SELECT 1 FROM blocked_words WHERE pinyin=? AND word=?) "
                          "ON CONFLICT(pinyin,word) DO UPDATE SET "
                          "freq=flowime_increment(freq,last_used,excluded.last_used,14), "
                          "last_used=max(last_used,excluded.last_used);", a, b, timestamp, a, b);
            });
        case WriteTask::Kind::AddWord:
            return transaction([&] {
                return write(unblock, a, b) &&
                    write(clear_tomb, std::string("DELETE_WORD"), a, b, timestamp) &&
                    write("INSERT INTO user_words(pinyin,word,freq,last_used,pinned) VALUES(?,?,?,?,?) "
                          "ON CONFLICT(pinyin,word) DO UPDATE SET freq=max(freq,excluded.freq), "
                          "last_used=max(last_used,excluded.last_used), pinned=max(pinned,excluded.pinned);",
                          a, b, task.d1, timestamp, flag);
            });
        case WriteTask::Kind::MergeWord:
            return transaction([&] {
                bool word_changed = false;
                bool ok_clear = write(clear_tomb, std::string("DELETE_WORD"), a, b, timestamp);
                bool ok_merge = write("INSERT INTO user_words(pinyin,word,freq,last_used,pinned) "
                                      "SELECT ?,?,?,?,? WHERE NOT EXISTS (SELECT 1 FROM blocked_words WHERE pinyin=? AND word=?) "
                                      "ON CONFLICT(pinyin,word) DO UPDATE SET freq=max(freq,excluded.freq), "
                                      "pinned=CASE WHEN excluded.last_used>=last_used THEN excluded.pinned ELSE pinned END, "
                                      "last_used=max(last_used,excluded.last_used) "
                                      "WHERE excluded.freq>freq OR excluded.last_used>last_used OR "
                                      "(excluded.last_used=last_used AND excluded.pinned<>pinned);",
                                      a, b, task.d1, timestamp, flag, a, b);
                if (ok_merge && changed) word_changed = *changed;
                if (changed) *changed = word_changed;
                return ok_clear && ok_merge;
            });
        case WriteTask::Kind::SetPinned:
            return write("UPDATE user_words SET pinned=?, last_used=max(last_used,?) WHERE pinyin=? AND word=?;",
                         flag, timestamp, a, b) && sqlite3_changes(db_) > 0;
        case WriteTask::Kind::DeleteWord:
            return transaction([&] {
                bool any = false;
                bool ok_del = write(erase_word, a, b);
                if (ok_del && changed && *changed) any = true;
                bool ok_tomb = write(upsert_tomb, std::string("DELETE_WORD"), a, b, timestamp);
                if (ok_tomb && changed && *changed) any = true;
                if (changed) *changed = any;
                return ok_del && ok_tomb;
            });
        case WriteTask::Kind::RecordBigram:
            return write("INSERT INTO user_bigrams(prev_word,curr_word,freq,last_used) VALUES(?,?,1,?) "
                         "ON CONFLICT(prev_word,curr_word) DO UPDATE SET "
                         "freq=flowime_increment(freq,last_used,excluded.last_used,30), "
                         "last_used=max(last_used,excluded.last_used);", a, b, timestamp);
        case WriteTask::Kind::MergeBigram:
            return write("INSERT INTO user_bigrams(prev_word,curr_word,freq,last_used) VALUES(?,?,?,?) "
                         "ON CONFLICT(prev_word,curr_word) DO UPDATE SET freq=max(freq,excluded.freq), "
                         "last_used=max(last_used,excluded.last_used) WHERE excluded.freq>freq OR excluded.last_used>last_used;",
                         a, b, task.d1, timestamp);
        case WriteTask::Kind::BlockWord:
            return transaction([&] {
                return write(clear_tomb, std::string("UNBLOCK_WORD"), a, b, timestamp) &&
                    write("INSERT INTO blocked_words(pinyin,word,updated_at) VALUES(?,?,?) "
                          "ON CONFLICT(pinyin,word) DO UPDATE SET updated_at=max(updated_at,excluded.updated_at);",
                          a, b, timestamp) &&
                    write(erase_word, a, b);
            });
        case WriteTask::Kind::UnblockWord:
            return transaction([&] {
                return write(unblock, a, b) &&
                    write(upsert_tomb, std::string("UNBLOCK_WORD"), a, b, timestamp);
            });
        case WriteTask::Kind::UpsertSnippet:
            return transaction([&] {
                const int64_t ts = task.i2 > 0 ? task.i2 : now_epoch_sec();
                return write(clear_tomb, std::string("DELETE_SNIPPET"), a, b, ts) &&
                    write("INSERT OR REPLACE INTO snippets(code,expansion,is_dynamic,priority,updated_at) VALUES(?,?,?,?,?);",
                          a, b, flag, timestamp, ts);
            });
        case WriteTask::Kind::DeleteSnippet:
            return transaction([&] {
                const int64_t ts = timestamp > 0 ? timestamp : now_epoch_sec();
                return write("DELETE FROM snippets WHERE code=? AND expansion=?;", a, b) &&
                    write(upsert_tomb, std::string("DELETE_SNIPPET"), a, b, ts);
            });
        case WriteTask::Kind::SetAppMode:
            return transaction([&] {
                const int64_t ts = timestamp > 0 ? timestamp : now_epoch_sec();
                return write(clear_tomb, std::string("DELETE_APP_MODE"), a, std::string(""), ts) &&
                    write("INSERT OR REPLACE INTO app_modes(bundle_id,chinese_mode,updated_at) VALUES(?,?,?);", a, flag, ts);
            });
        case WriteTask::Kind::DeleteAppMode:
            return transaction([&] {
                const int64_t ts = timestamp > 0 ? timestamp : now_epoch_sec();
                return write("DELETE FROM app_modes WHERE bundle_id=?;", a) &&
                    write(upsert_tomb, std::string("DELETE_APP_MODE"), a, std::string(""), ts);
            });
        case WriteTask::Kind::SavePack:
            return write("INSERT OR REPLACE INTO packs(pack_id,name,path,entry_count,enabled) VALUES(?,?,?,?,?);",
                         a, b, task.s3, timestamp, flag);
        case WriteTask::Kind::DeletePack:
            return write("DELETE FROM packs WHERE pack_id=?;", a);
        case WriteTask::Kind::SaveTypingStats:
            return write("INSERT OR REPLACE INTO meta(k,v) VALUES('typing_stats',?);", a);
    }
    return false;
}

} // namespace flowime
