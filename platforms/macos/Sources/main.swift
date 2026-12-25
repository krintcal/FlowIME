import AppKit
import InputMethodKit

@objc(AppDelegate)
final class AppDelegate: NSObject, NSApplicationDelegate {
    var server: IMKServer?
    private var autoSyncTimer: Timer?
    private var lastAutoSyncAttempt: Date = .distantPast
    private let autoSyncQueue = DispatchQueue(label: "com.flowime.autosync", qos: .utility)
    private var isSyncingInBackground = false

    func applicationDidFinishLaunching(_ notification: Notification) {
        DiagnosticsManager.shared.installCrashHandlers(processName: "FlowIME-IMKit")
        _ = EngineBridge.shared
        _ = CoreMLRerankerBridge.shared

        let cfg = EngineBridge.shared.getConfig()
        ClipboardManager.shared.syncEnabledState(cfg.clipboard_enabled)

        DistributedNotificationCenter.default().addObserver(
            forName: FlowNotifications.settingsDidChange,
            object: nil,
            queue: .main
        ) { note in
            if let senderId = note.object as? String, senderId == Bundle.main.bundleIdentifier {
                return
            }
            EngineBridge.shared.reloadFromDisk()
            let updated = EngineBridge.shared.getConfig()
            ClipboardManager.shared.syncEnabledState(updated.clipboard_enabled)
        }

        // Background silent CRDT sync check (every 60s; zero disk writes when unchanged)
        autoSyncTimer = Timer.scheduledTimer(withTimeInterval: 60.0, repeats: true) { [weak self] _ in
            self?.triggerSilentAutoSyncIfDue()
        }
        autoSyncTimer?.tolerance = 15.0

        let connName = Bundle.main.infoDictionary?["InputMethodConnectionName"] as? String ?? "FlowIME_1_Connection"
        let bundleId = Bundle.main.bundleIdentifier ?? "com.flowime.inputmethod.FlowIME"
        server = IMKServer(name: connName, bundleIdentifier: bundleId)
    }

    private func triggerSilentAutoSyncIfDue() {
        guard !isSyncingInBackground, !EngineBridge.shared.isComposing else { return }
        let scfg = EngineBridge.shared.getSyncConfig()
        guard scfg.autoSyncEnabled, !scfg.syncDir.isEmpty else { return }
        let interval = TimeInterval(max(1, scfg.intervalMinutes)) * 60.0
        guard Date().timeIntervalSince(lastAutoSyncAttempt) >= interval else { return }

        isSyncingInBackground = true
        lastAutoSyncAttempt = Date()
        let dir = scfg.syncDir
        autoSyncQueue.async { [weak self] in
            _ = EngineBridge.shared.syncIfNeeded(dir)
            DispatchQueue.main.async {
                self?.isSyncingInBackground = false
            }
        }
    }
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.run()
