#pragma once

#include "flowime/types.hpp"
#include "flowime/user_db.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>

namespace flowime {

struct SyncCursor {
    uint64_t last_dirty_gen = 0;
    std::unordered_map<std::string, int64_t> peer_mtimes;
    std::string last_sync_dir;
    bool initialized = false;
};

// CRDT incremental sync engine over any shared folder (iCloud Drive, OneDrive, Dropbox, Syncthing, local backup)
class CrdtSyncEngine {
public:
    // Perform bidirectional CRDT sync between local UserDatabase and a shared sync directory
    static SyncReport sync_with_directory(UserDatabase& db, const std::string& sync_dir);

    // Zero-overhead conditional sync: skips disk writes when local DB and peer snapshots are unchanged
    static SyncReport sync_if_needed(UserDatabase& db, const std::string& sync_dir, SyncCursor& cursor);
};

} // namespace flowime
