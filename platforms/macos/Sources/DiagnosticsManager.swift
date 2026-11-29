import AppKit
import Darwin
import Foundation

/// Privacy-safe local crash reporter, ring runtime logger, and one-click diagnostics bundle exporter.
/// Never records raw keystrokes, preedit text, or personal dictionary contents.
final class DiagnosticsManager {
    static let shared = DiagnosticsManager()

    private let fm = FileManager.default
    private let queue = DispatchQueue(label: "com.flowime.diagnostics", qos: .utility)
    private let maxLogBytes: UInt64 = 256 * 1024
    private static var processTag: String = "FlowIME"
    private static var lastClientBundleId: String = "unknown"

    var logsDirectory: URL {
        let support = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask).first!
        let dir = support.appendingPathComponent("FlowIME/logs", isDirectory: true)
        try? fm.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir
    }

    var baseSupportDirectory: URL {
        let support = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask).first!
        return support.appendingPathComponent("FlowIME", isDirectory: true)
    }

    func setActiveClientBundleId(_ bundleId: String) {
        if !bundleId.isEmpty {
            Self.lastClientBundleId = bundleId
        }
    }

    func installCrashHandlers(processName: String) {
        Self.processTag = processName
        _ = logsDirectory

        NSSetUncaughtExceptionHandler { exc in
            let syms = exc.callStackSymbols.joined(separator: "\n")
            let body = """
            Process: \(DiagnosticsManager.processTag)
            Type: NSException (\(exc.name.rawValue))
            Reason: \(exc.reason ?? "none")
            LastClientApp: \(DiagnosticsManager.lastClientBundleId)
            OS: \(ProcessInfo.processInfo.operatingSystemVersionString)
            Timestamp: \(ISO8601DateFormatter().string(from: Date()))

            CallStack:
            \(syms)
            """
            DiagnosticsManager.writeCrashReportSync(body)
        }

        let signals: [Int32] = [SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE]
        for sig in signals {
            signal(sig) { s in
                var callstack = [UnsafeMutableRawPointer?](repeating: nil, count: 64)
                let frames = backtrace(&callstack, 64)
                var traceLines: [String] = []
                if let syms = backtrace_symbols(&callstack, frames) {
                    for i in 0..<Int(frames) {
                        if let cstr = syms[i] {
                            traceLines.append(String(cString: cstr))
                        }
                    }
                    free(syms)
                }
                let body = """
                Process: \(DiagnosticsManager.processTag)
                Type: POSIX Signal \(s)
                LastClientApp: \(DiagnosticsManager.lastClientBundleId)
                OS: \(ProcessInfo.processInfo.operatingSystemVersionString)
                Timestamp: \(ISO8601DateFormatter().string(from: Date()))

                Backtrace:
                \(traceLines.joined(separator: "\n"))
                """
                DiagnosticsManager.writeCrashReportSync(body)
                signal(s, SIG_DFL)
                raise(s)
            }
        }

        log("lifecycle", "Started \(processName) (v0.8.0-beta, \(ProcessInfo.processInfo.operatingSystemVersionString))")
    }

    private static func writeCrashReportSync(_ content: String) {
        let fm = FileManager.default
        guard let support = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask).first else { return }
        let dir = support.appendingPathComponent("FlowIME/logs", isDirectory: true)
        try? fm.createDirectory(at: dir, withIntermediateDirectories: true)
        let df = DateFormatter()
        df.dateFormat = "yyyyMMdd_HHmmss"
        let file = dir.appendingPathComponent("crash_\(Self.processTag)_\(df.string(from: Date())).log")
        try? content.write(to: file, atomically: true, encoding: .utf8)
    }

    func log(_ category: String, _ message: String) {
        let ts = ISO8601DateFormatter().string(from: Date())
        let line = "[\(ts)] [\(Self.processTag)] [\(category)] \(message)\n"
        queue.async { [weak self] in
            guard let self = self else { return }
            let logFile = self.logsDirectory.appendingPathComponent("flowime.log")
            if let attrs = try? self.fm.attributesOfItem(atPath: logFile.path),
               let sz = attrs[.size] as? UInt64, sz >= self.maxLogBytes {
                let bak2 = self.logsDirectory.appendingPathComponent("flowime.2.log")
                let bak1 = self.logsDirectory.appendingPathComponent("flowime.1.log")
                try? self.fm.removeItem(at: bak2)
                if self.fm.fileExists(atPath: bak1.path) { try? self.fm.moveItem(at: bak1, to: bak2) }
                try? self.fm.moveItem(at: logFile, to: bak1)
            }
            if let data = line.data(using: .utf8) {
                if self.fm.fileExists(atPath: logFile.path),
                   let fh = try? FileHandle(forWritingTo: logFile) {
                    fh.seekToEndOfFile()
                    fh.write(data)
                    try? fh.close()
                } else {
                    try? data.write(to: logFile, options: .atomic)
                }
            }
        }
    }

    func recentCrashLogCount() -> Int {
        guard let items = try? fm.contentsOfDirectory(atPath: logsDirectory.path) else { return 0 }
        return items.filter { $0.hasPrefix("crash_") && $0.hasSuffix(".log") }.count
    }

    /// Exports a privacy-clean diagnostics archive (.zip) containing system summary, config.ini, pack list, and logs.
    /// Explicitly EXCLUDES user.db and any user input text.
    func exportDiagnosticsZip(to destURL: URL, packsSummary: String, statsSummary: String) -> Bool {
        let stage = fm.temporaryDirectory.appendingPathComponent("FlowIME-Diagnostics-\(UUID().uuidString)", isDirectory: true)
        defer { try? fm.removeItem(at: stage) }
        do {
            try fm.createDirectory(at: stage, withIntermediateDirectories: true)
            let summary = """
            FlowIME Diagnostics Report (Privacy-Safe: No user.db or keystrokes included)
            ===========================================================================
            Version: v0.8.0-beta
            Generated: \(ISO8601DateFormatter().string(from: Date()))
            macOS: \(ProcessInfo.processInfo.operatingSystemVersionString)
            ActiveProcessors: \(ProcessInfo.processInfo.activeProcessorCount)
            PhysicalMemoryMB: \(ProcessInfo.processInfo.physicalMemory / (1024 * 1024))
            CrashLogsFound: \(recentCrashLogCount())

            --- Lexicon & Packs ---
            \(packsSummary)

            --- Aggregate Stats ---
            \(statsSummary)
            """
            try summary.write(to: stage.appendingPathComponent("system_summary.txt"), atomically: true, encoding: .utf8)

            let cfgSrc = baseSupportDirectory.appendingPathComponent("config.ini")
            if fm.fileExists(atPath: cfgSrc.path) {
                try? fm.copyItem(at: cfgSrc, to: stage.appendingPathComponent("config.ini"))
            }

            let logsDst = stage.appendingPathComponent("logs", isDirectory: true)
            if fm.fileExists(atPath: logsDirectory.path) {
                try? fm.copyItem(at: logsDirectory, to: logsDst)
            }

            try? fm.removeItem(at: destURL)
            let task = Process()
            task.executableURL = URL(fileURLWithPath: "/usr/bin/ditto")
            task.arguments = ["-c", "-k", "--sequesterRsrc", "--keepParent", stage.path, destURL.path]
            try task.run()
            task.waitUntilExit()
            return task.terminationStatus == 0
        } catch {
            return false
        }
    }
}
