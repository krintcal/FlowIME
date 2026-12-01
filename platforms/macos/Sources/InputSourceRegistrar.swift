import Carbon
import Foundation

struct InputSourceStatus {
    let installedPath: String?
    let registered: Bool
    let enabled: Bool
}

enum InputSourceRegistrar {
    static let bundleId = "com.flowime.inputmethod.FlowIME"
    static let modeId = "com.flowime.inputmethod.FlowIME.zhHans"

    static func installedBundleURL() -> URL? {
        let candidates = [
            "/Library/Input Methods/FlowIME.app",
            (NSHomeDirectory() as NSString).appendingPathComponent("Library/Input Methods/FlowIME.app"),
        ]
        for p in candidates where FileManager.default.fileExists(atPath: p) {
            return URL(fileURLWithPath: p)
        }
        return nil
    }

    static func queryStatus() -> InputSourceStatus {
        let url = installedBundleURL()
        let allSources = matchingInputSources(includeDisabled: true)
        let enabledSources = matchingInputSources(includeDisabled: false)
        // Check that BOTH the parent input method (ModeEnabled) AND the zhHans mode are enabled.
        // macOS HIToolbox requires the parent Keyboard Input Method to be enabled in AppleEnabledInputSources
        // for native Caps Lock <-> ABC language switching (TISRomanSwitchState) to recognize the IME!
        let parentEnabled = enabledSources.contains { src in
            guard let ptr = TISGetInputSourceProperty(src, kTISPropertyInputSourceType) else { return false }
            let typ = Unmanaged<CFString>.fromOpaque(ptr).takeUnretainedValue() as String
            return typ == (kTISTypeKeyboardInputMethodModeEnabled as String)
        }
        let modeEnabled = enabledSources.contains { src in
            guard let ptr = TISGetInputSourceProperty(src, kTISPropertyInputSourceType) else { return false }
            let typ = Unmanaged<CFString>.fromOpaque(ptr).takeUnretainedValue() as String
            return typ == (kTISTypeKeyboardInputMode as String)
        }
        return InputSourceStatus(
            installedPath: url?.path,
            registered: !allSources.isEmpty,
            enabled: parentEnabled && modeEnabled
        )
    }

    /// Register FlowIME.app with LaunchServices + Carbon TIS, enable BOTH parent input method and zhHans mode!
    @discardableResult
    static func registerAndEnable(autoSelect: Bool = false) -> (ok: Bool, message: String) {
        guard let url = installedBundleURL() else {
            return (false, "未检测到已安装的 FlowIME.app，请先运行 .pkg 安装包")
        }

        // 1. Force LaunchServices to index the freshly installed bundle
        let lsreg = "/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"
        if FileManager.default.isExecutableFile(atPath: lsreg) {
            let p = Process()
            p.executableURL = URL(fileURLWithPath: lsreg)
            p.arguments = ["-f", url.path]
            try? p.run()
            p.waitUntilExit()
        }

        // 2. Register bundle with Carbon HIToolbox TIS
        let regStatus = TISRegisterInputSource(url as CFURL)

        // If FlowIME is already enabled (upgrade reinstall), skip calling TISEnableInputSource()
        // so macOS does not repeatedly show the system "Allow FlowIME to enable FlowIME?" prompt!
        if !autoSelect && queryStatus().enabled {
            return (true, "「FlowIME」已处于启用状态，已刷新系统注册信息。")
        }

        // 3. Enable BOTH the parent Keyboard Input Method AND the child Input Mode (required by macOS HIToolbox)
        let sources = matchingInputSources(includeDisabled: true)
        if sources.isEmpty {
            return (false, "系统注册返回状态 \(regStatus)，若列表尚未刷新请重启系统设置或重新登录一次")
        }

        // Sort so parent (ModeEnabled) is enabled first, then child (InputMode)
        let sorted = sources.sorted { a, b in
            let ta = TISGetInputSourceProperty(a, kTISPropertyInputSourceType).map { Unmanaged<CFString>.fromOpaque($0).takeUnretainedValue() as String } ?? ""
            let tb = TISGetInputSourceProperty(b, kTISPropertyInputSourceType).map { Unmanaged<CFString>.fromOpaque($0).takeUnretainedValue() as String } ?? ""
            return ta.contains("ModeEnabled") && !tb.contains("ModeEnabled")
        }

        var enabledCount = 0
        for src in sorted {
            let st = TISEnableInputSource(src)
            if st == noErr {
                enabledCount += 1
                if autoSelect,
                   let ptr = TISGetInputSourceProperty(src, kTISPropertyInputSourceType),
                   (Unmanaged<CFString>.fromOpaque(ptr).takeUnretainedValue() as String) == (kTISTypeKeyboardInputMode as String) {
                    _ = TISSelectInputSource(src)
                }
            }
        }

        if enabledCount > 0 {
            return (true, "已成功注册并启用「FlowIME」！请直接点击屏幕右上角输入法菜单切换（若正开着系统设置，关闭重开即可看到）。")
        }
        return (true, "已在系统中注册「FlowIME」，请在「系统设置 → 键盘 → 文字输入 → 输入法 → 编辑 → 简体中文」中添加。")
    }

    private static func matchingInputSources(includeDisabled: Bool) -> [TISInputSource] {
        guard let rawList = TISCreateInputSourceList(nil, includeDisabled)?.takeRetainedValue() as? [TISInputSource] else {
            return []
        }
        var out: [TISInputSource] = []
        for src in rawList {
            if let bidPtr = TISGetInputSourceProperty(src, kTISPropertyBundleID) {
                let bid = Unmanaged<CFString>.fromOpaque(bidPtr).takeUnretainedValue() as String
                if bid == bundleId {
                    out.append(src)
                    continue
                }
            }
            if let sidPtr = TISGetInputSourceProperty(src, kTISPropertyInputSourceID) {
                let sid = Unmanaged<CFString>.fromOpaque(sidPtr).takeUnretainedValue() as String
                if sid == bundleId || sid == modeId || sid.hasPrefix(bundleId + ".") {
                    out.append(src)
                }
            }
        }
        return out
    }
}
