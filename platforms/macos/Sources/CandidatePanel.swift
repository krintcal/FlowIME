import AppKit
import QuartzCore

enum FlowThemeStyle: Int, CaseIterable, Identifiable {
    case wechatGreen = 0
    case appleBlue = 1
    case minimalGraphite = 2
    case sakuraPink = 3
    case amberGold = 4
    case claudeCoral = 5

    var id: Int { rawValue }

    var title: String {
        switch self {
        case .wechatGreen: return "清雅微信绿"
        case .appleBlue: return "原生极简蓝"
        case .minimalGraphite: return "素雅石墨灰"
        case .sakuraPink: return "绯樱浅粉"
        case .amberGold: return "琥珀暖金"
        case .claudeCoral: return "陶土珊瑚橙"
        }
    }

    var accentColor: NSColor {
        switch self {
        case .wechatGreen: return NSColor(red: 0.03, green: 0.76, blue: 0.38, alpha: 1.0)
        case .appleBlue: return NSColor(red: 0.04, green: 0.48, blue: 1.0, alpha: 1.0)
        case .minimalGraphite: return NSColor(red: 0.34, green: 0.36, blue: 0.40, alpha: 1.0)
        case .sakuraPink: return NSColor(red: 0.93, green: 0.36, blue: 0.54, alpha: 1.0)
        case .amberGold: return NSColor(red: 0.90, green: 0.56, blue: 0.12, alpha: 1.0)
        case .claudeCoral: return NSColor(red: 0.800, green: 0.471, blue: 0.361, alpha: 1.0) // #cc785c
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

enum FlowVisualStyle: Int, CaseIterable, Identifiable {
    case macOSNative = 0
    case wechatFresh = 1
    case minimalFlat = 2
    case warmPaper = 3
    case compactGeek = 4
    case claudeEditorial = 5

    var id: Int { rawValue }
    var title: String {
        switch self {
        case .macOSNative: return "原生毛玻璃"
        case .wechatFresh: return "灵动全胶囊"
        case .minimalFlat: return "机械键帽"
        case .warmPaper: return "纸感书卷"
        case .compactGeek: return "紧凑极客"
        case .claudeEditorial: return "Claude 暖纸"
        }
    }

    var subtitle: String {
        switch self {
        case .macOSNative: return "通透毛玻璃 · 实心胶囊"
        case .wechatFresh: return "单行超级药丸 · 拼音内联"
        case .minimalFlat: return "独立 3D 键帽 · 立体触感"
        case .warmPaper: return "宣纸暖底 · 宋体书卷风"
        case .compactGeek: return "高密度单行 · 利落小圆角"
        case .claudeEditorial: return "象牙暖底 · 陶土珊瑚 · 衬线"
        }
    }
}

enum FlowNumberStyle: Int, CaseIterable, Identifiable {
    case plain = 0
    case dot = 1
    case circled = 2
    case hidden = 3

    var id: Int { rawValue }
    var title: String {
        switch self {
        case .plain: return "1 2 3"
        case .dot: return "1. 2. 3."
        case .circled: return "① ② ③"
        case .hidden: return "隐藏"
        }
    }

    func format(_ index: Int) -> String {
        switch self {
        case .plain: return "\(index + 1)"
        case .dot: return "\(index + 1)."
        case .circled:
            let syms = ["①","②","③","④","⑤","⑥","⑦","⑧","⑨"]
            return index < syms.count ? syms[index] : "·"
        case .hidden: return ""
        }
    }
}

struct FlowSkinPayload: Codable {
    var version: Int = 1
    var visualStyle: Int
    var theme: Int
    var useCustomAccent: Bool
    var customR: Double
    var customG: Double
    var customB: Double
    var appearanceMode: Int
    var layout: Int
    var numberStyle: Int
    var fontSize: Double
    var cornerRadius: Double
    var panelOpacity: Double
    var showPreeditInPanel: Bool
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

    private var cachedSystemIsDark: Bool = {
        if let style = UserDefaults.standard.string(forKey: "AppleInterfaceStyle") {
            return style.caseInsensitiveCompare("Dark") == .orderedSame
        }
        return false
    }()

    private var cachedNativeMacSwitching: Bool = true

    private init() {
        cachedNativeMacSwitching = (defaults.object(forKey: "FlowIME.nativeMacSwitching") as? Bool) ?? true
        DistributedNotificationCenter.default().addObserver(
            forName: Notification.Name("AppleInterfaceThemeChangedNotification"),
            object: nil,
            queue: .main
        ) { [weak self] _ in
            if let style = UserDefaults.standard.string(forKey: "AppleInterfaceStyle") {
                self?.cachedSystemIsDark = (style.caseInsensitiveCompare("Dark") == .orderedSame)
            } else {
                self?.cachedSystemIsDark = false
            }
        }
        DistributedNotificationCenter.default().addObserver(
            forName: FlowNotifications.settingsDidChange,
            object: nil,
            queue: .main
        ) { [weak self] _ in
            guard let self = self else { return }
            self.cachedNativeMacSwitching = (self.defaults.object(forKey: "FlowIME.nativeMacSwitching") as? Bool) ?? true
        }
    }

    var resolvedIsDark: Bool {
        switch appearanceMode {
        case .light: return false
        case .dark: return true
        case .system: return cachedSystemIsDark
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

    var nativeMacSwitching: Bool {
        get { cachedNativeMacSwitching }
        set {
            cachedNativeMacSwitching = newValue
            defaults.set(newValue, forKey: "FlowIME.nativeMacSwitching")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var visualStyle: FlowVisualStyle {
        get { FlowVisualStyle(rawValue: defaults.integer(forKey: "FlowIME.visualStyle")) ?? .macOSNative }
        set {
            defaults.set(newValue.rawValue, forKey: "FlowIME.visualStyle")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    var numberStyle: FlowNumberStyle {
        get { FlowNumberStyle(rawValue: defaults.integer(forKey: "FlowIME.numberStyle")) ?? .plain }
        set {
            defaults.set(newValue.rawValue, forKey: "FlowIME.numberStyle")
            FlowNotifications.broadcastSettingsChanged()
        }
    }

    func exportSkinJSON() -> String {
        let (r, g, b) = customAccentRGB
        let payload = FlowSkinPayload(
            visualStyle: visualStyle.rawValue,
            theme: theme.rawValue,
            useCustomAccent: useCustomAccent,
            customR: Double(r), customG: Double(g), customB: Double(b),
            appearanceMode: appearanceMode.rawValue,
            layout: layout.rawValue,
            numberStyle: numberStyle.rawValue,
            fontSize: Double(fontSize),
            cornerRadius: Double(cornerRadius),
            panelOpacity: Double(panelOpacity),
            showPreeditInPanel: showPreeditInPanel
        )
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let data = try? enc.encode(payload), let str = String(data: data, encoding: .utf8) {
            return str
        }
        return "{}"
    }

    func importSkinJSON(_ json: String) -> Bool {
        guard let data = json.data(using: .utf8),
              let p = try? JSONDecoder().decode(FlowSkinPayload.self, from: data) else { return false }
        visualStyle = FlowVisualStyle(rawValue: p.visualStyle) ?? .macOSNative
        theme = FlowThemeStyle(rawValue: p.theme) ?? .wechatGreen
        useCustomAccent = p.useCustomAccent
        customAccentRGB = (CGFloat(p.customR), CGFloat(p.customG), CGFloat(p.customB))
        appearanceMode = FlowAppearanceMode(rawValue: p.appearanceMode) ?? .system
        layout = FlowLayoutMode(rawValue: p.layout) ?? .horizontal
        numberStyle = FlowNumberStyle(rawValue: p.numberStyle) ?? .plain
        fontSize = CGFloat(min(22, max(12, p.fontSize)))
        cornerRadius = CGFloat(min(18, max(6, p.cornerRadius)))
        panelOpacity = CGFloat(min(1.0, max(0.72, p.panelOpacity)))
        showPreeditInPanel = p.showPreeditInPanel
        return true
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
    private var inlinePreeditRect: NSRect = .zero
    private var controlDividerX: CGFloat? = nil
    private var hoveredIndex: Int? = nil
    private var hoveredControl: Int = 0 // 0=none, 1=prev, 2=next, 3=expand

    // Dedicated subview stack: backdropView (flipped: tint + rim + hover + sliding highlight) -> foregroundView (crisp text)
    private let backdropView = CandidateBackdropView()
    private let foregroundView = CandidateForegroundView()

    private let tintLayer = CALayer()
    private let rimLayer = CALayer()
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
        backdropView.layer?.addSublayer(rimLayer)

        hoverLayer.cornerRadius = 7
        hoverLayer.cornerCurve = .continuous
        hoverLayer.opacity = 0
        backdropView.layer?.addSublayer(hoverLayer)

        highlightLayer.cornerRadius = 7
        highlightLayer.cornerCurve = .continuous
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

        let settings = AppearanceSettings.shared
        let style = settings.visualStyle
        let isFloatingPill = (style == .wechatFresh && settings.layout == .horizontal && !resp.expandedGrid)
        let cr: CGFloat = {
            if isFloatingPill { return size.height / 2.0 }
            switch style {
            case .compactGeek: return 6
            case .minimalFlat: return 10
            case .wechatFresh: return max(settings.cornerRadius, 14)
            default: return settings.cornerRadius
            }
        }()
        let pillCr: CGFloat = {
            if isFloatingPill { return (settings.fontSize + 14) / 2.0 }
            switch style {
            case .compactGeek: return 4
            case .minimalFlat: return 6
            default: return max(6, cr - 4)
            }
        }()
        let dark = isDark

        CATransaction.begin()
        CATransaction.setDisableActions(true)
        tintLayer.frame = boundsRect
        switch style {
        case .macOSNative:
            tintLayer.backgroundColor = (dark
                ? NSColor(red: 0.11, green: 0.12, blue: 0.14, alpha: 0.48)
                : NSColor(white: 1.0, alpha: 0.44)
            ).cgColor
            rimLayer.isHidden = false
            rimLayer.frame = NSRect(x: cr * 0.5, y: 0.5, width: max(0, boundsRect.width - cr), height: 0.5)
            rimLayer.backgroundColor = (dark ? NSColor.white.withAlphaComponent(0.18) : NSColor.white.withAlphaComponent(0.78)).cgColor
        case .wechatFresh:
            // Floating Pill (Dynamic Island-inspired sleek capsule)
            tintLayer.backgroundColor = (dark
                ? NSColor(red: 0.10, green: 0.11, blue: 0.13, alpha: 0.88)
                : NSColor(white: 1.0, alpha: 0.92)
            ).cgColor
            rimLayer.isHidden = false
            rimLayer.frame = NSRect(x: cr * 0.7, y: 0.5, width: max(0, boundsRect.width - cr * 1.4), height: 0.5)
            rimLayer.backgroundColor = (dark ? NSColor.white.withAlphaComponent(0.16) : NSColor.white.withAlphaComponent(0.85)).cgColor
        case .minimalFlat:
            // Mechanical Keycap tray base (recessed matte tray)
            tintLayer.backgroundColor = (dark
                ? NSColor(red: 0.10, green: 0.105, blue: 0.12, alpha: 0.98)
                : NSColor(red: 0.90, green: 0.91, blue: 0.93, alpha: 0.98)
            ).cgColor
            rimLayer.isHidden = true
        case .warmPaper:
            // Warm Xuan Paper + Editorial Serif
            tintLayer.backgroundColor = (dark
                ? NSColor(red: 0.135, green: 0.115, blue: 0.092, alpha: 0.98)
                : NSColor(red: 0.969, green: 0.945, blue: 0.890, alpha: 0.99)
            ).cgColor
            rimLayer.isHidden = true
        case .claudeEditorial:
            // Claude Editorial tokens: #faf9f5 warm ivory canvas / #181715 warm charcoal dark
            tintLayer.backgroundColor = (dark
                ? NSColor(red: 0.094, green: 0.090, blue: 0.082, alpha: 0.98)
                : NSColor(red: 0.980, green: 0.976, blue: 0.961, alpha: 0.99)
            ).cgColor
            rimLayer.isHidden = true
        case .compactGeek:
            tintLayer.backgroundColor = (dark
                ? NSColor(red: 0.09, green: 0.10, blue: 0.12, alpha: 0.94)
                : NSColor(red: 0.965, green: 0.972, blue: 0.982, alpha: 0.95)
            ).cgColor
            rimLayer.isHidden = true
        }
        highlightLayer.cornerRadius = pillCr
        hoverLayer.cornerRadius = max(3, pillCr)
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

    private struct CachedFontSet {
        let fontSize: CGFloat
        let isSerif: Bool
        let font: NSFont
        let activeFont: NSFont
        let numFont: NSFont
        let commentFont: NSFont
        let preeditFont: NSFont
    }
    private var cachedFonts: CachedFontSet?

    private func fontSet(fontSize: CGFloat, isSerif: Bool) -> CachedFontSet {
        if let c = cachedFonts, c.fontSize == fontSize, c.isSerif == isSerif {
            return c
        }
        let font: NSFont = isSerif
            ? (NSFont(name: "Songti SC", size: fontSize + 0.5) ?? NSFont.systemFont(ofSize: fontSize, weight: .regular))
            : NSFont.systemFont(ofSize: fontSize, weight: .regular)
        let activeFont: NSFont = isSerif
            ? (NSFont(name: "Songti SC", size: fontSize + 0.5) ?? NSFont.systemFont(ofSize: fontSize, weight: .medium))
            : NSFont.systemFont(ofSize: fontSize, weight: .medium)
        let set = CachedFontSet(
            fontSize: fontSize,
            isSerif: isSerif,
            font: font,
            activeFont: activeFont,
            numFont: NSFont.monospacedDigitSystemFont(ofSize: fontSize - 3.0, weight: .regular),
            commentFont: NSFont.systemFont(ofSize: fontSize - 3.2, weight: .regular),
            preeditFont: NSFont.systemFont(ofSize: fontSize - 2.2, weight: .medium)
        )
        cachedFonts = set
        return set
    }

    private func computeLayout(for resp: FlowResponse) -> NSSize {
        let settings = AppearanceSettings.shared
        let style = settings.visualStyle
        let isFloatingPill = (style == .wechatFresh && settings.layout == .horizontal && !resp.expandedGrid)
        let isSerif = (style == .warmPaper || style == .claudeEditorial)
        let fonts = fontSet(fontSize: settings.fontSize, isSerif: isSerif)
        let activeFont = fonts.activeFont
        let numFont = fonts.numFont
        let commentFont = fonts.commentFont
        let preeditFont = fonts.preeditFont

        let padX: CGFloat = (style == .compactGeek) ? 7 : (isFloatingPill ? 12 : 10)
        let padY: CGFloat = (style == .compactGeek) ? 5 : (isFloatingPill ? 6 : 8)
        let showHeader = !isFloatingPill && settings.showPreeditInPanel && ((resp.preeditDisplay?.isEmpty == false) || (resp.auxHint != nil))
        let headerHeight: CGFloat = showHeader ? ((style == .compactGeek) ? 25 : 30) : 0

        itemRects.removeAll()
        prevBtnRect = .zero
        nextBtnRect = .zero
        expandBtnRect = .zero
        inlinePreeditRect = .zero
        controlDividerX = nil

        // Mode A: 5x5 Expandable Multi-Row Candidate Grid
        if resp.expandedGrid {
            let cols = 5
            let rowHeight: CGFloat = settings.fontSize + 15
            var colW: CGFloat = 82
            for item in resp.candidates {
                let tw = item.text.size(withAttributes: [.font: activeFont]).width + 38
                colW = max(colW, min(tw, 138))
            }
            let gapX: CGFloat = 5
            let gapY: CGFloat = 4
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
            let footY = startY + CGFloat(rows) * (rowHeight + gapY) + 4
            prevBtnRect = NSRect(x: totalW - padX - 64, y: footY, width: 20, height: 20)
            nextBtnRect = NSRect(x: totalW - padX - 42, y: footY, width: 20, height: 20)
            expandBtnRect = NSRect(x: totalW - padX - 20, y: footY, width: 20, height: 20)
            return NSSize(width: ceil(totalW), height: ceil(footY + 24 + padY))
        }

        // Mode B: Horizontal Single-Row
        if settings.layout == .horizontal {
            var curX: CGFloat = padX
            let rowY: CGFloat = padY + headerHeight
            let compact = (style == .compactGeek)
            let isKeycap = (style == .minimalFlat)
            let rowHeight: CGFloat = compact ? (settings.fontSize + 10) : (settings.fontSize + 14)

            // Floating Pill: inline preedit badge on the left of the single-row super-capsule
            if isFloatingPill, settings.showPreeditInPanel, let pre = resp.preeditDisplay, !pre.isEmpty {
                let preW = min(pre.size(withAttributes: [.font: preeditFont]).width + 18, 160)
                inlinePreeditRect = NSRect(x: curX, y: rowY + 2, width: ceil(preW), height: rowHeight - 4)
                curX += ceil(preW) + 8
            }

            let maxItemTextW: CGFloat = 220
            let hideNum = (settings.numberStyle == .hidden)
            for (idx, item) in resp.candidates.enumerated() {
                let numLabel = settings.numberStyle.format(idx)
                let numW = hideNum ? 0 : (numLabel.size(withAttributes: [.font: numFont]).width + (compact ? 4 : 6))
                let rawTextW = item.text.size(withAttributes: [.font: activeFont]).width
                let clampedTextW = min(rawTextW, maxItemTextW)
                var commentW: CGFloat = 0
                if let c = item.comment, !c.isEmpty {
                    commentW = min(c.size(withAttributes: [.font: commentFont]).width, 64) + 6
                }
                let sidePad: CGFloat = compact ? 7 : (isFloatingPill ? 11 : 9.5)
                let w = ceil(sidePad + numW + clampedTextW + commentW + sidePad)
                itemRects.append(NSRect(x: curX, y: rowY, width: w, height: rowHeight))
                curX += w + (compact ? 3 : (isKeycap ? 6 : 5))
            }

            if resp.hasPrevPage || resp.hasNextPage {
                curX += 1
                controlDividerX = curX
                curX += 6
                let btnY = rowY + (rowHeight - 20) / 2
                prevBtnRect = NSRect(x: curX, y: btnY, width: 19, height: 20)
                curX += 19
                nextBtnRect = NSRect(x: curX, y: btnY, width: 19, height: 20)
                curX += 20
                expandBtnRect = NSRect(x: curX, y: btnY, width: 20, height: 20)
                curX += 20
            }

            var headerW: CGFloat = 0
            if showHeader {
                let preText = resp.preeditDisplay ?? ""
                headerW = preText.size(withAttributes: [.font: preeditFont]).width + padX * 2 + 18
                if let hint = resp.auxHint {
                    headerW += hint.size(withAttributes: [.font: commentFont]).width + 20
                }
            }

            let totalW = max(curX + padX - 4, max(headerW, 144))
            let totalH = rowY + rowHeight + padY
            return NSSize(width: ceil(totalW), height: ceil(totalH))
        }

        // Mode C: Vertical List
        var curY: CGFloat = padY + headerHeight
        let rowHeight: CGFloat = settings.fontSize + 14
        var maxW: CGFloat = 186

        if showHeader, let pre = resp.preeditDisplay {
            maxW = max(maxW, pre.size(withAttributes: [.font: preeditFont]).width + padX * 2 + 24)
        }

        for (idx, item) in resp.candidates.enumerated() {
            let numSize = "\(idx + 1)".size(withAttributes: [.font: numFont])
            let textSize = item.text.size(withAttributes: [.font: activeFont])
            var commentW: CGFloat = 0
            if let c = item.comment, !c.isEmpty {
                commentW = c.size(withAttributes: [.font: commentFont]).width + 8
            }
            let w = 10 + numSize.width + 8 + min(textSize.width, 260) + commentW + 16
            maxW = min(max(maxW, w + padX * 2), 340)
        }

        for _ in 0..<resp.candidates.count {
            itemRects.append(NSRect(x: padX, y: curY, width: maxW - padX * 2, height: rowHeight))
            curY += rowHeight + 3
        }

        if resp.hasPrevPage || resp.hasNextPage {
            let footY = curY + 3
            prevBtnRect = NSRect(x: maxW - padX - 64, y: footY, width: 20, height: 20)
            nextBtnRect = NSRect(x: maxW - padX - 42, y: footY, width: 20, height: 20)
            expandBtnRect = NSRect(x: maxW - padX - 20, y: footY, width: 20, height: 20)
            curY += 24
        }

        return NSSize(width: ceil(maxW), height: ceil(curY + padY - 2))
    }

    private func updateHighlightLayer(animated: Bool) {
        guard let resp = response, resp.highlightedIndex < itemRects.count else {
            highlightLayer.opacity = 0
            return
        }
        let targetFrame = itemRects[resp.highlightedIndex]
        let settings = AppearanceSettings.shared
        let accent = settings.effectiveAccentColor

        // Every visual style respects the user's chosen accent color 100%
        highlightLayer.borderWidth = 0
        highlightLayer.borderColor = nil
        highlightLayer.backgroundColor = accent.cgColor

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

    private func drawSymbol(_ name: String, in rect: NSRect, color: NSColor, pointSize: CGFloat = 10.5) {
        let cfg = NSImage.SymbolConfiguration(pointSize: pointSize, weight: .semibold)
        guard let base = NSImage(systemSymbolName: name, accessibilityDescription: nil)?.withSymbolConfiguration(cfg) else { return }
        let tinted = NSImage(size: base.size, flipped: false) { r in
            color.setFill()
            r.fill()
            base.draw(in: r, from: .zero, operation: .destinationIn, fraction: 1.0)
            return true
        }
        let sz = tinted.size
        let dest = NSRect(
            x: round(rect.midX - sz.width / 2),
            y: round(rect.midY - sz.height / 2),
            width: sz.width,
            height: sz.height
        )
        tinted.draw(in: dest)
    }

    private func drawForeground(_ dirtyRect: NSRect) {
        guard let resp = response else { return }
        let settings = AppearanceSettings.shared
        let style = settings.visualStyle
        let isFloatingPill = (style == .wechatFresh && settings.layout == .horizontal && !resp.expandedGrid)
        let isKeycap = (style == .minimalFlat)
        let isSerif = (style == .warmPaper || style == .claudeEditorial)
        let fonts = fontSet(fontSize: settings.fontSize, isSerif: isSerif)
        let font = fonts.font
        let activeFont = fonts.activeFont
        let numFont = fonts.numFont
        let commentFont = fonts.commentFont
        let preeditFont = fonts.preeditFont

        let dark = isDark
        let primaryText: NSColor = {
            if style == .claudeEditorial {
                return dark
                    ? NSColor(red: 0.980, green: 0.976, blue: 0.961, alpha: 0.96) // #faf9f5
                    : NSColor(red: 0.078, green: 0.078, blue: 0.075, alpha: 1.0)  // #141413
            }
            return isSerif
                ? (dark ? NSColor(red: 0.94, green: 0.89, blue: 0.81, alpha: 1.0) : NSColor(red: 0.23, green: 0.18, blue: 0.13, alpha: 1.0))
                : (dark ? NSColor.white.withAlphaComponent(0.94) : NSColor.black.withAlphaComponent(0.88))
        }()
        let secondaryText: NSColor = {
            if style == .claudeEditorial {
                return dark
                    ? NSColor(red: 0.627, green: 0.616, blue: 0.588, alpha: 1.0)  // #a09d96
                    : NSColor(red: 0.424, green: 0.416, blue: 0.392, alpha: 1.0)  // #6c6a64
            }
            return isSerif
                ? (dark ? NSColor(red: 0.72, green: 0.65, blue: 0.56, alpha: 0.78) : NSColor(red: 0.45, green: 0.37, blue: 0.28, alpha: 0.65))
                : (dark ? NSColor.white.withAlphaComponent(0.46) : NSColor.black.withAlphaComponent(0.42))
        }()
        let accent = settings.effectiveAccentColor

        let truncStyle = NSMutableParagraphStyle()
        truncStyle.lineBreakMode = .byTruncatingTail

        // Floating Pill inline preedit badge on the left
        if isFloatingPill && inlinePreeditRect != .zero, let preText = resp.preeditDisplay, !preText.isEmpty {
            let badgeBg = accent.withAlphaComponent(dark ? 0.22 : 0.12)
            badgeBg.setFill()
            let badgePath = NSBezierPath(roundedRect: inlinePreeditRect, xRadius: inlinePreeditRect.height / 2, yRadius: inlinePreeditRect.height / 2)
            badgePath.fill()
            let preSize = preText.size(withAttributes: [.font: preeditFont])
            let py = inlinePreeditRect.minY + (inlinePreeditRect.height - preSize.height) / 2
            let textRect = NSRect(x: inlinePreeditRect.minX + 9, y: py, width: max(12, inlinePreeditRect.width - 18), height: ceil(preSize.height + 2))
            preText.draw(in: textRect, withAttributes: [
                .font: preeditFont,
                .foregroundColor: accent,
                .paragraphStyle: truncStyle
            ])
        }

        let showHeader = !isFloatingPill && settings.showPreeditInPanel && ((resp.preeditDisplay?.isEmpty == false) || (resp.auxHint != nil))
        if showHeader {
            let preText = resp.preeditDisplay ?? ""
            let hintText = resp.auxHint ?? (resp.expandedGrid ? "选字网格 · Esc 收起" : nil)
            var hintReservedW: CGFloat = 0
            if let hint = hintText {
                let attrs: [NSAttributedString.Key: Any] = [.font: commentFont, .foregroundColor: accent]
                let hs = hint.size(withAttributes: attrs)
                hintReservedW = hs.width + 16
                let hx = preText.isEmpty ? 14 : max(14, bounds.width - hs.width - 13)
                hint.draw(at: NSPoint(x: hx, y: 9.5), withAttributes: attrs)
            }

            if !preText.isEmpty {
                let maxPreW = max(40, bounds.width - 28 - hintReservedW)
                let preRect = NSRect(x: 14, y: 8.5, width: maxPreW, height: 19)
                preText.draw(in: preRect, withAttributes: [
                    .font: preeditFont,
                    .foregroundColor: dark ? NSColor.white.withAlphaComponent(0.80) : NSColor.black.withAlphaComponent(0.70),
                    .paragraphStyle: truncStyle
                ])
            }

            let sepColor = dark ? NSColor.white.withAlphaComponent(0.09) : NSColor.black.withAlphaComponent(0.065)
            sepColor.setFill()
            NSRect(x: 12, y: 31.5, width: bounds.width - 24, height: 0.5).fill()
        }

        for (idx, item) in resp.candidates.enumerated() where idx < itemRects.count {
            let rect = itemRects[idx]
            let isSelected = (idx == resp.highlightedIndex)

            // Mechanical Keycap: draw 3D tactile keycap body & bottom thickness lip for unselected keys
            if isKeycap && !isSelected {
                let lipColor = dark ? NSColor(white: 0.04, alpha: 0.85) : NSColor(red: 0.74, green: 0.76, blue: 0.80, alpha: 1.0)
                let faceColor = dark ? NSColor(red: 0.18, green: 0.19, blue: 0.22, alpha: 1.0) : NSColor(white: 0.995, alpha: 1.0)
                let rimCol = dark ? NSColor.white.withAlphaComponent(0.10) : NSColor.black.withAlphaComponent(0.08)

                let lipRect = NSRect(x: rect.minX, y: rect.minY + 1.5, width: rect.width, height: rect.height)
                lipColor.setFill()
                NSBezierPath(roundedRect: lipRect, xRadius: 6, yRadius: 6).fill()

                let faceRect = NSRect(x: rect.minX, y: rect.minY - 0.5, width: rect.width, height: rect.height - 1.5)
                faceColor.setFill()
                let facePath = NSBezierPath(roundedRect: faceRect, xRadius: 6, yRadius: 6)
                facePath.fill()
                rimCol.setStroke()
                facePath.lineWidth = 0.7
                facePath.stroke()
            }

            let numColor: NSColor = isSelected ? NSColor.white.withAlphaComponent(0.85) : secondaryText
            let textColor: NSColor = isSelected ? NSColor.white : primaryText
            let commentColor: NSColor = isSelected ? NSColor.white.withAlphaComponent(0.80) : secondaryText

            let compactPad: CGFloat = (settings.visualStyle == .compactGeek) ? 6.5 : 9.0
            let labelStr = resp.expandedGrid ? (idx < 9 ? settings.numberStyle.format(idx) : "·") : settings.numberStyle.format(idx)
            let numSize = labelStr.isEmpty ? .zero : labelStr.size(withAttributes: [.font: numFont])
            let useFont = isSelected ? activeFont : font
            let textSize = item.text.size(withAttributes: [.font: useFont])

            let xNum = rect.minX + compactPad
            if !labelStr.isEmpty {
                let yNum = rect.minY + (rect.height - numSize.height) / 2 + 0.5
                labelStr.draw(at: NSPoint(x: xNum, y: yNum), withAttributes: [.font: numFont, .foregroundColor: numColor])
            }

            var commentW: CGFloat = 0
            if !resp.expandedGrid, let comment = item.comment, !comment.isEmpty {
                commentW = min(comment.size(withAttributes: [.font: commentFont]).width, 64) + 6
            }

            let numGap: CGFloat = labelStr.isEmpty ? 0 : (settings.visualStyle == .compactGeek ? 4 : 6)
            let xText = xNum + numSize.width + numGap
            let yText = rect.minY + (rect.height - textSize.height) / 2
            let availTextW = max(16, rect.maxX - xText - commentW - compactPad)
            let drawW = min(ceil(textSize.width + 1), availTextW)
            item.text.draw(
                in: NSRect(x: xText, y: yText, width: drawW, height: ceil(textSize.height + 2)),
                withAttributes: [.font: useFont, .foregroundColor: textColor, .paragraphStyle: truncStyle]
            )

            if !resp.expandedGrid, let comment = item.comment, !comment.isEmpty {
                let cSize = comment.size(withAttributes: [.font: commentFont])
                let xC = xText + drawW + 5
                let yC = rect.minY + (rect.height - cSize.height) / 2 + 0.5
                let availCW = max(12, rect.maxX - xC - 7)
                comment.draw(
                    in: NSRect(x: xC, y: yC, width: availCW, height: ceil(cSize.height + 2)),
                    withAttributes: [.font: commentFont, .foregroundColor: commentColor, .paragraphStyle: truncStyle]
                )
            }
        }

        if prevBtnRect != .zero {
            // Subtle vertical hairline between candidates and pager buttons in horizontal mode
            if let divX = controlDividerX {
                let divColor = dark ? NSColor.white.withAlphaComponent(0.10) : NSColor.black.withAlphaComponent(0.07)
                divColor.setFill()
                NSRect(x: divX, y: prevBtnRect.minY + 3, width: 0.5, height: prevBtnRect.height - 6).fill()
            }

            // Grid footer page count on left
            if resp.expandedGrid {
                let totalPages = max(1, (resp.totalCandidates + 24) / 25)
                let pageLabel = "第 \(resp.pageIndex + 1) / \(totalPages) 页"
                pageLabel.draw(
                    at: NSPoint(x: 13, y: prevBtnRect.minY + 3),
                    withAttributes: [.font: commentFont, .foregroundColor: secondaryText]
                )
            }

            let hoverBg = dark ? NSColor.white.withAlphaComponent(0.10) : NSColor.black.withAlphaComponent(0.06)
            if hoveredControl == 1 && resp.hasPrevPage {
                hoverBg.setFill()
                NSBezierPath(roundedRect: prevBtnRect, xRadius: 5, yRadius: 5).fill()
            } else if hoveredControl == 2 && resp.hasNextPage {
                hoverBg.setFill()
                NSBezierPath(roundedRect: nextBtnRect, xRadius: 5, yRadius: 5).fill()
            } else if hoveredControl == 3 {
                hoverBg.setFill()
                NSBezierPath(roundedRect: expandBtnRect, xRadius: 5, yRadius: 5).fill()
            }

            let prevColor = resp.hasPrevPage ? primaryText.withAlphaComponent(0.76) : secondaryText.withAlphaComponent(0.24)
            let nextColor = resp.hasNextPage ? primaryText.withAlphaComponent(0.76) : secondaryText.withAlphaComponent(0.24)
            drawSymbol("chevron.left", in: prevBtnRect, color: prevColor, pointSize: 10.0)
            drawSymbol("chevron.right", in: nextBtnRect, color: nextColor, pointSize: 10.0)
            if expandBtnRect != .zero {
                let sym = resp.expandedGrid ? "chevron.up" : "chevron.down"
                drawSymbol(sym, in: expandBtnRect, color: accent, pointSize: 10.0)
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
                hoverLayer.backgroundColor = (isDark ? NSColor.white.withAlphaComponent(0.08) : NSColor.black.withAlphaComponent(0.045)).cgColor
                hoverLayer.opacity = 1
            } else {
                hoverLayer.opacity = 0
            }
            CATransaction.commit()
        }

        let ctrl = prevBtnRect.contains(pt) ? 1 : (nextBtnRect.contains(pt) ? 2 : (expandBtnRect.contains(pt) ? 3 : 0))
        if ctrl != hoveredControl {
            hoveredControl = ctrl
            foregroundView.needsDisplay = true
        }
    }

    override func mouseExited(with event: NSEvent) {
        hoveredIndex = nil
        hoverLayer.opacity = 0
        if hoveredControl != 0 {
            hoveredControl = 0
            foregroundView.needsDisplay = true
        }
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
        effectView.layer?.cornerCurve = .continuous
        effectView.layer?.masksToBounds = true
        effectView.layer?.borderWidth = 0.5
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
        let style = AppearanceSettings.shared.visualStyle
        let size = canvasView.update(with: response)
        let isFloatingPill = (style == .wechatFresh && AppearanceSettings.shared.layout == .horizontal && !response.expandedGrid)
        let cr: CGFloat = {
            if isFloatingPill { return size.height / 2.0 }
            switch style {
            case .compactGeek: return 6
            case .minimalFlat: return 10
            case .wechatFresh: return max(AppearanceSettings.shared.cornerRadius, 14)
            default: return AppearanceSettings.shared.cornerRadius
            }
        }()

        hasShadow = true
        effectView.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        effectView.material = dark ? .hudWindow : .popover
        effectView.state = (style == .minimalFlat || style == .warmPaper || style == .claudeEditorial) ? .inactive : .active
        effectView.layer?.cornerRadius = cr
        if abs(lastMaskCornerRadius - cr) > 0.1 {
            effectView.maskImage = Self.makeRoundedMaskImage(cornerRadius: cr)
            lastMaskCornerRadius = cr
        }
        effectView.layer?.borderWidth = (style == .claudeEditorial) ? 1.0 : ((style == .minimalFlat || style == .warmPaper) ? 0.9 : 0.6)
        let borderColor: NSColor = {
            switch style {
            case .wechatFresh:
                return dark ? NSColor.white.withAlphaComponent(0.14) : NSColor.black.withAlphaComponent(0.08)
            case .minimalFlat:
                return dark ? NSColor.white.withAlphaComponent(0.14) : NSColor.black.withAlphaComponent(0.12)
            case .warmPaper:
                return dark ? NSColor(red: 0.36, green: 0.30, blue: 0.23, alpha: 1.0) : NSColor(red: 0.84, green: 0.78, blue: 0.68, alpha: 1.0)
            case .claudeEditorial:
                return dark
                    ? NSColor(red: 0.184, green: 0.176, blue: 0.161, alpha: 1.0) // #2f2d29
                    : NSColor(red: 0.902, green: 0.875, blue: 0.847, alpha: 1.0) // #e6dfd8 hairline
            case .compactGeek:
                return dark ? NSColor.white.withAlphaComponent(0.15) : NSColor.black.withAlphaComponent(0.10)
            case .macOSNative:
                return dark ? NSColor.white.withAlphaComponent(0.16) : NSColor.black.withAlphaComponent(0.08)
            }
        }()
        effectView.layer?.borderColor = borderColor.cgColor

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
