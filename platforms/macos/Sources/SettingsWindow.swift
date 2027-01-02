import AppKit
import SwiftUI
import UniformTypeIdentifiers

struct CuratedPackItem: Identifiable {
    let id: String
    let name: String
    let subtitle: String
    let icon: String
    let remoteURL: String
    let localFileName: String?

    static let catalog: [CuratedPackItem] = [
        CuratedPackItem(
            id: "medical",
            name: "医学临床综合词库",
            subtitle: "9.9 万条 · 全科医学、临床新药、多音字与教材高频词汇总（一套全含）",
            icon: "cross.case",
            remoteURL: "https://raw.githubusercontent.com/thunlp/THUOCL/master/data/THUOCL_medical.txt",
            localFileName: "医学临床综合词库.txt"
        ),
        CuratedPackItem(
            id: "drug",
            name: "临床药品与原研药词库",
            subtitle: "6,100 条 · 16 大药理分类（已并入上方综合词库，可按需单独启用）",
            icon: "pills",
            remoteURL: "https://raw.githubusercontent.com/thunlp/THUOCL/master/data/THUOCL_medical.txt",
            localFileName: "临床药品与原研药词库.txt"
        ),
        CuratedPackItem(
            id: "it",
            name: "计算机与编程",
            subtitle: "1.8 万条 · 软件开发、网络与算法术语",
            icon: "chevron.left.forwardslash.chevron.right",
            remoteURL: "https://raw.githubusercontent.com/thunlp/THUOCL/master/data/THUOCL_it.txt",
            localFileName: nil
        ),
        CuratedPackItem(
            id: "law",
            name: "法律专业",
            subtitle: "1.8 万条 · 司法、法条与合规词汇",
            icon: "scale.3d",
            remoteURL: "https://raw.githubusercontent.com/thunlp/THUOCL/master/data/THUOCL_law.txt",
            localFileName: nil
        ),
        CuratedPackItem(
            id: "caijing",
            name: "财经金融",
            subtitle: "3.7 万条 · 财税、证券与商业术语",
            icon: "chart.line.uptrend.xyaxis",
            remoteURL: "https://raw.githubusercontent.com/thunlp/THUOCL/master/data/THUOCL_caijing.txt",
            localFileName: nil
        ),
        CuratedPackItem(
            id: "science",
            name: "科研与学术写作词库",
            subtitle: "内置离线 · 实验设计、统计学、论文写作与生信高频术语",
            icon: "graduationcap",
            remoteURL: "https://raw.githubusercontent.com/thunlp/THUOCL/master/data/THUOCL_it.txt",
            localFileName: "科研与学术写作词库.txt"
        ),
        CuratedPackItem(
            id: "chengyu",
            name: "成语俗语",
            subtitle: "8,500 条 · 常用成语、典故与俗语",
            icon: "text.book.closed",
            remoteURL: "https://raw.githubusercontent.com/thunlp/THUOCL/master/data/THUOCL_chengyu.txt",
            localFileName: nil
        ),
    ]
}

// MARK: - ViewModel (zero @State macro dependency for standalone CommandLineTools builds)

final class SettingsViewModel: ObservableObject {
    @Published var selectedTab: Int = 0
    @Published var rulesSubTab: Int = 0 // 0=短语, 1=应用规则

    // Input & Schema
    @Published var schema: UInt32 = 0
    @Published var pageSize: Int = 5
    @Published var nativeMacSwitching: Bool = true
    @Published var shiftMode: UInt32 = 0
    @Published var autoSpace: Bool = true
    @Published var smartPunctuation: Bool = true
    @Published var autoPairQuotes: Bool = true
    @Published var englishMixed: Bool = false
    @Published var emojiSuggestions: Bool = false
    @Published var typoCorrection: Bool = true
    @Published var bracketSelect: Bool = true
    @Published var clipboardEnabled: Bool = false
    @Published var rerankerEnabled: Bool = true
    @Published var nextWordPrediction: Bool = false
    @Published var escAutoEnglish: Bool = true
    @Published var auxCodeEnabled: Bool = true
    @Published var commaPeriodPaging: Bool = true
    @Published var chinesePunctuation: Bool = true
    @Published var traditionalChinese: Bool = false
    @Published var fuzzyFlags: UInt32 = 0
    @Published var showFuzzyGrid: Bool = false
    @Published var showDoublePinyinMap: Bool = false

    // Appearance
    @Published var visualStyle: FlowVisualStyle = AppearanceSettings.shared.visualStyle
    @Published var numberStyle: FlowNumberStyle = AppearanceSettings.shared.numberStyle
    @Published var theme: FlowThemeStyle = AppearanceSettings.shared.theme
    @Published var appearanceMode: FlowAppearanceMode = AppearanceSettings.shared.appearanceMode
    @Published var useCustomAccent: Bool = AppearanceSettings.shared.useCustomAccent
    @Published var customColor: Color = {
        let (r, g, b) = AppearanceSettings.shared.customAccentRGB
        return Color(red: r, green: g, blue: b)
    }()
    @Published var layout: FlowLayoutMode = AppearanceSettings.shared.layout
    @Published var fontSize: Double = Double(AppearanceSettings.shared.fontSize)
    @Published var cornerRadius: Double = Double(AppearanceSettings.shared.cornerRadius)
    @Published var panelOpacity: Double = Double(AppearanceSettings.shared.panelOpacity)
    @Published var showPreeditInPanel: Bool = AppearanceSettings.shared.showPreeditInPanel
    @Published var previewDarkMode: Bool = false
    @Published var previewHighlightIdx: Int = 0

    // Lexicon, Personal Dict, Snippets, App Rules, Sync, Stats
    @Published var stats = FlowEngineStats(entries: 0, unigrams: 0, bigrams: 0, trigrams: 0, english: 0)
    @Published var typingStats = FlowTypingStats(totalChars: 0, todayChars: 0, totalCommits: 0, autoPhrases: 0, typoRescues: 0, todayDate: "")
    @Published var packs: [FlowPackInfo] = []
    @Published var userWords: [FlowUserWordInfo] = []
    @Published var blockedWords: [FlowBlockedWordInfo] = []
    @Published var userWordQuery: String = ""
    @Published var userWordSortMode: Int = 0 // 0=频次, 1=最近
    @Published var snippets: [FlowSnippetInfo] = []
    @Published var appRules: [FlowAppModeRule] = []
    @Published var isDropTargeted: Bool = false
    @Published var downloadingPackId: String? = nil
    @Published var syncDir: String = AppearanceSettings.shared.syncDirectory
    @Published var autoSyncEnabled: Bool = false
    @Published var autoSyncInterval: UInt32 = 5
    @Published var contextAdaptivePacks: Bool = true
    @Published var activeContextLabel: String = "通用语境"
    @Published var userDataDir: String = EngineBridge.resolveUserDir()
    @Published var isUsingCustomDataDir: Bool = (EngineBridge.customDataDir() != nil)
    @Published var lastSyncSummary: String = ""
    @Published var isCheckingUpdate: Bool = false
    @Published var updateStatusText: String = ""
    @Published var latestReleaseURL: String? = nil

    // v0.20 Opt-in AI Assistant (default OFF)
    @Published var aiEnabled: Bool = AIAssistantService.shared.config.enabled
    @Published var aiProvider: AIProviderKind = AIAssistantService.shared.config.provider
    @Published var aiEndpoint: String = AIAssistantService.shared.config.endpoint
    @Published var aiModel: String = AIAssistantService.shared.config.model
    @Published var aiApiKey: String = AIAssistantService.shared.loadAPIKey()
    @Published var aiTestStatus: String = ""
    @Published var isTestingAI: Bool = false

    // Forms
    @Published var newWordText: String = ""
    @Published var newWordPinyin: String = ""
    @Published var newSnippetCode: String = ""
    @Published var newSnippetExpansion: String = ""
    @Published var newSnippetDynamic: Bool = false
    @Published var newAppBundleId: String = ""
    @Published var newAppChineseMode: Bool = false

    // Lightweight Typing Test (in Advanced tab)
    @Published var playgroundCommitted: String = ""
    @Published var playgroundRawInput: String = ""
    @Published var playgroundResponse: FlowResponse? = nil

    // Feedback banner & system TIS registration status
    @Published var statusBanner: String = ""
    @Published var statusIsError: Bool = false
    @Published var imeRegistered: Bool = false
    @Published var imeEnabled: Bool = false
    @Published var imeInstalled: Bool = false

    // v0.8.0 Onboarding wizard & diagnostics
    @Published var showOnboarding: Bool = false
    @Published var onboardingStep: Int = 0
    @Published var crashLogCount: Int = 0

    init() {
        DiagnosticsManager.shared.installCrashHandlers(processName: "FlowIME-Settings")
        reloadAll()
        crashLogCount = DiagnosticsManager.shared.recentCrashLogCount()
        let done = UserDefaults.standard.bool(forKey: "flowime.onboardingCompleted")
        if !done && !imeEnabled {
            showOnboarding = true
        }
    }

    func completeOnboarding() {
        UserDefaults.standard.set(true, forKey: "flowime.onboardingCompleted")
        showOnboarding = false
    }

