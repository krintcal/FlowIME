import AppKit
import SwiftUI
import UniformTypeIdentifiers

// MARK: - ViewModel (zero @State macro dependency for standalone CommandLineTools builds)

final class SettingsViewModel: ObservableObject {
    @Published var selectedTab: Int = 0

    // Input & Schema
    @Published var schema: UInt32 = 0
    @Published var pageSize: Int = 5
    @Published var shiftMode: UInt32 = 0
    @Published var autoSpace: Bool = true
    @Published var smartPunctuation: Bool = true
    @Published var autoPairQuotes: Bool = true
    @Published var englishMixed: Bool = true
    @Published var emojiSuggestions: Bool = true
    @Published var typoCorrection: Bool = true
    @Published var bracketSelect: Bool = true
    @Published var clipboardEnabled: Bool = false
    @Published var rerankerEnabled: Bool = true
    @Published var nextWordPrediction: Bool = true
    @Published var escAutoEnglish: Bool = true
    @Published var auxCodeEnabled: Bool = true
    @Published var fuzzyFlags: UInt32 = 0
    @Published var showDoublePinyinMap: Bool = false

    // Appearance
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
    @Published var packs: [FlowPackInfo] = []
    @Published var userWords: [FlowUserWordInfo] = []
    @Published var blockedWords: [FlowBlockedWordInfo] = []
    @Published var userWordQuery: String = ""
    @Published var snippets: [FlowSnippetInfo] = []
    @Published var appRules: [FlowAppModeRule] = []
    @Published var isDropTargeted: Bool = false
    @Published var syncDir: String = AppearanceSettings.shared.syncDirectory
    @Published var lastSyncSummary: String = ""

    // Forms
    @Published var newWordText: String = ""
    @Published var newWordPinyin: String = ""
    @Published var newSnippetCode: String = ""
    @Published var newSnippetExpansion: String = ""
    @Published var newSnippetDynamic: Bool = false
    @Published var newAppBundleId: String = ""
    @Published var newAppChineseMode: Bool = false

    // Live Typing Playground
    @Published var playgroundCommitted: String = ""
    @Published var playgroundRawInput: String = ""
    @Published var playgroundResponse: FlowResponse? = nil
    @Published var playgroundLatencyMs: Double = 0.0

    // Feedback banner & system TIS registration status
    @Published var statusBanner: String = ""
    @Published var statusIsError: Bool = false
    @Published var imeRegistered: Bool = false
    @Published var imeEnabled: Bool = false
    @Published var imeInstalled: Bool = false

    init() {
        reloadAll()
    }

    var effectiveAccentColor: Color {
        if useCustomAccent { return customColor }
        return Color(nsColor: theme.accentColor)
    }

    func reloadAll() {
        let cfg = EngineBridge.shared.getConfig()
        schema = cfg.schema
        pageSize = Int(cfg.page_size)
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
        fuzzyFlags = cfg.fuzzy_flags

        stats = EngineBridge.shared.getStats()
        packs = EngineBridge.shared.listPacks()
        userWords = EngineBridge.shared.searchUserWords(query: userWordQuery)
        blockedWords = EngineBridge.shared.listBlockedWords()
        snippets = EngineBridge.shared.listSnippets()
        appRules = EngineBridge.shared.listAppModes()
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
        cfg.fuzzy_flags = fuzzyFlags
        EngineBridge.shared.setConfig(cfg)
        ClipboardManager.shared.syncEnabledState(clipboardEnabled)
        if !playgroundRawInput.isEmpty {
            runPlaygroundInput(playgroundRawInput)
        }
    }

    func pushAppearance() {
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

    func isFuzzyEnabled(_ bit: UInt32) -> Bool { (fuzzyFlags & bit) != 0 }

    func toggleFuzzyBit(_ bit: UInt32) {
        if (fuzzyFlags & bit) != 0 { fuzzyFlags &= ~bit } else { fuzzyFlags |= bit }
        pushConfig()
    }

    func showStatus(_ message: String, isError: Bool = false) {
        statusBanner = message
        statusIsError = isError
    }

    // MARK: - Live Playground Driver

    func runPlaygroundInput(_ text: String) {
        playgroundRawInput = text
        let t0 = CFAbsoluteTimeGetCurrent()
        _ = EngineBridge.shared.reset()
        EngineBridge.shared.setContext(appBundleId: "com.flowime.playground", surroundingBefore: playgroundCommitted)
        EngineBridge.shared.setChineseMode(true, rememberForApp: false)

        if text.isEmpty {
            playgroundResponse = nil
            playgroundLatencyMs = 0
            return
        }

        var lastResp: FlowResponse? = nil
        for ch in text {
            lastResp = EngineBridge.shared.handleKey(code: FLOW_KEY_CHAR, modifiers: 0, text: String(ch))
        }
        let dt = (CFAbsoluteTimeGetCurrent() - t0) * 1000.0
        playgroundLatencyMs = dt / Double(max(1, text.count))
        playgroundResponse = lastResp
    }

    func playgroundSelect(_ indexInPage: Int) {
        let resp = EngineBridge.shared.selectCandidate(indexInPage: indexInPage)
        if let committed = resp.commitText, !committed.isEmpty {
            playgroundCommitted += committed
            playgroundRawInput = ""
            playgroundResponse = nil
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

    // MARK: - Lexicon, Personal Dict, Snippets, App Rules & CRDT Sync

    func importLexiconFile(url: URL, asPack: Bool) {
        let name = url.deletingPathExtension().lastPathComponent
        let report = EngineBridge.shared.importLexicon(sourcePath: url.path, packName: name, asPack: asPack)
        if report.success {
            FlowNotifications.broadcastSettingsChanged()
            showStatus("导入成功：共 \(report.importedCount) 条词条（自动注音 \(report.autoAnnotatedCount) 条），已热加载生效")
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
            showStatus("已录入词条「\(w)」并置顶生效")
            newWordText = ""
            newWordPinyin = ""
            userWords = EngineBridge.shared.searchUserWords(query: userWordQuery)
        } else {
            showStatus("无法自动注音，请手动填写空格分隔拼音（例如：xing ji）", isError: true)
        }
    }

    func refreshUserWords() {
        userWords = EngineBridge.shared.searchUserWords(query: userWordQuery)
        blockedWords = EngineBridge.shared.listBlockedWords()
    }

    func exportUserBackup() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "flowime_user_backup.json"
        panel.allowedContentTypes = [.json]
        panel.title = "导出个人词库、自学习 Bigram 与自定义短语备份"
        if panel.runModal() == .OK, let url = panel.url {
            let json = EngineBridge.shared.exportBackupJson()
            do {
                try json.write(to: url, atomically: true, encoding: .utf8)
                showStatus("个人词库备份已导出至：\(url.lastPathComponent)")
            } catch {
                showStatus("导出失败：\(error.localizedDescription)", isError: true)
            }
        }
    }

    func runCrdtSync() {
        AppearanceSettings.shared.syncDirectory = syncDir
        let rep = EngineBridge.shared.syncWithDirectory(syncDir)
        lastSyncSummary = rep.message
        showStatus(rep.message, isError: !rep.success)
        if rep.success { reloadAll() }
    }

    func pickSyncDirectory() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.title = "选择多端同步目录（如 iCloud Drive / Dropbox / Syncthing 文件夹）"
        if panel.runModal() == .OK, let url = panel.url {
            syncDir = url.path
            AppearanceSettings.shared.syncDirectory = syncDir
        }
    }

    func addSnippet() {
        let c = newSnippetCode.trimmingCharacters(in: .whitespacesAndNewlines)
        let e = newSnippetExpansion.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !c.isEmpty && !e.isEmpty else { return }
        _ = EngineBridge.shared.upsertSnippet(code: c, expansion: e, isDynamic: newSnippetDynamic)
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
        newAppBundleId = ""
        appRules = EngineBridge.shared.listAppModes()
        showStatus("已保存应用规则：\(bid)")
    }

    func pickAppForRule() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowedContentTypes = [.application]
        panel.directoryURL = URL(fileURLWithPath: "/Applications")
        panel.title = "选择要配置默认中/英状态的应用程序"
        if panel.runModal() == .OK, let url = panel.url, let bundle = Bundle(url: url), let bid = bundle.bundleIdentifier {
            EngineBridge.shared.setAppModeRule(bundleId: bid, chineseMode: newAppChineseMode)
            appRules = EngineBridge.shared.listAppModes()
            showStatus("已添加应用：\(url.deletingPathExtension().lastPathComponent) (\(bid))")
        }
    }

