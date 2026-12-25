import AppKit
import Carbon

/// Lean AppKit floating panel near caret for opt-in AI quick actions (Ctrl+Opt+A).
/// Zero SwiftUI dependency so resident IMKit process stays ultra-lightweight.
final class AIActionPanel: NSPanel {
    static let shared = AIActionPanel()

    var onAcceptResult: ((String) -> Void)?

    private var sourceText: String = ""
    private var resultText: String? = nil
    private var templates: [AIPromptTemplate] = []
    private var isLoading: Bool = false
    private var errorText: String? = nil

    private let stack = NSStackView()
    private let headerLabel = NSTextField(labelWithString: "")
    private let bodyLabel = NSTextField(wrappingLabelWithString: "")
    private let footerLabel = NSTextField(labelWithString: "")

    private init() {
        super.init(
            contentRect: NSRect(x: 0, y: 0, width: 380, height: 150),
            styleMask: [.nonactivatingPanel, .borderless],
            backing: .buffered,
            defer: false
        )
        level = .popUpMenu
        isFloatingPanel = true
        hidesOnDeactivate = false
        backgroundColor = .clear
        isOpaque = false
        hasShadow = true

        let visual = NSVisualEffectView()
        visual.material = .hudWindow
        visual.state = .active
        visual.wantsLayer = true
        visual.layer?.cornerRadius = 12
        visual.layer?.masksToBounds = true
        visual.layer?.borderWidth = 0.8
        visual.layer?.borderColor = NSColor.separatorColor.cgColor

        stack.orientation = .vertical
        stack.alignment = .leading
        stack.spacing = 8
        stack.edgeInsets = NSEdgeInsets(top: 12, left: 14, bottom: 12, right: 14)
        stack.translatesAutoresizingMaskIntoConstraints = false

        headerLabel.font = .systemFont(ofSize: 12, weight: .semibold)
        headerLabel.textColor = .secondaryLabelColor

        bodyLabel.font = .systemFont(ofSize: 13.5, weight: .regular)
        bodyLabel.textColor = .labelColor
        bodyLabel.maximumNumberOfLines = 8
        bodyLabel.preferredMaxLayoutWidth = 352

        footerLabel.font = .monospacedSystemFont(ofSize: 11, weight: .regular)
        footerLabel.textColor = .tertiaryLabelColor

        stack.addArrangedSubview(headerLabel)
        stack.addArrangedSubview(bodyLabel)
        stack.addArrangedSubview(footerLabel)
        visual.addSubview(stack)

        NSLayoutConstraint.activate([
            stack.leadingAnchor.constraint(equalTo: visual.leadingAnchor),
            stack.trailingAnchor.constraint(equalTo: visual.trailingAnchor),
            stack.topAnchor.constraint(equalTo: visual.topAnchor),
            stack.bottomAnchor.constraint(equalTo: visual.bottomAnchor),
        ])

        contentView = visual
    }

    var isShowing: Bool { isVisible }

    func showMenu(for text: String, near caret: NSRect) {
        sourceText = text.trimmingCharacters(in: .whitespacesAndNewlines)
        resultText = nil
        errorText = nil
        isLoading = false
        templates = Array(AIAssistantService.shared.config.templates.prefix(4))
        renderState()
        position(near: caret)
        orderFrontRegardless()
    }

    func hidePanel() {
        isLoading = false
        resultText = nil
        errorText = nil
        orderOut(nil)
    }

    /// Handles keys while panel is visible: 1-4 run template, Enter accepts result, Esc dismisses.
    func handleKeyEvent(_ event: NSEvent) -> Bool {
        guard isVisible else { return false }
        let kc = Int(event.keyCode)
        if kc == kVK_Escape {
            hidePanel()
            return true
        }
        if kc == kVK_Return || kc == kVK_ANSI_KeypadEnter {
            if let res = resultText, !res.isEmpty {
                hidePanel()
                onAcceptResult?(res)
                return true
            }
            return true
        }
        if !isLoading && resultText == nil, let ch = event.characters, ch.count == 1,
           let digit = Int(ch), digit >= 1 && digit <= templates.count {
            triggerTemplate(at: digit - 1)
            return true
        }
        return true
    }

    private func triggerTemplate(at idx: Int) {
        guard idx >= 0 && idx < templates.count else { return }
        let tpl = templates[idx]
        isLoading = true
        errorText = nil
        resultText = nil
        renderState(activeTemplateName: tpl.name)

        AIAssistantService.shared.runAction(template: tpl, input: sourceText) { [weak self] res in
            guard let self = self, self.isVisible else { return }
            self.isLoading = false
            switch res {
            case .success(let output):
                self.resultText = output
                self.errorText = nil
            case .failure(let err):
                self.errorText = err.localizedDescription
            }
            self.renderState(activeTemplateName: tpl.name)
        }
    }

    private func renderState(activeTemplateName: String? = nil) {
        let cfg = AIAssistantService.shared.config
        let badge = cfg.provider == .ollama ? "本地 Ollama · \(cfg.model)" : "自定义 API · \(cfg.model)"
        if isLoading {
            headerLabel.stringValue = "✨ AI 处理中（\(activeTemplateName ?? "")）· \(badge)"
            bodyLabel.stringValue = "正在生成，请稍候…"
            footerLabel.stringValue = "Esc 取消"
        } else if let err = errorText {
            headerLabel.stringValue = "⚠️ AI 调用失败 · \(badge)"
            bodyLabel.stringValue = err
            footerLabel.stringValue = "按 1-\(templates.count) 重试 · Esc 关闭"
        } else if let res = resultText {
            headerLabel.stringValue = "✅ \(activeTemplateName ?? "结果预览") · \(badge)"
            bodyLabel.stringValue = res
            footerLabel.stringValue = "Enter 替换/上屏 · Esc 取消"
        } else {
            headerLabel.stringValue = "✨ FlowIME AI 快捷增强 · \(badge)"
            let preview = sourceText.count > 48 ? String(sourceText.prefix(48)) + "…" : sourceText
            let actions = templates.enumerated().map { "[\($0.offset + 1)] \($0.element.name)" }.joined(separator: "   ")
            bodyLabel.stringValue = "待处理：「\(preview)」\n\n\(actions)"
            footerLabel.stringValue = "按数字键 1-\(templates.count) 执行 · Esc 取消"
        }
        contentView?.layoutSubtreeIfNeeded()
        let fitting = stack.fittingSize
        let size = NSSize(width: max(360, min(460, fitting.width + 8)), height: max(96, fitting.height + 4))
        setContentSize(size)
    }

    private func position(near caret: NSRect) {
        let size = frame.size
        var origin = NSPoint(x: caret.minX, y: caret.minY - size.height - 8)
        if let screen = NSScreen.screens.first(where: { $0.frame.contains(caret.origin) }) ?? NSScreen.main {
            let vis = screen.visibleFrame
            if origin.y < vis.minY + 8 {
                origin.y = caret.maxY + 8
            }
            if origin.x + size.width > vis.maxX - 8 {
                origin.x = vis.maxX - size.width - 8
            }
            if origin.x < vis.minX + 8 {
                origin.x = vis.minX + 8
            }
        }
        setFrameOrigin(origin)
    }
}