    func exportDiagnosticsZip() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "FlowIME-Diagnostics.zip"
        panel.allowedContentTypes = [.zip]
        panel.title = "导出隐私安全诊断包 (.zip)"
        if panel.runModal() == .OK, let url = panel.url {
            let packsSummary = packs.map { "\($0.name) [\($0.enabled ? "ON" : "OFF")] entries=\($0.entryCount)" }.joined(separator: "\n")
            let statsSummary = "entries=\(stats.entries) bigrams=\(stats.bigrams) trigrams=\(stats.trigrams) totalChars=\(typingStats.totalChars)"
            let ok = DiagnosticsManager.shared.exportDiagnosticsZip(to: url, packsSummary: packsSummary, statsSummary: statsSummary)
            showStatus(ok ? "已导出诊断包（不含个人词库与输入内容）" : "导出诊断包失败", isError: !ok)
        }
    }

    var effectiveAccentColor: Color {
        if useCustomAccent { return customColor }
        return Color(nsColor: theme.accentColor)
    }

    var enabledFuzzyCount: Int {
        var c = 0
        for i in 0..<11 where (fuzzyFlags & (1 << i)) != 0 { c += 1 }
        return c
    }

    func reloadAll() {
        let cfg = EngineBridge.shared.getConfig()
        schema = cfg.schema
        pageSize = Int(cfg.page_size)
        nativeMacSwitching = AppearanceSettings.shared.nativeMacSwitching
        shiftMode = cfg.shift_mode
        autoSpace = cfg.auto_space
        smartPunctuation = cfg.smart_punctuation
        autoPairQuotes = cfg.auto_pair_quotes
        englishMixed = cfg.english_mixed
        emojiSuggestions = cfg.emoji_suggestions
        typoCorrection = cfg.typo_correction
        bracketSelect = cfg.bracket_select
        clipboardEnabled = cfg.clipboard_enabled
        rerankerEnabled = cfg.reranker_enabled
        nextWordPrediction = cfg.next_word_prediction
        escAutoEnglish = cfg.esc_auto_english
        auxCodeEnabled = cfg.aux_code_enabled
        commaPeriodPaging = cfg.comma_period_paging
        chinesePunctuation = cfg.chinese_punctuation
        traditionalChinese = cfg.traditional_chinese
        fuzzyFlags = cfg.fuzzy_flags

        stats = EngineBridge.shared.getStats()
        typingStats = EngineBridge.shared.getTypingStats()
        packs = EngineBridge.shared.listPacks()
        userWords = EngineBridge.shared.searchUserWords(query: userWordQuery)
        blockedWords = EngineBridge.shared.listBlockedWords()
        snippets = EngineBridge.shared.listSnippets()
        appRules = EngineBridge.shared.listAppModes()
        let scfg = EngineBridge.shared.getSyncConfig()
        if !scfg.syncDir.isEmpty {
            syncDir = scfg.syncDir
        }
        autoSyncEnabled = scfg.autoSyncEnabled
        autoSyncInterval = scfg.intervalMinutes
        contextAdaptivePacks = EngineBridge.shared.getContextAdaptive()
        activeContextLabel = EngineBridge.shared.getActiveContext().label
        let aic = AIAssistantService.shared.config
        aiEnabled = aic.enabled
        aiProvider = aic.provider
        aiEndpoint = aic.endpoint
        aiModel = aic.model
        aiApiKey = AIAssistantService.shared.loadAPIKey()
        let info = EngineBridge.lastSyncInfo()
        if !info.summary.isEmpty && info.timestamp > 0 {
            let fmt = DateFormatter()
            fmt.dateFormat = "HH:mm:ss"
            lastSyncSummary = "上次同步 \(fmt.string(from: Date(timeIntervalSince1970: info.timestamp))) · \(info.summary)"
        }
        refreshSystemImeStatus()
    }

    func refreshSystemImeStatus() {
        let st = InputSourceRegistrar.queryStatus()
        imeInstalled = (st.installedPath != nil)
        imeRegistered = st.registered
        imeEnabled = st.enabled
    }

    func registerAndEnableInSystem() {
        let res = InputSourceRegistrar.registerAndEnable(autoSelect: false)
        refreshSystemImeStatus()
        showStatus(res.message, isError: !res.ok)
    }

    func pushConfig() {
        var cfg = EngineBridge.shared.getConfig()
        cfg.schema = schema
        cfg.page_size = UInt32(pageSize)
        cfg.shift_mode = shiftMode
        cfg.auto_space = autoSpace
        cfg.smart_punctuation = smartPunctuation
        cfg.auto_pair_quotes = autoPairQuotes
        cfg.english_mixed = englishMixed
        cfg.emoji_suggestions = emojiSuggestions
        cfg.typo_correction = typoCorrection
        cfg.bracket_select = bracketSelect
        cfg.clipboard_enabled = clipboardEnabled
        cfg.reranker_enabled = rerankerEnabled
        cfg.next_word_prediction = nextWordPrediction
        cfg.esc_auto_english = escAutoEnglish
        cfg.aux_code_enabled = auxCodeEnabled
        cfg.comma_period_paging = commaPeriodPaging
        cfg.chinese_punctuation = chinesePunctuation
        cfg.traditional_chinese = traditionalChinese
        cfg.fuzzy_flags = fuzzyFlags
        EngineBridge.shared.setConfig(cfg)
        ClipboardManager.shared.syncEnabledState(clipboardEnabled)
        if !playgroundRawInput.isEmpty {
            runPlaygroundInput(playgroundRawInput)
        }
    }

    func pushAppearance() {
        AppearanceSettings.shared.visualStyle = visualStyle
        AppearanceSettings.shared.numberStyle = numberStyle
        AppearanceSettings.shared.theme = theme
        AppearanceSettings.shared.appearanceMode = appearanceMode
        AppearanceSettings.shared.useCustomAccent = useCustomAccent
        if let ns = NSColor(customColor).usingColorSpace(.sRGB) {
            AppearanceSettings.shared.customAccentRGB = (ns.redComponent, ns.greenComponent, ns.blueComponent)
        }
        AppearanceSettings.shared.layout = layout
        AppearanceSettings.shared.fontSize = CGFloat(fontSize)
        AppearanceSettings.shared.cornerRadius = CGFloat(cornerRadius)
        AppearanceSettings.shared.panelOpacity = CGFloat(panelOpacity)
        AppearanceSettings.shared.showPreeditInPanel = showPreeditInPanel
    }

    func applyVisualPreset(_ style: FlowVisualStyle) {
        visualStyle = style
        switch style {
        case .macOSNative:
            theme = .appleBlue; useCustomAccent = false; cornerRadius = 12.0; panelOpacity = 0.94; fontSize = 15.5; showPreeditInPanel = true
        case .wechatFresh:
            theme = .wechatGreen; useCustomAccent = false; cornerRadius = 14.0; panelOpacity = 0.98; fontSize = 16.0; showPreeditInPanel = true
        case .minimalFlat:
            theme = .minimalGraphite; useCustomAccent = false; cornerRadius = 8.0; panelOpacity = 0.99; fontSize = 15.0; showPreeditInPanel = true
        case .warmPaper:
            theme = .amberGold; useCustomAccent = false; cornerRadius = 10.0; panelOpacity = 0.99; fontSize = 15.5; showPreeditInPanel = true
        case .compactGeek:
            theme = .minimalGraphite; useCustomAccent = false; cornerRadius = 6.0; panelOpacity = 0.95; fontSize = 14.5; showPreeditInPanel = false
        case .claudeEditorial:
            theme = .claudeCoral; useCustomAccent = false; cornerRadius = 12.0; panelOpacity = 0.99; fontSize = 15.5; showPreeditInPanel = true
        }
        pushAppearance()
    }

    func exportSkinFile() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "flowime_skin.json"
        panel.allowedContentTypes = [.json]
        panel.title = "导出皮肤配置 (.json)"
        if panel.runModal() == .OK, let url = panel.url {
            let json = AppearanceSettings.shared.exportSkinJSON()
            do {
                try json.write(to: url, atomically: true, encoding: .utf8)
                showStatus("已导出皮肤至 \(url.lastPathComponent)")
            } catch {
                showStatus("导出皮肤失败：\(error.localizedDescription)", isError: true)
            }
        }
    }

    func copySkinJSONToClipboard() {
        let json = AppearanceSettings.shared.exportSkinJSON()
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(json, forType: .string)
        showStatus("已复制皮肤 JSON 到剪贴板，可直接分享给好友")
    }

    func importSkinJSONFromClipboard() {
        guard let json = NSPasteboard.general.string(forType: .string),
              applySkinJSON(json, title: "剪贴板皮肤") else {
            showStatus("剪贴板中没有有效的 FlowIME 皮肤 JSON", isError: true)
            return
        }
    }

    @discardableResult
    func applySkinJSON(_ json: String, title: String) -> Bool {
        guard AppearanceSettings.shared.importSkinJSON(json) else { return false }
        visualStyle = AppearanceSettings.shared.visualStyle
        numberStyle = AppearanceSettings.shared.numberStyle
        theme = AppearanceSettings.shared.theme
        appearanceMode = AppearanceSettings.shared.appearanceMode
        useCustomAccent = AppearanceSettings.shared.useCustomAccent
        let (r, g, b) = AppearanceSettings.shared.customAccentRGB
        customColor = Color(red: r, green: g, blue: b)
        layout = AppearanceSettings.shared.layout
        fontSize = Double(AppearanceSettings.shared.fontSize)
        cornerRadius = Double(AppearanceSettings.shared.cornerRadius)
        panelOpacity = Double(AppearanceSettings.shared.panelOpacity)
        showPreeditInPanel = AppearanceSettings.shared.showPreeditInPanel
        showStatus("已应用皮肤「\(title)」")
        return true
    }

    func applyCommunitySkin(name: String, json: String) {
        _ = applySkinJSON(json, title: name)
    }

    func pushContextAdaptive() {
        EngineBridge.shared.setContextAdaptive(contextAdaptivePacks)
        activeContextLabel = EngineBridge.shared.getActiveContext().label
    }

    func pushAIConfig() {
        var cfg = AIAssistantService.shared.config
        cfg.enabled = aiEnabled
        cfg.provider = aiProvider
        cfg.endpoint = aiEndpoint
        cfg.model = aiModel
        AIAssistantService.shared.config = cfg
        AIAssistantService.shared.saveAPIKey(aiApiKey)
    }

    func switchAIProvider(_ provider: AIProviderKind) {
        aiProvider = provider
        if provider == .ollama {
            if aiEndpoint.isEmpty || aiEndpoint.contains("openai.com") || aiEndpoint.contains("deepseek.com") {
                aiEndpoint = "http://127.0.0.1:11434/api/chat"
            }
            if aiModel.isEmpty || aiModel.hasPrefix("gpt-") || aiModel.hasPrefix("deepseek-") {
                aiModel = "qwen2.5:7b"
            }
        } else {
            if aiEndpoint.isEmpty || aiEndpoint.contains("11434") {
                aiEndpoint = "https://api.openai.com/v1/chat/completions"
            }
            if aiModel.isEmpty || aiModel.contains(":") {
                aiModel = "gpt-4o-mini"
            }
        }
        pushAIConfig()
    }

    func testAIConnection() {
        guard !isTestingAI else { return }
        pushAIConfig()
        isTestingAI = true
        aiTestStatus = "正在测试连接..."
        AIAssistantService.shared.testConnection { [weak self] ok, msg in
            guard let self = self else { return }
            self.isTestingAI = false
            self.aiTestStatus = msg
            self.showStatus(msg, isError: !ok)
        }
    }

    func domainBadgeTitle(_ tag: String?) -> String? {
        switch tag {
        case "medical": return "医学"
        case "coding":  return "编程"
        case "law":     return "法律"
        case "finance": return "财经"
        case "science": return "科研"
        default:        return nil
        }
    }

    func importSkinFile() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowedContentTypes = [.json]
        panel.title = "导入皮肤配置 (.json)"
        if panel.runModal() == .OK, let url = panel.url,
           let json = try? String(contentsOf: url, encoding: .utf8),
           AppearanceSettings.shared.importSkinJSON(json) {
            visualStyle = AppearanceSettings.shared.visualStyle
            numberStyle = AppearanceSettings.shared.numberStyle
            theme = AppearanceSettings.shared.theme
            appearanceMode = AppearanceSettings.shared.appearanceMode
            useCustomAccent = AppearanceSettings.shared.useCustomAccent
            let (r, g, b) = AppearanceSettings.shared.customAccentRGB
            customColor = Color(red: r, green: g, blue: b)
            layout = AppearanceSettings.shared.layout
            fontSize = Double(AppearanceSettings.shared.fontSize)
            cornerRadius = Double(AppearanceSettings.shared.cornerRadius)
            panelOpacity = Double(AppearanceSettings.shared.panelOpacity)
            showPreeditInPanel = AppearanceSettings.shared.showPreeditInPanel
            showStatus("已应用皮肤「\(url.deletingPathExtension().lastPathComponent)」")
        } else if panel.url != nil {
            showStatus("皮肤 JSON 格式无效", isError: true)
        }
    }

    func isFuzzyEnabled(_ bit: UInt32) -> Bool { (fuzzyFlags & bit) != 0 }

    func toggleFuzzyBit(_ bit: UInt32) {
        if (fuzzyFlags & bit) != 0 { fuzzyFlags &= ~bit } else { fuzzyFlags |= bit }
        pushConfig()
    }

    func showStatus(_ message: String, isError: Bool = false) {
        statusBanner = message
        statusIsError = isError
    }

    // MARK: - Lightweight Typing Test

    func runPlaygroundInput(_ text: String) {
        playgroundRawInput = text
        _ = EngineBridge.shared.reset()
        EngineBridge.shared.setContext(appBundleId: "com.flowime.playground", surroundingBefore: playgroundCommitted)
        EngineBridge.shared.setChineseMode(true, rememberForApp: false)

        if text.isEmpty {
            playgroundResponse = nil
            return
        }

        var lastResp: FlowResponse? = nil
        for ch in text {
            lastResp = EngineBridge.shared.handleKey(code: FLOW_KEY_CHAR, modifiers: 0, text: String(ch))
        }
        playgroundResponse = lastResp
    }

    func playgroundSelect(_ indexInPage: Int) {
        let resp = EngineBridge.shared.selectCandidate(indexInPage: indexInPage)
        if let committed = resp.commitText, !committed.isEmpty {
            playgroundCommitted += committed
            playgroundRawInput = ""
            playgroundResponse = resp.predictionMode ? resp : nil
            userWords = EngineBridge.shared.searchUserWords(query: userWordQuery)
        } else {
            playgroundResponse = resp
        }
    }

    func playgroundPage(_ delta: Int32) {
        playgroundResponse = EngineBridge.shared.pageDelta(delta)
    }

    func playgroundToggleGrid() {
        playgroundResponse = EngineBridge.shared.toggleExpandGrid()
    }

    func playgroundCommitTop() {
        guard playgroundResponse != nil else { return }
        playgroundSelect(playgroundResponse?.highlightedIndex ?? 0)
    }

    func playgroundClearAll() {
        playgroundCommitted = ""
        playgroundRawInput = ""
        playgroundResponse = nil
        _ = EngineBridge.shared.reset()
    }

    // MARK: - Lexicon, Personal Dict, Snippets, App Rules & Sync

    func isCuratedInstalled(_ item: CuratedPackItem) -> Bool {
        packs.contains { !$0.isSystem && $0.name == item.name }
    }

    func reinstallCuratedPack(_ item: CuratedPackItem) {
        guard downloadingPackId == nil else { return }
        for existing in packs where !existing.isSystem && existing.name == item.name {
            _ = EngineBridge.shared.removePack(id: existing.id)
        }
        reloadAll()
        installCuratedPack(item)
    }

    func installCuratedPack(_ item: CuratedPackItem) {
        guard downloadingPackId == nil else { return }

        // Prefer freshest local workspace pack before Downloads / user packs folder
        if let localName = item.localFileName {
            let home = NSHomeDirectory()
            let candidatePaths = [
                (home as NSString).appendingPathComponent(".gemini/antigravity/scratch/FlowIME/data/packs/\(localName)"),
                (home as NSString).appendingPathComponent("Downloads/\(localName)"),
                (home as NSString).appendingPathComponent("Library/Application Support/FlowIME/packs/\(localName)"),
            ]
            for path in candidatePaths where FileManager.default.fileExists(atPath: path) {
                importLexiconFile(url: URL(fileURLWithPath: path), asPack: true)
                return
            }
        }

        guard let url = URL(string: item.remoteURL) else {
            showStatus("无效的词库地址", isError: true)
            return
        }

        downloadingPackId = item.id
        showStatus("正在下载「\(item.name)」...")

        let req = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20)
        URLSession.shared.dataTask(with: req) { [weak self] data, response, error in
            guard let self = self else { return }
            if let error = error {
                DispatchQueue.main.async {
                    self.downloadingPackId = nil
                    self.showStatus("下载失败：\(error.localizedDescription)", isError: true)
                }
                return
            }
            guard let http = response as? HTTPURLResponse, http.statusCode == 200, let data = data, !data.isEmpty else {
                DispatchQueue.main.async {
                    self.downloadingPackId = nil
                    self.showStatus("词库源暂不可用，也可将本地 .txt / .scel 文件拖入上方导入", isError: true)
                }
                return
            }
            let tmpURL = FileManager.default.temporaryDirectory.appendingPathComponent("\(item.name).txt")
            do {
                try data.write(to: tmpURL, options: .atomic)
                DispatchQueue.main.async {
                    self.downloadingPackId = nil
                    self.importLexiconFile(url: tmpURL, asPack: true)
                    try? FileManager.default.removeItem(at: tmpURL)
                }
            } catch {
                DispatchQueue.main.async {
                    self.downloadingPackId = nil
                    self.showStatus("写入临时文件失败：\(error.localizedDescription)", isError: true)
                }
            }
        }.resume()
    }

    func importLexiconFile(url: URL, asPack: Bool) {
        let name = url.deletingPathExtension().lastPathComponent
        let report = EngineBridge.shared.importLexicon(sourcePath: url.path, packName: name, asPack: asPack)
        if report.success {
            FlowNotifications.broadcastSettingsChanged()
            showStatus("已导入「\(name)」（\(report.importedCount) 条）")
            packs = EngineBridge.shared.listPacks()
            stats = EngineBridge.shared.getStats()
            userWords = EngineBridge.shared.searchUserWords(query: userWordQuery)
        } else {
            showStatus("导入失败：\(report.errorMessage)", isError: true)
        }
    }

    func addQuickWord() {
        let w = newWordText.trimmingCharacters(in: .whitespacesAndNewlines)
        let p = newWordPinyin.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !w.isEmpty else { return }
        if EngineBridge.shared.addUserWord(word: w, pinyin: p) {
            FlowNotifications.broadcastSettingsChanged()
            showStatus("已添加词条「\(w)」")
            newWordText = ""
            newWordPinyin = ""
            userWords = EngineBridge.shared.searchUserWords(query: userWordQuery)
        } else {
            showStatus("自动注音失败，请用空格分隔填写拼音", isError: true)
        }
    }

    func refreshUserWords() {
        var list = EngineBridge.shared.searchUserWords(query: userWordQuery)
        if userWordSortMode == 1 {
            list.sort { $0.lastUsed > $1.lastUsed }
        } else {
            list.sort { ($0.pinned ? 1 : 0, $0.freq) > ($1.pinned ? 1 : 0, $1.freq) }
        }
        userWords = list
        blockedWords = EngineBridge.shared.listBlockedWords()
    }

    func pruneStaleWords() {
        let removed = EngineBridge.shared.pruneStaleUserWords(olderThanDays: 30)
        FlowNotifications.broadcastSettingsChanged()
        refreshUserWords()
        showStatus(removed > 0 ? "已清理 \(removed) 条 30 天未用的低频词" : "暂无需要清理的低频词")
    }

    func resetTypingStats() {
        EngineBridge.shared.resetTypingStats()
        typingStats = EngineBridge.shared.getTypingStats()
        showStatus("已重置本地输入统计")
    }

    func checkForUpdates() {
        guard !isCheckingUpdate else { return }
        isCheckingUpdate = true
        updateStatusText = "正在检查最新版本..."
        latestReleaseURL = nil

        guard let url = URL(string: "https://api.github.com/repos/krintcal/FlowIME/releases/latest") else {
            isCheckingUpdate = false
            updateStatusText = "更新地址无效"
            return
        }
        var req = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 10)
        req.setValue("FlowIME/0.23.0", forHTTPHeaderField: "User-Agent")

        URLSession.shared.dataTask(with: req) { [weak self] data, response, error in
            DispatchQueue.main.async {
                guard let self = self else { return }
                self.isCheckingUpdate = false
                if let error = error {
                    self.updateStatusText = "检查失败：\(error.localizedDescription)"
                    return
                }
                guard let http = response as? HTTPURLResponse, http.statusCode == 200,
                      let data = data,
                      let obj = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
                      let tag = obj["tag_name"] as? String else {
                    self.updateStatusText = "当前已是最新本地构建（v0.23.0）"
                    return
                }
                let html = obj["html_url"] as? String
                if tag == "v0.23.0" || tag == "0.23.0" {
                    self.updateStatusText = "当前已是最新版本（\(tag)）"
                } else {
                    self.updateStatusText = "发现新版本：\(tag)"
                    self.latestReleaseURL = html
                }
            }
        }.resume()
    }

    func exportUserBackup() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "flowime_backup.json"
        panel.allowedContentTypes = [.json]
        panel.title = "导出个人词库备份"
        if panel.runModal() == .OK, let url = panel.url {
            let json = EngineBridge.shared.exportBackupJson()
            do {
                try json.write(to: url, atomically: true, encoding: .utf8)
                showStatus("已导出至 \(url.lastPathComponent)")
            } catch {
                showStatus("导出失败：\(error.localizedDescription)", isError: true)
            }
        }
    }

    func pushSyncConfig() {
        AppearanceSettings.shared.syncDirectory = syncDir
        EngineBridge.shared.setSyncConfig(syncDir: syncDir, autoSyncEnabled: autoSyncEnabled, intervalMinutes: autoSyncInterval)
    }

    func bindICloudDrive() {
        let icloudDir = EngineBridge.defaultICloudSyncDir()
        syncDir = icloudDir
        autoSyncEnabled = true
        if autoSyncInterval == 0 { autoSyncInterval = 5 }
        pushSyncConfig()
        runCrdtSync()
    }

    func runCrdtSync() {
        pushSyncConfig()
        let rep = EngineBridge.shared.syncWithDirectory(syncDir)
        let fmt = DateFormatter()
        fmt.dateFormat = "HH:mm:ss"
        lastSyncSummary = "上次同步 \(fmt.string(from: Date())) · \(rep.message)"
        showStatus(rep.message, isError: !rep.success)
        if rep.success { reloadAll() }
    }

    func syncAppearanceWithCloud() {
        let dir = syncDir.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !dir.isEmpty else {
            showStatus("请先绑定同步目录（如 iCloud Drive）", isError: true)
            return
        }
        let fm = FileManager.default
        try? fm.createDirectory(atPath: dir, withIntermediateDirectories: true)
        let dirURL = URL(fileURLWithPath: dir).standardizedFileURL
        let dirKey = dirURL.path
        let cloudURL = dirURL.appendingPathComponent("flowime_appearance.json")
        let mapKey = "FlowIME.appearanceSyncTsByDir"
        var tsMap = UserDefaults.standard.dictionary(forKey: mapKey) as? [String: Double] ?? [:]
        let lastSyncTs = tsMap[dirKey] ?? 0.0

        if fm.fileExists(atPath: cloudURL.path) {
            guard let attrs = try? fm.attributesOfItem(atPath: cloudURL.path),
                  let modDate = attrs[.modificationDate] as? Date else {
                showStatus("无法读取云端外观文件属性，已中止同步以防覆盖", isError: true)
                return
            }
            if lastSyncTs == 0.0 || modDate.timeIntervalSince1970 > lastSyncTs + 1.0 {
                if let json = try? String(contentsOf: cloudURL, encoding: .utf8),
                   AppearanceSettings.shared.importSkinJSON(json) {
                    tsMap[dirKey] = modDate.timeIntervalSince1970
                    UserDefaults.standard.set(tsMap, forKey: mapKey)
                    reloadAll()
                    showStatus("已从同步目录拉取最新外观皮肤")
                } else {
                    showStatus("云端外观皮肤读取或解析失败，已中止以防覆盖", isError: true)
                }
                return
            }
        }

        let json = AppearanceSettings.shared.exportSkinJSON()
        let tmpURL = dirURL.appendingPathComponent("flowime_appearance.json.tmp")
        do {
            try json.write(to: tmpURL, atomically: true, encoding: .utf8)
            if fm.fileExists(atPath: cloudURL.path) {
                _ = try fm.replaceItemAt(cloudURL, withItemAt: tmpURL)
            } else {
                try fm.moveItem(at: tmpURL, to: cloudURL)
            }
            let nowTs = Date().timeIntervalSince1970
            tsMap[dirKey] = nowTs
            UserDefaults.standard.set(tsMap, forKey: mapKey)
            showStatus("已将当前外观皮肤推送至同步目录")
        } catch {
            try? fm.removeItem(at: tmpURL)
            showStatus("外观同步失败：\(error.localizedDescription)", isError: true)
        }
    }

    func pickSyncDirectory() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.title = "选择同步文件夹"
        if panel.runModal() == .OK, let url = panel.url {
            syncDir = url.path
            pushSyncConfig()
        }
    }

    func pickCustomDataDirectory() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.title = "选择个人数据目录（自动迁移词库与配置）"
        if panel.runModal() == .OK, let url = panel.url {
            let res = EngineBridge.setCustomDataDir(url.path, migrateExisting: true)
            userDataDir = EngineBridge.resolveUserDir()
            isUsingCustomDataDir = (EngineBridge.customDataDir() != nil)
            showStatus(res.message, isError: !res.ok)
        }
    }

    func resetCustomDataDirectory() {
        let res = EngineBridge.setCustomDataDir(nil, migrateExisting: true)
        userDataDir = EngineBridge.resolveUserDir()
        isUsingCustomDataDir = false
        showStatus(res.message, isError: !res.ok)
    }

    func openUserDataDirectory() {
        let path = EngineBridge.resolveUserDir()
        try? FileManager.default.createDirectory(atPath: path, withIntermediateDirectories: true)
        NSWorkspace.shared.open(URL(fileURLWithPath: path))
    }

    func addSnippet() {
        let c = newSnippetCode.trimmingCharacters(in: .whitespacesAndNewlines)
        let e = newSnippetExpansion.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !c.isEmpty && !e.isEmpty else { return }
        _ = EngineBridge.shared.upsertSnippet(code: c, expansion: e, isDynamic: newSnippetDynamic)
        FlowNotifications.broadcastSettingsChanged()
        newSnippetCode = ""
        newSnippetExpansion = ""
        snippets = EngineBridge.shared.listSnippets()
        showStatus("已添加短语「\(c)」")
    }

    func insertVariable(_ token: String) {
        newSnippetExpansion += token
        newSnippetDynamic = true
    }

    func addAppRule() {
        let bid = newAppBundleId.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !bid.isEmpty else { return }
        EngineBridge.shared.setAppModeRule(bundleId: bid, chineseMode: newAppChineseMode)
        FlowNotifications.broadcastSettingsChanged()
        newAppBundleId = ""
        appRules = EngineBridge.shared.listAppModes()
        showStatus("已添加应用规则")
    }

    func pickAppForRule() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowedContentTypes = [.application]
        panel.directoryURL = URL(fileURLWithPath: "/Applications")
        panel.title = "选择应用程序"
        if panel.runModal() == .OK, let url = panel.url, let bundle = Bundle(url: url), let bid = bundle.bundleIdentifier {
            EngineBridge.shared.setAppModeRule(bundleId: bid, chineseMode: newAppChineseMode)
            FlowNotifications.broadcastSettingsChanged()
            appRules = EngineBridge.shared.listAppModes()
            showStatus("已添加 \(url.deletingPathExtension().lastPathComponent)")
        }
    }

    func formatCount(_ n: UInt64) -> String {
        if n >= 10000 { return String(format: "%.1f 万", Double(n) / 10000.0) }
        return "\(n)"
    }
}

