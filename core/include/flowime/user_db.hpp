#pragma once

#include "flowime/types.hpp"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <queue>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct sqlite3;

namespace flowime {

struct UserWordEntry {
    std::string word;
    std::string pinyin;
    double freq = 1.0;
    int64_t last_used = 0;
    bool pinned = false;
};

struct UserBigramEntry {
    std::string prev_word;
    std::string curr_word;
    double freq = 1.0;
    int64_t last_used = 0;
};

struct CrdtOp {
    std::string device_id;
    int64_t ts = 0;
    std::string op;      // UPSERT_WORD | DELETE_WORD | BLOCK_WORD | UNBLOCK_WORD | UPSERT_BIGRAM | UPSERT_SNIPPET | DELETE_SNIPPET | SET_APP_MODE | DELETE_APP_MODE
    std::string k1;
    std::string k2;
    double d1 = 0.0;
    bool b1 = false;
};

bool valid_crdt_op(const CrdtOp& op);

class UserDatabase {
public:
    UserDatabase();
    ~UserDatabase();

    UserDatabase(const UserDatabase&) = delete;
    UserDatabase& operator=(const UserDatabase&) = delete;

    bool open(const std::string& db_path);
    static bool backup_file(const std::string& source, const std::string& destination);
    void close();

    // Fast in-memory lookups (zero disk I/O on keystroke path)
    void lookup_exact(std::string_view pinyin, size_t max_results, std::vector<UserWordEntry>& out) const;
    void lookup_initials(std::string_view initials, size_t max_results, std::vector<UserWordEntry>& out) const;
    bool is_blocked(std::string_view pinyin, std::string_view word) const;
    double compute_boost(const UserWordEntry& entry, int64_t now_sec) const;

    // Personal Bigram learning & lookup (returns updated decayed frequency)
    double record_bigram(const std::string& prev_word, const std::string& curr_word);
    double lookup_user_bigram_boost(std::string_view prev_word, std::string_view curr_word, int64_t now_sec) const;
    void predict_next_words(std::string_view prev_word, size_t max_results, std::vector<std::pair<std::string, double>>& out, int64_t now_sec) const;

    // Async learning / mutation
    void record_commit(const std::string& pinyin, const std::string& word);
    bool add_user_word(const std::string& pinyin, const std::string& word, bool pinned = false);
    bool set_user_word_pinned(const std::string& pinyin, const std::string& word, bool pinned);
    bool delete_user_word(const std::string& pinyin, const std::string& word);
    bool block_word(const std::string& pinyin, const std::string& word);
    bool unblock_word(const std::string& pinyin, const std::string& word);

    // Personal dictionary browsing & backup (for Settings UI)
    std::vector<UserWordEntry> search_user_words(std::string_view query, size_t limit = 200) const;
    std::vector<BlockedWordEntry> list_blocked_words() const;
    std::string export_backup_json() const;
    uint64_t prune_stale_words(int64_t older_than_days = 30, double max_freq = 1.5);

    // Snippets
    void lookup_snippets(std::string_view code, std::vector<SnippetItem>& out) const;
    bool upsert_snippet(const SnippetItem& item);
    bool delete_snippet(const std::string& code, const std::string& expansion);
    std::vector<SnippetItem> list_snippets() const;

    // App-specific mode memory
    std::optional<bool> get_app_chinese_mode(const std::string& bundle_id) const;
    bool set_app_chinese_mode(const std::string& bundle_id, bool chinese_mode);
    void delete_app_chinese_mode(const std::string& bundle_id);
    std::vector<std::pair<std::string, bool>> list_app_modes() const;

    // Pack metadata persistence
    bool save_pack_state(const PackInfo& info);
    bool delete_pack_state(const std::string& pack_id);
    std::optional<std::vector<PackInfo>> load_saved_packs() const;

    // Local privacy-preserving aggregate typing stats (no raw text ever stored)
    void record_typing_stat(uint64_t chars_delta, bool auto_phrase_created, bool typo_rescued);
    TypingStats get_typing_stats() const;
    void reset_typing_stats();

    // CRDT Sync primitives
    const std::string& device_id() const { return device_id_; }
    uint64_t dirty_generation() const { return dirty_generation_.load(std::memory_order_relaxed); }
    std::vector<CrdtOp> snapshot_all_crdt_ops() const;
    std::optional<uint64_t> apply_crdt_ops(const std::vector<CrdtOp>& ops);

    bool reload_from_disk();
    bool has_external_changes();
    bool flush();

private:
    struct WriteTask {
        enum class Kind {
            RecordCommit,
            AddWord,
            SetPinned,
            DeleteWord,
            BlockWord,
            UnblockWord,
            RecordBigram,
            MergeBigram,
            MergeWord,
            UpsertSnippet,
            DeleteSnippet,
            SetAppMode,
            DeleteAppMode,
            SavePack,
            DeletePack,
            SaveTypingStats,
        } kind;
        std::string s1;
        std::string s2;
        std::string s3;
        double d1 = 0.0;
        int64_t i1 = 0;
        int64_t i2 = 0;
        bool b1 = false;
    };

    sqlite3* db_ = nullptr;
    std::string device_id_;
    mutable std::mutex db_mu_;
    mutable std::shared_mutex cache_mu_;

    struct TransparentStrHash {
        using is_transparent = void;
        size_t operator()(std::string_view sv) const noexcept {
            return std::hash<std::string_view>{}(sv);
        }
    };

    std::unordered_map<std::string, std::vector<UserWordEntry>, TransparentStrHash, std::equal_to<>> by_pinyin_;
    std::unordered_map<std::string, std::vector<UserWordEntry>, TransparentStrHash, std::equal_to<>> by_initials_;
    std::unordered_map<uint64_t, UserBigramEntry> user_bigrams_;
    std::unordered_set<std::string> blocked_set_;
    std::unordered_set<uint64_t> blocked_hashes_;
    std::atomic<bool> has_user_words_{false};
    std::atomic<bool> has_bigrams_{false};
    std::atomic<bool> has_blocked_{false};
    std::unordered_map<std::string, std::vector<SnippetItem>> snippets_by_code_;
    std::unordered_map<std::string, int64_t> blocked_ts_;
    std::unordered_map<std::string, int64_t> snippet_ts_;
    std::unordered_map<std::string, bool> app_modes_;
    std::unordered_map<std::string, int64_t> app_mode_ts_;
    std::unordered_map<std::string, int64_t> tombstones_;
    std::atomic<uint64_t> dirty_generation_{0};
    TypingStats typing_stats_;

    std::mutex queue_mu_;
    std::condition_variable queue_cv_;
    std::condition_variable flush_cv_;
    std::queue<WriteTask> write_queue_;
    std::atomic<bool> ready_{false};
    std::mutex mutation_mu_;
    bool write_failed_ = false;
    std::atomic<bool> cache_needs_reload_{false};
    int data_version_ = 0;
    bool stop_worker_ = false;
    bool worker_busy_ = false;
    std::thread worker_;

    bool init_schema();
    bool init_device_id();
    bool load_caches_from_db();
    bool seed_default_snippets();
    void enqueue(WriteTask task);
    void worker_loop();
    bool execute_task(const WriteTask& task, bool* changed = nullptr);
    void upsert_memory_word(const UserWordEntry& entry);
    void remove_memory_word(const std::string& pinyin, const std::string& word);
    static uint64_t bigram_key(std::string_view prev, std::string_view curr);
    static std::string tombstone_key(std::string_view op, std::string_view k1, std::string_view k2);
};

} // namespace flowime
