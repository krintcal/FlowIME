import AppKit
import QuartzCore

enum FlowThemeStyle: Int, CaseIterable, Identifiable {
    case wechatGreen = 0
    case appleBlue = 1
    case minimalGraphite = 2
    case sakuraPink = 3
    case amberGold = 4

    var id: Int { rawValue }

    var title: String {
        switch self {
        case .wechatGreen: return "清雅微信绿"
        case .appleBlue: return "原生极简蓝"
        case .minimalGraphite: return "素雅石墨灰"
        case .sakuraPink: return "绯樱浅粉"
        case .amberGold: return "琥珀暖金"
        }
    }

    var accentColor: NSColor {
        switch self {
        case .wechatGreen: return NSColor(red: 0.03, green: 0.76, blue: 0.38, alpha: 1.0)
        case .appleBlue: return NSColor(red: 0.04, green: 0.48, blue: 1.0, alpha: 1.0)
        case .minimalGraphite: return NSColor(red: 0.34, green: 0.36, blue: 0.40, alpha: 1.0)
        case .sakuraPink: return NSColor(red: 0.93, green: 0.36, blue: 0.54, alpha: 1.0)
        case .amberGold: return NSColor(red: 0.90, green: 0.56, blue: 0.12, alpha: 1.0)
        }
    }
}

enum FlowLayoutMode: Int, CaseIterable, Identifiable {
    case horizontal = 0
    case vertical = 1

    var id: Int { rawValue }
    var title: String { self == .horizontal ? "横排单行（推荐）" : "竖排列表" }
}

enum FlowAppearanceMode: Int, CaseIterable, Identifiable {
    case system = 0
    case light = 1
    case dark = 2

    var id: Int { rawValue }
    var title: String {
        switch self {
        case .system: return "跟随系统"
        case .light: return "浅色瓷白"
        case .dark: return "深色磨砂"
        }
    }
}

final class AppearanceSettings {
    static let shared = AppearanceSettings()
    private let defaults = UserDefaults(suiteName: "com.flowime.shared") ?? .standard

