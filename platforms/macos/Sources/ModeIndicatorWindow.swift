import AppKit

final class ModeIndicatorWindow: NSPanel {
    static let shared = ModeIndicatorWindow()

    private let effectView = NSVisualEffectView()
    private let label = NSTextField(labelWithString: "中")
    private var dismissWorkItem: DispatchWorkItem?

    private init() {
        super.init(
            contentRect: NSRect(x: 0, y: 0, width: 42, height: 28),
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )
        isFloatingPanel = true
        level = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.popUpMenuWindow)) + 3)
        collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .ignoresCycle]
        backgroundColor = .clear
        isOpaque = false
        hasShadow = true
        ignoresMouseEvents = true

        effectView.material = .popover
        effectView.blendingMode = .behindWindow
        effectView.state = .active
        effectView.wantsLayer = true
        effectView.layer?.cornerRadius = 8
        effectView.layer?.masksToBounds = true
        effectView.frame = NSRect(x: 0, y: 0, width: 42, height: 28)

        label.alignment = .center
        label.font = NSFont.systemFont(ofSize: 13, weight: .semibold)
        label.frame = NSRect(x: 0, y: 5, width: 42, height: 18)
        effectView.addSubview(label)

        contentView = effectView
    }

    func flash(badge: String, near caret: NSRect) {
        dismissWorkItem?.cancel()

        let isChinese = (badge == "中")
        label.stringValue = badge
        label.textColor = isChinese ? AppearanceSettings.shared.effectiveAccentColor : NSColor.secondaryLabelColor

        let width: CGFloat = isChinese ? 36 : 44
        let size = NSSize(width: width, height: 28)
        effectView.frame = NSRect(origin: .zero, size: size)
        label.frame = NSRect(x: 0, y: 5, width: width, height: 18)

        let origin = NSPoint(x: round(caret.minX), y: round(caret.minY - size.height - 8))
        setFrame(NSRect(origin: origin, size: size), display: true)
        alphaValue = 0.0
        orderFrontRegardless()

        NSAnimationContext.runAnimationGroup { ctx in
            ctx.duration = 0.1
            self.animator().alphaValue = 1.0
        }

        let work = DispatchWorkItem { [weak self] in
            guard let self = self else { return }
            NSAnimationContext.runAnimationGroup({ ctx in
                ctx.duration = 0.18
                self.animator().alphaValue = 0.0
            }, completionHandler: {
                self.orderOut(nil)
            })
        }
        dismissWorkItem = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.65, execute: work)
    }
}
