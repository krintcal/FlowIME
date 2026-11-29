import AppKit
import InputMethodKit

@objc(AppDelegate)
final class AppDelegate: NSObject, NSApplicationDelegate {
    var server: IMKServer?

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

        let connName = Bundle.main.infoDictionary?["InputMethodConnectionName"] as? String ?? "FlowIME_1_Connection"
        let bundleId = Bundle.main.bundleIdentifier ?? "com.flowime.inputmethod.FlowIME"
        server = IMKServer(name: connName, bundleIdentifier: bundleId)
    }
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.run()
