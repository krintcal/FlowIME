#include "flowime/sync.hpp"
#include "flowime/utf8_path.hpp"
#include <filesystem>
#include <iomanip>
#include <limits>
#include <locale>
#include <fstream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace flowime {

namespace {

std::string escape_field(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

std::string unescape_field(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            if (n == 't') out.push_back('\t');
            else if (n == 'n') out.push_back('\n');
            else if (n == 'r') out.push_back('\r');
            else out.push_back(n);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

bool parse_sync_file(const fs::path& path, std::vector<CrdtOp>& out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> cols;
        size_t pos = 0;
        while (true) {
            size_t tab = line.find('\t', pos);
            if (tab == std::string::npos) {
                cols.push_back(line.substr(pos));
                break;
            }
            cols.push_back(line.substr(pos, tab - pos));
            pos = tab + 1;
        }
        if (cols.size() != 7) continue;
        try {
            CrdtOp op;
            op.device_id = unescape_field(cols[0]);
            size_t used = 0;
            op.ts = std::stoll(cols[1], &used);
            if (used != cols[1].size() || cols[1].empty() || cols[1].find_first_not_of("0123456789") != std::string::npos) continue;
            op.op = unescape_field(cols[2]);
            op.k1 = unescape_field(cols[3]);
            op.k2 = unescape_field(cols[4]);
            std::istringstream number(cols[5]);
            number.imbue(std::locale::classic());
            if (!(number >> std::noskipws >> op.d1) || !number.eof() ||
                (cols[6] != "0" && cols[6] != "1")) continue;
            op.b1 = (cols[6] == "1");
            if (valid_crdt_op(op)) out.push_back(std::move(op));
        } catch (...) {}
    }
    return ifs.eof() && !ifs.bad();
}

} // namespace

SyncReport CrdtSyncEngine::sync_with_directory(UserDatabase& db, const std::string& sync_dir) {
    SyncReport report;
    if (sync_dir.empty()) {
        report.success = false;
        report.message = "未指定同步目录";
        return report;
    }

    std::error_code ec;
    const fs::path sync_root = utf8_to_fs_path(sync_dir);
    fs::create_directories(sync_root, ec);
    if (ec) {
        report.success = false;
        report.message = "无法创建同步目录: " + ec.message();
        return report;
    }

    if (!db.flush()) {
        report.message = "Cannot flush the user database";
        return report;
    }

    // 1. Pull & CRDT-merge all peer device snapshots in sync_dir
    std::vector<CrdtOp> remote_ops;
    for (fs::directory_iterator it(sync_root, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        if (!entry.is_regular_file(ec)) continue;
        std::string fname = fs_path_to_utf8(entry.path().filename());
        if (fname.size() > 13 && fname.compare(fname.size() - 13, 13, ".flowsync.tsv") == 0) {
            if (!parse_sync_file(entry.path(), remote_ops)) {
                report.message = "Cannot read sync snapshot: " + fname;
                return report;
            }
        }
    }
    if (ec) {
        report.message = ec.message();
        return report;
    }
    const auto imported = db.apply_crdt_ops(remote_ops);
    if (!imported) {
        report.message = "Cannot merge the sync snapshot into the user database";
        return report;
    }
    report.imported_ops = *imported;

    // 2. Atomically export local merged CRDT snapshot for this device
    auto local_ops = db.snapshot_all_crdt_ops();
    fs::path final_path = sync_root / utf8_to_fs_path(db.device_id() + ".flowsync.tsv");
    fs::path tmp_path = temporary_sibling(final_path);

    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        ofs.imbue(std::locale::classic());
        ofs << std::setprecision(std::numeric_limits<double>::max_digits10);
        if (!ofs.is_open()) {
            fs::remove(tmp_path, ec);
            report.success = false;
            report.message = "无法写入同步文件: " + fs_path_to_utf8(tmp_path);
            return report;
        }
        ofs << "# FlowIME CRDT Sync Snapshot v2 (device=" << db.device_id() << ")\n";
        for (const auto& op : local_ops) {
            ofs << escape_field(op.device_id) << "\t"
                << op.ts << "\t"
                << escape_field(op.op) << "\t"
                << escape_field(op.k1) << "\t"
                << escape_field(op.k2) << "\t"
                << op.d1 << "\t"
                << (op.b1 ? 1 : 0) << "\n";
        }
        ofs.close();
        if (!ofs) {
            fs::remove(tmp_path, ec);
            report.success = false;
            report.message = "写入同步数据失败";
            return report;
        }
    }

    fs::rename(tmp_path, final_path, ec);
    if (ec) {
        std::error_code cleanup;
        fs::remove(tmp_path, cleanup);
        report.success = false;
        report.message = "原子提交同步文件失败: " + ec.message();
        return report;
    }

    report.success = true;
    report.exported_ops = local_ops.size();
    report.sync_file_path = fs_path_to_utf8(final_path);
    report.message = "双向同步完成（合并远端 " + std::to_string(report.imported_ops) +
                     " 条，导出本地 " + std::to_string(report.exported_ops) + " 条）";
    return report;
}

SyncReport CrdtSyncEngine::sync_if_needed(UserDatabase& db, const std::string& sync_dir, SyncCursor& cursor) {
    SyncReport report;
    if (sync_dir.empty()) {
        report.success = false;
        report.message = "未指定同步目录";
        return report;
    }

    std::error_code ec;
    const fs::path sync_root = utf8_to_fs_path(sync_dir);
    if (!fs::exists(sync_root, ec)) {
        auto rep = sync_with_directory(db, sync_dir);
        if (rep.success) {
            cursor.initialized = true;
            cursor.last_sync_dir = sync_dir;
            cursor.last_dirty_gen = db.dirty_generation();
            cursor.peer_mtimes.clear();
        }
        return rep;
    }

    const std::string own_filename = db.device_id() + ".flowsync.tsv";
    bool own_exists = false;
    std::unordered_map<std::string, int64_t> current_peer_mtimes;
    for (fs::directory_iterator it(sync_root, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        if (!entry.is_regular_file(ec)) continue;
        std::string fname = fs_path_to_utf8(entry.path().filename());
        if (fname.size() <= 13 || fname.compare(fname.size() - 13, 13, ".flowsync.tsv") != 0) continue;
        if (fname == own_filename) {
            own_exists = true;
            continue;
        }
        auto ftime = entry.last_write_time(ec);
        if (!ec) {
            current_peer_mtimes[fname] = static_cast<int64_t>(ftime.time_since_epoch().count());
        }
    }

    const uint64_t current_gen = db.dirty_generation();
    if (!ec && cursor.initialized && cursor.last_sync_dir == sync_dir &&
        own_exists && current_gen == cursor.last_dirty_gen &&
        current_peer_mtimes == cursor.peer_mtimes) {
        report.success = true;
        report.skipped = true;
        report.sync_file_path = fs_path_to_utf8(sync_root / utf8_to_fs_path(own_filename));
        report.message = "无变更，跳过同步";
        return report;
    }

    auto rep = sync_with_directory(db, sync_dir);
    if (rep.success) {
        cursor.initialized = true;
        cursor.last_sync_dir = sync_dir;
        cursor.last_dirty_gen = db.dirty_generation();
        cursor.peer_mtimes = std::move(current_peer_mtimes);
    }
    return rep;
}

} // namespace flowime
