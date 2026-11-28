import AppKit
import SwiftUI

final class StandaloneSettingsDelegate: NSObject, NSApplicationDelegate {
    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApp.setActivationPolicy(.regular)
        setupMenuBar()
        _ = EngineBridge.shared

        // Auto-register & enable FlowIME.app in real user Aqua session on launch if installed and not yet enabled
        let st = InputSourceRegistrar.queryStatus()
        if st.installedPath != nil && !st.enabled {
            _ = InputSourceRegistrar.registerAndEnable(autoSelect: false)
        }

        SettingsWindowController.shared.showWindowAndFocus()
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        return true
    }

    private func setupMenuBar() {
        let mainMenu = NSMenu()

        let appItem = NSMenuItem()
        mainMenu.addItem(appItem)
        let appMenu = NSMenu()
        appMenu.addItem(withTitle: "退出 FlowIME", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        appItem.submenu = appMenu

        let editItem = NSMenuItem()
        mainMenu.addItem(editItem)
        let editMenu = NSMenu(title: "编辑")
        editMenu.addItem(withTitle: "撤销", action: Selector(("undo:")), keyEquivalent: "z")
        editMenu.addItem(withTitle: "剪切", action: #selector(NSText.cut(_:)), keyEquivalent: "x")
        editMenu.addItem(withTitle: "拷贝", action: #selector(NSText.copy(_:)), keyEquivalent: "c")
        editMenu.addItem(withTitle: "粘贴", action: #selector(NSText.paste(_:)), keyEquivalent: "v")
        editMenu.addItem(withTitle: "全选", action: #selector(NSText.selectAll(_:)), keyEquivalent: "a")
        editItem.submenu = editMenu

        NSApp.mainMenu = mainMenu
    }
}

@main
enum SettingsAppLauncher {
    static func main() {
        // Headless CLI mode invoked by .pkg postinstall / install_macos.sh inside console user session
        if CommandLine.arguments.contains("--register-ime") {
            let res = InputSourceRegistrar.registerAndEnable(autoSelect: false)
            print(res.message)
            exit(res.ok ? 0 : 1)
        }

        if let idx = CommandLine.arguments.firstIndex(of: "--import-pack"),
           idx + 2 < CommandLine.arguments.count {
            let srcPath = CommandLine.arguments[idx + 1]
            let packName = CommandLine.arguments[idx + 2]
            let existing = EngineBridge.shared.listPacks()
            if existing.contains(where: { $0.name == packName }) {
                print("Pack already installed: \(packName)")
                exit(0)
            }
            let rep = EngineBridge.shared.importLexicon(sourcePath: srcPath, packName: packName, asPack: true)
            if rep.success {
                print("Imported pack \(packName): \(rep.importedCount) entries")
                exit(0)
            } else {
                fputs("Failed to import \(packName): \(rep.errorMessage)\n", stderr)
                exit(1)
            }
        }

        let app = NSApplication.shared
        let delegate = StandaloneSettingsDelegate()
        app.delegate = delegate
        app.run()
    }
}