    func formatCount(_ n: UInt64) -> String {
        if n >= 10000 { return String(format: "%.1f 万", Double(n) / 10000.0) }
        return "\(n)"
    }
}

// MARK: - Root Settings View

struct SettingsRootView: View {
    @StateObject private var vm = SettingsViewModel()

    var accentSwiftUI: Color { vm.effectiveAccentColor }

    var body: some View {
        NavigationSplitView {
            VStack(spacing: 0) {
                HStack(spacing: 10) {
                    Image(nsImage: NSApp.applicationIconImage)
                        .resizable()
                        .interpolation(.high)
                        .frame(width: 36, height: 36)
                        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    VStack(alignment: .leading, spacing: 1) {
                        Text("FlowIME").font(.system(size: 14.5, weight: .semibold))
                        Text("v0.3.0-beta").font(.system(size: 11)).foregroundColor(.secondary)
                    }
                    Spacer()
                }
                .padding(.horizontal, 14).padding(.top, 14).padding(.bottom, 10)

                List(selection: $vm.selectedTab) {
                    Section("体验与样式") {
                        Label("实时打字演练", systemImage: "sparkles").tag(0)
                        Label("外观与皮肤", systemImage: "paintbrush.pointed").tag(1)
                        Label("输入与方案", systemImage: "keyboard").tag(2)
                    }
                    Section("词库与效率") {
                        Label("词库与个人词典", systemImage: "books.vertical").tag(3)
                        Label("自定义短语", systemImage: "text.badge.plus").tag(4)
                        Label("应用默认模式", systemImage: "app.badge.checkmark").tag(5)
                    }
                    Section("同步与智能") {
                        Label("多端同步与高阶", systemImage: "icloud.and.arrow.up").tag(6)
                    }
                }
                .listStyle(.sidebar)

                Divider()

                // One-click macOS TIS Input Source Status & Instant Registration Footer
                VStack(alignment: .leading, spacing: 6) {
                    HStack(spacing: 6) {
                        Circle()
                            .fill(vm.imeEnabled ? Color.green : (vm.imeRegistered ? Color.orange : Color.secondary))
                            .frame(width: 7, height: 7)
                        Text(vm.imeEnabled ? "输入法已在系统启用" : (vm.imeRegistered ? "已注册 · 可在系统启用" : "未在系统注册"))
                            .font(.system(size: 11, weight: .medium))
                            .foregroundColor(.secondary)
                    }
                    if !vm.imeEnabled {
                        Button("一键注册并启用") {
                            vm.registerAndEnableInSystem()
                        }
                        .buttonStyle(.borderedProminent)
                        .tint(accentSwiftUI)
                        .controlSize(.small)
                        .frame(maxWidth: .infinity)
                    }
                }
                .padding(12)
            }
            .navigationSplitViewColumnWidth(min: 195, ideal: 205, max: 230)
        } detail: {
            VStack(spacing: 0) {
                if !vm.statusBanner.isEmpty {
                    HStack(spacing: 8) {
                        Image(systemName: vm.statusIsError ? "exclamationmark.triangle.fill" : "checkmark.circle.fill")
                            .foregroundColor(vm.statusIsError ? .orange : accentSwiftUI)
                        Text(vm.statusBanner).font(.system(size: 12.5))
                        Spacer()
                        Button("关闭") { vm.statusBanner = "" }
                            .buttonStyle(.plain).font(.caption).foregroundColor(.secondary)
                    }
                    .padding(.horizontal, 18).padding(.vertical, 9)
                    .background((vm.statusIsError ? Color.orange : accentSwiftUI).opacity(0.12))
                }

                ScrollView {
                    VStack(alignment: .leading, spacing: 20) {
                        switch vm.selectedTab {
                        case 0: playgroundTab
                        case 1: appearanceTab
                        case 2: inputTab
                        case 3: lexiconTab
                        case 4: snippetsTab
                        case 5: appRulesTab
                        default: syncAndPowerTab
                        }
                    }
                    .padding(26)
                }
            }
            .background(Color(nsColor: .windowBackgroundColor))
        }
        .frame(minWidth: 850, minHeight: 610)
    }

    // MARK: - Tab 0: Live Typing Playground