    var theme: FlowThemeStyle {
        get { FlowThemeStyle(rawValue: defaults.integer(forKey: "FlowIME.theme")) ?? .wechatGreen }
        set {
            defaults.set(newValue.rawValue, forKey: "FlowIME.theme")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var appearanceMode: FlowAppearanceMode {
        get { FlowAppearanceMode(rawValue: defaults.integer(forKey: "FlowIME.appearanceMode")) ?? .system }
        set {
            defaults.set(newValue.rawValue, forKey: "FlowIME.appearanceMode")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var resolvedIsDark: Bool {
        switch appearanceMode {
        case .light: return false
        case .dark: return true
        case .system:
            if let style = UserDefaults.standard.string(forKey: "AppleInterfaceStyle") {
                return style.caseInsensitiveCompare("Dark") == .orderedSame
            }
            return false
        }
    }

    var useCustomAccent: Bool {
        get { defaults.bool(forKey: "FlowIME.useCustomAccent") }
        set {
            defaults.set(newValue, forKey: "FlowIME.useCustomAccent")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var customAccentRGB: (CGFloat, CGFloat, CGFloat) {
        get {
            if defaults.object(forKey: "FlowIME.customR") == nil { return (0.03, 0.76, 0.38) }
            return (
                CGFloat(defaults.double(forKey: "FlowIME.customR")),
                CGFloat(defaults.double(forKey: "FlowIME.customG")),
                CGFloat(defaults.double(forKey: "FlowIME.customB"))
            )
        }
        set {
            defaults.set(Double(newValue.0), forKey: "FlowIME.customR")
            defaults.set(Double(newValue.1), forKey: "FlowIME.customG")
            defaults.set(Double(newValue.2), forKey: "FlowIME.customB")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var effectiveAccentColor: NSColor {
        if useCustomAccent {
            let (r, g, b) = customAccentRGB
            return NSColor(red: r, green: g, blue: b, alpha: 1.0)
        }
        return theme.accentColor
    }

    var layout: FlowLayoutMode {
        get { FlowLayoutMode(rawValue: defaults.integer(forKey: "FlowIME.layout")) ?? .horizontal }
        set {
            defaults.set(newValue.rawValue, forKey: "FlowIME.layout")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var fontSize: CGFloat {
        get {
            let v = defaults.double(forKey: "FlowIME.fontSize")
            return v >= 12 && v <= 22 ? CGFloat(v) : 15.5
        }
        set {
            defaults.set(Double(newValue), forKey: "FlowIME.fontSize")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var cornerRadius: CGFloat {
        get {
            let v = defaults.double(forKey: "FlowIME.cornerRadius")
            return v >= 6 && v <= 18 ? CGFloat(v) : 11.0
        }
        set {
            defaults.set(Double(newValue), forKey: "FlowIME.cornerRadius")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var panelOpacity: CGFloat {
        get {
            let v = defaults.double(forKey: "FlowIME.panelOpacity")
            return v >= 0.72 && v <= 1.0 ? CGFloat(v) : 0.96
        }
        set {
            defaults.set(Double(newValue), forKey: "FlowIME.panelOpacity")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var showPreeditInPanel: Bool {
        get {
            if defaults.object(forKey: "FlowIME.showPreeditInPanel") == nil { return true }
            return defaults.bool(forKey: "FlowIME.showPreeditInPanel")
        }
        set {
            defaults.set(newValue, forKey: "FlowIME.showPreeditInPanel")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var syncDirectory: String {
        get {
            if let s = defaults.string(forKey: "FlowIME.syncDir"), !s.isEmpty { return s }
            return (NSHomeDirectory() as NSString).appendingPathComponent("Library/Mobile Documents/com~apple~CloudDocs/FlowIME")
        }
        set { defaults.set(newValue, forKey: "FlowIME.syncDir") }
    }
}

// Flipped backdrop view so CALayer frames (highlightLayer & hoverLayer) use exact top-down coordinates
private final class CandidateBackdropView: NSView {
    override var isFlipped: Bool { true }
}

// Transparent foreground view that ALWAYS renders text strictly ABOVE the sliding highlight CALayer
private final class CandidateForegroundView: NSView {
    var drawHandler: ((NSRect) -> Void)?

    override var isFlipped: Bool { true }
    override var isOpaque: Bool { false }

    override func hitTest(_ point: NSPoint) -> NSView? { nil }

    override func draw(_ dirtyRect: NSRect) {
        drawHandler?(dirtyRect)
    }
}

// High-FPS AppKit/CALayer Candidate View with sliding highlight capsule & expandable 5x5 grid
final class CandidateCanvasView: NSView {
    var onSelectCandidate: ((Int) -> Void)?
    var onPageDelta: ((Int32) -> Void)?
    var onToggleExpandGrid: (() -> Void)?
    var onPinCandidate: ((Int) -> Void)?
    var onBlockCandidate: ((Int) -> Void)?
    var onSaveAsSnippet: ((String, String) -> Void)?

    private var response: FlowResponse?
    private var itemRects: [NSRect] = []
    private var prevBtnRect: NSRect = .zero
    private var nextBtnRect: NSRect = .zero
    private var expandBtnRect: NSRect = .zero
    private var hoveredIndex: Int? = nil

    // Dedicated subview stack: backdropView (flipped: tint + hover + sliding highlight) -> foregroundView (crisp text)
    private let backdropView = CandidateBackdropView()
    private let foregroundView = CandidateForegroundView()

    private let tintLayer = CALayer()
    private let hoverLayer = CALayer()
    private let highlightLayer = CALayer()
    private var hasAnimatedHighlight = false

    override var isFlipped: Bool { true }

    override init(frame frameRect: NSRect) {
        super.init(frame: frameRect)
        wantsLayer = true
        layer?.masksToBounds = false

        backdropView.wantsLayer = true
        backdropView.layer?.isGeometryFlipped = true
        backdropView.layer?.masksToBounds = false
        backdropView.layer?.addSublayer(tintLayer)

        hoverLayer.cornerRadius = 7
        hoverLayer.opacity = 0
        backdropView.layer?.addSublayer(hoverLayer)

        highlightLayer.cornerRadius = 7
        highlightLayer.opacity = 0
        backdropView.layer?.addSublayer(highlightLayer)

        foregroundView.wantsLayer = true
        foregroundView.layer?.backgroundColor = NSColor.clear.cgColor
        foregroundView.drawHandler = { [weak self] dirtyRect in
            self?.drawForeground(dirtyRect)
        }

        // Strict z-order: backdropView behind, foregroundView in front
        addSubview(backdropView)
        addSubview(foregroundView)

        let area = NSTrackingArea(
            rect: .zero,
            options: [.activeAlways, .inVisibleRect, .mouseMoved, .mouseEnteredAndExited],
            owner: self,
            userInfo: nil
        )
        addTrackingArea(area)
    }

    required init?(coder: NSCoder) { fatalError() }

    private var isDark: Bool {
        AppearanceSettings.shared.resolvedIsDark
    }

    func update(with resp: FlowResponse) -> NSSize {
        self.response = resp
        let size = computeLayout(for: resp)
        let boundsRect = NSRect(origin: .zero, size: size)
        frame = boundsRect
        backdropView.frame = boundsRect
        foregroundView.frame = boundsRect

        let cr = AppearanceSettings.shared.cornerRadius
        let pillCr = max(5, cr - 4)
        let dark = isDark

        CATransaction.begin()
        CATransaction.setDisableActions(true)
        tintLayer.frame = boundsRect
        // Subtle porcelain-white (light) / deep charcoal (dark) tint prevents behind-window dark apps
        // from muddying the light-mode candidate bar into low-contrast gray
        tintLayer.backgroundColor = (dark
            ? NSColor(red: 0.12, green: 0.13, blue: 0.15, alpha: 0.78)
            : NSColor(white: 1.0, alpha: 0.80)
        ).cgColor
        highlightLayer.cornerRadius = pillCr
        hoverLayer.cornerRadius = pillCr
        CATransaction.commit()

        updateHighlightLayer(animated: hasAnimatedHighlight)
        hasAnimatedHighlight = true
        foregroundView.needsDisplay = true
        return size
    }

    func resetAnimationState() {
        hasAnimatedHighlight = false
        hoveredIndex = nil
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        highlightLayer.opacity = 0
        hoverLayer.opacity = 0
        CATransaction.commit()
    }

    private func computeLayout(for resp: FlowResponse) -> NSSize {
        let settings = AppearanceSettings.shared
        let activeFont = NSFont.systemFont(ofSize: settings.fontSize, weight: .medium)
        let numFont = NSFont.monospacedDigitSystemFont(ofSize: settings.fontSize - 2.5, weight: .medium)
        let commentFont = NSFont.systemFont(ofSize: settings.fontSize - 3.0, weight: .regular)
        let preeditFont = NSFont.systemFont(ofSize: settings.fontSize - 2.0, weight: .medium)

        let padX: CGFloat = 10
        let padY: CGFloat = 7
        let showHeader = settings.showPreeditInPanel && ((resp.preeditDisplay?.isEmpty == false) || (resp.auxHint != nil))
        let headerHeight: CGFloat = showHeader ? 27 : 0

        itemRects.removeAll()
        prevBtnRect = .zero
        nextBtnRect = .zero
        expandBtnRect = .zero

        // Mode A: 5x5 Expandable Multi-Row Candidate Grid
        if resp.expandedGrid {
            let cols = 5
            let rowHeight: CGFloat = settings.fontSize + 13
            var colW: CGFloat = 78
            for item in resp.candidates {
                let tw = item.text.size(withAttributes: [.font: activeFont]).width + 34
                colW = max(colW, min(tw, 134))
            }
            let gapX: CGFloat = 4
            let gapY: CGFloat = 3
            let startY = padY + headerHeight
            let rows = max(1, (resp.candidates.count + cols - 1) / cols)

            for idx in 0..<resp.candidates.count {
                let r = idx / cols
                let c = idx % cols
                let x = padX + CGFloat(c) * (colW + gapX)
                let y = startY + CGFloat(r) * (rowHeight + gapY)
                itemRects.append(NSRect(x: x, y: y, width: colW, height: rowHeight))
            }

            let totalW = padX * 2 + CGFloat(cols) * colW + CGFloat(cols - 1) * gapX
            let footY = startY + CGFloat(rows) * (rowHeight + gapY) + 2
            prevBtnRect = NSRect(x: totalW - padX - 60, y: footY, width: 18, height: 18)
            nextBtnRect = NSRect(x: totalW - padX - 40, y: footY, width: 18, height: 18)
            expandBtnRect = NSRect(x: totalW - padX - 20, y: footY, width: 20, height: 18)
            return NSSize(width: ceil(totalW), height: ceil(footY + 22 + padY))
        }

        // Mode B: Horizontal Single-Row (WeChat default)
        if settings.layout == .horizontal {
            var curX: CGFloat = padX
            let rowY: CGFloat = padY + headerHeight
            let rowHeight: CGFloat = settings.fontSize + 13

            let maxItemTextW: CGFloat = 220
            for (idx, item) in resp.candidates.enumerated() {
                let numSize = "\(idx + 1)".size(withAttributes: [.font: numFont])
                let rawTextW = item.text.size(withAttributes: [.font: activeFont]).width
                let clampedTextW = min(rawTextW, maxItemTextW)
                var commentW: CGFloat = 0
                if let c = item.comment, !c.isEmpty {
                    commentW = min(c.size(withAttributes: [.font: commentFont]).width, 64) + 5
                }
                let w = ceil(8 + numSize.width + 5 + clampedTextW + commentW + 10)
                itemRects.append(NSRect(x: curX, y: rowY, width: w, height: rowHeight))
                curX += w + 4
            }

            if resp.hasPrevPage || resp.hasNextPage {
                curX += 2
                prevBtnRect = NSRect(x: curX, y: rowY + (rowHeight - 20) / 2, width: 17, height: 20)
                curX += 17
                nextBtnRect = NSRect(x: curX, y: rowY + (rowHeight - 20) / 2, width: 17, height: 20)
                curX += 18
                expandBtnRect = NSRect(x: curX, y: rowY + (rowHeight - 20) / 2, width: 18, height: 20)
                curX += 18
            }

            var headerW: CGFloat = 0
            if showHeader {
                let preText = resp.preeditDisplay ?? ""
                headerW = preText.size(withAttributes: [.font: preeditFont]).width + padX * 2 + 16
                if let hint = resp.auxHint {
                    headerW += hint.size(withAttributes: [.font: commentFont]).width + 18
                }
            }

            let totalW = max(curX + padX - 4, max(headerW, 136))
            let totalH = rowY + rowHeight + padY
            return NSSize(width: ceil(totalW), height: ceil(totalH))
        }

        // Mode C: Vertical List
        var curY: CGFloat = padY + headerHeight
        let rowHeight: CGFloat = settings.fontSize + 12
        var maxW: CGFloat = 176

        if showHeader, let pre = resp.preeditDisplay {
            maxW = max(maxW, pre.size(withAttributes: [.font: preeditFont]).width + padX * 2 + 20)
        }

        for (idx, item) in resp.candidates.enumerated() {
            let numSize = "\(idx + 1)".size(withAttributes: [.font: numFont])
            let textSize = item.text.size(withAttributes: [.font: activeFont])
            var commentW: CGFloat = 0
            if let c = item.comment, !c.isEmpty {
                commentW = c.size(withAttributes: [.font: commentFont]).width + 8
            }
            let w = 10 + numSize.width + 7 + min(textSize.width, 260) + commentW + 14
            maxW = min(max(maxW, w + padX * 2), 340)
        }

        for _ in 0..<resp.candidates.count {
            itemRects.append(NSRect(x: padX, y: curY, width: maxW - padX * 2, height: rowHeight))
            curY += rowHeight + 2
        }

        if resp.hasPrevPage || resp.hasNextPage {
            let footY = curY + 2
            prevBtnRect = NSRect(x: maxW - padX - 60, y: footY, width: 18, height: 18)
            nextBtnRect = NSRect(x: maxW - padX - 40, y: footY, width: 18, height: 18)
            expandBtnRect = NSRect(x: maxW - padX - 20, y: footY, width: 18, height: 18)
            curY += 22
        }

        return NSSize(width: ceil(maxW), height: ceil(curY + padY - 2))
    }

    private func updateHighlightLayer(animated: Bool) {
        guard let resp = response, resp.highlightedIndex < itemRects.count else {
            highlightLayer.opacity = 0
            return
        }
        let targetFrame = itemRects[resp.highlightedIndex]
        highlightLayer.backgroundColor = AppearanceSettings.shared.effectiveAccentColor.cgColor

        if !animated || highlightLayer.opacity == 0 {
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            highlightLayer.frame = targetFrame
            highlightLayer.opacity = 1.0
            CATransaction.commit()
        } else {
            let animPos = CASpringAnimation(keyPath: "position")
            animPos.damping = 24; animPos.stiffness = 380; animPos.mass = 0.8; animPos.duration = 0.14
            animPos.fromValue = highlightLayer.presentation()?.position ?? highlightLayer.position
            animPos.toValue = CGPoint(x: targetFrame.midX, y: targetFrame.midY)

            let animBounds = CASpringAnimation(keyPath: "bounds")
            animBounds.damping = 24; animBounds.stiffness = 380; animBounds.mass = 0.8; animBounds.duration = 0.14
            animBounds.fromValue = highlightLayer.presentation()?.bounds ?? highlightLayer.bounds
            animBounds.toValue = CGRect(origin: .zero, size: targetFrame.size)

            CATransaction.begin()
            CATransaction.setDisableActions(true)
            highlightLayer.frame = targetFrame
            highlightLayer.opacity = 1.0
            CATransaction.commit()

            highlightLayer.add(animPos, forKey: "slidePos")
            highlightLayer.add(animBounds, forKey: "slideBounds")
        }
    }

    private func drawForeground(_ dirtyRect: NSRect) {
        guard let resp = response else { return }
        let settings = AppearanceSettings.shared
        let font = NSFont.systemFont(ofSize: settings.fontSize, weight: .regular)
        let activeFont = NSFont.systemFont(ofSize: settings.fontSize, weight: .medium)
        let numFont = NSFont.monospacedDigitSystemFont(ofSize: settings.fontSize - 2.5, weight: .medium)
        let commentFont = NSFont.systemFont(ofSize: settings.fontSize - 3.0, weight: .regular)
        let preeditFont = NSFont.systemFont(ofSize: settings.fontSize - 2.0, weight: .medium)

        let dark = isDark
        let primaryText = dark ? NSColor.white.withAlphaComponent(0.94) : NSColor.black.withAlphaComponent(0.88)
        let secondaryText = dark ? NSColor.white.withAlphaComponent(0.48) : NSColor.black.withAlphaComponent(0.44)
        let accent = settings.effectiveAccentColor

        let truncStyle = NSMutableParagraphStyle()
        truncStyle.lineBreakMode = .byTruncatingTail

        let showHeader = settings.showPreeditInPanel && ((resp.preeditDisplay?.isEmpty == false) || (resp.auxHint != nil))
        if showHeader {
            let preText = resp.preeditDisplay ?? ""
            let hintText = resp.auxHint ?? (resp.expandedGrid ? "多行选字网格 · Esc 收起" : nil)
            var hintReservedW: CGFloat = 0
            if let hint = hintText {
                let attrs: [NSAttributedString.Key: Any] = [.font: commentFont, .foregroundColor: accent]
                let hs = hint.size(withAttributes: attrs)
                hintReservedW = hs.width + 14
                let hx = preText.isEmpty ? 13 : max(13, bounds.width - hs.width - 12)
                hint.draw(at: NSPoint(x: hx, y: 8), withAttributes: attrs)
            }

            if !preText.isEmpty {
                let maxPreW = max(40, bounds.width - 26 - hintReservedW)
                let preRect = NSRect(x: 13, y: 7, width: maxPreW, height: 18)
                preText.draw(in: preRect, withAttributes: [
                    .font: preeditFont,
                    .foregroundColor: dark ? NSColor.white.withAlphaComponent(0.82) : NSColor.black.withAlphaComponent(0.72),
                    .paragraphStyle: truncStyle
                ])
            }

            let sepColor = dark ? NSColor.white.withAlphaComponent(0.10) : NSColor.black.withAlphaComponent(0.07)
            sepColor.setFill()
            NSRect(x: 10, y: 28.5, width: bounds.width - 20, height: 0.5).fill()
        }

        for (idx, item) in resp.candidates.enumerated() where idx < itemRects.count {
            let rect = itemRects[idx]
            let isSelected = (idx == resp.highlightedIndex)

            let numColor = isSelected ? NSColor.white.withAlphaComponent(0.86) : secondaryText
            let textColor = isSelected ? NSColor.white : primaryText
            let commentColor = isSelected ? NSColor.white.withAlphaComponent(0.82) : secondaryText

            let labelStr = resp.expandedGrid ? (idx < 9 ? "\(idx + 1)" : "·") : "\(idx + 1)"
            let numSize = labelStr.size(withAttributes: [.font: numFont])
            let useFont = isSelected ? activeFont : font
            let textSize = item.text.size(withAttributes: [.font: useFont])

            let xNum = rect.minX + 8
            let yNum = rect.minY + (rect.height - numSize.height) / 2 + 0.5
            labelStr.draw(at: NSPoint(x: xNum, y: yNum), withAttributes: [.font: numFont, .foregroundColor: numColor])

            var commentW: CGFloat = 0
            if !resp.expandedGrid, let comment = item.comment, !comment.isEmpty {
                commentW = min(comment.size(withAttributes: [.font: commentFont]).width, 64) + 5
            }

            let xText = xNum + numSize.width + 5
            let yText = rect.minY + (rect.height - textSize.height) / 2
            let availTextW = max(16, rect.maxX - xText - commentW - 8)
            let drawW = min(ceil(textSize.width + 1), availTextW)
            item.text.draw(
                in: NSRect(x: xText, y: yText, width: drawW, height: ceil(textSize.height + 2)),
                withAttributes: [.font: useFont, .foregroundColor: textColor, .paragraphStyle: truncStyle]
            )

            if !resp.expandedGrid, let comment = item.comment, !comment.isEmpty {
                let cSize = comment.size(withAttributes: [.font: commentFont])
                let xC = xText + drawW + 4
                let yC = rect.minY + (rect.height - cSize.height) / 2 + 0.5
                let availCW = max(12, rect.maxX - xC - 6)
                comment.draw(
                    in: NSRect(x: xC, y: yC, width: availCW, height: ceil(cSize.height + 2)),
                    withAttributes: [.font: commentFont, .foregroundColor: commentColor, .paragraphStyle: truncStyle]
                )
            }
        }

        if prevBtnRect != .zero {
            let pFont = NSFont.systemFont(ofSize: 13, weight: .semibold)
            let prevColor = resp.hasPrevPage ? primaryText : secondaryText.withAlphaComponent(0.28)
            let nextColor = resp.hasNextPage ? primaryText : secondaryText.withAlphaComponent(0.28)
            "‹".draw(at: NSPoint(x: prevBtnRect.minX + 5, y: prevBtnRect.minY + 1), withAttributes: [.font: pFont, .foregroundColor: prevColor])
            "›".draw(at: NSPoint(x: nextBtnRect.minX + 5, y: nextBtnRect.minY + 1), withAttributes: [.font: pFont, .foregroundColor: nextColor])
            if expandBtnRect != .zero {
                let glyph = resp.expandedGrid ? "⌃" : "⌄"
                glyph.draw(at: NSPoint(x: expandBtnRect.minX + 4, y: expandBtnRect.minY + 1), withAttributes: [.font: pFont, .foregroundColor: accent])
            }
        }
    }

    override func mouseMoved(with event: NSEvent) {
        let pt = convert(event.locationInWindow, from: nil)
        var found: Int? = nil
        for (i, r) in itemRects.enumerated() where r.contains(pt) { found = i; break }
        if found != hoveredIndex {
            hoveredIndex = found
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            if let idx = found, idx != response?.highlightedIndex {
                hoverLayer.frame = itemRects[idx]
                hoverLayer.backgroundColor = (isDark ? NSColor.white.withAlphaComponent(0.10) : NSColor.black.withAlphaComponent(0.06)).cgColor
                hoverLayer.opacity = 1
            } else {
                hoverLayer.opacity = 0
            }
            CATransaction.commit()
        }
    }

    override func mouseExited(with event: NSEvent) {
        hoveredIndex = nil
        hoverLayer.opacity = 0
    }

    override func mouseDown(with event: NSEvent) {
        let pt = convert(event.locationInWindow, from: nil)
        for (i, r) in itemRects.enumerated() where r.contains(pt) {
            onSelectCandidate?(i)
            return
        }
        if prevBtnRect.contains(pt) { onPageDelta?(-1) }
        else if nextBtnRect.contains(pt) { onPageDelta?(1) }
        else if expandBtnRect.contains(pt) { onToggleExpandGrid?() }
    }

    override func rightMouseDown(with event: NSEvent) {
        let pt = convert(event.locationInWindow, from: nil)
        guard let idx = itemRects.firstIndex(where: { $0.contains(pt) }),
              let resp = response, idx < resp.candidates.count else { return }
        let menu = NSMenu()
        let word = resp.candidates[idx].text
        let shortWord = word.count > 12 ? String(word.prefix(12)) + "…" : word

        let pinItem = NSMenuItem(title: "置顶候选「\(shortWord)」", action: #selector(handleContextPin(_:)), keyEquivalent: "")
        pinItem.target = self; pinItem.tag = idx
        menu.addItem(pinItem)

        let blockItem = NSMenuItem(title: "屏蔽误词「\(shortWord)」", action: #selector(handleContextBlock(_:)), keyEquivalent: "")
        blockItem.target = self; blockItem.tag = idx
        menu.addItem(blockItem)

        menu.addItem(.separator())

        let snippetItem = NSMenuItem(title: "存为快捷短语「\(shortWord)」", action: #selector(handleContextSaveSnippet(_:)), keyEquivalent: "")
        snippetItem.target = self; snippetItem.tag = idx
        menu.addItem(snippetItem)

        NSMenu.popUpContextMenu(menu, with: event, for: self)
    }

    @objc private func handleContextPin(_ sender: NSMenuItem) { onPinCandidate?(sender.tag) }
    @objc private func handleContextBlock(_ sender: NSMenuItem) { onBlockCandidate?(sender.tag) }
    @objc private func handleContextSaveSnippet(_ sender: NSMenuItem) {
        guard let resp = response, sender.tag >= 0, sender.tag < resp.candidates.count else { return }
        let word = resp.candidates[sender.tag].text
        let pre = (resp.preeditDisplay ?? "").lowercased()
        let parts = pre.split(whereSeparator: { $0 == "'" || $0 == " " || $0 == "|" })
        var code = ""
        if parts.count >= 2 {
            for p in parts {
                if let ch = p.first, ch >= "a" && ch <= "z" { code.append(ch) }
            }
        } else {
            code = String(pre.filter { $0 >= "a" && $0 <= "z" }.prefix(6))
        }
        onSaveAsSnippet?(word, code)
    }
}

final class CandidatePanel: NSPanel {
    static let shared = CandidatePanel()

    private let effectView = NSVisualEffectView()
    private let canvasView = CandidateCanvasView()
    private var sessionAnchorCaret: NSRect? = nil
    private var lastExpandedGrid: Bool = false

    var onSelectCandidate: ((Int) -> Void)? {
        get { canvasView.onSelectCandidate }
        set { canvasView.onSelectCandidate = newValue }
    }
    var onPageDelta: ((Int32) -> Void)? {
        get { canvasView.onPageDelta }
        set { canvasView.onPageDelta = newValue }
    }
    var onToggleExpandGrid: (() -> Void)? {
        get { canvasView.onToggleExpandGrid }
        set { canvasView.onToggleExpandGrid = newValue }
    }
    var onPinCandidate: ((Int) -> Void)? {
        get { canvasView.onPinCandidate }
        set { canvasView.onPinCandidate = newValue }
    }
    var onBlockCandidate: ((Int) -> Void)? {
        get { canvasView.onBlockCandidate }
        set { canvasView.onBlockCandidate = newValue }
    }
    var onSaveAsSnippet: ((String, String) -> Void)? {
        get { canvasView.onSaveAsSnippet }
        set { canvasView.onSaveAsSnippet = newValue }
    }

    private init() {
        super.init(
            contentRect: NSRect(x: 0, y: 0, width: 220, height: 48),
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )
        isFloatingPanel = true
        level = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.popUpMenuWindow)) + 2)
        collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .ignoresCycle]
        backgroundColor = .clear
        isOpaque = false
        hasShadow = true
        hidesOnDeactivate = false
        ignoresMouseEvents = false

        effectView.material = .popover
        effectView.blendingMode = .behindWindow
        effectView.state = .active
        effectView.wantsLayer = true
        effectView.layer?.cornerRadius = AppearanceSettings.shared.cornerRadius
        effectView.layer?.masksToBounds = true
        effectView.layer?.borderWidth = 0.75
        effectView.addSubview(canvasView)

        contentView = effectView
    }

    private var lastMaskCornerRadius: CGFloat = -1

    private static func makeRoundedMaskImage(cornerRadius r: CGFloat) -> NSImage {
        let edge = ceil(r * 2 + 2)
        let img = NSImage(size: NSSize(width: edge, height: edge), flipped: false) { rect in
            NSColor.black.setFill()
            NSBezierPath(roundedRect: rect, xRadius: r, yRadius: r).fill()
            return true
        }
        img.capInsets = NSEdgeInsets(top: r, left: r, bottom: r, right: r)
        img.resizingMode = .stretch
        return img
    }

    func show(response: FlowResponse, caretRect: NSRect) {
        let dark = AppearanceSettings.shared.resolvedIsDark
        let cr = AppearanceSettings.shared.cornerRadius

        effectView.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        effectView.material = dark ? .hudWindow : .popover
        effectView.layer?.cornerRadius = cr
        if abs(lastMaskCornerRadius - cr) > 0.1 {
            effectView.maskImage = Self.makeRoundedMaskImage(cornerRadius: cr)
            lastMaskCornerRadius = cr
        }
        effectView.layer?.borderColor = (dark
            ? NSColor.white.withAlphaComponent(0.16)
            : NSColor.black.withAlphaComponent(0.10)
        ).cgColor

        let size = canvasView.update(with: response)
        effectView.frame = NSRect(origin: .zero, size: size)
        let targetAlpha = AppearanceSettings.shared.panelOpacity

        if sessionAnchorCaret == nil || !isVisible {
            sessionAnchorCaret = caretRect
        }
        let anchor = sessionAnchorCaret ?? caretRect
        let targetOrigin = computeSafeOrigin(caret: anchor, panelSize: size)
        let targetFrame = NSRect(origin: targetOrigin, size: size)

        let gridToggled = (response.expandedGrid != lastExpandedGrid)
        lastExpandedGrid = response.expandedGrid

        if !isVisible {
            setFrame(targetFrame, display: true)
            invalidateShadow()
            alphaValue = 0.0
            orderFrontRegardless()
            NSAnimationContext.runAnimationGroup { ctx in
                ctx.duration = 0.08
                ctx.timingFunction = CAMediaTimingFunction(name: .easeOut)
                self.animator().alphaValue = targetAlpha
            }
        } else {
            NSAnimationContext.runAnimationGroup { ctx in
                ctx.duration = gridToggled ? 0.13 : 0.065
                ctx.timingFunction = CAMediaTimingFunction(name: gridToggled ? .easeInEaseOut : .easeOut)
                self.animator().alphaValue = targetAlpha
                self.animator().setFrame(targetFrame, display: true)
            }
            invalidateShadow()
        }
    }

    func hidePanel() {
        sessionAnchorCaret = nil
        canvasView.resetAnimationState()
        if isVisible { orderOut(nil) }
    }

    private func computeSafeOrigin(caret: NSRect, panelSize: NSSize) -> NSPoint {
        let screen = NSScreen.screens.first(where: { $0.frame.contains(caret.origin) }) ?? NSScreen.main ?? NSScreen.screens.first
        let visible = screen?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1440, height: 900)
        let gap: CGFloat = 6

        var x = caret.minX
        var y = caret.minY - panelSize.height - gap
        if y < visible.minY + 6 { y = caret.maxY + gap }
        if x + panelSize.width > visible.maxX - 8 { x = visible.maxX - panelSize.width - 8 }
        if x < visible.minX + 8 { x = visible.minX + 8 }
        if y + panelSize.height > visible.maxY - 8 { y = visible.maxY - panelSize.height - 8 }
        return NSPoint(x: round(x), y: round(y))
    }
}
