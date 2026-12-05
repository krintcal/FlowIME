#include "flowime/sync.hpp"
#include "flowime/utf8_path.hpp"
#include <filesystem>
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
    std::ifstream ifs(path);
    if (!ifs.is_open()) return false;
    std::string line;
    while (std::getline(ifs, line)) {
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
        if (cols.size() < 7) continue;
        try {
            CrdtOp op;
            op.device_id = unescape_field(cols[0]);
            op.ts = std::stoll(cols[1]);
            op.op = unescape_field(cols[2]);
            op.k1 = unescape_field(cols[3]);
            op.k2 = unescape_field(cols[4]);
            op.d1 = std::stod(cols[5]);
            op.b1 = (cols[6] == "1");
            out.push_back(std::move(op));
        } catch (...) {}
    }
    return true;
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

    db.flush();

    // 1. Pull & CRDT-merge all peer device snapshots in sync_dir
    std::vector<CrdtOp> remote_ops;
    for (const auto& entry : fs::directory_iterator(sync_root, ec)) {
        if (!entry.is_regular_file()) continue;
        std::string fname = fs_path_to_utf8(entry.path().filename());
        if (fname.size() > 13 && fname.compare(fname.size() - 13, 13, ".flowsync.tsv") == 0) {
            parse_sync_file(entry.path(), remote_ops);
        }
    }
    report.imported_ops = db.apply_crdt_ops(remote_ops);

    // 2. Atomically export local merged CRDT snapshot for this device
    auto local_ops = db.snapshot_all_crdt_ops();
    fs::path final_path = sync_root / utf8_to_fs_path(db.device_id() + ".flowsync.tsv");
    fs::path tmp_path = sync_root / utf8_to_fs_path(db.device_id() + ".flowsync.tmp");

    {
        std::ofstream ofs(tmp_path, std::ios::trunc);
        if (!ofs.is_open()) {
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
        if (!ofs.good()) {
            report.success = false;
            report.message = "写入同步数据失败";
            return report;
        }
    }

    fs::rename(tmp_path, final_path, ec);
    if (ec) {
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

} // namespace flowime
