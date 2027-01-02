import AppKit
import ApplicationServices
import Carbon
import InputMethodKit

@objc(FlowInputController)
final class FlowInputController: IMKInputController {
    private var shiftDownSolo = false
    private var shiftDownKeyCode: UInt16 = 0
    private var lastCapsLockOn = false
    private var hasActiveMarkedText = false
    private var currentClient: (any IMKTextInput)?
    private var lastValidCaretRect: NSRect = NSRect(x: 400, y: 400, width: 2, height: 18)
    private var lastCommittedSentence: String = ""

    // v3.0 McBopomofo-inspired macOS Complex Client Compatibility Matrix
    private static let vimTerminalBundleIds: Set<String> = [
        "com.apple.Terminal",
        "com.googlecode.iterm2",
        "dev.warp.Warp-Stable",
        "net.kovidgoyal.kitty",
        "org.alacritty",
        "io.alacritty",
        "com.mitchellh.ghostty",
        "com.microsoft.VSCode",
        "com.todesktop.230313mzl4w4u92",
        "com.qvacua.VimR",
        "org.vim.MacVim",
        "com.neovide.neovide",
    ]

    private static let electronWebBundleIds: Set<String> = [
        "com.google.Chrome",
        "com.brave.Browser",
        "com.microsoft.edgemac",
        "org.chromium.Chromium",
        "com.microsoft.VSCode",
        "com.todesktop.230313mzl4w4u92",
        "com.tinyspeck.slackmacgap",
        "md.obsidian",
        "notion.id",
        "com.electron.lark",
        "com.bytedance.feishu",
        "com.kingsoft.wpsoffice.mac",
        "com.microsoft.Word",
    ]

    private static let remoteDesktopBundleIds: Set<String> = [
        "com.microsoft.rdc.macos",
        "com.microsoft.rdc.osx.beta",
        "tv.parsec.www",
        "com.moonlight-stream.Moonlight",
        "com.todesk.mac",
        "com.oray.sunlogin.macclient",
    ]

    private func isVimOrTerminalClient(_ bundleId: String) -> Bool {
        if Self.vimTerminalBundleIds.contains(bundleId) { return true }
        if Self.remoteDesktopBundleIds.contains(bundleId) { return true }
        return bundleId.hasPrefix("com.jetbrains.")
    }

    private func isElectronOrWebClient(_ bundleId: String) -> Bool {
        if Self.electronWebBundleIds.contains(bundleId) { return true }
        return bundleId.hasPrefix("com.jetbrains.")
    }

    override func activateServer(_ sender: Any!) {
        super.activateServer(sender)
        let client = sender as? any IMKTextInput
        currentClient = client
        shiftDownSolo = false
        lastCapsLockOn = NSEvent.modifierFlags.contains(.capsLock)
        syncClientContext(client)
        // macOS native switching: returning from system ABC via Caps Lock / Globe / Control+Space
        // always lands cleanly in Chinese mode without double-layer EN state conflicts.
        if AppearanceSettings.shared.nativeMacSwitching && !EngineBridge.shared.isChineseMode() {
            EngineBridge.shared.setChineseMode(true, rememberForApp: false)
        }
        bindPanelCallbacks()
        let cfg = EngineBridge.shared.getConfig()
        ClipboardManager.shared.syncEnabledState(cfg.clipboard_enabled)
    }