// MARK: - Root Settings View (Native macOS Sequoia Minimalist Style)

struct SettingsRootView: View {
    @StateObject private var vm = SettingsViewModel()

    var accentSwiftUI: Color { vm.effectiveAccentColor }

    var body: some View {
        NavigationSplitView {
            VStack(spacing: 0) {
                // Brand Header
                HStack(spacing: 10) {
                    Image(nsImage: NSApp.applicationIconImage)
                        .resizable()
                        .interpolation(.high)
                        .frame(width: 34, height: 34)
                        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                        .shadow(color: Color.black.opacity(0.12), radius: 3, x: 0, y: 1)
                    VStack(alignment: .leading, spacing: 1) {
                        Text("FlowIME").font(.system(size: 13.5, weight: .semibold))
                        Text("v0.23.0").font(.system(size: 10.5, design: .monospaced)).foregroundColor(.secondary)
                    }
                    Spacer()
                }
                .padding(.horizontal, 14).padding(.top, 10).padding(.bottom, 12)

                // Clean 5-Tab Navigation
                List(selection: $vm.selectedTab) {
                    Label("输入", systemImage: "keyboard").tag(0)
                    Label("外观", systemImage: "paintbrush").tag(1)
                    Label("词库", systemImage: "books.vertical").tag(2)
                    Label("短语与规则", systemImage: "text.quote").tag(3)
                    Label("高级", systemImage: "gearshape").tag(4)
                }
                .listStyle(.sidebar)

                Divider().opacity(0.6)

                // Compact Input Source Status Footer
                VStack(alignment: .leading, spacing: 8) {
                    HStack(spacing: 7) {
                        Circle()
                            .fill(vm.imeEnabled ? Color.green : (vm.imeRegistered ? Color.orange : Color.secondary))
                            .frame(width: 7, height: 7)
                        Text(vm.imeEnabled ? "输入法已启用" : (vm.imeRegistered ? "已注册 · 未启用" : "未在系统启用"))
                            .font(.system(size: 11.5, weight: .medium))
                            .foregroundColor(.secondary)
                    }
                    if !vm.imeEnabled {
                        Button("启用输入法") {
                            vm.registerAndEnableInSystem()
                        }
                        .buttonStyle(.borderedProminent)
                        .tint(accentSwiftUI)
                        .controlSize(.small)
                        .frame(maxWidth: .infinity)
                    }
                }
                .padding(.horizontal, 14).padding(.vertical, 12)
            }
            .navigationSplitViewColumnWidth(min: 185, ideal: 196, max: 215)
        } detail: {
            VStack(spacing: 0) {
                if !vm.statusBanner.isEmpty {
                    HStack(spacing: 8) {
                        Image(systemName: vm.statusIsError ? "exclamationmark.triangle.fill" : "checkmark.circle.fill")
                            .font(.system(size: 12.5))
                            .foregroundColor(vm.statusIsError ? .orange : accentSwiftUI)
                        Text(vm.statusBanner).font(.system(size: 12.5))
                        Spacer()
                        Button { vm.statusBanner = "" } label: {
                            Image(systemName: "xmark").font(.system(size: 10.5, weight: .medium))
                        }.buttonStyle(.plain).foregroundColor(.secondary)
                    }
                    .padding(.horizontal, 20).padding(.vertical, 9)
                    .background((vm.statusIsError ? Color.orange : accentSwiftUI).opacity(0.08))
                    Divider().opacity(0.6)
                }

                ScrollView {
                    VStack(alignment: .leading, spacing: 24) {
                        switch vm.selectedTab {
                        case 0: inputTab
                        case 1: appearanceTab
                        case 2: lexiconTab
                        case 3: rulesTab
                        default: advancedTab
                        }
                    }
                    .padding(.horizontal, 32)
                    .padding(.vertical, 26)
                    .frame(maxWidth: 740, alignment: .leading)
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(Color(nsColor: .windowBackgroundColor))
            }
        }
        .frame(minWidth: 800, minHeight: 580)
        .sheet(isPresented: $vm.showOnboarding) {
            onboardingSheet
        }
    }

    // MARK: - v0.8.0 First-Run 4-Step Onboarding Wizard

    private var onboardingSheet: some View {
        VStack(spacing: 0) {
            HStack {
                VStack(alignment: .leading, spacing: 2) {
                    Text("欢迎使用 FlowIME").font(.title3).fontWeight(.semibold)
                    Text("第 \(vm.onboardingStep + 1) / 4 步 · 10 秒完成最佳配置").font(.system(size: 12)).foregroundColor(.secondary)
                }
                Spacer()
                Button("跳过") { vm.completeOnboarding() }.buttonStyle(.plain).foregroundColor(.secondary)
            }
            .padding(20)

            Divider()

            ScrollView {
                VStack(alignment: .leading, spacing: 14) {
                    switch vm.onboardingStep {
                    case 0:
                        Text("1. 启用系统输入法").font(.headline)
                        Text("点击下方按钮将自动注册并启用 FlowIME，之后即可按 Control + 空格或地球键切换。").font(.system(size: 13)).foregroundColor(.secondary)
                        HStack(spacing: 12) {
                            Image(systemName: vm.imeEnabled ? "checkmark.circle.fill" : "exclamationmark.circle")
                                .font(.system(size: 20))
                                .foregroundColor(vm.imeEnabled ? .green : .orange)
                            Text(vm.imeEnabled ? "FlowIME 已成功启用" : "尚未在系统输入源中启用").font(.system(size: 13.5, weight: .medium))
                            Spacer()
                            Button(vm.imeEnabled ? "重新检测" : "一键注册并启用") { vm.registerAndEnableInSystem() }
                                .buttonStyle(.borderedProminent).tint(accentSwiftUI)
                        }
                        .padding(14)
                        .background(Color(nsColor: .controlBackgroundColor))
                        .cornerRadius(10)
                    case 1:
                        Text("2. 选择你习惯的拼音方案").font(.headline)
                        Text("支持全拼与主流双拼方案，均内置漏键补全与邻键纠错。").font(.system(size: 13)).foregroundColor(.secondary)
                        VStack(spacing: 8) {
                            ForEach([
                                (UInt32(0), "全拼（默认）", "标准汉语拼音 + 智能纠错"),
                                (UInt32(1), "小鹤双拼", "经典双拼方案，含双键倒序容错"),
                                (UInt32(2), "自然码双拼", "自然码键位映射"),
                                (UInt32(3), "微软双拼", "Windows / macOS 微软双拼键位"),
                                (UInt32(4), "搜狗双拼", "搜狗双拼键位映射"),
                            ], id: \.0) { code, title, desc in
                                let active = (vm.schema == code)
                                Button {
                                    vm.schema = code
                                    vm.pushConfig()
                                } label: {
                                    HStack {
                                        VStack(alignment: .leading, spacing: 2) {
                                            Text(title).font(.system(size: 13, weight: .medium)).foregroundColor(.primary)
                                            Text(desc).font(.system(size: 11.5)).foregroundColor(.secondary)
                                        }
                                        Spacer()
                                        if active {
                                            Image(systemName: "checkmark.circle.fill").foregroundColor(accentSwiftUI)
                                        }
                                    }
                                    .padding(.horizontal, 12).padding(.vertical, 9)
                                    .background(active ? accentSwiftUI.opacity(0.10) : Color(nsColor: .controlBackgroundColor))
                                    .overlay(RoundedRectangle(cornerRadius: 8).stroke(active ? accentSwiftUI : Color.primary.opacity(0.08), lineWidth: active ? 1.2 : 0.5))
                                    .cornerRadius(8)
                                }.buttonStyle(.plain)
                            }
                        }
                    case 2:
                        Text("3. 挑选候选窗视觉风格").font(.headline)
                        Text("随时可在「外观」页自定义字号、圆角或导入/导出 JSON 皮肤。").font(.system(size: 13)).foregroundColor(.secondary)
                        HStack(spacing: 8) {
                            ForEach(FlowVisualStyle.allCases) { st in
                                let active = (vm.visualStyle == st)
                                Button { vm.applyVisualPreset(st) } label: {
                                    VStack(spacing: 3) {
                                        Text(st.title).font(.system(size: 12, weight: active ? .semibold : .regular))
                                            .foregroundColor(active ? .white : .primary)
                                        Text(st.subtitle).font(.system(size: 9.5))
                                            .foregroundColor(active ? .white.opacity(0.85) : .secondary)
                                            .lineLimit(1)
                                    }
                                    .frame(maxWidth: .infinity).padding(.vertical, 10).padding(.horizontal, 4)
                                    .background(active ? accentSwiftUI : Color(nsColor: .controlBackgroundColor))
                                    .cornerRadius(8)
                                }.buttonStyle(.plain)
                            }
                        }
                    default:
                        Text("4. 迁移旧词库或按需装词包（可选）").font(.headline)
                        Text("支持一键导入搜狗 .scel、Rime .dict.yaml 或纯文本词库，自动标注多音字拼音。").font(.system(size: 13)).foregroundColor(.secondary)
                        HStack(spacing: 10) {
                            Button("导入搜狗 / Rime / 文本词库...") { pickAndImport(asPack: true) }
                                .buttonStyle(.borderedProminent).tint(accentSwiftUI)
                        }
                        VStack(spacing: 8) {
                            ForEach(CuratedPackItem.catalog.prefix(3)) { item in
                                let installed = vm.isCuratedInstalled(item)
                                HStack {
                                    VStack(alignment: .leading, spacing: 2) {
                                        Text(item.name).font(.system(size: 13, weight: .medium))
                                        Text(item.subtitle).font(.system(size: 11)).foregroundColor(.secondary)
                                    }
                                    Spacer()
                                    if installed {
                                        Text("已安装").font(.system(size: 11.5)).foregroundColor(accentSwiftUI)
                                    } else {
                                        Button("安装") { vm.installCuratedPack(item) }.buttonStyle(.bordered).controlSize(.small)
                                    }
                                }
                                .padding(10)
                                .background(Color(nsColor: .controlBackgroundColor))
                                .cornerRadius(8)
                            }
                        }
                    }
                }
                .padding(20)
            }

            Divider()

            HStack {
                if vm.onboardingStep > 0 {
                    Button("上一步") { vm.onboardingStep -= 1 }.buttonStyle(.bordered)
                }
                Spacer()
                if vm.onboardingStep < 3 {
                    Button("下一步") { vm.onboardingStep += 1 }
                        .buttonStyle(.borderedProminent).tint(accentSwiftUI)
                } else {
                    Button("开始使用") { vm.completeOnboarding() }
                        .buttonStyle(.borderedProminent).tint(accentSwiftUI)
                }
            }
            .padding(16)
        }
        .frame(width: 560, height: 420)
    }

    // MARK: - Native macOS Grouped Row Helpers

    private func settingsSection<Content: View>(title: String? = nil, footer: String? = nil, @ViewBuilder content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 7) {
            if let t = title {
                Text(t)
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(.secondary)
                    .padding(.leading, 4)
            }
            VStack(spacing: 0) {
                content()
            }
            .background(Color(nsColor: .controlBackgroundColor))
            .clipShape(RoundedRectangle(cornerRadius: 11, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 11, style: .continuous)
                    .stroke(Color.primary.opacity(0.075), lineWidth: 0.5)
            )
            .shadow(color: Color.black.opacity(0.03), radius: 2, x: 0, y: 1)

            if let f = footer {
                Text(f)
                    .font(.system(size: 11.5))
                    .foregroundColor(.secondary)
                    .padding(.leading, 4)
                    .padding(.top, 1)
            }
        }
    }

