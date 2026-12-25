import Foundation

struct IOSCandidate: Identifiable {
    let id: Int
    let text: String
    let comment: String?
}

struct IOSResponse {
    let consumed: Bool
    let composing: Bool
    let predictionMode: Bool
    let chineseMode: Bool
    let commitText: String?
    let preeditDisplay: String
    let candidates: [IOSCandidate]
    let hasNextPage: Bool
}

struct IOSSyncReport: Codable {
    let success: Bool
    let skipped: Bool?
    let exportedOps: UInt64
    let importedOps: UInt64
    let syncFilePath: String
    let message: String
}

struct IOSSyncConfig: Codable {
    let syncDir: String
    let autoSyncEnabled: Bool
    let intervalMinutes: UInt32
}

/// Ultra-lightweight C-ABI bridge for iOS Host App and Keyboard Extension (< 15 MB RSS via 23 MB mobile.fdict mmap).
final class FlowEngineWrapper {
    static let shared = FlowEngineWrapper()
    static let appGroupId = "group.com.flowime.shared"

    private var handle: OpaquePointer?
    private let lock = NSLock()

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
        if let res = Bundle.main.resourcePath {
            if fm.fileExists(atPath: (res as NSString).appendingPathComponent("mobile.fdict")) ||
               fm.fileExists(atPath: (res as NSString).appendingPathComponent("base.fdict")) {
                return res
            }
        }
        if let shared = fm.containerURL(forSecurityApplicationGroupIdentifier: appGroupId)?.appendingPathComponent("data").path {
            return shared
        }
        return Bundle.main.resourcePath ?? NSTemporaryDirectory()
    }

    static func resolveUserDir() -> String {
        if let shared = FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: appGroupId) {
            return shared.appendingPathComponent("user", isDirectory: true).path
        }
        let docs = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first!
        return docs.appendingPathComponent("FlowIME", isDirectory: true).path
    }

    static func defaultICloudSyncDir() -> String? {
        guard let root = FileManager.default.url(forUbiquityContainerIdentifier: "iCloud.com.flowime.shared") else {
            return nil
        }
        return root.appendingPathComponent("Documents/FlowIME-Sync", isDirectory: true).path
    }

    var isReady: Bool {
        lock.lock(); defer { lock.unlock() }
        return handle != nil
    }

    private func convert(_ ptr: UnsafeMutablePointer<FlowResponseC>?) -> IOSResponse {
        guard let ptr = ptr else {
            return IOSResponse(consumed: false, composing: false, predictionMode: false, chineseMode: true,
                               commitText: nil, preeditDisplay: "", candidates: [], hasNextPage: false)
        }
        defer { flow_response_free(ptr) }
        let r = ptr.pointee
        var cands: [IOSCandidate] = []
        if let arr = r.candidates, r.candidate_count > 0 {
            cands.reserveCapacity(r.candidate_count)
            for i in 0..<r.candidate_count {
                let c = arr[i]
                let text = c.text != nil ? String(cString: c.text!) : ""
                let comment = c.comment != nil ? String(cString: c.comment!) : nil
                cands.append(IOSCandidate(id: i, text: text, comment: comment))
            }
        }
        return IOSResponse(
            consumed: r.consumed,
            composing: r.composing,
            predictionMode: r.prediction_mode,
            chineseMode: r.chinese_mode,
            commitText: r.commit_text != nil ? String(cString: r.commit_text!) : nil,
            preeditDisplay: r.preedit_display != nil ? String(cString: r.preedit_display!) : "",
            candidates: cands,
            hasNextPage: r.has_next_page
        )
    }

    func handleKey(code: FlowKeyCode, text: String? = nil) -> IOSResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convert(nil) }
        if let t = text {
            return convert(t.withCString { flow_engine_handle_key(h, code, 0, $0) })
        }
        return convert(flow_engine_handle_key(h, code, 0, nil))
    }

    func selectCandidate(_ index: Int) -> IOSResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convert(nil) }
        return convert(flow_engine_select_candidate(h, index))
    }

    func pageDelta(_ delta: Int32) -> IOSResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convert(nil) }
        return convert(flow_engine_page_delta(h, delta))
    }

    func commitRaw() -> IOSResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convert(nil) }
        return convert(flow_engine_commit_raw(h))
    }

    func reset() -> IOSResponse {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return convert(nil) }
        return convert(flow_engine_reset(h))
    }

    func setChineseMode(_ chinese: Bool) {
        lock.lock(); defer { lock.unlock() }
        if let h = handle { flow_engine_set_chinese_mode(h, chinese, false) }
    }

    func isChineseMode() -> Bool {
        lock.lock(); defer { lock.unlock() }
        return handle != nil ? flow_engine_get_chinese_mode(handle!) : true
    }

    func setSchema(_ schema: UInt32) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        var cfg = flow_engine_get_config(h)
        cfg.schema = schema
        flow_engine_set_config(h, cfg)
        flow_engine_flush(h)
    }

    func getSchema() -> UInt32 {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return 0 }
        return flow_engine_get_config(h).schema
    }

    /// Queries the C++20 Pinyin DAG for next-key probabilities ('a'..'z') to dynamically expand mobile hitboxes.
    func predictNextKeys() -> [Float] {
        lock.lock(); defer { lock.unlock() }
        var probs = [Float](repeating: 0, count: 26)
        guard let h = handle else { return probs }
        probs.withUnsafeMutableBufferPointer { buf in
            flow_engine_predict_next_keys(h, buf.baseAddress)
        }
        return probs
    }

    func syncIfNeeded(_ dir: String = "") -> IOSSyncReport {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else {
            return IOSSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "引擎未就绪")
        }
        guard let raw = dir.withCString({ flow_engine_sync_if_needed_json(h, $0) }) else {
            return IOSSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "同步异常")
        }
        defer { flow_string_free(raw) }
        guard let data = String(cString: raw).data(using: .utf8),
              let rep = try? JSONDecoder().decode(IOSSyncReport.self, from: data) else {
            return IOSSyncReport(success: false, skipped: false, exportedOps: 0, importedOps: 0, syncFilePath: "", message: "同步解析失败")
        }
        return rep
    }

    func getSyncConfig() -> IOSSyncConfig {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle, let raw = flow_engine_get_sync_config_json(h) else {
            return IOSSyncConfig(syncDir: "", autoSyncEnabled: false, intervalMinutes: 5)
        }
        defer { flow_string_free(raw) }
        guard let data = String(cString: raw).data(using: .utf8),
              let cfg = try? JSONDecoder().decode(IOSSyncConfig.self, from: data) else {
            return IOSSyncConfig(syncDir: "", autoSyncEnabled: false, intervalMinutes: 5)
        }
        return cfg
    }

    func setSyncConfig(syncDir: String, autoSyncEnabled: Bool, intervalMinutes: UInt32) {
        lock.lock(); defer { lock.unlock() }
        guard let h = handle else { return }
        syncDir.withCString { flow_engine_set_sync_config(h, $0, autoSyncEnabled, intervalMinutes) }
        flow_engine_flush(h)
    }

    func flush() {
        lock.lock(); defer { lock.unlock() }
        if let h = handle { flow_engine_flush(h) }
    }
}
