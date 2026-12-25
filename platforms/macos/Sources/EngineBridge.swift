import Foundation

struct FlowCandidateItem: Identifiable {
    var id: Int { index }
    let index: Int
    let text: String
    let comment: String?
    let source: UInt32
}

struct FlowResponse {
    let consumed: Bool
    let composing: Bool
    let predictionMode: Bool
    let chineseMode: Bool
    let commitText: String?
    let deleteBackward: UInt32
    let preeditDisplay: String?
    let preeditRaw: String?
    let preeditCaret: Int
    let modeBadge: String?
    let auxHint: String?
    let candidates: [FlowCandidateItem]
    let highlightedIndex: Int
    let pageIndex: Int
    let totalCandidates: Int
    let hasPrevPage: Bool
    let hasNextPage: Bool
    let expandedGrid: Bool
}

struct FlowPackInfo: Codable, Identifiable {
    let id: String
    let name: String
    let path: String
    let entryCount: UInt64
    var enabled: Bool
    let isSystem: Bool
    let domainTag: String?
}

struct FlowActiveContext: Codable {
    let domain: String
    let label: String
    let packBoost: Double
    let boostEnglishMixed: Bool
    let enabled: Bool
}

struct FlowSnippetInfo: Codable, Identifiable {
    var id: String { "\(code)::\(expansion)" }
    let code: String
    let expansion: String
    let isDynamic: Bool
    let priority: Int32
}

struct FlowAppModeRule: Codable, Identifiable {
    var id: String { bundleId }
    let bundleId: String
    var chineseMode: Bool
}

struct FlowUserWordInfo: Codable, Identifiable {
    var id: String { "\(pinyin)::\(word)" }
    let pinyin: String
    let word: String
    let freq: Double
    let lastUsed: Int64
    var pinned: Bool
}

struct FlowBlockedWordInfo: Codable, Identifiable {
    var id: String { "\(pinyin)::\(word)" }
    let pinyin: String
    let word: String
}

struct FlowEngineStats: Codable {
    let entries: UInt64
    let unigrams: UInt64
    let bigrams: UInt64
    let trigrams: UInt64
    let english: UInt64
}

struct FlowTypingStats: Codable {
    let totalChars: UInt64
    let todayChars: UInt64
    let totalCommits: UInt64
    let autoPhrases: UInt64
    let typoRescues: UInt64
    let todayDate: String
}

struct FlowSyncReport: Codable {
    let success: Bool
    let skipped: Bool?
    let exportedOps: UInt64
    let importedOps: UInt64
    let syncFilePath: String
    let message: String
}

struct FlowSyncConfig: Codable {
    let syncDir: String
    let autoSyncEnabled: Bool
    let intervalMinutes: UInt32
}

struct FlowImportReport {
    let success: Bool
    let importedCount: UInt64
    let autoAnnotatedCount: UInt64
    let skippedCount: UInt64
    let outputPath: String
    let errorMessage: String
}

enum FlowNotifications {
    static let settingsDidChange = Notification.Name("com.flowime.settingsDidChange")

    static func broadcastSettingsChanged() {
        DistributedNotificationCenter.default().postNotificationName(
            settingsDidChange,
            object: Bundle.main.bundleIdentifier,
            userInfo: nil,
            deliverImmediately: true
        )
    }
}

final class EngineBridge: @unchecked Sendable {
    static let shared = EngineBridge()

    private var handle: OpaquePointer?
    private let lock = NSLock()
    private var _isComposing: Bool = false

    var isComposing: Bool {
        lock.lock(); defer { lock.unlock() }
        return _isComposing
    }

    static func defaultICloudSyncDir() -> String {
        let base = (NSHomeDirectory() as NSString)
            .appendingPathComponent("Library/Mobile Documents/com~apple~CloudDocs")
        return (base as NSString).appendingPathComponent("FlowIME-Sync")
    }

    static func isICloudDriveAvailable() -> Bool {
        let base = (NSHomeDirectory() as NSString)
            .appendingPathComponent("Library/Mobile Documents/com~apple~CloudDocs")
        return FileManager.default.fileExists(atPath: base)
    }