    private func switchRow(_ title: String, subtitle: String? = nil, isOn: Binding<Bool>, onChange: @escaping () -> Void) -> some View {
        HStack(alignment: .center, spacing: 14) {
            VStack(alignment: .leading, spacing: 2.5) {
                Text(title).font(.system(size: 13))
                if let sub = subtitle {
                    Text(sub).font(.system(size: 11.5)).foregroundColor(.secondary)
                }
            }
            Spacer()
            Toggle("", isOn: isOn)
                .labelsHidden()
                .toggleStyle(.switch)
                .controlSize(.small)
                .tint(accentSwiftUI)
                .onChange(of: isOn.wrappedValue) { onChange() }
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 11)
    }

    private func rowDivider() -> some View {
        Divider().opacity(0.55).padding(.leading, 16)
    }

    private func iconBadge(_ systemName: String, active: Bool) -> some View {
        ZStack {
            RoundedRectangle(cornerRadius: 7, style: .continuous)
                .fill(active ? accentSwiftUI.opacity(0.12) : Color.primary.opacity(0.05))
                .frame(width: 28, height: 28)
            Image(systemName: systemName)
                .font(.system(size: 13, weight: .medium))
                .foregroundColor(active ? accentSwiftUI : .secondary)
        }
    }

    private func shortcutPill(_ key: String, _ desc: String) -> some View {
        HStack(spacing: 4) {
            Text(key)
                .font(.system(size: 10.5, weight: .medium, design: .monospaced))
                .padding(.horizontal, 5).padding(.vertical, 2)
                .background(Color.primary.opacity(0.06))
                .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
            Text(desc)
                .font(.system(size: 11))
                .foregroundColor(.secondary)
        }
    }

