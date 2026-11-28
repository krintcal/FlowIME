import AppKit

final class ModeIndicatorWindow: NSPanel {
    static let shared = ModeIndicatorWindow()

    private let effectView = NSVisualEffectView()
    private let tintView = NSView()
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
        effectView.layer?.cornerRadius = 9
        effectView.layer?.cornerCurve = .continuous
        effectView.layer?.masksToBounds = true
        effectView.layer?.borderWidth = 0.5
        effectView.frame = NSRect(x: 0, y: 0, width: 42, height: 26)

        tintView.wantsLayer = true
        tintView.frame = effectView.bounds
        effectView.addSubview(tintView)

        label.alignment = .center
        label.font = NSFont.systemFont(ofSize: 12.5, weight: .medium)
        label.frame = NSRect(x: 0, y: 4, width: 42, height: 18)
        effectView.addSubview(label)

        contentView = effectView
    }

    func flash(badge: String, near caret: NSRect) {
        dismissWorkItem?.cancel()

        let dark = AppearanceSettings.shared.resolvedIsDark
        effectView.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        effectView.material = dark ? .hudWindow : .popover
        effectView.layer?.borderColor = (dark ? NSColor.white.withAlphaComponent(0.14) : NSColor.black.withAlphaComponent(0.08)).cgColor
        tintView.layer?.backgroundColor = (dark
            ? NSColor(red: 0.11, green: 0.12, blue: 0.14, alpha: 0.54)
            : NSColor(white: 1.0, alpha: 0.62)
        ).cgColor

        let isChinese = (badge == "中")
        label.stringValue = badge
        label.textColor = (isChinese || badge.hasPrefix("短语"))
            ? AppearanceSettings.shared.effectiveAccentColor
            : (dark ? NSColor.white.withAlphaComponent(0.86) : NSColor.black.withAlphaComponent(0.76))

        let measuredW = badge.size(withAttributes: [.font: label.font ?? NSFont.systemFont(ofSize: 12.5, weight: .medium)]).width
        let width: CGFloat = max(isChinese ? 34 : 42, ceil(measuredW + 18))
        let size = NSSize(width: width, height: 26)
        effectView.frame = NSRect(origin: .zero, size: size)
        tintView.frame = NSRect(origin: .zero, size: size)
        label.frame = NSRect(x: 0, y: 4, width: width, height: 18)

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