    static func recordSyncResult(_ summary: String) {
        let defaults = UserDefaults(suiteName: "com.flowime.shared") ?? .standard
        defaults.set(Date().timeIntervalSince1970, forKey: "FlowIME.lastSyncTime")
        defaults.set(summary, forKey: "FlowIME.lastSyncSummary")
        defaults.synchronize()
    }

    static func lastSyncInfo() -> (timestamp: TimeInterval, summary: String) {
        let defaults = UserDefaults(suiteName: "com.flowime.shared") ?? .standard
        return (defaults.double(forKey: "FlowIME.lastSyncTime"),
                defaults.string(forKey: "FlowIME.lastSyncSummary") ?? "")
    }

    private init() {
        let dataDir = Self.resolveDataDir()
        let userDir = Self.resolveUserDir()
        try? FileManager.default.createDirectory(atPath: userDir, withIntermediateDirectories: true)
        handle = dataDir.withCString { dPtr in
            userDir.withCString { uPtr in
                flow_engine_create(dPtr, uPtr)
            }
        }
    }

    deinit {
        if let h = handle {
            flow_engine_destroy(h)
        }
    }

    static func resolveDataDir() -> String {
        let fm = FileManager.default
        var candidates: [String] = []
        if let resPath = Bundle.main.resourcePath { candidates.append(resPath) }
        candidates.append("/Library/Input Methods/FlowIME.app/Contents/Resources")
        let bundleParent = (Bundle.main.bundlePath as NSString).deletingLastPathComponent
        candidates.append((bundleParent as NSString).appendingPathComponent("FlowIME.app/Contents/Resources"))
        candidates.append((bundleParent as NSString).appendingPathComponent("data"))
        candidates.append((NSHomeDirectory() as NSString).appendingPathComponent("Library/Input Methods/FlowIME.app/Contents/Resources"))
        candidates.append((NSHomeDirectory() as NSString).appendingPathComponent("Library/Application Support/FlowIME/data"))

        for dir in candidates {
            let dictFile = (dir as NSString).appendingPathComponent("base.fdict")
            if fm.fileExists(atPath: dictFile) { return dir }
        }
        return candidates.first ?? (NSHomeDirectory() as NSString).appendingPathComponent("Library/Application Support/FlowIME/data")
    }

    static func defaultUserDir() -> String {
        return (NSHomeDirectory() as NSString).appendingPathComponent("Library/Application Support/FlowIME")
    }

    static func customDataDir() -> String? {
        let defaults = UserDefaults(suiteName: "com.flowime.shared") ?? .standard
        guard let raw = defaults.string(forKey: "FlowIME.customDataDir")?.trimmingCharacters(in: .whitespacesAndNewlines),
              !raw.isEmpty, raw.hasPrefix("/") else {
            return nil
        }
        return (raw as NSString).standardizingPath
    }

    static func resolveUserDir() -> String {
        return customDataDir() ?? defaultUserDir()
    }

    @discardableResult
    static func setCustomDataDir(_ newDir: String?, migrateExisting: Bool = true) -> (ok: Bool, message: String) {
        let fm = FileManager.default
        let defaults = UserDefaults(suiteName: "com.flowime.shared") ?? .standard
        let oldDir = resolveUserDir()
        let targetDir: String
        if let raw = newDir?.trimmingCharacters(in: .whitespacesAndNewlines), !raw.isEmpty {
            let std = (raw as NSString).standardizingPath
            guard std.hasPrefix("/") else {
                return (false, "目录路径必须为绝对路径")
            }
            targetDir = std
        } else {
            targetDir = defaultUserDir()
        }

        do {
            try fm.createDirectory(atPath: targetDir, withIntermediateDirectories: true)
        } catch {
            return (false, "无法创建目录：\(error.localizedDescription)")
        }

        if migrateExisting && targetDir != oldDir {
            let items = ["user.db", "config.json", "packs", "backups"]
            for name in items {
                let src = (oldDir as NSString).appendingPathComponent(name)
                let dst = (targetDir as NSString).appendingPathComponent(name)
                if fm.fileExists(atPath: src) && !fm.fileExists(atPath: dst) {
                    try? fm.copyItem(atPath: src, toPath: dst)
                }
            }
        }

        if let raw = newDir?.trimmingCharacters(in: .whitespacesAndNewlines), !raw.isEmpty {
            defaults.set(targetDir, forKey: "FlowIME.customDataDir")
        } else {
            defaults.removeObject(forKey: "FlowIME.customDataDir")
        }
        defaults.synchronize()
        FlowNotifications.broadcastSettingsChanged()
        return (true, "数据目录已切换至 \(targetDir)（重开输入法或重新登录后生效）")
    }