    private func statTile(_ title: String, value: String, unit: String, icon: String) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(spacing: 5) {
                Image(systemName: icon).font(.system(size: 11)).foregroundColor(accentSwiftUI)
                Text(title).font(.system(size: 11.5)).foregroundColor(.secondary)
            }
            HStack(alignment: .firstTextBaseline, spacing: 3) {
                Text(value).font(.system(size: 18, weight: .semibold, design: .monospaced))
                Text(unit).font(.system(size: 11)).foregroundColor(.secondary)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    // MARK: - Tab 0: 输入 (Clean Default Landing Page)

    private var inputTab: some View {
        VStack(alignment: .leading, spacing: 20) {
            Text("输入").font(.title2).fontWeight(.semibold)

            settingsSection(title: "拼音方案") {
                VStack(alignment: .leading, spacing: 10) {
                    HStack {
                        Text("输入方案").font(.system(size: 13))
                        Spacer()
                        Picker("", selection: $vm.schema) {
                            Text("全拼").tag(UInt32(0))
                            Text("小鹤双拼").tag(UInt32(1))
                            Text("自然码").tag(UInt32(2))
                            Text("微软双拼").tag(UInt32(3))
                            Text("搜狗双拼").tag(UInt32(4))
                        }
                        .pickerStyle(.segmented)
                        .labelsHidden()
                        .fixedSize()
                        .onChange(of: vm.schema) { vm.pushConfig() }
                    }

                    if vm.schema != 0 && vm.showDoublePinyinMap {
                        Text("声母：V=zh I=ch U=sh  ·  韵母：Q=iu W=ei R=uan T=ue Y=un O=uo P=ie S=ong D=ai F=en G=eng H=ang J=an K=ing L=iang Z=ou X=ia C=ao V=ui B=in N=iao M=ian")
                            .font(.system(size: 11, design: .monospaced))
                            .foregroundColor(.secondary)
                            .padding(10)
                            .background(Color.primary.opacity(0.035))
                            .clipShape(RoundedRectangle(cornerRadius: 7, style: .continuous))
                    }
                }
                .padding(.horizontal, 16).padding(.vertical, 13)

                rowDivider()

                HStack {
                    Text("每页候选数").font(.system(size: 13))
                    Spacer()
                    if vm.schema != 0 {
                        Button(vm.showDoublePinyinMap ? "隐藏键位" : "查看键位") {
                            vm.showDoublePinyinMap.toggle()
                        }.buttonStyle(.borderless).font(.system(size: 12)).foregroundColor(accentSwiftUI)
                            .padding(.trailing, 8)
                    }
                    Stepper("\(vm.pageSize) 个", value: $vm.pageSize, in: 3...9)
                        .font(.system(size: 13))
                        .onChange(of: vm.pageSize) { vm.pushConfig() }
                }
                .padding(.horizontal, 16).padding(.vertical, 11)

                rowDivider()

                switchRow(
                    "跟随 macOS 原生中英与大小写切换",
                    subtitle: "短按 ⇪ Caps Lock 切系统 ABC，长按大写锁定；未组词时 Shift+字母直出大写，单按 Shift 不误切",
                    isOn: $vm.nativeMacSwitching
                ) {
                    AppearanceSettings.shared.nativeMacSwitching = vm.nativeMacSwitching
                    if vm.nativeMacSwitching {
                        EngineBridge.shared.setChineseMode(true, rememberForApp: false)
                    }
                }

                if !vm.nativeMacSwitching {
                    rowDivider()

                    HStack {
                        Text("Shift 切换中英文").font(.system(size: 13))
                        Spacer()
                        Picker("", selection: $vm.shiftMode) {
                            Text("左右均可").tag(UInt32(0))
                            Text("仅左键").tag(UInt32(1))
                            Text("仅右键").tag(UInt32(2))
                            Text("关闭").tag(UInt32(3))
                        }
                        .labelsHidden()
                        .frame(width: 120)
                        .onChange(of: vm.shiftMode) { vm.pushConfig() }
                    }
                    .padding(.horizontal, 16).padding(.vertical, 10)
                }
            }

            settingsSection(title: "输入习惯") {
                switchRow("拼写纠错", subtitle: "自动纠正邻键误触、漏键、多敲与倒序（支持全拼与双拼）", isOn: $vm.typoCorrection) { vm.pushConfig() }
                rowDivider()
                switchRow("逗号句号翻页", subtitle: "输入拼音时按 , 上翻、. 下翻候选页", isOn: $vm.commaPeriodPaging) { vm.pushConfig() }
                rowDivider()
                switchRow("中文标点", subtitle: "按 ⌃. 快速切换中/英文标点；网址与邮箱自动半角直出", isOn: $vm.chinesePunctuation) { vm.pushConfig() }
                rowDivider()
                switchRow("繁体中文输出", subtitle: "按 ⌃⇧F 快速切换简/繁体中文", isOn: $vm.traditionalChinese) { vm.pushConfig() }
                rowDivider()
                switchRow("智能标点", subtitle: "数字后的小数点与冒号自动输出半角", isOn: $vm.smartPunctuation) { vm.pushConfig() }
                rowDivider()
                switchRow("成对引号", subtitle: "中文引号自动左右交替", isOn: $vm.autoPairQuotes) { vm.pushConfig() }
                rowDivider()
                switchRow("中英自动空格", subtitle: "中英文交界处自动保留空格", isOn: $vm.autoSpace) { vm.pushConfig() }
                rowDivider()
                switchRow("以词定字", subtitle: "按 [ 选首字，] 选尾字", isOn: $vm.bracketSelect) { vm.pushConfig() }
                rowDivider()
                switchRow("声形辅助码", subtitle: "拼音末尾输入 ;偏旁 筛选重码（如 li;m → 李）", isOn: $vm.auxCodeEnabled) { vm.pushConfig() }
                rowDivider()
                switchRow("Esc 自动切英文", subtitle: "在终端与代码编辑器中按 Esc 切回英文", isOn: $vm.escAutoEnglish) { vm.pushConfig() }
            }

            HStack(spacing: 12) {
                shortcutPill("⌃.", "中英标点")
                shortcutPill("⌃⇧F", "简繁")
                shortcutPill("⌃Z", "撤销上屏")
                shortcutPill("⇧←→", "句内锁词")
                shortcutPill("⌥↓", "网格")
                Spacer()
            }
            .padding(.horizontal, 4)
            .padding(.top, -10)

            settingsSection(title: "联想与混输") {
                switchRow("中英混输", subtitle: "中文模式下自动识别英文单词", isOn: $vm.englishMixed) { vm.pushConfig() }
                rowDivider()
                switchRow("下一词预测", subtitle: "上屏后提示高频后续词，按数字或 Tab 选词", isOn: $vm.nextWordPrediction) { vm.pushConfig() }
                rowDivider()
                switchRow("Emoji 联想", subtitle: "输入高频词时推荐对应表情", isOn: $vm.emojiSuggestions) { vm.pushConfig() }
            }

            settingsSection(title: "模糊音") {
                Button {
                    vm.showFuzzyGrid.toggle()
                } label: {
                    HStack {
                        Text("模糊音设置").font(.system(size: 13)).foregroundColor(.primary)
                        Spacer()
                        Text(vm.enabledFuzzyCount == 0 ? "已关闭" : "已开启 \(vm.enabledFuzzyCount) 项")
                            .font(.system(size: 12)).foregroundColor(.secondary)
                        Image(systemName: vm.showFuzzyGrid ? "chevron.up" : "chevron.down")
                            .font(.system(size: 11)).foregroundColor(.secondary)
                    }
                    .padding(.horizontal, 14).padding(.vertical, 11)
                    .contentShape(Rectangle())
                }.buttonStyle(.plain)

                if vm.showFuzzyGrid {
                    rowDivider()
                    let fuzzyItems: [(String, UInt32)] = [
                        ("zh = z", 1 << 0), ("ch = c", 1 << 1), ("sh = s", 1 << 2),
                        ("l = n", 1 << 3), ("f = h", 1 << 4), ("r = l", 1 << 5),
                        ("an = ang", 1 << 6), ("en = eng", 1 << 7), ("in = ing", 1 << 8),
                        ("ian = iang", 1 << 9), ("uan = uang", 1 << 10),
                    ]
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 104), spacing: 8)], spacing: 8) {
                        ForEach(fuzzyItems, id: \.1) { label, bit in
                            let on = vm.isFuzzyEnabled(bit)
                            Button { vm.toggleFuzzyBit(bit) } label: {
                                HStack(spacing: 5) {
                                    Image(systemName: on ? "checkmark.circle.fill" : "circle").font(.system(size: 11.5))
                                    Text(label).font(.system(size: 12, weight: on ? .medium : .regular, design: .monospaced))
                                }
                                .frame(maxWidth: .infinity).padding(.vertical, 6)
                                .background(on ? accentSwiftUI.opacity(0.14) : Color.primary.opacity(0.04))
                                .foregroundColor(on ? accentSwiftUI : .primary)
                                .cornerRadius(7)
                            }.buttonStyle(.plain)
                        }
                    }
                    .padding(14)
                }
            }
        }
    }

    // MARK: - Tab 1: 外观

    private var appearanceTab: some View {
        VStack(alignment: .leading, spacing: 20) {
            Text("外观").font(.title2).fontWeight(.semibold)

            // Live Candidate Preview Stage (macOS subtle ambient wallpaper gradient)
            ZStack {
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .fill(
                        LinearGradient(
                            colors: vm.previewDarkMode
                                ? [Color(red: 0.10, green: 0.12, blue: 0.16), Color(red: 0.14, green: 0.15, blue: 0.20)]
                                : [Color(red: 0.92, green: 0.94, blue: 0.97), Color(red: 0.96, green: 0.95, blue: 0.97)],
                            startPoint: .topLeading,
                            endPoint: .bottomTrailing
                        )
                    )
                    .overlay(
                        RoundedRectangle(cornerRadius: 14, style: .continuous)
                            .stroke(Color.primary.opacity(0.07), lineWidth: 0.5)
                    )
                    .frame(height: vm.layout == .vertical ? 248 : 142)

                VStack(alignment: .leading, spacing: 7) {
                    HStack(spacing: 1) {
                        Text("jin'tian'tian'qi")
                            .font(.system(size: 13))
                            .underline(true, color: accentSwiftUI)
                            .foregroundColor(vm.previewDarkMode ? .white.opacity(0.85) : .black.opacity(0.75))
                        Rectangle()
                            .fill(accentSwiftUI)
                            .frame(width: 1.5, height: 15)
                    }
                    .padding(.leading, 4)

                    liveCandidateCard(
                        preedit: "jin'tian'tian'qi",
                        auxHint: nil,
                        items: [
                            FlowCandidateItem(index: 0, text: "今天天气", comment: nil, source: 3),
                            FlowCandidateItem(index: 1, text: "今天", comment: nil, source: 0),
                            FlowCandidateItem(index: 2, text: "今", comment: nil, source: 0),
                            FlowCandidateItem(index: 3, text: "近", comment: nil, source: 0),
                            FlowCandidateItem(index: 4, text: "进", comment: nil, source: 0),
                        ],
                        highlighted: vm.previewHighlightIdx,
                        hasPrev: false, hasNext: true, expandedGrid: false,
                        darkOverride: vm.previewDarkMode,
                        onSelect: { idx in withAnimation(.spring(response: 0.22, dampingFraction: 0.80)) { vm.previewHighlightIdx = idx } },
                        onPage: { _ in }, onExpand: {}
                    )
                }
            }
            .overlay(alignment: .topTrailing) {
                Button {
                    vm.previewDarkMode.toggle()
                } label: {
                    Image(systemName: vm.previewDarkMode ? "sun.max.fill" : "moon.fill")
                        .font(.system(size: 11))
                        .foregroundColor(vm.previewDarkMode ? .white.opacity(0.8) : .secondary)
                        .padding(7)
                        .background((vm.previewDarkMode ? Color.white.opacity(0.12) : Color.white.opacity(0.75)))
                        .clipShape(Circle())
                }
                .buttonStyle(.plain)
                .padding(10)
            }

            settingsSection(title: "视觉风格") {
                HStack(spacing: 8) {
                    ForEach(FlowVisualStyle.allCases) { st in
                        let active = (vm.visualStyle == st)
                        Button {
                            vm.applyVisualPreset(st)
                        } label: {
                            VStack(spacing: 3) {
                                Text(st.title)
                                    .font(.system(size: 12.5, weight: active ? .semibold : .regular))
                                    .foregroundColor(active ? .white : .primary)
                            }
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 8)
                            .background(active ? accentSwiftUI : Color.primary.opacity(0.05))
                            .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                        }.buttonStyle(.plain)
                    }
                }
                .padding(.horizontal, 14).padding(.vertical, 12)

                rowDivider()

                HStack {
                    Text(vm.visualStyle.subtitle).font(.system(size: 11.5)).foregroundColor(.secondary)
                    Spacer()
                    Button("导入皮肤...") { vm.importSkinFile() }.buttonStyle(.bordered).controlSize(.small)
                    Button("导出 JSON") { vm.exportSkinFile() }.buttonStyle(.bordered).controlSize(.small)
                }
                .padding(.horizontal, 14).padding(.vertical, 9)
            }

            settingsSection(title: "主题色") {
                HStack(spacing: 12) {
                    ForEach(FlowThemeStyle.allCases) { style in
                        let selected = !vm.useCustomAccent && vm.theme == style
                        Button {
                            vm.theme = style
                            vm.useCustomAccent = false
                            vm.pushAppearance()
                        } label: {
                            VStack(spacing: 5) {
                                ZStack {
                                    Circle().fill(Color(nsColor: style.accentColor)).frame(width: 28, height: 28)
                                    if selected {
                                        Circle().stroke(Color.primary.opacity(0.6), lineWidth: 2).frame(width: 34, height: 34)
                                        Image(systemName: "checkmark").font(.system(size: 11, weight: .bold)).foregroundColor(.white)
                                    }
                                }
                                Text(style.title).font(.system(size: 11)).foregroundColor(selected ? .primary : .secondary)
                            }
                            .frame(maxWidth: .infinity)
                        }.buttonStyle(.plain)
                    }
                }
                .padding(14)

                rowDivider()

                HStack {
                    Text("自定义强调色").font(.system(size: 13))
                    Spacer()
                    ColorPicker("", selection: $vm.customColor, supportsOpacity: false)
                        .labelsHidden()
                        .onChange(of: vm.customColor) {
                            vm.useCustomAccent = true
                            vm.pushAppearance()
                        }
                    Toggle("", isOn: $vm.useCustomAccent)
                        .labelsHidden().toggleStyle(.switch).controlSize(.small).tint(accentSwiftUI)
                        .onChange(of: vm.useCustomAccent) { vm.pushAppearance() }
                }
                .padding(.horizontal, 14).padding(.vertical, 10)
            }

            settingsSection(title: "候选窗样式") {
                HStack {
                    Text("明暗模式").font(.system(size: 13))
                    Spacer()
                    Picker("", selection: $vm.appearanceMode) {
                        ForEach(FlowAppearanceMode.allCases) { m in Text(m.title).tag(m) }
                    }
                    .pickerStyle(.segmented).labelsHidden().frame(width: 240)
                    .onChange(of: vm.appearanceMode) {
                        vm.pushAppearance()
                        if vm.appearanceMode == .dark { vm.previewDarkMode = true }
                        else if vm.appearanceMode == .light { vm.previewDarkMode = false }
                    }
                }
                .padding(.horizontal, 14).padding(.vertical, 10)

                rowDivider()

                HStack {
                    Text("排列方向").font(.system(size: 13))
                    Spacer()
                    Picker("", selection: $vm.layout) {
                        Text("横排").tag(FlowLayoutMode.horizontal)
                        Text("竖排").tag(FlowLayoutMode.vertical)
                    }
                    .pickerStyle(.segmented).labelsHidden().frame(width: 160)
                    .onChange(of: vm.layout) { vm.pushAppearance() }
                }
                .padding(.horizontal, 14).padding(.vertical, 10)

                rowDivider()

                HStack {
                    Text("字号").font(.system(size: 13)).frame(width: 72, alignment: .leading)
                    Slider(value: $vm.fontSize, in: 13...21, step: 0.5).tint(accentSwiftUI)
                        .onChange(of: vm.fontSize) { vm.pushAppearance() }
                    Text(String(format: "%.1f", vm.fontSize)).font(.system(size: 12, design: .monospaced)).foregroundColor(.secondary).frame(width: 38, alignment: .trailing)
                }
                .padding(.horizontal, 14).padding(.vertical, 9)

                rowDivider()

                HStack {
                    Text("圆角").font(.system(size: 13)).frame(width: 72, alignment: .leading)
                    Slider(value: $vm.cornerRadius, in: 6...16, step: 1).tint(accentSwiftUI)
                        .onChange(of: vm.cornerRadius) { vm.pushAppearance() }
                    Text("\(Int(vm.cornerRadius)) px").font(.system(size: 12, design: .monospaced)).foregroundColor(.secondary).frame(width: 38, alignment: .trailing)
                }
                .padding(.horizontal, 14).padding(.vertical, 9)

                rowDivider()

                HStack {
                    Text("不透明度").font(.system(size: 13)).frame(width: 72, alignment: .leading)
                    Slider(value: $vm.panelOpacity, in: 0.78...1.0, step: 0.01).tint(accentSwiftUI)
                        .onChange(of: vm.panelOpacity) { vm.pushAppearance() }
                    Text("\(Int(vm.panelOpacity * 100))%").font(.system(size: 12, design: .monospaced)).foregroundColor(.secondary).frame(width: 38, alignment: .trailing)
                }
                .padding(.horizontal, 14).padding(.vertical, 9)

                rowDivider()

                HStack {
                    Text("序号样式").font(.system(size: 13))
                    Spacer()
                    Picker("", selection: $vm.numberStyle) {
                        ForEach(FlowNumberStyle.allCases) { ns in Text(ns.title).tag(ns) }
                    }
                    .pickerStyle(.segmented).labelsHidden().frame(width: 240)
                    .onChange(of: vm.numberStyle) { vm.pushAppearance() }
                }
                .padding(.horizontal, 14).padding(.vertical, 10)

                rowDivider()

                switchRow("显示顶部拼音栏", isOn: $vm.showPreeditInPanel) { vm.pushAppearance() }
            }

            settingsSection(title: "社区精选皮肤与分享", footer: "支持一键套用社区 JSON 皮肤，或直接复制/粘贴皮肤 JSON 字符串分享给好友。") {
                let presets: [(String, Color, String)] = [
                    ("Claude 暖纸", Color(red: 0.80, green: 0.47, blue: 0.36), #"{"appearanceMode":0,"cornerRadius":12,"customB":0.36,"customG":0.47,"customR":0.80,"fontSize":15.5,"layout":0,"numberStyle":0,"panelOpacity":0.99,"showPreeditInPanel":true,"theme":5,"useCustomAccent":false,"visualStyle":5}"#),
                    ("北欧霜蓝", Color(red: 0.37, green: 0.63, blue: 0.76), #"{"appearanceMode":0,"cornerRadius":12,"customB":0.76,"customG":0.63,"customR":0.37,"fontSize":15.5,"layout":0,"numberStyle":1,"panelOpacity":0.93,"showPreeditInPanel":true,"theme":1,"useCustomAccent":true,"visualStyle":0}"#),
                    ("抹茶宣纸", Color(red: 0.36, green: 0.54, blue: 0.35), #"{"appearanceMode":0,"cornerRadius":10,"customB":0.35,"customG":0.54,"customR":0.36,"fontSize":15.5,"layout":0,"numberStyle":2,"panelOpacity":0.99,"showPreeditInPanel":true,"theme":0,"useCustomAccent":true,"visualStyle":3}"#),
                    ("极夜极客", Color(red: 0.25, green: 0.60, blue: 0.95), #"{"appearanceMode":2,"cornerRadius":6,"customB":0.95,"customG":0.60,"customR":0.25,"fontSize":14.5,"layout":0,"numberStyle":0,"panelOpacity":0.95,"showPreeditInPanel":false,"theme":2,"useCustomAccent":true,"visualStyle":4}"#),
                    ("绯樱胶囊", Color(red: 0.93, green: 0.36, blue: 0.54), #"{"appearanceMode":0,"cornerRadius":14,"customB":0.54,"customG":0.36,"customR":0.93,"fontSize":16.0,"layout":0,"numberStyle":0,"panelOpacity":0.96,"showPreeditInPanel":true,"theme":3,"useCustomAccent":false,"visualStyle":1}"#),
                ]
                HStack(spacing: 8) {
                    ForEach(presets, id: \.0) { name, swatch, json in
                        Button {
                            vm.applyCommunitySkin(name: name, json: json)
                        } label: {
                            HStack(spacing: 5) {
                                Circle().fill(swatch).frame(width: 9, height: 9)
                                Text(name).font(.system(size: 11.5, weight: .medium)).lineLimit(1)
                            }
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 7).padding(.horizontal, 6)
                            .background(Color.primary.opacity(0.045))
                            .clipShape(RoundedRectangle(cornerRadius: 7, style: .continuous))
                        }.buttonStyle(.plain)
                    }
                }
                .padding(14)

                rowDivider()

                HStack(spacing: 8) {
                    Button("复制 JSON 皮肤") { vm.copySkinJSONToClipboard() }.buttonStyle(.bordered).controlSize(.small)
                    Button("从剪贴板导入") { vm.importSkinJSONFromClipboard() }.buttonStyle(.bordered).controlSize(.small)
                    Spacer()
                    Button("导出 .json...") { vm.exportSkinFile() }.buttonStyle(.borderless).font(.system(size: 12)).foregroundColor(.secondary)
                    Button("导入 .json...") { vm.importSkinFile() }.buttonStyle(.borderless).font(.system(size: 12)).foregroundColor(.secondary)
                }
                .padding(.horizontal, 14).padding(.vertical, 10)
            }
        }
    }

    // MARK: - Tab 2: 词库

    private var lexiconTab: some View {
        VStack(alignment: .leading, spacing: 20) {
            HStack {
                VStack(alignment: .leading, spacing: 2) {
                    Text("词库").font(.title2).fontWeight(.semibold)
                    Text("共载入 \(vm.formatCount(vm.stats.entries)) 词条")
                        .font(.system(size: 12)).foregroundColor(.secondary)
                }
                Spacer()
                Button("打开词库文件夹") {
                    let packsDir = (EngineBridge.resolveUserDir() as NSString).appendingPathComponent("packs")
                    try? FileManager.default.createDirectory(atPath: packsDir, withIntermediateDirectories: true)
                    NSWorkspace.shared.open(URL(fileURLWithPath: packsDir, isDirectory: true))
                }.buttonStyle(.bordered)
                Button("导出备份") { vm.exportUserBackup() }.buttonStyle(.bordered)
            }

            // Drag & Drop Zone
            VStack(spacing: 8) {
                Image(systemName: "arrow.down.doc").font(.system(size: 22))
                    .foregroundColor(vm.isDropTargeted ? accentSwiftUI : .secondary)
                Text("拖入词库文件导入").font(.system(size: 13.5, weight: .medium))
                Text("支持 .scel · .dict.yaml · .txt / .tsv（纯中文自动注音）")
                    .font(.system(size: 11.5)).foregroundColor(.secondary)
                HStack(spacing: 8) {
                    Button("导入为词库包...") { pickAndImport(asPack: true) }
                        .buttonStyle(.borderedProminent).tint(accentSwiftUI).controlSize(.small)
                    Button("合并到个人词典...") { pickAndImport(asPack: false) }
                        .buttonStyle(.bordered).controlSize(.small)
                }.padding(.top, 2)
            }
            .frame(maxWidth: .infinity).padding(.vertical, 16)
            .background(vm.isDropTargeted ? accentSwiftUI.opacity(0.08) : Color(nsColor: .controlBackgroundColor))
            .overlay(RoundedRectangle(cornerRadius: 10).strokeBorder(vm.isDropTargeted ? accentSwiftUI : Color.primary.opacity(0.14), style: StrokeStyle(lineWidth: 1.2, dash: [5, 4])))
            .cornerRadius(10)
            .onDrop(of: [.fileURL], isTargeted: $vm.isDropTargeted) { providers in
                for provider in providers {
                    _ = provider.loadObject(ofClass: URL.self) { url, _ in
                        if let url = url {
                            DispatchQueue.main.async { vm.importLexiconFile(url: url, asPack: true) }
                        }
                    }
                }
                return true
            }

            settingsSection(title: "场景自适应词库权重", footer: "根据前台应用与光标前语境自动强化医学/编程/法律/财经/科研词包权重（写代码时自动强化中英混输，日常聊天零干扰）。") {
                switchRow("启用场景自适应权重", subtitle: "当前识别：\(vm.activeContextLabel)", isOn: $vm.contextAdaptivePacks) {
                    vm.pushContextAdaptive()
                }
            }

            // Mounted Packs Manager (directly visible below dropzone)
            let userPacksCount = vm.packs.filter { !$0.isSystem }.count
            settingsSection(title: "已安装词库（\(userPacksCount) 个扩展词包）") {
                ForEach(vm.packs) { pack in
                    HStack(spacing: 12) {
                        iconBadge(pack.isSystem ? "book.closed" : "books.vertical", active: pack.enabled)
                        VStack(alignment: .leading, spacing: 2) {
                            HStack(spacing: 6) {
                                Text(pack.name).font(.system(size: 13, weight: .medium))
                                if pack.isSystem {
                                    Text("内置").font(.system(size: 10.5))
                                        .padding(.horizontal, 5).padding(.vertical, 1)
                                        .background(Color.primary.opacity(0.06)).foregroundColor(.secondary)
                                        .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
                                } else if let badge = vm.domainBadgeTitle(pack.domainTag) {
                                    Text(badge).font(.system(size: 10.5, weight: .medium))
                                        .padding(.horizontal, 5).padding(.vertical, 1)
                                        .background(accentSwiftUI.opacity(0.14)).foregroundColor(accentSwiftUI)
                                        .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
                                }
                            }
                            Text("\(vm.formatCount(pack.entryCount)) 词条")
                                .font(.system(size: 11.5)).foregroundColor(.secondary)
                        }
                        Spacer()
                        if !pack.isSystem {
                            Toggle("", isOn: Binding(
                                get: { pack.enabled },
                                set: { val in
                                    _ = EngineBridge.shared.setPackEnabled(id: pack.id, enabled: val)
                                    FlowNotifications.broadcastSettingsChanged()
                                    vm.packs = EngineBridge.shared.listPacks()
                                    vm.stats = EngineBridge.shared.getStats()
                                }
                            )).labelsHidden().toggleStyle(.switch).controlSize(.small).tint(accentSwiftUI)
                            Button(role: .destructive) {
                                _ = EngineBridge.shared.removePack(id: pack.id)
                                FlowNotifications.broadcastSettingsChanged()
                                vm.packs = EngineBridge.shared.listPacks()
                                vm.stats = EngineBridge.shared.getStats()
                                vm.showStatus("已移除「\(pack.name)」")
                            } label: {
                                Image(systemName: "trash").font(.system(size: 12.5))
                            }.buttonStyle(.borderless).foregroundColor(.secondary)
                        }
                    }
                    .padding(.horizontal, 16).padding(.vertical, 10)
                    if pack.id != vm.packs.last?.id { rowDivider() }
                }
                if userPacksCount == 0 {
                    rowDivider()
                    Text("将专业词库（如医学、编程、法律）拖入上方，或在下方一键按需安装。")
                        .font(.system(size: 11.5)).foregroundColor(.secondary)
                        .padding(.horizontal, 16).padding(.vertical, 10)
                }
            }

            // Online Curated Specialty Lexicon Store (on-demand download/compile)
            settingsSection(title: "精选专业词库（按需安装）", footer: "基础安装包保持精简；按需安装的词库将保存在个人目录，软件升级不会丢失。") {
                ForEach(CuratedPackItem.catalog) { item in
                    let installed = vm.isCuratedInstalled(item)
                    let busy = (vm.downloadingPackId == item.id)
                    HStack(spacing: 12) {
                        iconBadge(item.icon, active: installed)
                        VStack(alignment: .leading, spacing: 2) {
                            Text(item.name).font(.system(size: 13, weight: .medium))
                            Text(item.subtitle).font(.system(size: 11.5)).foregroundColor(.secondary)
                        }
                        Spacer()
                        if busy {
                            ProgressView().controlSize(.small)
                        } else if installed {
                            HStack(spacing: 6) {
                                Text("已安装")
                                    .font(.system(size: 11, weight: .medium))
                                    .foregroundColor(accentSwiftUI)
                                    .padding(.horizontal, 7).padding(.vertical, 3)
                                    .background(accentSwiftUI.opacity(0.11))
                                    .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                                Button("重装更新") { vm.reinstallCuratedPack(item) }
                                    .buttonStyle(.bordered)
                                    .controlSize(.small)
                                    .disabled(vm.downloadingPackId != nil)
                            }
                        } else {
                            Button("安装") { vm.installCuratedPack(item) }
                                .buttonStyle(.bordered)
                                .controlSize(.small)
                                .disabled(vm.downloadingPackId != nil)
                        }
                    }
                    .padding(.horizontal, 16).padding(.vertical, 10)
                    if item.id != CuratedPackItem.catalog.last?.id { rowDivider() }
                }
            }

            settingsSection(title: "手动添加词条") {
                HStack(spacing: 8) {
                    TextField("词条", text: $vm.newWordText).textFieldStyle(.roundedBorder)
                    TextField("拼音（可留空自动注音）", text: $vm.newWordPinyin).textFieldStyle(.roundedBorder)
                    Button("添加") { vm.addQuickWord() }
                        .buttonStyle(.borderedProminent).tint(accentSwiftUI).controlSize(.regular)
                }
                .padding(14)
            }

            settingsSection(title: "个人词典（\(vm.userWords.count) 条）") {
                HStack(spacing: 8) {
                    TextField("搜索词条或拼音...", text: $vm.userWordQuery)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: vm.userWordQuery) { vm.refreshUserWords() }
                    Picker("", selection: $vm.userWordSortMode) {
                        Text("按频次").tag(0)
                        Text("按最近").tag(1)
                    }
                    .pickerStyle(.segmented).labelsHidden().frame(width: 112)
                    .onChange(of: vm.userWordSortMode) { vm.refreshUserWords() }
                    Button("清理低频词") { vm.pruneStaleWords() }.buttonStyle(.bordered).controlSize(.regular)
                }
                .padding(.horizontal, 16).padding(.vertical, 12)

                if vm.userWords.isEmpty {
                    rowDivider()
                    Text("日常打字积累的常用词将显示在这里。")
                        .font(.system(size: 12)).foregroundColor(.secondary)
                        .padding(.horizontal, 14).padding(.vertical, 12)
                } else {
                    ForEach(vm.userWords.prefix(25)) { item in
                        rowDivider()
                        HStack {
                            Text(item.word).font(.system(size: 13, weight: .medium))
                            Text(item.pinyin).font(.system(size: 11.5, design: .monospaced)).foregroundColor(.secondary)
                            Spacer()
                            Button {
                                _ = EngineBridge.shared.setUserWordPinned(pinyin: item.pinyin, word: item.word, pinned: !item.pinned)
                                vm.refreshUserWords()
                            } label: {
                                Image(systemName: item.pinned ? "pin.fill" : "pin")
                                    .font(.system(size: 11.5))
                                    .foregroundColor(item.pinned ? accentSwiftUI : .secondary)
                            }.buttonStyle(.borderless)
                            Button(role: .destructive) {
                                _ = EngineBridge.shared.deleteUserWord(pinyin: item.pinyin, word: item.word)
                                vm.refreshUserWords()
                            } label: {
                                Image(systemName: "trash").font(.system(size: 11.5))
                            }.buttonStyle(.borderless).foregroundColor(.secondary)
                        }
                        .padding(.horizontal, 14).padding(.vertical, 8)
                    }
                }
            }

            if !vm.blockedWords.isEmpty {
                settingsSection(title: "已屏蔽词条（\(vm.blockedWords.count) 条）") {
                    ForEach(vm.blockedWords) { bw in
                        HStack {
                            Text(bw.word).font(.system(size: 13))
                            Text(bw.pinyin).font(.system(size: 11.5)).foregroundColor(.secondary)
                            Spacer()
                            Button("恢复") {
                                _ = EngineBridge.shared.unblockWord(pinyin: bw.pinyin, word: bw.word)
                                vm.refreshUserWords()
                            }.buttonStyle(.bordered).controlSize(.small)
                        }
                        .padding(.horizontal, 14).padding(.vertical, 8)
                        if bw.id != vm.blockedWords.last?.id { rowDivider() }
                    }
                }
            }
        }
    }

    // MARK: - Tab 3: 短语与规则 (Merged Cleanly)

    private var rulesTab: some View {
        VStack(alignment: .leading, spacing: 20) {
            HStack {
                Text("短语与规则").font(.title2).fontWeight(.semibold)
                Spacer()
                Picker("", selection: $vm.rulesSubTab) {
                    Text("自定义短语").tag(0)
                    Text("应用默认模式").tag(1)
                }
                .pickerStyle(.segmented).labelsHidden().frame(width: 210)
            }

            if vm.rulesSubTab == 0 {
                settingsSection(title: "添加短语") {
                    VStack(alignment: .leading, spacing: 10) {
                        HStack(spacing: 8) {
                            TextField("触发码（如 rq）", text: $vm.newSnippetCode).textFieldStyle(.roundedBorder).frame(width: 150)
                            TextField("展开内容（如 {{YYYY}}-{{MM}}-{{DD}}）", text: $vm.newSnippetExpansion).textFieldStyle(.roundedBorder)
                            Button("添加") { vm.addSnippet() }.buttonStyle(.borderedProminent).tint(accentSwiftUI)
                        }
                        HStack(spacing: 6) {
                            Text("快捷变量：").font(.system(size: 11.5)).foregroundColor(.secondary)
                            ForEach([("日期", "{{YYYY}}-{{MM}}-{{DD}}"), ("时间", "{{HH}}:{{mm}}"), ("星期", "{{WEEK}}")], id: \.0) { label, token in
                                Button(label) { vm.insertVariable(token) }.buttonStyle(.bordered).controlSize(.mini)
                            }
                            Spacer()
                            Toggle("动态模板", isOn: $vm.newSnippetDynamic).toggleStyle(.switch).controlSize(.mini).tint(accentSwiftUI)
                        }
                    }
                    .padding(14)
                }

                settingsSection(title: "已配置短语（\(vm.snippets.count) 条）") {
                    if vm.snippets.isEmpty {
                        Text("暂无自定义短语").font(.system(size: 12)).foregroundColor(.secondary).padding(14)
                    } else {
                        ForEach(vm.snippets) { s in
                            HStack(spacing: 10) {
                                Text(s.code)
                                    .font(.system(size: 12, weight: .semibold, design: .monospaced))
                                    .padding(.horizontal, 7).padding(.vertical, 2)
                                    .background(accentSwiftUI.opacity(0.12)).foregroundColor(accentSwiftUI).cornerRadius(5)
                                Text(s.expansion).font(.system(size: 13)).lineLimit(1)
                                Spacer()
                                Button(role: .destructive) {
                                    _ = EngineBridge.shared.deleteSnippet(code: s.code, expansion: s.expansion)
                                    vm.snippets = EngineBridge.shared.listSnippets()
                                } label: { Image(systemName: "trash").font(.system(size: 12)) }
                                    .buttonStyle(.borderless).foregroundColor(.secondary)
                            }
                            .padding(.horizontal, 14).padding(.vertical, 9)
                            if s.id != vm.snippets.last?.id { rowDivider() }
                        }
                    }
                }
            } else {
                settingsSection(title: "添加应用规则", footer: "切换至指定应用时自动切换中/英文状态。") {
                    HStack(spacing: 8) {
                        Button("选择应用...") { vm.pickAppForRule() }.buttonStyle(.bordered)
                        TextField("或输入 Bundle ID", text: $vm.newAppBundleId).textFieldStyle(.roundedBorder)
                        Picker("", selection: $vm.newAppChineseMode) {
                            Text("默认英文").tag(false)
                            Text("默认中文").tag(true)
                        }.labelsHidden().frame(width: 96)
                        Button("添加") { vm.addAppRule() }.buttonStyle(.borderedProminent).tint(accentSwiftUI)
                    }
                    .padding(14)
                }

                settingsSection(title: "已配置应用（\(vm.appRules.count) 个）") {
                    if vm.appRules.isEmpty {
                        Text("暂无应用规则").font(.system(size: 12)).foregroundColor(.secondary).padding(14)
                    } else {
                        ForEach(vm.appRules) { r in
                            HStack {
                                Text(r.bundleId).font(.system(size: 12.5, design: .monospaced))
                                Spacer()
                                Picker("", selection: Binding(
                                    get: { r.chineseMode },
                                    set: { val in
                                        EngineBridge.shared.setAppModeRule(bundleId: r.bundleId, chineseMode: val)
                                        vm.appRules = EngineBridge.shared.listAppModes()
                                    }
                                )) {
                                    Text("英文").tag(false)
                                    Text("中文").tag(true)
                                }.pickerStyle(.segmented).labelsHidden().frame(width: 110)
                                Button(role: .destructive) {
                                    EngineBridge.shared.deleteAppModeRule(bundleId: r.bundleId)
                                    vm.appRules = EngineBridge.shared.listAppModes()
                                } label: { Image(systemName: "trash").font(.system(size: 12)) }
                                    .buttonStyle(.borderless).foregroundColor(.secondary)
                            }
                            .padding(.horizontal, 14).padding(.vertical, 9)
                            if r.id != vm.appRules.last?.id { rowDivider() }
                        }
                    }
                }
            }
        }
    }

    // MARK: - Tab 4: 高级

    private var advancedTab: some View {
        VStack(alignment: .leading, spacing: 20) {
            Text("高级").font(.title2).fontWeight(.semibold)

            settingsSection(title: "本地输入统计", footer: "仅记录本地计数，不保存具体输入内容，绝不上传。") {
                HStack(spacing: 12) {
                    statTile("今日输入", value: "\(vm.typingStats.todayChars)", unit: "字", icon: "sun.max")
                    Divider().frame(height: 32).opacity(0.5)
                    statTile("累计输入", value: vm.formatCount(vm.typingStats.totalChars), unit: "字", icon: "character.cursor.ibeam")
                    Divider().frame(height: 32).opacity(0.5)
                    statTile("纠错救回", value: "\(vm.typingStats.typoRescues)", unit: "次", icon: "wand.and.stars")
                    Divider().frame(height: 32).opacity(0.5)
                    statTile("自动造词", value: "\(vm.typingStats.autoPhrases)", unit: "条", icon: "sparkles")
                }
                .padding(.horizontal, 16).padding(.vertical, 14)

                rowDivider()

                HStack {
                    Text(CoreMLRerankerBridge.shared.statusDescription)
                        .font(.system(size: 11.5)).foregroundColor(.secondary)
                    Spacer()
                    Button("重置统计") { vm.resetTypingStats() }.buttonStyle(.borderless).font(.system(size: 12)).foregroundColor(.secondary)
                }
                .padding(.horizontal, 16).padding(.vertical, 9)
            }

            settingsSection(title: "个人数据目录", footer: "存放 user.db、扩展词包与配置文件；可指向 iCloud Drive 或自定义目录（与 Windows 端完全一致）。") {
                VStack(alignment: .leading, spacing: 8) {
                    Text(vm.userDataDir)
                        .font(.system(size: 11.5, design: .monospaced))
                        .foregroundColor(.secondary)
                        .lineLimit(2)
                        .textSelection(.enabled)
                    HStack(spacing: 8) {
                        Button("更改目录...") { vm.pickCustomDataDirectory() }.buttonStyle(.bordered).controlSize(.small)
                        Button("在 Finder 中打开") { vm.openUserDataDirectory() }.buttonStyle(.bordered).controlSize(.small)
                        if vm.isUsingCustomDataDir {
                            Button("恢复默认") { vm.resetCustomDataDirectory() }.buttonStyle(.borderless).font(.system(size: 12)).foregroundColor(.secondary)
                        }
                        Spacer()
                    }
                }
                .padding(14)
            }

            settingsSection(title: "多端无感同步（CRDT）", footer: "基于 CRDT + 删除墓碑算法，通过 iCloud Drive / OneDrive / 任意网盘目录自动合并词库、频次、短语与屏蔽词，无变更零磁盘写入。") {
                VStack(alignment: .leading, spacing: 10) {
                    HStack(spacing: 8) {
                        TextField("同步目录路径", text: $vm.syncDir)
                            .textFieldStyle(.roundedBorder)
                            .onSubmit { vm.pushSyncConfig() }
                        Button("选择...") { vm.pickSyncDirectory() }.buttonStyle(.bordered)
                        Button("同步外观") { vm.syncAppearanceWithCloud() }.buttonStyle(.bordered)
                        Button("立即同步") { vm.runCrdtSync() }.buttonStyle(.borderedProminent).tint(accentSwiftUI)
                    }
                    HStack(spacing: 8) {
                        Button {
                            vm.bindICloudDrive()
                        } label: {
                            Label("一键绑定 iCloud Drive", systemImage: "icloud.and.arrow.up")
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                        if !EngineBridge.isICloudDriveAvailable() {
                            Text("未检测到本地 iCloud Drive 目录，绑定后将自动创建")
                                .font(.system(size: 11)).foregroundColor(.secondary)
                        }
                        Spacer()
                    }
                }
                .padding(14)

                rowDivider()

                switchRow("后台静默自动同步", subtitle: "闲置时按间隔增量同步，无变更直接跳过零写入", isOn: $vm.autoSyncEnabled) {
                    vm.pushSyncConfig()
                }

                if vm.autoSyncEnabled {
                    rowDivider()
                    HStack {
                        Text("同步检查间隔").font(.system(size: 13))
                        Spacer()
                        Picker("", selection: $vm.autoSyncInterval) {
                            Text("5 分钟").tag(UInt32(5))
                            Text("15 分钟").tag(UInt32(15))
                            Text("30 分钟").tag(UInt32(30))
                        }
                        .pickerStyle(.segmented)
                        .labelsHidden()
                        .frame(width: 210)
                        .onChange(of: vm.autoSyncInterval) { vm.pushSyncConfig() }
                    }
                    .padding(.horizontal, 16).padding(.vertical, 10)
                }

                if !vm.lastSyncSummary.isEmpty {
                    rowDivider()
                    Text(vm.lastSyncSummary).font(.system(size: 11.5)).foregroundColor(.secondary)
                        .padding(.horizontal, 16).padding(.vertical, 9)
                }
            }

            settingsSection(title: "AI 快捷增强（可选 · 默认离线）", footer: "坚守“日常输入 100% 离线零上报”底线：仅在开启且你主动按下 ⌃⌥A 时对选中或刚上屏的文本触发润色、互译或专业模板；API Key 仅存本机钥匙串，绝不参与多端同步。") {
                switchRow("启用 AI 快捷增强（⌃⌥A 唤出）", subtitle: "支持本地 Ollama（零离机）或自带 Key 自定义 API", isOn: $vm.aiEnabled) {
                    vm.pushAIConfig()
                }
                if vm.aiEnabled {
                    rowDivider()
                    HStack {
                        Text("服务后端").font(.system(size: 13))
                        Spacer()
                        Picker("", selection: Binding(
                            get: { vm.aiProvider },
                            set: { vm.switchAIProvider($0) }
                        )) {
                            ForEach(AIProviderKind.allCases) { p in Text(p.title).tag(p) }
                        }
                        .pickerStyle(.segmented).labelsHidden().frame(width: 280)
                    }
                    .padding(.horizontal, 16).padding(.vertical, 10)

                    rowDivider()
                    VStack(alignment: .leading, spacing: 8) {
                        HStack(spacing: 8) {
                            Text("接口地址").font(.system(size: 12.5)).frame(width: 60, alignment: .leading)
                            TextField("http://127.0.0.1:11434/api/chat", text: $vm.aiEndpoint)
                                .textFieldStyle(.roundedBorder)
                                .onSubmit { vm.pushAIConfig() }
                        }
                        HStack(spacing: 8) {
                            Text("模型名称").font(.system(size: 12.5)).frame(width: 60, alignment: .leading)
                            TextField("qwen2.5:7b / gpt-4o-mini", text: $vm.aiModel)
                                .textFieldStyle(.roundedBorder)
                                .onSubmit { vm.pushAIConfig() }
                        }
                        if vm.aiProvider == .openaiCompatible {
                            HStack(spacing: 8) {
                                Text("API Key").font(.system(size: 12.5)).frame(width: 60, alignment: .leading)
                                SecureField("sk-...（仅存本机钥匙串，绝不同步）", text: $vm.aiApiKey)
                                    .textFieldStyle(.roundedBorder)
                                    .onSubmit { vm.pushAIConfig() }
                            }
                        }
                        HStack(spacing: 8) {
                            Button("保存配置") { vm.pushAIConfig(); vm.showStatus("AI 配置已保存") }
                                .buttonStyle(.bordered).controlSize(.small)
                            if vm.isTestingAI {
                                ProgressView().controlSize(.small)
                            } else {
                                Button("测试连接") { vm.testAIConnection() }
                                    .buttonStyle(.borderedProminent).tint(accentSwiftUI).controlSize(.small)
                            }
                            if !vm.aiTestStatus.isEmpty {
                                Text(vm.aiTestStatus).font(.system(size: 11.5)).foregroundColor(.secondary).lineLimit(1)
                            }
                            Spacer()
                        }
                    }
                    .padding(14)
                }
            }

            settingsSection(title: "实验与隐私") {
                switchRow("剪贴板历史", subtitle: "仅保存在内存，输入 jqb 快速粘贴", isOn: $vm.clipboardEnabled) { vm.pushConfig() }
                rowDivider()
                switchRow("长句语义重排", subtitle: "本地辅助优化长句通顺度", isOn: $vm.rerankerEnabled) { vm.pushConfig() }
            }

            settingsSection(title: "软件更新与诊断", footer: "诊断包仅包含系统版本、配置与崩溃堆栈日志，绝不包含个人词库或任何输入文本。") {
                HStack {
                    VStack(alignment: .leading, spacing: 2) {
                        Text("当前版本 v0.23.0").font(.system(size: 13))
                        if !vm.updateStatusText.isEmpty {
                            Text(vm.updateStatusText).font(.system(size: 11.5)).foregroundColor(.secondary)
                        }
                    }
                    Spacer()
                    if let relURL = vm.latestReleaseURL, let url = URL(string: relURL) {
                        Button("前往下载") { NSWorkspace.shared.open(url) }
                            .buttonStyle(.borderedProminent).tint(accentSwiftUI).controlSize(.small)
                    }
                    if vm.isCheckingUpdate {
                        ProgressView().controlSize(.small)
                    } else {
                        Button("检查更新") { vm.checkForUpdates() }.buttonStyle(.bordered).controlSize(.small)
                    }
                }
                .padding(.horizontal, 16).padding(.vertical, 11)

                rowDivider()

                HStack {
                    VStack(alignment: .leading, spacing: 2) {
                        Text("本地崩溃日志与诊断导出").font(.system(size: 13))
                        Text(vm.crashLogCount > 0 ? "检测到 \(vm.crashLogCount) 份历史崩溃记录" : "运行稳定，暂无崩溃记录")
                            .font(.system(size: 11.5)).foregroundColor(.secondary)
                    }
                    Spacer()
                    Button("日志目录") {
                        NSWorkspace.shared.open(DiagnosticsManager.shared.logsDirectory)
                    }.buttonStyle(.bordered).controlSize(.small)
                    Button("导出诊断包 (.zip)") {
                        vm.exportDiagnosticsZip()
                    }.buttonStyle(.bordered).controlSize(.small)
                }
                .padding(.horizontal, 16).padding(.vertical, 11)

                rowDivider()

                HStack {
                    Text("首次安装引导向导").font(.system(size: 13))
                    Spacer()
                    Button("重新打开向导") {
                        vm.onboardingStep = 0
                        vm.showOnboarding = true
                    }.buttonStyle(.bordered).controlSize(.small)
                }
                .padding(.horizontal, 16).padding(.vertical, 11)
            }

            settingsSection(title: "打字测试") {
                VStack(alignment: .leading, spacing: 10) {
                    HStack {
                        TextField("输入拼音测试当前配置（回车上屏）", text: Binding(
                            get: { vm.playgroundRawInput },
                            set: { vm.runPlaygroundInput($0) }
                        ))
                        .textFieldStyle(.roundedBorder)
                        .onSubmit { vm.playgroundCommitTop() }
                        if !vm.playgroundCommitted.isEmpty || !vm.playgroundRawInput.isEmpty {
                            Button("清空") { vm.playgroundClearAll() }.buttonStyle(.bordered).controlSize(.small)
                        }
                    }
                    if !vm.playgroundCommitted.isEmpty {
                        Text(vm.playgroundCommitted)
                            .font(.system(size: 13.5))
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .padding(8)
                            .background(Color.primary.opacity(0.04))
                            .cornerRadius(6)
                    }
                    if let resp = vm.playgroundResponse, !resp.candidates.isEmpty {
                        liveCandidateCard(
                            preedit: resp.preeditDisplay ?? vm.playgroundRawInput,
                            auxHint: resp.auxHint,
                            items: resp.candidates,
                            highlighted: resp.highlightedIndex,
                            hasPrev: resp.hasPrevPage,
                            hasNext: resp.hasNextPage,
                            expandedGrid: resp.expandedGrid,
                            darkOverride: nil,
                            onSelect: { vm.playgroundSelect($0) },
                            onPage: { vm.playgroundPage($0) },
                            onExpand: { vm.playgroundToggleGrid() }
                        )
                    }
                }
                .padding(14)
            }
        }
    }

    // MARK: - Candidate Preview Card

    private func liveCandidateCard(
        preedit: String,
        auxHint: String?,
        items: [FlowCandidateItem],
        highlighted: Int,
        hasPrev: Bool,
        hasNext: Bool,
        expandedGrid: Bool,
        darkOverride: Bool?,
        onSelect: @escaping (Int) -> Void,
        onPage: @escaping (Int32) -> Void,
        onExpand: @escaping () -> Void
    ) -> some View {
        let isDark = darkOverride ?? (NSApp.effectiveAppearance.bestMatch(from: [.darkAqua, .aqua]) == .darkAqua)
        let st = vm.visualStyle
        let isFloatingPill = (st == .wechatFresh && vm.layout == .horizontal && !expandedGrid)
        let isKeycap = (st == .minimalFlat)
        let isSerif = (st == .warmPaper || st == .claudeEditorial)
        let cardBg: Color = {
            switch st {
            case .macOSNative:
                return isDark ? Color(red: 0.13, green: 0.14, blue: 0.16).opacity(vm.panelOpacity * 0.72) : Color.white.opacity(vm.panelOpacity * 0.68)
            case .wechatFresh:
                return isDark ? Color(red: 0.10, green: 0.11, blue: 0.13).opacity(0.90) : Color.white.opacity(0.92)
            case .minimalFlat:
                return isDark ? Color(red: 0.10, green: 0.105, blue: 0.12) : Color(red: 0.90, green: 0.91, blue: 0.93)
            case .warmPaper:
                return isDark ? Color(red: 0.135, green: 0.115, blue: 0.092) : Color(red: 0.969, green: 0.945, blue: 0.890)
            case .claudeEditorial:
                return isDark ? Color(red: 0.094, green: 0.090, blue: 0.082) : Color(red: 0.980, green: 0.976, blue: 0.961)
            case .compactGeek:
                return isDark ? Color(red: 0.09, green: 0.10, blue: 0.12) : Color(red: 0.965, green: 0.972, blue: 0.982)
            }
        }()
        let textPrimary: Color = {
            if st == .claudeEditorial {
                return isDark ? Color(red: 0.980, green: 0.976, blue: 0.961) : Color(red: 0.078, green: 0.078, blue: 0.075)
            }
            return isSerif
                ? (isDark ? Color(red: 0.94, green: 0.89, blue: 0.81) : Color(red: 0.23, green: 0.18, blue: 0.13))
                : (isDark ? Color.white.opacity(0.94) : Color.black.opacity(0.88))
        }()
        let textSecondary: Color = {
            if st == .claudeEditorial {
                return isDark ? Color(red: 0.627, green: 0.616, blue: 0.588) : Color(red: 0.424, green: 0.416, blue: 0.392)
            }
            return isSerif
                ? (isDark ? Color(red: 0.72, green: 0.65, blue: 0.56).opacity(0.78) : Color(red: 0.45, green: 0.37, blue: 0.28).opacity(0.65))
                : (isDark ? Color.white.opacity(0.46) : Color.black.opacity(0.42))
        }()
        let effRadius: CGFloat = {
            if isFloatingPill { return 999 }
            switch st {
            case .compactGeek: return 6
            case .minimalFlat: return 10
            case .wechatFresh: return max(vm.cornerRadius, 14)
            default: return vm.cornerRadius
            }
        }()
        let pillRadius: CGFloat = {
            if isFloatingPill { return 999 }
            switch st {
            case .compactGeek: return 4
            case .minimalFlat: return 6
            default: return max(6, effRadius - 4)
            }
        }()
        let borderCol: Color = {
            switch st {
            case .wechatFresh: return isDark ? Color.white.opacity(0.14) : Color.black.opacity(0.08)
            case .minimalFlat: return isDark ? Color.white.opacity(0.14) : Color.black.opacity(0.12)
            case .warmPaper: return isDark ? Color(red: 0.36, green: 0.30, blue: 0.23) : Color(red: 0.84, green: 0.78, blue: 0.68)
            case .claudeEditorial: return isDark ? Color(red: 0.184, green: 0.176, blue: 0.161) : Color(red: 0.902, green: 0.875, blue: 0.847)
            case .compactGeek: return isDark ? Color.white.opacity(0.15) : Color.black.opacity(0.10)
            case .macOSNative: return isDark ? Color.white.opacity(0.16) : Color.black.opacity(0.08)
            }
        }()

        return VStack(alignment: .leading, spacing: 6) {
            if !isFloatingPill && vm.showPreeditInPanel && (!preedit.isEmpty || auxHint != nil) {
                HStack {
                    if !preedit.isEmpty {
                        Text(preedit)
                            .font(.system(size: vm.fontSize - 2.2, weight: .medium))
                            .foregroundColor(isDark ? .white.opacity(0.80) : .black.opacity(0.70))
                    }
                    Spacer()
                    if let hint = auxHint {
                        Text(hint).font(.system(size: vm.fontSize - 3.2, weight: .medium)).foregroundColor(accentSwiftUI)
                    }
                }
                .padding(.horizontal, 6)
                Rectangle().fill(isDark ? Color.white.opacity(0.09) : Color.black.opacity(0.065)).frame(height: 0.5)
            }

            if vm.layout == .horizontal {
                HStack(spacing: st == .compactGeek ? 3 : (isKeycap ? 6 : 5)) {
                    if isFloatingPill && vm.showPreeditInPanel && !preedit.isEmpty {
                        Text(preedit)
                            .font(.system(size: vm.fontSize - 2.4, weight: .medium))
                            .foregroundColor(accentSwiftUI)
                            .padding(.horizontal, 10).padding(.vertical, 4)
                            .background(accentSwiftUI.opacity(isDark ? 0.22 : 0.12))
                            .clipShape(Capsule())
                    }
                    ForEach(Array(items.enumerated()), id: \.offset) { idx, item in
                        let sel = (idx == highlighted)
                        let selNumCol: Color = sel ? .white.opacity(0.85) : textSecondary
                        let selTxtCol: Color = sel ? .white : textPrimary
                        let keycapBg: Color = isDark ? Color(red: 0.18, green: 0.19, blue: 0.22) : Color(white: 0.995)
                        let keycapLip: Color = isDark ? Color.black.opacity(0.85) : Color(red: 0.74, green: 0.76, blue: 0.80)
                        Button { onSelect(idx) } label: {
                            HStack(spacing: st == .compactGeek ? 4 : 5) {
                                let numStr = vm.numberStyle.format(idx)
                                if !numStr.isEmpty {
                                    Text(numStr).font(.system(size: vm.fontSize - 3.0, weight: .regular, design: .monospaced))
                                        .foregroundColor(selNumCol)
                                }
                                Text(item.text)
                                    .font(isSerif
                                          ? .custom("Songti SC", size: vm.fontSize + 0.5)
                                          : .system(size: vm.fontSize, weight: sel ? .medium : .regular))
                                    .foregroundColor(selTxtCol)
                            }
                            .padding(.horizontal, st == .compactGeek ? 7 : (isFloatingPill ? 11 : 9))
                            .padding(.vertical, st == .compactGeek ? 4 : 5.5)
                            .background(sel ? accentSwiftUI : (isKeycap ? keycapBg : Color.clear))
                            .clipShape(RoundedRectangle(cornerRadius: pillRadius, style: .continuous))
                            .overlay {
                                if isKeycap && !sel {
                                    RoundedRectangle(cornerRadius: pillRadius, style: .continuous)
                                        .stroke(isDark ? Color.white.opacity(0.10) : Color.black.opacity(0.08), lineWidth: 0.7)
                                }
                            }
                            .shadow(color: (isKeycap && !sel) ? keycapLip : .clear, radius: 0, x: 0, y: 2.2)
                        }.buttonStyle(.plain)
                    }
                    if hasPrev || hasNext {
                        Rectangle()
                            .fill(isDark ? Color.white.opacity(0.10) : Color.black.opacity(0.07))
                            .frame(width: 0.5, height: 14)
                            .padding(.horizontal, 2)
                        HStack(spacing: 6) {
                            Button { onPage(-1) } label: {
                                Image(systemName: "chevron.left").font(.system(size: 10, weight: .semibold))
                            }.buttonStyle(.plain).foregroundColor(hasPrev ? textPrimary.opacity(0.76) : textSecondary.opacity(0.25))
                            Button { onPage(1) } label: {
                                Image(systemName: "chevron.right").font(.system(size: 10, weight: .semibold))
                            }.buttonStyle(.plain).foregroundColor(hasNext ? textPrimary.opacity(0.76) : textSecondary.opacity(0.25))
                            Button { onExpand() } label: {
                                Image(systemName: expandedGrid ? "chevron.up" : "chevron.down").font(.system(size: 10, weight: .semibold))
                            }.buttonStyle(.plain).foregroundColor(accentSwiftUI)
                        }
                        .padding(.trailing, 2)
                    }
                }
            } else {
                VStack(alignment: .leading, spacing: 3) {
                    ForEach(Array(items.enumerated()), id: \.offset) { idx, item in
                        let sel = (idx == highlighted)
                        Button { onSelect(idx) } label: {
                            HStack(spacing: 8) {
                                Text("\(idx + 1)").font(.system(size: vm.fontSize - 3.0, weight: .regular, design: .monospaced))
                                    .foregroundColor(sel ? .white.opacity(0.85) : textSecondary)
                                Text(item.text).font(.system(size: vm.fontSize, weight: sel ? .medium : .regular))
                                    .foregroundColor(sel ? .white : textPrimary)
                                Spacer(minLength: 18)
                            }
                            .padding(.horizontal, 10).padding(.vertical, 5.5)
                            .background(sel ? accentSwiftUI : Color.clear)
                            .clipShape(RoundedRectangle(cornerRadius: pillRadius, style: .continuous))
                        }.buttonStyle(.plain)
                    }
                }.frame(minWidth: 192)
            }
        }
        .padding(.horizontal, st == .compactGeek ? 7 : (st == .wechatFresh ? 11 : 10))
        .padding(.vertical, st == .compactGeek ? 6 : (st == .wechatFresh ? 9 : 8))
        .background(.ultraThinMaterial)
        .background(cardBg)
        .clipShape(RoundedRectangle(cornerRadius: effRadius, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: effRadius, style: .continuous)
                .stroke(borderCol, lineWidth: (st == .claudeEditorial) ? 1.0 : ((st == .minimalFlat || st == .warmPaper) ? 0.9 : 0.6))
        )
        .shadow(color: Color.black.opacity(isDark ? 0.36 : (st == .minimalFlat ? 0.08 : 0.13)), radius: st == .minimalFlat ? 8 : 14, x: 0, y: st == .minimalFlat ? 3 : 6)
    }

    private func pickAndImport(asPack: Bool) {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = true
        panel.title = "选择词库文件"
        if panel.runModal() == .OK {
            for url in panel.urls {
                vm.importLexiconFile(url: url, asPack: asPack)
            }
        }
    }
}

final class SettingsWindowController: NSWindowController {
    static let shared = SettingsWindowController()

    private init() {
        let hosting = NSHostingController(rootView: SettingsRootView())
        let win = NSWindow(contentViewController: hosting)
        win.title = "FlowIME"
        win.titleVisibility = .hidden
        win.titlebarAppearsTransparent = true
        win.toolbarStyle = .unified
        win.isMovableByWindowBackground = true
        win.styleMask = [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView]
        win.setContentSize(NSSize(width: 840, height: 620))
        win.center()
        super.init(window: win)
    }

    required init?(coder: NSCoder) { fatalError() }

    func showWindowAndFocus() {
        NSApp.activate(ignoringOtherApps: true)
        showWindow(nil)
        window?.makeKeyAndOrderFront(nil)
    }
}