    private var playgroundTab: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text("实时打字演练场").font(.title2).bold()
                    Text("直连 FDICT003 187 万词库 + 140 万 Bigram/Trigram 增量引擎，支持句中中英混输与 5×5 网格展开")
                        .font(.subheadline).foregroundColor(.secondary)
                }
                Spacer()
                if vm.playgroundLatencyMs > 0 {
                    HStack(spacing: 4) {
                        Circle().fill(Color.green).frame(width: 7, height: 7)
                        Text(String(format: "单键 %.2f ms", vm.playgroundLatencyMs))
                            .font(.system(size: 11.5, weight: .medium, design: .monospaced))
                    }
                    .padding(.horizontal, 10).padding(.vertical, 5)
                    .background(Color.green.opacity(0.12)).cornerRadius(20)
                }
            }

            VStack(alignment: .leading, spacing: 8) {
                Text("一键试打示例（含句中中英混输 / 邻键容错 / 扩展模式）").font(.caption).foregroundColor(.secondary)
                HStack(spacing: 7) {
                    samplePill("句中中英混输", code: "woyongmacoskaifapython")
                    samplePill("长句整句", code: "zhegefanganyouhenduowenti")
                    samplePill("邻键容错", code: "weiximshurufa")
                    samplePill("V计算器", code: "v12*(3+4)")
                    samplePill("V财务大写", code: "v123.45")
                    samplePill("U拆字", code: "uhuohuohuo")
                    samplePill("动态日期", code: "rq")
                }
            }

            VStack(alignment: .leading, spacing: 10) {
                HStack {
                    Text("已上屏文本").font(.caption).foregroundColor(.secondary)
                    Spacer()
                    Button("清空画布") { vm.playgroundClearAll() }.buttonStyle(.borderless).font(.caption)
                }
                ZStack(alignment: .topLeading) {
                    RoundedRectangle(cornerRadius: 12)
                        .fill(Color(nsColor: .textBackgroundColor))
                        .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color.primary.opacity(0.08), lineWidth: 1))
                        .frame(minHeight: 84)
                    Text(vm.playgroundCommitted.isEmpty ? "在这里体验打字结果：在下方输入拼音，回车或点击候选词即可上屏..." : vm.playgroundCommitted)
                        .font(.system(size: 16))
                        .foregroundColor(vm.playgroundCommitted.isEmpty ? .secondary.opacity(0.6) : .primary)
                        .padding(14)
                        .textSelection(.enabled)
                }
            }

            HStack(spacing: 10) {
                Image(systemName: "character.cursor.ibeam").foregroundColor(accentSwiftUI).font(.system(size: 16, weight: .medium))
                TextField("键入拼音（试试 woyongmacoskaifapython / weixinshurufa / v12*34）...", text: Binding(
                    get: { vm.playgroundRawInput },
                    set: { vm.runPlaygroundInput($0) }
                ))
                .textFieldStyle(.plain)
                .font(.system(size: 15, design: .monospaced))
                .onSubmit { vm.playgroundCommitTop() }

                if vm.playgroundResponse != nil {
                    Button(vm.playgroundResponse?.expandedGrid == true ? "收起网格 ⌃" : "展开网格 ⌄") {
                        vm.playgroundToggleGrid()
                    }.buttonStyle(.bordered)

                    Button("上屏首选 ⏎") { vm.playgroundCommitTop() }
                        .buttonStyle(.borderedProminent).tint(accentSwiftUI)
                }
            }
            .padding(.horizontal, 14).padding(.vertical, 11)
            .background(Color(nsColor: .controlBackgroundColor))
            .overlay(RoundedRectangle(cornerRadius: 11).stroke(accentSwiftUI.opacity(0.45), lineWidth: 1.5))
            .cornerRadius(11)

            if let resp = vm.playgroundResponse, resp.composing {
                liveCandidateCard(
                    preedit: resp.preeditDisplay ?? vm.playgroundRawInput,
                    auxHint: resp.auxHint,
                    items: resp.candidates,
                    highlighted: resp.highlightedIndex,
                    hasPrev: resp.hasPrevPage,
                    hasNext: resp.hasNextPage,
                    expandedGrid: resp.expandedGrid,
                    darkOverride: nil,
                    onSelect: { idx in vm.playgroundSelect(idx) },
                    onPage: { delta in vm.playgroundPage(delta) },
                    onExpand: { vm.playgroundToggleGrid() }
                )
            }

            HStack(spacing: 12) {
                kpiBadge(title: "中文词条", value: vm.formatCount(vm.stats.entries), icon: "character.book.closed")
                kpiBadge(title: "Bigram 转移", value: vm.formatCount(vm.stats.bigrams), icon: "arrow.triangle.branch")
                kpiBadge(title: "Trigram 转移", value: vm.formatCount(vm.stats.trigrams), icon: "point.3.connected.trianglepath.dotted")
                kpiBadge(title: "英文词库", value: vm.formatCount(vm.stats.english), icon: "a.magnify")
            }
        }
    }

    private func samplePill(_ title: String, code: String) -> some View {
        Button { vm.runPlaygroundInput(code) } label: {
            Text(title)
                .font(.system(size: 11.5, weight: .medium))
                .padding(.horizontal, 9).padding(.vertical, 5)
                .background(accentSwiftUI.opacity(0.11)).foregroundColor(accentSwiftUI).cornerRadius(14)
        }.buttonStyle(.plain)
    }

    private func kpiBadge(title: String, value: String, icon: String) -> some View {
        HStack(spacing: 10) {
            Image(systemName: icon)
                .font(.system(size: 15)).foregroundColor(accentSwiftUI)
                .frame(width: 28, height: 28).background(accentSwiftUI.opacity(0.12)).cornerRadius(8)
            VStack(alignment: .leading, spacing: 1) {
                Text(value).font(.system(size: 13.5, weight: .bold))
                Text(title).font(.system(size: 10.5)).foregroundColor(.secondary)
            }
            Spacer()
        }
        .padding(10)
        .background(Color(nsColor: .controlBackgroundColor))
        .overlay(RoundedRectangle(cornerRadius: 11).stroke(Color.primary.opacity(0.06), lineWidth: 1))
        .cornerRadius(11)
    }

    // MARK: - Tab 1: Appearance & Custom RGB Skin

    private var appearanceTab: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("外观与皮肤定制").font(.title2).bold()

            VStack(alignment: .leading, spacing: 12) {
                HStack {
                    Text("实时候选窗预览（点击候选词体验高亮胶囊）").font(.caption).foregroundColor(.secondary)
                    Spacer()
                    Picker("预览背景", selection: $vm.previewDarkMode) {
                        Text("浅色背景").tag(false)
                        Text("深色背景").tag(true)
                    }.pickerStyle(.segmented).frame(width: 170)
                }

                ZStack {
                    RoundedRectangle(cornerRadius: 14)
                        .fill(
                            vm.previewDarkMode
                            ? LinearGradient(colors: [Color(red: 0.11, green: 0.12, blue: 0.15), Color(red: 0.16, green: 0.18, blue: 0.22)], startPoint: .topLeading, endPoint: .bottomTrailing)
                            : LinearGradient(colors: [Color(red: 0.92, green: 0.95, blue: 0.97), Color(red: 0.96, green: 0.95, blue: 0.98)], startPoint: .topLeading, endPoint: .bottomTrailing)
                        )
                        .frame(minHeight: vm.layout == .horizontal ? 130 : 240)

                    liveCandidateCard(
                        preedit: "wo'yong'macOS'kai'fa",
                        auxHint: nil,
                        items: [
                            FlowCandidateItem(index: 0, text: "我用 macOS 开发", comment: nil, source: 3),
                            FlowCandidateItem(index: 1, text: "我用", comment: nil, source: 0),
                            FlowCandidateItem(index: 2, text: "我", comment: nil, source: 0),
                            FlowCandidateItem(index: 3, text: "握", comment: nil, source: 0),
                            FlowCandidateItem(index: 4, text: "卧", comment: nil, source: 0),
                        ],
                        highlighted: vm.previewHighlightIdx,
                        hasPrev: false, hasNext: true, expandedGrid: false,
                        darkOverride: vm.previewDarkMode,
                        onSelect: { idx in withAnimation(.spring(response: 0.22, dampingFraction: 0.78)) { vm.previewHighlightIdx = idx } },
                        onPage: { _ in }, onExpand: {}
                    )
                    .padding(18)
                }
            }

            settingsCard(title: "主题配色与自定义 RGB 取色器") {
                VStack(alignment: .leading, spacing: 14) {
                    HStack(spacing: 14) {
                        ForEach(FlowThemeStyle.allCases) { style in
                            Button {
                                vm.theme = style
                                vm.useCustomAccent = false
                                vm.pushAppearance()
                            } label: {
                                VStack(spacing: 6) {
                                    ZStack {
                                        Circle().fill(Color(nsColor: style.accentColor)).frame(width: 34, height: 34)
                                        if !vm.useCustomAccent && vm.theme == style {
                                            Circle().stroke(Color.primary, lineWidth: 2).frame(width: 42, height: 42)
                                            Image(systemName: "checkmark").font(.system(size: 13, weight: .bold)).foregroundColor(.white)
                                        }
                                    }
                                    Text(style.title)
                                        .font(.system(size: 11.5, weight: (!vm.useCustomAccent && vm.theme == style) ? .semibold : .regular))
                                        .foregroundColor((!vm.useCustomAccent && vm.theme == style) ? .primary : .secondary)
                                }
                                .frame(maxWidth: .infinity).padding(.vertical, 4)
                            }.buttonStyle(.plain)
                        }
                    }

                    Divider()

                    HStack {
                        Toggle("使用自定义 RGB 主题色", isOn: $vm.useCustomAccent)
                            .onChange(of: vm.useCustomAccent) { vm.pushAppearance() }
                        Spacer()
                        ColorPicker("选择任意强调色", selection: $vm.customColor, supportsOpacity: false)
                            .onChange(of: vm.customColor) {
                                vm.useCustomAccent = true
                                vm.pushAppearance()
                            }
                    }
                }
            }

            settingsCard(title: "排版、外观与毛玻璃透明度") {
                VStack(alignment: .leading, spacing: 14) {
                    HStack {
                        Text("候选窗明暗").frame(width: 110, alignment: .leading)
                        Picker("", selection: $vm.appearanceMode) {
                            ForEach(FlowAppearanceMode.allCases) { m in Text(m.title).tag(m) }
                        }.pickerStyle(.segmented).labelsHidden()
                            .onChange(of: vm.appearanceMode) {
                                vm.pushAppearance()
                                if vm.appearanceMode == .dark { vm.previewDarkMode = true }
                                else if vm.appearanceMode == .light { vm.previewDarkMode = false }
                            }
                    }
                    HStack {
                        Text("默认排列方向").frame(width: 110, alignment: .leading)
                        Picker("", selection: $vm.layout) {
                            ForEach(FlowLayoutMode.allCases) { l in Text(l.title).tag(l) }
                        }.pickerStyle(.segmented).labelsHidden()
                            .onChange(of: vm.layout) { vm.pushAppearance() }
                    }
                    HStack {
                        Text("字号大小").frame(width: 110, alignment: .leading)
                        Slider(value: $vm.fontSize, in: 13...21, step: 0.5).onChange(of: vm.fontSize) { vm.pushAppearance() }
                        Text(String(format: "%.1f pt", vm.fontSize)).font(.system(.caption, design: .monospaced)).frame(width: 54, alignment: .trailing)
                    }
                    HStack {
                        Text("窗口圆角").frame(width: 110, alignment: .leading)
                        Slider(value: $vm.cornerRadius, in: 6...16, step: 1).onChange(of: vm.cornerRadius) { vm.pushAppearance() }
                        Text("\(Int(vm.cornerRadius)) px").font(.system(.caption, design: .monospaced)).frame(width: 54, alignment: .trailing)
                    }
                    HStack {
                        Text("窗口透明度").frame(width: 110, alignment: .leading)
                        Slider(value: $vm.panelOpacity, in: 0.75...1.0, step: 0.01).onChange(of: vm.panelOpacity) { vm.pushAppearance() }
                        Text("\(Int(vm.panelOpacity * 100))%").font(.system(.caption, design: .monospaced)).frame(width: 54, alignment: .trailing)
                    }
                    Toggle("在候选窗顶部显示拼音编码与模式提示栏", isOn: $vm.showPreeditInPanel)
                        .onChange(of: vm.showPreeditInPanel) { vm.pushAppearance() }
                }
            }
        }
    }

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
        let cardBg = isDark ? Color(red: 0.16, green: 0.17, blue: 0.19).opacity(vm.panelOpacity) : Color.white.opacity(vm.panelOpacity)
        let textPrimary = isDark ? Color.white.opacity(0.92) : Color.black.opacity(0.88)
        let textSecondary = isDark ? Color.white.opacity(0.45) : Color.black.opacity(0.42)
        let pillRadius = max(5, vm.cornerRadius - 4)

        return VStack(alignment: .leading, spacing: 6) {
            if vm.showPreeditInPanel {
                HStack {
                    Text(preedit)
                        .font(.system(size: vm.fontSize - 2, weight: .medium))
                        .foregroundColor(isDark ? .white.opacity(0.76) : .black.opacity(0.68))
                    Spacer()
                    if let hint = auxHint ?? (expandedGrid ? "5×5 多行候选网格" : nil) {
                        Text(hint).font(.system(size: vm.fontSize - 3.5, weight: .medium)).foregroundColor(accentSwiftUI)
                    }
                }
                .padding(.horizontal, 6)
                Rectangle().fill(isDark ? Color.white.opacity(0.08) : Color.black.opacity(0.06)).frame(height: 0.6)
            }

            if expandedGrid {
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 4), count: 5), spacing: 4) {
                    ForEach(Array(items.enumerated()), id: \.offset) { idx, item in
                        let sel = (idx == highlighted)
                        Button { onSelect(idx) } label: {
                            HStack(spacing: 4) {
                                Text(idx < 9 ? "\(idx + 1)" : "·")
                                    .font(.system(size: vm.fontSize - 2.5, weight: .medium, design: .monospaced))
                                    .foregroundColor(sel ? .white.opacity(0.82) : textSecondary)
                                Text(item.text).lineLimit(1)
                                    .font(.system(size: vm.fontSize - 0.5, weight: sel ? .medium : .regular))
                                    .foregroundColor(sel ? .white : textPrimary)
                                Spacer(minLength: 2)
                            }
                            .padding(.horizontal, 7).padding(.vertical, 5)
                            .background(sel ? accentSwiftUI : Color.clear).cornerRadius(pillRadius)
                        }.buttonStyle(.plain)
                    }
                }
                HStack {
                    Spacer()
                    Button("‹") { onPage(-1) }.buttonStyle(.plain).foregroundColor(hasPrev ? textPrimary : textSecondary.opacity(0.3))
                    Button("›") { onPage(1) }.buttonStyle(.plain).foregroundColor(hasNext ? textPrimary : textSecondary.opacity(0.3))
                    Button("⌃") { onExpand() }.buttonStyle(.plain).foregroundColor(accentSwiftUI)
                }
            } else if vm.layout == .horizontal {
                HStack(spacing: 4) {
                    ForEach(Array(items.enumerated()), id: \.offset) { idx, item in
                        let sel = (idx == highlighted)
                        Button { onSelect(idx) } label: {
                            HStack(spacing: 4) {
                                Text("\(idx + 1)").font(.system(size: vm.fontSize - 2.5, weight: .medium, design: .monospaced))
                                    .foregroundColor(sel ? .white.opacity(0.82) : textSecondary)
                                Text(item.text).font(.system(size: vm.fontSize, weight: sel ? .medium : .regular))
                                    .foregroundColor(sel ? .white : textPrimary)
                                if let c = item.comment, !c.isEmpty {
                                    Text(c).font(.system(size: vm.fontSize - 3.5))
                                        .foregroundColor(sel ? .white.opacity(0.8) : textSecondary)
                                }
                            }
                            .padding(.horizontal, 8).padding(.vertical, 5)
                            .background(sel ? accentSwiftUI : Color.clear).cornerRadius(pillRadius)
                        }.buttonStyle(.plain)
                    }
                    if hasPrev || hasNext {
                        HStack(spacing: 3) {
                            Button("‹") { onPage(-1) }.buttonStyle(.plain).foregroundColor(hasPrev ? textPrimary : textSecondary.opacity(0.3))
                            Button("›") { onPage(1) }.buttonStyle(.plain).foregroundColor(hasNext ? textPrimary : textSecondary.opacity(0.3))
                            Button("⌄") { onExpand() }.buttonStyle(.plain).foregroundColor(accentSwiftUI)
                        }.padding(.leading, 4)
                    }
                }
            } else {
                VStack(alignment: .leading, spacing: 2) {
                    ForEach(Array(items.enumerated()), id: \.offset) { idx, item in
                        let sel = (idx == highlighted)
                        Button { onSelect(idx) } label: {
                            HStack(spacing: 7) {
                                Text("\(idx + 1)").font(.system(size: vm.fontSize - 2.5, weight: .medium, design: .monospaced))
                                    .foregroundColor(sel ? .white.opacity(0.82) : textSecondary)
                                Text(item.text).font(.system(size: vm.fontSize, weight: sel ? .medium : .regular))
                                    .foregroundColor(sel ? .white : textPrimary)
                                Spacer(minLength: 16)
                            }
                            .padding(.horizontal, 10).padding(.vertical, 5)
                            .background(sel ? accentSwiftUI : Color.clear).cornerRadius(pillRadius)
                        }.buttonStyle(.plain)
                    }
                }.frame(minWidth: 190)
            }
        }
        .padding(10)
        .background(cardBg)
        .overlay(RoundedRectangle(cornerRadius: vm.cornerRadius).stroke(isDark ? Color.white.opacity(0.14) : Color.black.opacity(0.08), lineWidth: 0.7))
        .cornerRadius(vm.cornerRadius)
        .shadow(color: Color.black.opacity(isDark ? 0.35 : 0.14), radius: 14, x: 0, y: 6)
    }

    // MARK: - Tab 2: Input Schemes & Shortcuts

    private var inputTab: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("输入方案与智能习惯").font(.title2).bold()

            settingsCard(title: "拼音输入方案") {
                VStack(alignment: .leading, spacing: 12) {
                    HStack(spacing: 8) {
                        schemaTile("全拼", subtitle: "标准全拼", tag: 0)
                        schemaTile("小鹤双拼", subtitle: "主流高效", tag: 1)
                        schemaTile("自然码", subtitle: "经典双拼", tag: 2)
                        schemaTile("微软双拼", subtitle: "Windows 习惯", tag: 3)
                        schemaTile("搜狗双拼", subtitle: "搜狗兼容", tag: 4)
                    }

                    HStack {
                        Stepper("每页候选词数量：\(vm.pageSize) 个", value: $vm.pageSize, in: 3...9)
                            .onChange(of: vm.pageSize) { vm.pushConfig() }
                        Spacer()
                        if vm.schema != 0 {
                            Button(vm.showDoublePinyinMap ? "收起双拼键位图" : "查看小鹤双拼键位速查") {
                                vm.showDoublePinyinMap.toggle()
                            }.buttonStyle(.bordered).font(.caption)
                        }
                    }

                    if vm.showDoublePinyinMap {
                        Text("声母：V=zh  I=ch  U=sh  |  韵母：Q=iu W=ei R=uan T=ue/ve Y=un O=o/uo P=ie S=ong/iong D=ai F=en G=eng H=ang J=an K=ing/uai L=iang/uang Z=ou X=ia/ua C=ao V=ui/v B=in N=iao M=ian")
                            .font(.system(size: 11.5, design: .monospaced)).foregroundColor(.secondary)
                            .padding(10).background(Color.primary.opacity(0.04)).cornerRadius(8)
                    }
                }
            }

            settingsCard(title: "中英切换快捷键策略") {
                Picker("Shift 单按切换中英文", selection: $vm.shiftMode) {
                    Text("左右 Shift 均可").tag(UInt32(0))
                    Text("仅左 Shift").tag(UInt32(1))
                    Text("仅右 Shift").tag(UInt32(2))
                    Text("关闭 Shift 切换").tag(UInt32(3))
                }
                .pickerStyle(.segmented)
                .onChange(of: vm.shiftMode) { vm.pushConfig() }
                Text("快捷键：Ctrl+Z 撤销上屏 · Option+←/→ 改字 · Shift+←/→ 句内锁词重算 · Option+↓ 5×5 网格 · [ / ] 以词定字")
                    .font(.caption).foregroundColor(.secondary)
            }

            settingsCard(title: "文本输入强相关增强") {
                VStack(alignment: .leading, spacing: 10) {
                    Toggle("上屏后下一词智能预测（复用 85 万 Bigram + 个人习惯，数字/Tab 连打）", isOn: $vm.nextWordPrediction).onChange(of: vm.nextWordPrediction) { vm.pushConfig() }
                    Toggle("声形辅助码（全拼/双拼后输入 ;偏旁，如 li;m → 李、he;s → 河）", isOn: $vm.auxCodeEnabled).onChange(of: vm.auxCodeEnabled) { vm.pushConfig() }
                    Toggle("Vim / 终端 / IDE 按 Esc 自动切回英文模式", isOn: $vm.escAutoEnglish).onChange(of: vm.escAutoEnglish) { vm.pushConfig() }
                    Divider()
                    Toggle("中英文智能自动空格（含句中中英混输自动空格）", isOn: $vm.autoSpace).onChange(of: vm.autoSpace) { vm.pushConfig() }
                    Toggle("句中中英混输与 2.2 万英文词联想", isOn: $vm.englishMixed).onChange(of: vm.englishMixed) { vm.pushConfig() }
                    Toggle("智能标点（数字后小数点自动输出半角 .）", isOn: $vm.smartPunctuation).onChange(of: vm.smartPunctuation) { vm.pushConfig() }
                    Toggle("智能中英文成对引号（自动交替 “ ” / ‘ ’）", isOn: $vm.autoPairQuotes).onChange(of: vm.autoPairQuotes) { vm.pushConfig() }
                    Toggle("Emoji 语义联想", isOn: $vm.emojiSuggestions).onChange(of: vm.emojiSuggestions) { vm.pushConfig() }
                    Toggle("拼音智能容错纠错（韵母颠倒 + QWERTY 物理邻键容错）", isOn: $vm.typoCorrection).onChange(of: vm.typoCorrection) { vm.pushConfig() }
                    Toggle("以词定字（按 [ 选首字，] 选尾字）", isOn: $vm.bracketSelect).onChange(of: vm.bracketSelect) { vm.pushConfig() }
                }
            }

            settingsCard(title: "模糊音配置") {
                let fuzzyItems: [(String, UInt32)] = [
                    ("zh = z", 1 << 0), ("ch = c", 1 << 1), ("sh = s", 1 << 2),
                    ("l = n", 1 << 3), ("f = h", 1 << 4), ("r = l", 1 << 5),
                    ("an = ang", 1 << 6), ("en = eng", 1 << 7), ("in = ing", 1 << 8),
                    ("ian = iang", 1 << 9), ("uan = uang", 1 << 10),
                ]
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 112), spacing: 8)], spacing: 8) {
                    ForEach(fuzzyItems, id: \.1) { label, bit in
                        let on = vm.isFuzzyEnabled(bit)
                        Button { vm.toggleFuzzyBit(bit) } label: {
                            HStack(spacing: 5) {
                                Image(systemName: on ? "checkmark.circle.fill" : "circle").font(.system(size: 12))
                                Text(label).font(.system(size: 12.5, weight: on ? .semibold : .regular, design: .monospaced))
                            }
                            .frame(maxWidth: .infinity).padding(.vertical, 7)
                            .background(on ? accentSwiftUI.opacity(0.15) : Color.primary.opacity(0.04))
                            .foregroundColor(on ? accentSwiftUI : .primary)
                            .overlay(RoundedRectangle(cornerRadius: 8).stroke(on ? accentSwiftUI.opacity(0.5) : Color.clear, lineWidth: 1))
                            .cornerRadius(8)
                        }.buttonStyle(.plain)
                    }
                }
            }
        }
    }

    private func schemaTile(_ title: String, subtitle: String, tag: UInt32) -> some View {
        let active = (vm.schema == tag)
        return Button {
            vm.schema = tag; vm.pushConfig()
        } label: {
            VStack(spacing: 3) {
                Text(title).font(.system(size: 13, weight: active ? .semibold : .medium))
                Text(subtitle).font(.system(size: 10.5)).foregroundColor(active ? .white.opacity(0.85) : .secondary)
            }
            .frame(maxWidth: .infinity).padding(.vertical, 10)
            .background(active ? accentSwiftUI : Color.primary.opacity(0.045))
            .foregroundColor(active ? .white : .primary).cornerRadius(10)
        }.buttonStyle(.plain)
    }

    // MARK: - Tab 3: Lexicon & Personal Dictionary Studio

    private var lexiconTab: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack {
                Text("词库录入与个人词典管理").font(.title2).bold()
                Spacer()
                Button { vm.exportUserBackup() } label: {
                    Label("导出个人词库备份", systemImage: "square.and.arrow.up")
                }.buttonStyle(.bordered)
            }

            HStack(spacing: 12) {
                kpiBadge(title: "已载入总词条", value: vm.formatCount(vm.stats.entries), icon: "character.book.closed")
                kpiBadge(title: "Unigram 词表", value: vm.formatCount(vm.stats.unigrams), icon: "chart.bar")
                kpiBadge(title: "Bigram 模型", value: vm.formatCount(vm.stats.bigrams), icon: "arrow.triangle.branch")
                kpiBadge(title: "Trigram 模型", value: vm.formatCount(vm.stats.trigrams), icon: "network")
            }

            // Drag & Drop Zone
            VStack(spacing: 10) {
                Image(systemName: "arrow.down.doc.fill").font(.system(size: 26))
                    .foregroundColor(vm.isDropTargeted ? accentSwiftUI : .secondary)
                Text("将词库文件拖放到此处立即编译并热加载").font(.system(size: 14, weight: .semibold))
                Text("支持 搜狗细胞词库 (.scel) · Rime (.dict.yaml) · TSV/CSV · 纯中文术语表 (.txt 自动注音)")
                    .font(.caption).foregroundColor(.secondary)
                HStack(spacing: 10) {
                    Button("选择文件编译为独立词库包...") { pickAndImport(asPack: true) }
                        .buttonStyle(.borderedProminent).tint(accentSwiftUI)
                    Button("合并到个人动态词库...") { pickAndImport(asPack: false) }.buttonStyle(.bordered)
                }.padding(.top, 2)
            }
            .frame(maxWidth: .infinity).padding(.vertical, 18)
            .background(vm.isDropTargeted ? accentSwiftUI.opacity(0.10) : Color(nsColor: .controlBackgroundColor))
            .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(vm.isDropTargeted ? accentSwiftUI : Color.primary.opacity(0.14), style: StrokeStyle(lineWidth: 1.5, dash: [6, 4])))
            .cornerRadius(12)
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

            // Mounted Packs Manager (prominently placed directly below Drag & Drop Zone!)
            let userPacksCount = vm.packs.filter { !$0.isSystem }.count
            settingsCard(title: "已挂载词库包管理（系统底座 + \(userPacksCount) 个已导入扩展词库 · 实时热生效）") {
                VStack(alignment: .leading, spacing: 10) {
                    ForEach(vm.packs) { pack in
                        HStack(spacing: 12) {
                            Image(systemName: pack.isSystem ? "cpu" : "books.vertical.fill")
                                .font(.system(size: 16)).foregroundColor(pack.enabled ? accentSwiftUI : .secondary).frame(width: 26)
                            VStack(alignment: .leading, spacing: 2) {
                                HStack(spacing: 6) {
                                    Text(pack.name).font(.system(size: 13.5, weight: .semibold))
                                    if pack.isSystem {
                                        Text("系统底座").font(.caption2).padding(.horizontal, 6).padding(.vertical, 2)
                                            .background(accentSwiftUI.opacity(0.14)).foregroundColor(accentSwiftUI).cornerRadius(5)
                                    } else {
                                        Text(pack.enabled ? "已启用" : "已停用").font(.caption2).padding(.horizontal, 6).padding(.vertical, 2)
                                            .background((pack.enabled ? Color.green : Color.secondary).opacity(0.14))
                                            .foregroundColor(pack.enabled ? .green : .secondary).cornerRadius(5)
                                    }
                                }
                                Text("\(pack.entryCount) 条词条  ·  \(pack.path)").font(.caption).foregroundColor(.secondary).lineLimit(1).truncationMode(.middle)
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
                                )).labelsHidden()
                                Button(role: .destructive) {
                                    _ = EngineBridge.shared.removePack(id: pack.id)
                                    FlowNotifications.broadcastSettingsChanged()
                                    vm.packs = EngineBridge.shared.listPacks()
                                    vm.stats = EngineBridge.shared.getStats()
                                    vm.showStatus("已卸载扩展词库「\(pack.name)」")
                                } label: { Image(systemName: "trash") }.buttonStyle(.borderless)
                                    .help("卸载并移除该词库包")
                            }
                        }
                        if pack.id != vm.packs.last?.id { Divider() }
                    }
                    if userPacksCount == 0 {
                        Divider()
                        HStack(spacing: 6) {
                            Image(systemName: "info.circle").foregroundColor(.secondary)
                            Text("暂未导入外部词库包。将 .scel / .dict.yaml / .txt 词库拖入上方虚线框后，会立刻显示在这里供随时开关或卸载。")
                                .font(.caption).foregroundColor(.secondary)
                        }
                    }
                }
            }

            settingsCard(title: "单条极速录词（实时置顶生效）") {
                HStack(spacing: 10) {
                    TextField("输入词条（如：FlowIME、具身智能）", text: $vm.newWordText).textFieldStyle(.roundedBorder)
                    TextField("拼音（留空自动 G2P 注音）", text: $vm.newWordPinyin).textFieldStyle(.roundedBorder)
                    Button("立即录入") { vm.addQuickWord() }.buttonStyle(.borderedProminent).tint(accentSwiftUI)
                }
            }

            // Personal Learned Dictionary Browser
            settingsCard(title: "个人自学习词库（共 \(vm.userWords.count) 条 · 支持搜索、置顶与删除）") {
                VStack(alignment: .leading, spacing: 10) {
                    HStack {
                        TextField("搜索词条或拼音...", text: $vm.userWordQuery)
                            .textFieldStyle(.roundedBorder)
                            .onChange(of: vm.userWordQuery) { vm.refreshUserWords() }
                        Button("刷新") { vm.refreshUserWords() }.buttonStyle(.bordered)
                    }
                    if vm.userWords.isEmpty {
                        Text("暂无个人自学习词条，正常打字或上方录词后将自动积累于此。").font(.caption).foregroundColor(.secondary).padding(.vertical, 6)
                    } else {
                        ForEach(vm.userWords.prefix(30)) { item in
                            HStack {
                                Text(item.word).font(.system(size: 13.5, weight: .medium))
                                Text(item.pinyin).font(.system(size: 12, design: .monospaced)).foregroundColor(.secondary)
                                Spacer()
                                Text(String(format: "频次 %.1f", item.freq)).font(.caption).foregroundColor(.secondary)
                                Button {
                                    _ = EngineBridge.shared.setUserWordPinned(pinyin: item.pinyin, word: item.word, pinned: !item.pinned)
                                    vm.refreshUserWords()
                                } label: {
                                    Image(systemName: item.pinned ? "pin.fill" : "pin")
                                        .foregroundColor(item.pinned ? accentSwiftUI : .secondary)
                                }.buttonStyle(.borderless)
                                Button(role: .destructive) {
                                    _ = EngineBridge.shared.deleteUserWord(pinyin: item.pinyin, word: item.word)
                                    vm.refreshUserWords()
                                } label: { Image(systemName: "trash") }.buttonStyle(.borderless)
                            }
                            Divider()
                        }
                    }
                }
            }

            // Blocked Words Recovery
            if !vm.blockedWords.isEmpty {
                settingsCard(title: "已屏蔽误词黑名单（\(vm.blockedWords.count) 条）") {
                    ForEach(vm.blockedWords) { bw in
                        HStack {
                            Text(bw.word).font(.system(size: 13))
                            Text(bw.pinyin).font(.caption).foregroundColor(.secondary)
                            Spacer()
                            Button("恢复候选") {
                                _ = EngineBridge.shared.unblockWord(pinyin: bw.pinyin, word: bw.word)
                                vm.refreshUserWords()
                            }.buttonStyle(.bordered).font(.caption)
                        }
                        if bw.id != vm.blockedWords.last?.id { Divider() }
                    }
                }
            }
        }
    }

    // MARK: - Tab 4: Snippets

    private var snippetsTab: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("自定义短语与动态模板").font(.title2).bold()

            settingsCard(title: "新建短语") {
                VStack(alignment: .leading, spacing: 10) {
                    HStack(spacing: 10) {
                        TextField("触发码（如 yx / dz）", text: $vm.newSnippetCode).textFieldStyle(.roundedBorder).frame(width: 145)
                        TextField("展开内容（如 me@example.com 或 $date）", text: $vm.newSnippetExpansion).textFieldStyle(.roundedBorder)
                        Toggle("动态", isOn: $vm.newSnippetDynamic)
                        Button("添加") { vm.addSnippet() }.buttonStyle(.borderedProminent).tint(accentSwiftUI)
                    }
                    HStack(spacing: 6) {
                        Text("点击插入动态变量：").font(.caption).foregroundColor(.secondary)
                        ForEach(["$date", "$time", "$datetime", "$year", "$weekday"], id: \.self) { token in
                            Button(token) { vm.insertVariable(token) }.buttonStyle(.bordered).font(.system(size: 11, design: .monospaced))
                        }
                    }
                }
            }

            settingsCard(title: "当前短语列表（\(vm.snippets.count) 条）") {
                VStack(spacing: 8) {
                    ForEach(vm.snippets) { s in
                        HStack {
                            Text(s.code).font(.system(size: 13, weight: .bold, design: .monospaced))
                                .padding(.horizontal, 8).padding(.vertical, 3)
                                .background(accentSwiftUI.opacity(0.12)).foregroundColor(accentSwiftUI).cornerRadius(6)
                                .frame(width: 90, alignment: .leading)
                            Text(s.expansion).lineLimit(1)
                            Spacer()
                            if s.isDynamic {
                                Text("动态模板").font(.caption2).padding(.horizontal, 6).padding(.vertical, 2)
                                    .background(Color.blue.opacity(0.14)).foregroundColor(.blue).cornerRadius(4)
                            }
                            Button(role: .destructive) {
                                _ = EngineBridge.shared.deleteSnippet(code: s.code, expansion: s.expansion)
                                vm.snippets = EngineBridge.shared.listSnippets()
                            } label: { Image(systemName: "trash") }.buttonStyle(.borderless)
                        }
                        if s.id != vm.snippets.last?.id { Divider() }
                    }
                }
            }
        }
    }

    // MARK: - Tab 5: App Rules

    private var appRulesTab: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("应用级中英文状态记忆").font(.title2).bold()
            Text("切入指定应用时自动切换为默认语言（例如终端/VSCode/Xcode 默认英文，聊天软件默认中文）。")
                .font(.subheadline).foregroundColor(.secondary)

            settingsCard(title: "添加应用规则") {
                HStack(spacing: 10) {
                    TextField("Bundle ID（例如 com.tencent.xinWeChat）", text: $vm.newAppBundleId).textFieldStyle(.roundedBorder)
                    Picker("", selection: $vm.newAppChineseMode) {
                        Text("默认英文").tag(false)
                        Text("默认中文").tag(true)
                    }.pickerStyle(.segmented).frame(width: 150)
                    Button("添加") { vm.addAppRule() }.buttonStyle(.borderedProminent).tint(accentSwiftUI)
                    Button("选择 App...") { vm.pickAppForRule() }.buttonStyle(.bordered)
                }
            }

            settingsCard(title: "已配置的应用规则（\(vm.appRules.count) 个）") {
                VStack(spacing: 8) {
                    ForEach(vm.appRules) { rule in
                        HStack {
                            Image(systemName: "app.fill").foregroundColor(.secondary)
                            Text(rule.bundleId).font(.system(size: 13, design: .monospaced))
                            Spacer()
                            Picker("", selection: Binding(
                                get: { rule.chineseMode },
                                set: { cn in
                                    EngineBridge.shared.setAppModeRule(bundleId: rule.bundleId, chineseMode: cn)
                                    vm.appRules = EngineBridge.shared.listAppModes()
                                }
                            )) {
                                Text("英文").tag(false)
                                Text("中文").tag(true)
                            }.pickerStyle(.segmented).frame(width: 110)
                            Button(role: .destructive) {
                                EngineBridge.shared.deleteAppModeRule(bundleId: rule.bundleId)
                                vm.appRules = EngineBridge.shared.listAppModes()
                            } label: { Image(systemName: "trash") }.buttonStyle(.borderless)
                        }
                        if rule.id != vm.appRules.last?.id { Divider() }
                    }
                }
            }
        }
    }

    // MARK: - Tab 6: CRDT Multi-Device Sync, Clipboard History & CoreML Reranker

    private var syncAndPowerTab: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("多端同步与高阶智能能力").font(.title2).bold()

            // CRDT Sync Card
            settingsCard(title: "CRDT 增量多端同步（无冲突合并个人词频、Bigram、短语与应用规则）") {
                VStack(alignment: .leading, spacing: 10) {
                    Text("默认指向 iCloud Drive 目录，也可指向 Dropbox / Syncthing / 本地网盘同步文件夹，macOS、iOS 与 Windows 共享同一套 CRDT 协议。")
                        .font(.caption).foregroundColor(.secondary)
                    HStack(spacing: 8) {
                        TextField("同步目录路径", text: $vm.syncDir).textFieldStyle(.roundedBorder)
                        Button("选择目录...") { vm.pickSyncDirectory() }.buttonStyle(.bordered)
                        Button("立即双向同步") { vm.runCrdtSync() }.buttonStyle(.borderedProminent).tint(accentSwiftUI)
                    }
                    if !vm.lastSyncSummary.isEmpty {
                        Text(vm.lastSyncSummary).font(.caption).foregroundColor(accentSwiftUI)
                    }
                }
            }

            // Privacy-First Clipboard History
            settingsCard(title: "纯本地剪贴板历史快捷粘贴") {
                VStack(alignment: .leading, spacing: 8) {
                    Toggle("启用本地剪贴板历史（输入 jqb 直接在候选窗粘贴最近 20 条记录）", isOn: $vm.clipboardEnabled)
                        .onChange(of: vm.clipboardEnabled) { vm.pushConfig() }
                    Text("隐私保护承诺：默认关闭；开启后仅纯内存缓存、绝不写入明文磁盘，且自动过滤 1Password / Bitwarden / 钥匙串等密码管理器标记的敏感条目。")
                        .font(.caption).foregroundColor(.secondary)
                }
            }

            // On-Device Neural Reranker (CoreML / ANE)
            settingsCard(title: "端侧长句智能重排（IReranker + CoreML / Apple Neural Engine）") {
                VStack(alignment: .leading, spacing: 10) {
                    Toggle("启用长句（≥ 6 字符）端侧重排（含 4 ms 超时熔断保护）", isOn: $vm.rerankerEnabled)
                        .onChange(of: vm.rerankerEnabled) { vm.pushConfig() }
                    HStack {
                        Image(systemName: CoreMLRerankerBridge.shared.modelLoaded ? "bolt.circle.fill" : "cpu")
                            .foregroundColor(accentSwiftUI)
                        Text(CoreMLRerankerBridge.shared.statusDescription).font(.caption).foregroundColor(.secondary)
                        Spacer()
                        Button("打开模型目录") {
                            NSWorkspace.shared.open(URL(fileURLWithPath: CoreMLRerankerBridge.modelsDirectory))
                        }.buttonStyle(.bordered).font(.caption)
                    }
                }
            }
        }
    }

    // MARK: - Helpers

    private func settingsCard<Content: View>(title: String, @ViewBuilder content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(title).font(.system(size: 13.5, weight: .semibold))
            content()
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(Color(nsColor: .controlBackgroundColor))
        .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color.primary.opacity(0.06), lineWidth: 1))
        .cornerRadius(12)
    }

    private func pickAndImport(asPack: Bool) {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        panel.title = "选择要录入的词库文件 (.scel / .dict.yaml / .txt / .tsv)"
        if panel.runModal() == .OK, let url = panel.url {
            vm.importLexiconFile(url: url, asPack: asPack)
        }
    }
}

final class SettingsWindowController: NSWindowController {
    static let shared = SettingsWindowController()

    private init() {
        let hosting = NSHostingController(rootView: SettingsRootView())
        let win = NSWindow(contentViewController: hosting)
        win.title = "FlowIME"
        win.styleMask = [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView]
        win.titlebarAppearsTransparent = false
        win.setContentSize(NSSize(width: 890, height: 640))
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