    private func convertResponse(_ ptr: UnsafeMutablePointer<FlowResponseC>?) -> FlowResponse {
        guard let ptr = ptr else {
            return FlowResponse(
                consumed: false, composing: false, predictionMode: false, chineseMode: true,
                commitText: nil, deleteBackward: 0,
                preeditDisplay: nil, preeditRaw: nil, preeditCaret: 0,
                modeBadge: nil, auxHint: nil,
                candidates: [], highlightedIndex: 0, pageIndex: 0,
                totalCandidates: 0, hasPrevPage: false, hasNextPage: false, expandedGrid: false
            )
        }
        defer { flow_response_free(ptr) }
        let r = ptr.pointee
        _isComposing = r.composing

        var items: [FlowCandidateItem] = []
        if let cands = r.candidates, r.candidate_count > 0 {
            items.reserveCapacity(r.candidate_count)
            for i in 0..<r.candidate_count {
                let c = cands[i]
                let text = c.text != nil ? String(cString: c.text!) : ""
                let comment = c.comment != nil ? String(cString: c.comment!) : nil
                items.append(FlowCandidateItem(index: i, text: text, comment: comment, source: c.source))
            }
        }

        return FlowResponse(
            consumed: r.consumed,
            composing: r.composing,
            predictionMode: r.prediction_mode,
            chineseMode: r.chinese_mode,
            commitText: r.commit_text != nil ? String(cString: r.commit_text!) : nil,
            deleteBackward: r.delete_backward,
            preeditDisplay: r.preedit_display != nil ? String(cString: r.preedit_display!) : nil,
            preeditRaw: r.preedit_raw != nil ? String(cString: r.preedit_raw!) : nil,
            preeditCaret: r.preedit_caret,
            modeBadge: r.mode_badge != nil ? String(cString: r.mode_badge!) : nil,
            auxHint: r.aux_hint != nil ? String(cString: r.aux_hint!) : nil,
            candidates: items,
            highlightedIndex: r.highlighted_index,
            pageIndex: r.page_index,
            totalCandidates: r.total_candidates,
            hasPrevPage: r.has_prev_page,
            hasNextPage: r.has_next_page,
            expandedGrid: r.expanded_grid
        )
    }

