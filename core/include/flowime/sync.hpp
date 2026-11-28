#pragma once

#include "flowime/types.hpp"
#include "flowime/user_db.hpp"
#include <string>

namespace flowime {

// CRDT incremental sync engine over any shared folder (iCloud Drive, Dropbox, Syncthing, local backup)
class CrdtSyncEngine {
public:
    // Perform bidirectional CRDT sync between local UserDatabase and a shared sync directory
    static SyncReport sync_with_directory(UserDatabase& db, const std::string& sync_dir);
};

} // namespace flowime