    override func deactivateServer(_ sender: Any!) {
        shiftDownSolo = false
        hasActiveMarkedText = false
        let client = sender as? any IMKTextInput
        let resp = EngineBridge.shared.commitRaw()
        if let text = resp.commitText, !text.isEmpty {
            client?.insertText(text, replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
        } else {
            let marked = client?.markedRange() ?? NSRange(location: NSNotFound, length: 0)
            if marked.location != NSNotFound && marked.length > 0 {
                client?.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
            }
        }
        CandidatePanel.shared.hidePanel()
        super.deactivateServer(sender)
    }

    override func commitComposition(_ sender: Any!) {
        let client = sender as? any IMKTextInput
        let resp = EngineBridge.shared.commitRaw()
        if let text = resp.commitText, !text.isEmpty {
            client?.insertText(text, replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
        } else {
            let marked = client?.markedRange() ?? NSRange(location: NSNotFound, length: 0)
            if marked.location != NSNotFound && marked.length > 0 {
                client?.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
            }
        }
        CandidatePanel.shared.hidePanel()
    }

    override func recognizedEvents(_ sender: Any!) -> Int {
        return Int(NSEvent.EventTypeMask.keyDown.rawValue | NSEvent.EventTypeMask.flagsChanged.rawValue)
    }

    override func handle(_ event: NSEvent!, client sender: Any!) -> Bool {
        guard let event = event else { return false }

        // macOS Secure Input awareness: completely bypass password & secure fields
        if IsSecureEventInputEnabled() {
            CandidatePanel.shared.hidePanel()
            return false
        }

        let client = sender as? any IMKTextInput
        currentClient = client
        bindPanelCallbacks()

        // 1. Modifier key transitions: real-time Caps Lock handling + optional Shift tap toggle
        if event.type == .flagsChanged {
            let flags = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
            let kc = event.keyCode
            let isCapsOn = flags.contains(.capsLock)

            // Real-time Caps Lock transition (e.g., long-press Caps Lock on macOS):
            // Immediately commit any in-progress raw pinyin and hide candidate panel when Caps Lock turns ON.
            if kc == UInt16(kVK_CapsLock) || isCapsOn != lastCapsLockOn {
                let turnedOn = isCapsOn && !lastCapsLockOn
                lastCapsLockOn = isCapsOn
                shiftDownSolo = false
                if turnedOn {
                    let committed = EngineBridge.shared.commitRaw()
                    if let text = committed.commitText, !text.isEmpty {
                        client?.insertText(text, replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
                    } else if hasActiveMarkedText {
                        client?.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
                    }
                    hasActiveMarkedText = false
                    CandidatePanel.shared.hidePanel()
                }
                return false
            }

            // In macOS native switching mode, single-tap Shift does not flip internal Chinese/English state.
            if AppearanceSettings.shared.nativeMacSwitching {
                shiftDownSolo = false
                return false
            }

            let isLeftShift = (kc == 56)
            let isRightShift = (kc == 60)
            let shiftMode = EngineBridge.shared.getConfig().shift_mode
            let allowed = (shiftMode == 0 && (isLeftShift || isRightShift)) ||
                          (shiftMode == 1 && isLeftShift) ||
                          (shiftMode == 2 && isRightShift)

            if allowed {
                if flags == .shift {
                    shiftDownSolo = true
                    shiftDownKeyCode = kc
                } else if flags.isEmpty && shiftDownSolo && kc == shiftDownKeyCode {
                    shiftDownSolo = false
                    let resp = EngineBridge.shared.handleKey(code: FLOW_KEY_SHIFT_TOGGLE, modifiers: 0, text: nil)
                    applyResponse(resp, client: client)
                    return true
                } else {
                    shiftDownSolo = false
                }
            } else {
                shiftDownSolo = false
            }
            return false
        }

        guard event.type == .keyDown else { return false }
        shiftDownSolo = false

        // When opt-in AI quick-action panel is open, route keys (1-4 / Enter / Esc) directly to it
        if AIActionPanel.shared.isShowing {
            return AIActionPanel.shared.handleKeyEvent(event)
        }

        // Ctrl+Opt+A: Opt-in AI Quick Action Panel (only active when user explicitly enabled AI in Settings)
        let cleanMods = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
        if cleanMods.contains(.control) && cleanMods.contains(.option) &&
           !cleanMods.contains(.command) &&
           event.charactersIgnoringModifiers?.lowercased() == "a" &&
           AIAssistantService.shared.config.enabled {
            let text = captureTextForAI(client: client)
            if !text.isEmpty {
                AIActionPanel.shared.onAcceptResult = { [weak self] output in
                    self?.currentClient?.insertText(output, replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
                    self?.lastCommittedSentence = output
                }
                AIActionPanel.shared.showMenu(for: text, near: resolveCaretRect(for: client))
                return true
            }
        }

        // Caps Lock native uppercase passthrough: hide candidate panel and let macOS emit uppercase ASCII directly
        if event.modifierFlags.contains(.capsLock) {
            lastCapsLockOn = true
            let committed = EngineBridge.shared.commitRaw()
            if let text = committed.commitText, !text.isEmpty {
                client?.insertText(text, replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
            } else if hasActiveMarkedText {
                client?.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
            }
            hasActiveMarkedText = false
            CandidatePanel.shared.hidePanel()
            return false
        }
        lastCapsLockOn = false

        // macOS native Shift + Letter: when not composing, output uppercase ASCII directly without opening Pinyin candidates
        if AppearanceSettings.shared.nativeMacSwitching && !hasActiveMarkedText {
            let cleanFlags = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
            if cleanFlags.contains(.shift) &&
               !cleanFlags.contains(.command) &&
               !cleanFlags.contains(.control) &&
               !cleanFlags.contains(.option),
               let chars = event.characters, chars.count == 1,
               let scalar = chars.unicodeScalars.first,
               scalar.value >= 65 && scalar.value <= 90 {
                _ = EngineBridge.shared.reset()
                CandidatePanel.shared.hidePanel()
                return false
            }
        }

        syncClientContext(client)

        let modifiers = mapModifiers(event.modifierFlags)
        // Always pass Command shortcuts through
        if (modifiers & (1 << 3)) != 0 { return false }

        // Ctrl+. toggles Chinese / English punctuation
        if (modifiers & (1 << 1)) != 0 && event.charactersIgnoringModifiers == "." {
            let resp = EngineBridge.shared.handleKey(code: FLOW_KEY_TOGGLE_PUNCTUATION, modifiers: 0, text: nil)
            applyResponse(resp, client: client)
            return true
        }

        // Ctrl+Shift+F toggles Simplified / Traditional Chinese
        if (modifiers & (1 << 1)) != 0 && (modifiers & (1 << 0)) != 0 &&
           event.charactersIgnoringModifiers?.lowercased() == "f" {
            let resp = EngineBridge.shared.handleKey(code: FLOW_KEY_TOGGLE_TRADITIONAL, modifiers: 0, text: nil)
            applyResponse(resp, client: client)
            return true
        }

        // Ctrl+Z triggers Undo Commit (re-edit last committed phrase back into candidate bar)
        if (modifiers & (1 << 1)) != 0 && event.charactersIgnoringModifiers?.lowercased() == "z" {
            let resp = EngineBridge.shared.handleKey(code: FLOW_KEY_UNDO_COMMIT, modifiers: 0, text: nil)
            if resp.consumed {
                applyResponse(resp, client: client)
                return true
            }
        }

        let (keyCode, text) = mapKeyEvent(event)
        if keyCode == FLOW_KEY_UNKNOWN { return false }

        let resp = EngineBridge.shared.handleKey(code: keyCode, modifiers: modifiers, text: text)
        applyResponse(resp, client: client)

        // v3.0 Vim/Terminal Esc Auto-English: when pressing Esc outside composition in Vim/Terminal/IDE,
        // auto-switch to English so Normal-mode motions (jj/dd/yy/:wq) never get trapped in Chinese!
        if keyCode == FLOW_KEY_ESCAPE && !resp.consumed {
            let bundleId = client?.bundleIdentifier() ?? ""
            let cfg = EngineBridge.shared.getConfig()
            if cfg.esc_auto_english && cfg.chinese_mode && isVimOrTerminalClient(bundleId) {
                EngineBridge.shared.setChineseMode(false, rememberForApp: false)
                ModeIndicatorWindow.shared.flash(badge: "EN", near: resolveCaretRect(for: client))
            }
        }
        return resp.consumed
    }

    // MARK: - Input Method Menu

    override func menu() -> NSMenu! {
        let menu = NSMenu(title: "FlowIME")

        if AppearanceSettings.shared.nativeMacSwitching {
            let nativeItem = NSMenuItem(
                title: "中英切换：跟随 macOS 原生 (短按 ⇪ / 长按大写)",
                action: nil,
                keyEquivalent: ""
            )
            nativeItem.isEnabled = false
            menu.addItem(nativeItem)
        } else {
            let isCN = EngineBridge.shared.isChineseMode()
            let toggleItem = NSMenuItem(
                title: isCN ? "切换为英文模式 (Shift)" : "切换为中文模式 (Shift)",
                action: #selector(toggleLanguageAction(_:)),
                keyEquivalent: ""
            )
            toggleItem.target = self
            menu.addItem(toggleItem)
        }

        menu.addItem(.separator())

        let cfg = EngineBridge.shared.getConfig()
        let punctItem = NSMenuItem(
            title: cfg.chinese_punctuation ? "✓ 中文标点（点击切英文标点 ⌃.）" : "切换为中文标点 (⌃.)",
            action: #selector(togglePunctuationAction(_:)),
            keyEquivalent: ""
        )
        punctItem.target = self
        menu.addItem(punctItem)

        let tradItem = NSMenuItem(
            title: cfg.traditional_chinese ? "✓ 繁体中文（点击切回简体 ⌃⇧F）" : "切换为繁体中文 (⌃⇧F)",
            action: #selector(toggleTraditionalAction(_:)),
            keyEquivalent: ""
        )
        tradItem.target = self
        menu.addItem(tradItem)

        let dpItem = NSMenuItem(
            title: cfg.schema == 1 ? "✓ 小鹤双拼（点击切回全拼）" : "切换为小鹤双拼",
            action: #selector(toggleXiaoheAction(_:)),
            keyEquivalent: ""
        )
        dpItem.target = self
        menu.addItem(dpItem)

        let layoutItem = NSMenuItem(
            title: AppearanceSettings.shared.layout == .horizontal ? "切换为竖排候选窗" : "切换为横排候选窗",
            action: #selector(toggleLayoutAction(_:)),
            keyEquivalent: ""
        )
        layoutItem.target = self
        menu.addItem(layoutItem)

        menu.addItem(.separator())

        let settingsItem = NSMenuItem(
            title: "偏好设置与词库管理...",
            action: #selector(openSettingsAction(_:)),
            keyEquivalent: ","
        )
        settingsItem.target = self
        menu.addItem(settingsItem)

        return menu
    }

    @objc private func toggleLanguageAction(_ sender: Any?) {
        let next = !EngineBridge.shared.isChineseMode()
        EngineBridge.shared.setChineseMode(next, rememberForApp: true)
        ModeIndicatorWindow.shared.flash(badge: next ? "中" : "EN", near: resolveCaretRect(for: currentClient))
    }

    @objc private func toggleXiaoheAction(_ sender: Any?) {
        var cfg = EngineBridge.shared.getConfig()
        cfg.schema = (cfg.schema == 1) ? 0 : 1
        EngineBridge.shared.setConfig(cfg)
    }

    @objc private func togglePunctuationAction(_ sender: Any?) {
        let resp = EngineBridge.shared.handleKey(code: FLOW_KEY_TOGGLE_PUNCTUATION, modifiers: 0, text: nil)
        applyResponse(resp, client: currentClient)
    }

    @objc private func toggleTraditionalAction(_ sender: Any?) {
        let resp = EngineBridge.shared.handleKey(code: FLOW_KEY_TOGGLE_TRADITIONAL, modifiers: 0, text: nil)
        applyResponse(resp, client: currentClient)
    }

    @objc private func toggleLayoutAction(_ sender: Any?) {
        AppearanceSettings.shared.layout = (AppearanceSettings.shared.layout == .horizontal) ? .vertical : .horizontal
    }

    @objc private func openSettingsAction(_ sender: Any?) {
        // Launch standalone companion app (/Applications/FlowIME.app) so resident IMKit process stays lean without SwiftUI!
        let candidates = [
            "/Applications/FlowIME.app",
            (NSHomeDirectory() as NSString).appendingPathComponent(".gemini/antigravity/scratch/FlowIME/build/app/FlowIME.app"),
        ]
        for path in candidates where FileManager.default.fileExists(atPath: path) {
            let cfg = NSWorkspace.OpenConfiguration()
            cfg.activates = true
            NSWorkspace.shared.openApplication(at: URL(fileURLWithPath: path), configuration: cfg, completionHandler: nil)
            return
        }
    }

    // MARK: - Panel Callbacks & Context

    private func bindPanelCallbacks() {
        CandidatePanel.shared.onSelectCandidate = { [weak self] idx in
            guard let self = self else { return }
            let resp = EngineBridge.shared.selectCandidate(indexInPage: idx)
            self.applyResponse(resp, client: self.currentClient)
        }
        CandidatePanel.shared.onPageDelta = { [weak self] delta in
            guard let self = self else { return }
            let resp = EngineBridge.shared.pageDelta(delta)
            self.applyResponse(resp, client: self.currentClient)
        }
        CandidatePanel.shared.onToggleExpandGrid = { [weak self] in
            guard let self = self else { return }
            let resp = EngineBridge.shared.toggleExpandGrid()
            self.applyResponse(resp, client: self.currentClient)
        }
        CandidatePanel.shared.onPinCandidate = { [weak self] idx in
            guard let self = self else { return }
            _ = EngineBridge.shared.pinCandidate(indexInPage: idx)
            let resp = EngineBridge.shared.pageDelta(0)
            self.applyResponse(resp, client: self.currentClient)
        }
        CandidatePanel.shared.onBlockCandidate = { [weak self] idx in
            guard let self = self else { return }
            _ = EngineBridge.shared.deleteCandidate(indexInPage: idx)
            let resp = EngineBridge.shared.pageDelta(0)
            self.applyResponse(resp, client: self.currentClient)
        }
        CandidatePanel.shared.onSaveAsSnippet = { [weak self] word, code in
            guard let self = self else { return }
            let trigger = code.isEmpty ? "dy" : code
            _ = EngineBridge.shared.upsertSnippet(code: trigger, expansion: word, isDynamic: false)
            FlowNotifications.broadcastSettingsChanged()
            ModeIndicatorWindow.shared.flash(badge: "短语:\(trigger)", near: self.resolveCaretRect(for: self.currentClient))
        }
    }

    private func syncClientContext(_ client: (any IMKTextInput)?) {
        guard let client = client else { return }
        let bundleId = client.bundleIdentifier() ?? ""
        DiagnosticsManager.shared.setActiveClientBundleId(bundleId)

        // Never overwrite surroundingBefore while marked composition text is active:
        // Chrome/Electron/WebKit include the underlined pinyin ("shuan'sai") in attributedSubstring(selectedRange - N),
        // which ends with ASCII letters and tricks auto_space into prepending a phantom leading space!
        let marked = client.markedRange()
        if marked.location != NSNotFound && marked.length > 0 {
            return
        }

        var surrounding = ""
        let selRange = client.selectedRange()
        if selRange.location != NSNotFound && selRange.location > 0 {
            let fetchLen = min(128, selRange.location)
            let range = NSRange(location: selRange.location - fetchLen, length: fetchLen)
            if let attr = client.attributedSubstring(from: range) {
                surrounding = attr.string
            }
        }
        EngineBridge.shared.setContext(appBundleId: bundleId, surroundingBefore: surrounding)
    }

    private func applyResponse(_ resp: FlowResponse, client: (any IMKTextInput)?) {
        // Delete backward characters for Undo Commit
        if resp.deleteBackward > 0, let client = client {
            let sel = client.selectedRange()
            if sel.location != NSNotFound && sel.location >= Int(resp.deleteBackward) {
                let delRange = NSRange(location: sel.location - Int(resp.deleteBackward), length: Int(resp.deleteBackward))
                client.insertText("", replacementRange: delRange)
            }
        }

        if let commit = resp.commitText, !commit.isEmpty {
            client?.insertText(commit, replacementRange: NSRange(location: NSNotFound, length: NSNotFound))
            lastCommittedSentence += commit
            if lastCommittedSentence.count > 120 {
                lastCommittedSentence = String(lastCommittedSentence.suffix(120))
            }
        }

        if resp.composing, let preedit = resp.preeditDisplay {
            let attrs: [NSAttributedString.Key: Any] = [
                .underlineStyle: NSUnderlineStyle.single.rawValue,
                .underlineColor: AppearanceSettings.shared.effectiveAccentColor
            ]
            let marked = NSAttributedString(string: preedit, attributes: attrs)
            let utf8Count = preedit.utf8.count
            let clampedByteOffset = max(0, min(resp.preeditCaret, utf8Count))
            let utf8Idx = preedit.utf8.index(preedit.utf8.startIndex, offsetBy: clampedByteOffset)
            let caretUtf16 = utf8Idx.samePosition(in: preedit.utf16)
                .map { preedit.utf16.distance(from: preedit.utf16.startIndex, to: $0) }
                ?? preedit.utf16.count
            client?.setMarkedText(
                marked,
                selectionRange: NSRange(location: caretUtf16, length: 0),
                replacementRange: NSRange(location: NSNotFound, length: NSNotFound)
            )
            hasActiveMarkedText = true
            CandidatePanel.shared.show(response: resp, caretRect: resolveCaretRect(for: client))
        } else if resp.predictionMode && !resp.candidates.isEmpty {
            hasActiveMarkedText = false
            // Post-commit Next-Word Prediction: show floating candidates WITHOUT underlined markedText
            CandidatePanel.shared.show(response: resp, caretRect: resolveCaretRect(for: client))
        } else {
            if hasActiveMarkedText && resp.commitText == nil {
                // Unconditionally clear active markedText (fixes first-char stuck on Backspace across Chrome/Electron/WPS/Notes!)
                client?.setMarkedText(
                    "",
                    selectionRange: NSRange(location: 0, length: 0),
                    replacementRange: NSRange(location: NSNotFound, length: NSNotFound)
                )
            } else if resp.consumed && resp.commitText == nil {
                let marked = client?.markedRange() ?? NSRange(location: NSNotFound, length: 0)
                if marked.location != NSNotFound && marked.length > 0 {
                    client?.setMarkedText(
                        "",
                        selectionRange: NSRange(location: 0, length: 0),
                        replacementRange: NSRange(location: NSNotFound, length: NSNotFound)
                    )
                }
            }
            hasActiveMarkedText = false
            CandidatePanel.shared.hidePanel()
        }

        if let badge = resp.modeBadge {
            ModeIndicatorWindow.shared.flash(badge: badge, near: resolveCaretRect(for: client))
        }
    }

    // Precision Caret Resolver: IMKTextInput -> AXUIElement Fallback (Electron/VSCode/JetBrains/Chrome) -> Last Valid / Mouse
    private func resolveCaretRect(for client: (any IMKTextInput)?) -> NSRect {
        if let client = client {
            var lineRect = NSRect.zero
            client.attributes(forCharacterIndex: 0, lineHeightRectangle: &lineRect)
            if isReasonableScreenRect(lineRect) {
                lastValidCaretRect = lineRect
                return lineRect
            }
            let marked = client.markedRange()
            if marked.location != NSNotFound && marked.location > 0 {
                client.attributes(forCharacterIndex: marked.location, lineHeightRectangle: &lineRect)
                if isReasonableScreenRect(lineRect) {
                    lastValidCaretRect = lineRect
                    return lineRect
                }
            }
        }
        if let axRect = queryAccessibilityCaretRect(), isReasonableScreenRect(axRect) {
            lastValidCaretRect = axRect
            return axRect
        }
        let mouse = NSEvent.mouseLocation
        return NSRect(x: mouse.x, y: mouse.y - 18, width: 2, height: 18)
    }

    private func isReasonableScreenRect(_ r: NSRect) -> Bool {
        // Reject bogus (0,0,w,h) rects returned by Spotlight / Raycast / Electron before layout settles
        if r.origin.x <= 1.0 && r.origin.y <= 1.0 { return false }
        if r.height < 1 || r.height > 200 { return false }
        for screen in NSScreen.screens {
            if screen.frame.insetBy(dx: -40, dy: -40).contains(r.origin) {
                return true
            }
        }
        return false
    }

    private func queryAccessibilityCaretRect() -> NSRect? {
        guard AXIsProcessTrusted() else { return nil }
        let systemWide = AXUIElementCreateSystemWide()
        var focusedRef: CFTypeRef?
        guard AXUIElementCopyAttributeValue(systemWide, kAXFocusedUIElementAttribute as CFString, &focusedRef) == .success,
              let focused = focusedRef else { return nil }

        let axElement = focused as! AXUIElement
        var rangeRef: CFTypeRef?
        guard AXUIElementCopyAttributeValue(axElement, kAXSelectedTextRangeAttribute as CFString, &rangeRef) == .success,
              let rangeVal = rangeRef else { return nil }

        var boundsRef: CFTypeRef?
        guard AXUIElementCopyParameterizedAttributeValue(
            axElement,
            kAXBoundsForRangeParameterizedAttribute as CFString,
            rangeVal,
            &boundsRef
        ) == .success, let boundsVal = boundsRef else { return nil }

        var cgRect = CGRect.zero
        guard AXValueGetValue(boundsVal as! AXValue, .cgRect, &cgRect) else { return nil }

        // Convert AX top-left global coordinates to Cocoa bottom-left screen coordinates
        let primaryHeight = NSScreen.screens.first?.frame.height ?? 900
        let cocoaY = primaryHeight - cgRect.origin.y - cgRect.height
        return NSRect(x: cgRect.origin.x, y: cocoaY, width: max(2, cgRect.width), height: max(14, cgRect.height))
    }

    private func captureTextForAI(client: (any IMKTextInput)?) -> String {
        if let client = client {
            let sel = client.selectedRange()
            if sel.location != NSNotFound && sel.length > 0,
               let attr = client.attributedSubstring(from: sel)?.string,
               !attr.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
                return attr
            }
        }
        if !lastCommittedSentence.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            return lastCommittedSentence
        }
        return NSPasteboard.general.string(forType: .string) ?? ""
    }

    private func mapModifiers(_ flags: NSEvent.ModifierFlags) -> UInt32 {
        var m: UInt32 = 0
        if flags.contains(.shift) { m |= (1 << 0) }
        if flags.contains(.control) { m |= (1 << 1) }
        if flags.contains(.option) { m |= (1 << 2) }
        if flags.contains(.command) { m |= (1 << 3) }
        return m
    }

    private func mapKeyEvent(_ event: NSEvent) -> (FlowKeyCode, String?) {
        switch Int(event.keyCode) {
        case kVK_Delete: return (FLOW_KEY_BACKSPACE, nil)
        case kVK_ForwardDelete: return (FLOW_KEY_DELETE, nil)
        case kVK_Return, kVK_ANSI_KeypadEnter: return (FLOW_KEY_ENTER, nil)
        case kVK_Space: return (FLOW_KEY_SPACE, nil)
        case kVK_Escape: return (FLOW_KEY_ESCAPE, nil)
        case kVK_Tab: return (FLOW_KEY_TAB, nil)
        case kVK_LeftArrow: return (FLOW_KEY_LEFT, nil)
        case kVK_RightArrow: return (FLOW_KEY_RIGHT, nil)
        case kVK_UpArrow: return (FLOW_KEY_UP, nil)
        case kVK_DownArrow: return (FLOW_KEY_DOWN, nil)
        case kVK_PageUp: return (FLOW_KEY_PAGE_UP, nil)
        case kVK_PageDown: return (FLOW_KEY_PAGE_DOWN, nil)
        case kVK_Home: return (FLOW_KEY_HOME, nil)
        case kVK_End: return (FLOW_KEY_END, nil)
        default:
            if let chars = event.characters, !chars.isEmpty {
                return (FLOW_KEY_CHAR, chars)
            }
            return (FLOW_KEY_UNKNOWN, nil)
        }
    }
}