    func handleKey(code: FlowKeyCode, modifiers: UInt32, text: String?) -> FlowResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convertResponse(nil) }
        let ptr: UnsafeMutablePointer<FlowResponseC>?
        if let t = text { ptr = t.withCString { flow_engine_handle_key(h, code, modifiers, $0) } }
        else { ptr = flow_engine_handle_key(h, code, modifiers, nil) }
        return convertResponse(ptr)
    }

    func selectCandidate(indexInPage: Int) -> FlowResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convertResponse(nil) }
        return convertResponse(flow_engine_select_candidate(h, indexInPage))
    }

    func pageDelta(_ delta: Int32) -> FlowResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convertResponse(nil) }
        return convertResponse(flow_engine_page_delta(h, delta))
    }

    func toggleExpandGrid() -> FlowResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convertResponse(nil) }
        return convertResponse(flow_engine_toggle_expand_grid(h))
    }

    func commitRaw() -> FlowResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convertResponse(nil) }
        return convertResponse(flow_engine_commit_raw(h))
    }

    func reset() -> FlowResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convertResponse(nil) }
        return convertResponse(flow_engine_reset(h))
    }

    func setContext(appBundleId: String, surroundingBefore: String) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        appBundleId.withCString { bPtr in
            surroundingBefore.withCString { sPtr in
                flow_engine_set_context(h, bPtr, sPtr)
            }
        }
    }

    func isChineseMode() -> Bool {
        lock.lock(); defer { lock.unlock() }
        return handle != nil ? flow_engine_get_chinese_mode(handle!) : true
    }

    func setChineseMode(_ chinese: Bool, rememberForApp: Bool = true) {
        lock.lock(); defer { lock.unlock() }
        if let h = handle { flow_engine_set_chinese_mode(h, chinese, rememberForApp) }
    }

    func getConfig() -> FlowConfigC {
        lock.lock(); defer { lock.unlock() }
        return handle != nil ? flow_engine_get_config(handle!) : FlowConfigC()
    }

    func setConfig(_ cfg: FlowConfigC) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        flow_engine_set_config(h, cfg)
        flow_engine_flush(h)
        FlowNotifications.broadcastSettingsChanged()
    }

    func importLexicon(sourcePath: String, packName: String, asPack: Bool) -> FlowImportReport {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else {
            return FlowImportReport(success: false, importedCount: 0, autoAnnotatedCount: 0, skippedCount: 0, outputPath: "", errorMessage: "引擎未初始化")
        }
        let ptr = sourcePath.withCString { sPtr in packName.withCString { nPtr in flow_engine_import_lexicon(h, sPtr, nPtr, asPack) } }
        guard let p = ptr else {
            return FlowImportReport(success: false, importedCount: 0, autoAnnotatedCount: 0, skippedCount: 0, outputPath: "", errorMessage: "导入异常")
        }
        defer { flow_import_result_free(p) }
        let r = p.pointee
        flow_engine_flush(h)
        if r.success { FlowNotifications.broadcastSettingsChanged() }
        return FlowImportReport(
            success: r.success, importedCount: r.imported_count, autoAnnotatedCount: r.auto_annotated_count,
            skippedCount: r.skipped_count,
            outputPath: r.output_path != nil ? String(cString: r.output_path!) : "",
            errorMessage: r.error_message != nil ? String(cString: r.error_message!) : ""
        )
    }

    func addUserWord(word: String, pinyin: String) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = word.withCString { wPtr in pinyin.withCString { pPtr in flow_engine_add_user_word(h, wPtr, pPtr) } }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func setUserWordPinned(pinyin: String, word: String, pinned: Bool) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = pinyin.withCString { pPtr in word.withCString { wPtr in flow_engine_set_user_word_pinned(h, pPtr, wPtr, pinned) } }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func deleteUserWord(pinyin: String, word: String) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = pinyin.withCString { pPtr in word.withCString { wPtr in flow_engine_delete_user_word(h, pPtr, wPtr) } }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func pinCandidate(indexInPage: Int) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        return flow_engine_pin_candidate(h, indexInPage)
    }

    func deleteCandidate(indexInPage: Int) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        return flow_engine_delete_candidate(h, indexInPage)
    }

    func unblockWord(pinyin: String, word: String) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = pinyin.withCString { pPtr in word.withCString { wPtr in flow_engine_unblock_word(h, pPtr, wPtr) } }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func searchUserWords(query: String, limit: Int = 200) -> [FlowUserWordInfo] {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return [] }
        let cstr = query.withCString { flow_engine_search_user_words_json(h, $0, limit) }
        guard let s = cstr else { return [] }
        defer { flow_string_free(s) }
        guard let data = String(cString: s).data(using: .utf8),
              let list = try? JSONDecoder().decode([FlowUserWordInfo].self, from: data) else { return [] }
        return list
    }

    func listBlockedWords() -> [FlowBlockedWordInfo] {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let s = flow_engine_list_blocked_words_json(h) else { return [] }
        defer { flow_string_free(s) }
        guard let data = String(cString: s).data(using: .utf8),
              let list = try? JSONDecoder().decode([FlowBlockedWordInfo].self, from: data) else { return [] }
        return list
    }

    func exportBackupJson() -> String {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let s = flow_engine_export_backup_json(h) else { return "{}" }
        defer { flow_string_free(s) }
        return String(cString: s)
    }

    func pruneStaleUserWords(olderThanDays: Int64 = 30) -> UInt64 {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return 0 }
        let n = flow_engine_prune_stale_user_words(h, olderThanDays)
        flow_engine_flush(h)
        return n
    }

    func listPacks() -> [FlowPackInfo] {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let cstr = flow_engine_list_packs_json(h) else { return [] }
        defer { flow_string_free(cstr) }
        guard let data = String(cString: cstr).data(using: .utf8),
              let list = try? JSONDecoder().decode([FlowPackInfo].self, from: data) else { return [] }
        return list
    }

    func setPackEnabled(id: String, enabled: Bool) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = id.withCString { flow_engine_set_pack_enabled(h, $0, enabled) }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func removePack(id: String) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = id.withCString { flow_engine_remove_pack(h, $0) }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func listSnippets() -> [FlowSnippetInfo] {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let cstr = flow_engine_list_snippets_json(h) else { return [] }
        defer { flow_string_free(cstr) }
        guard let data = String(cString: cstr).data(using: .utf8),
              let list = try? JSONDecoder().decode([FlowSnippetInfo].self, from: data) else { return [] }
        return list
    }

    func upsertSnippet(code: String, expansion: String, isDynamic: Bool) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = code.withCString { cPtr in expansion.withCString { ePtr in flow_engine_upsert_snippet(h, cPtr, ePtr, isDynamic) } }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func deleteSnippet(code: String, expansion: String) -> Bool {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return false }
        let ok = code.withCString { cPtr in expansion.withCString { ePtr in flow_engine_delete_snippet(h, cPtr, ePtr) } }
        flow_engine_flush(h)
        if ok { FlowNotifications.broadcastSettingsChanged() }
        return ok
    }

    func listAppModes() -> [FlowAppModeRule] {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let cstr = flow_engine_list_app_modes_json(h) else { return [] }
        defer { flow_string_free(cstr) }
        guard let data = String(cString: cstr).data(using: .utf8),
              let list = try? JSONDecoder().decode([FlowAppModeRule].self, from: data) else { return [] }
        return list
    }

    func setAppModeRule(bundleId: String, chineseMode: Bool) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        bundleId.withCString { flow_engine_set_app_mode_rule(h, $0, chineseMode) }
        flow_engine_flush(h)
        FlowNotifications.broadcastSettingsChanged()
    }

    func deleteAppModeRule(bundleId: String) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        bundleId.withCString { flow_engine_delete_app_mode_rule(h, $0) }
        flow_engine_flush(h)
        FlowNotifications.broadcastSettingsChanged()
    }

    func getStats() -> FlowEngineStats {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let cstr = flow_engine_get_stats_json(h) else {
            return FlowEngineStats(entries: 0, unigrams: 0, bigrams: 0, trigrams: 0, english: 0)
        }
        defer { flow_string_free(cstr) }
        guard let data = String(cString: cstr).data(using: .utf8),
              let s = try? JSONDecoder().decode(FlowEngineStats.self, from: data) else {
            return FlowEngineStats(entries: 0, unigrams: 0, bigrams: 0, trigrams: 0, english: 0)
        }
        return s
    }

    func getTypingStats() -> FlowTypingStats {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let cstr = flow_engine_get_typing_stats_json(h) else {
            return FlowTypingStats(totalChars: 0, todayChars: 0, totalCommits: 0, autoPhrases: 0, typoRescues: 0, todayDate: "")
        }
        defer { flow_string_free(cstr) }
        guard let data = String(cString: cstr).data(using: .utf8),
              let s = try? JSONDecoder().decode(FlowTypingStats.self, from: data) else {
            return FlowTypingStats(totalChars: 0, todayChars: 0, totalCommits: 0, autoPhrases: 0, typoRescues: 0, todayDate: "")
        }
        return s
    }

    func resetTypingStats() {
        lock.lock(); defer { lock.unlock() }
        if let h = handle {
            flow_engine_reset_typing_stats(h)
            flow_engine_flush(h)
        }
    }

    func syncWithDirectory(_ syncDir: String) -> FlowSyncReport {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else {
            return FlowSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "引擎未初始化")
        }
        let cstr = syncDir.withCString { flow_engine_sync_directory_json(h, $0) }
        guard let s = cstr else {
            return FlowSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "同步异常")
        }
        defer { flow_string_free(s) }
        FlowNotifications.broadcastSettingsChanged()
        guard let data = String(cString: s).data(using: .utf8),
              let rep = try? JSONDecoder().decode(FlowSyncReport.self, from: data) else {
            return FlowSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "同步结果解析失败")
        }
        if rep.success { Self.recordSyncResult(rep.message) }
        return rep
    }

    func syncIfNeeded(_ syncDir: String = "") -> FlowSyncReport {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else {
            return FlowSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "引擎未初始化")
        }
        let cstr = syncDir.withCString { flow_engine_sync_if_needed_json(h, $0) }
        guard let s = cstr else {
            return FlowSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "同步异常")
        }
        defer { flow_string_free(s) }
        guard let data = String(cString: s).data(using: .utf8),
              let rep = try? JSONDecoder().decode(FlowSyncReport.self, from: data) else {
            return FlowSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "同步结果解析失败")
        }
        if rep.success && !(rep.skipped ?? false) {
            Self.recordSyncResult(rep.message)
            if rep.importedOps > 0 {
                FlowNotifications.broadcastSettingsChanged()
            }
        }
        return rep
    }

    func getSyncConfig() -> FlowSyncConfig {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let s = flow_engine_get_sync_config_json(h) else {
            return FlowSyncConfig(syncDir: "", autoSyncEnabled: false, intervalMinutes: 5)
        }
        defer { flow_string_free(s) }
        guard let data = String(cString: s).data(using: .utf8),
              let cfg = try? JSONDecoder().decode(FlowSyncConfig.self, from: data) else {
            return FlowSyncConfig(syncDir: "", autoSyncEnabled: false, intervalMinutes: 5)
        }
        return cfg
    }

    func setSyncConfig(syncDir: String, autoSyncEnabled: Bool, intervalMinutes: UInt32) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        syncDir.withCString { flow_engine_set_sync_config(h, $0, autoSyncEnabled, intervalMinutes) }
        flow_engine_flush(h)
        FlowNotifications.broadcastSettingsChanged()
    }

    func predictNextKeys() -> [Float] {
        lock.lock(); defer { lock.unlock() }
        var probs = [Float](repeating: 0.0, count: 26)
        guard let h = handle else { return probs }
        probs.withUnsafeMutableBufferPointer { buf in
            flow_engine_predict_next_keys(h, buf.baseAddress)
        }
        return probs
    }

    func getActiveContext() -> FlowActiveContext {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let s = flow_engine_get_active_context_json(h) else {
            return FlowActiveContext(domain: "general", label: "通用语境", packBoost: 0, boostEnglishMixed: false, enabled: true)
        }
        defer { flow_string_free(s) }
        guard let data = String(cString: s).data(using: .utf8),
              let ctx = try? JSONDecoder().decode(FlowActiveContext.self, from: data) else {
            return FlowActiveContext(domain: "general", label: "通用语境", packBoost: 0, boostEnglishMixed: false, enabled: true)
        }
        return ctx
    }

    func getContextAdaptive() -> Bool {
        lock.lock(); defer { lock.unlock() }
        return handle != nil ? flow_engine_get_context_adaptive(handle!) : true
    }

    func setContextAdaptive(_ enabled: Bool) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        flow_engine_set_context_adaptive(h, enabled)
        flow_engine_flush(h)
        FlowNotifications.broadcastSettingsChanged()
    }

    func setClipboardHistory(_ items: [String]) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        let cstrs = items.map { strdup($0) }
        defer { cstrs.forEach { free($0) } }
        let constPtrs = cstrs.map { UnsafePointer<CChar>($0) }
        constPtrs.withUnsafeBufferPointer { buf in
            flow_engine_set_clipboard_history(h, buf.baseAddress, buf.count)
        }
    }

    func reloadFromDisk() {
        lock.lock(); defer { lock.unlock() }
        if let h = handle { flow_engine_reload_from_disk(h) }
    }
}
