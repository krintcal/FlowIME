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
        let sources = matchingInputSources(includeDisabled: true)
        let enabledSources = matchingInputSources(includeDisabled: false)
        return InputSourceStatus(
            installedPath: url?.path,
            registered: !sources.isEmpty,
            enabled: !enabledSources.isEmpty
        )
    }

    /// Register FlowIME.app with macOS Carbon TIS and enable it immediately without logout.
    @discardableResult
    static func registerAndEnable(autoSelect: Bool = false) -> (ok: Bool, message: String) {
        guard let url = installedBundleURL() else {
            return (false, "未检测到已安装的 FlowIME.app，请先运行 .pkg 安装包")
        }

        // 1. Register bundle URL with HIToolbox TIS registry
        let regStatus = TISRegisterInputSource(url as CFURL)
        if regStatus != noErr && regStatus != -50 {
            // Continue anyway in case it's already registered
        }

        // 2. Locate all matching input sources (parent bundle & zhHans mode) and enable them
        let sources = matchingInputSources(includeDisabled: true)
        if sources.isEmpty {
            return (false, "已调用系统注册（错误码 \(regStatus)），如列表尚未刷新请打开「系统设置 → 键盘 → 输入法」查看或重新登录")
        }

        var enabledAny = false
        for src in sources {
            let enableStatus = TISEnableInputSource(src)
            if enableStatus == noErr {
                enabledAny = true
                if autoSelect, let idPtr = TISGetInputSourceProperty(src, kTISPropertyInputSourceID) {
                    let sid = Unmanaged<CFString>.fromOpaque(idPtr).takeUnretainedValue() as String
                    if sid == modeId {
                        _ = TISSelectInputSource(src)
                    }
                }
            }
        }

        if enabledAny {
            return (true, "已成功在 macOS 系统中注册并启用「清流输入法」，无需注销即可在输入法列表中切换！")
        }
        return (true, "已在系统中注册「清流输入法」，现在可在「系统设置 → 键盘 → 文字输入 → 输入法 → 编辑」中直接添加")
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
