import Foundation
import AppKit

@MainActor
final class PanelModel: ObservableObject {

    // MARK: - 面板导航与显示设置

    @Published var activeTab: PanelTab = .overview
    @Published var statusTitle: String = ""
    @Published var lastUpdated: Date?
    @Published var showSettings: Bool = false
    @Published var menuBarDisplayMode: MenuBarDisplayMode = .both
    @Published var includeCLITokens: Bool = true
    @Published var agentOrder: AgentOrder = .default

    // MARK: - Cursor (Grok) 状态

    @Published var cursorPhase: LoadPhase = .idle
    @Published var cursorSnapshot: CursorSnapshot?
    @Published var cursorTokenSource: String = "未配置"

    // MARK: - Antigravity 2.0 状态

    @Published var antigravityPhase: LoadPhase = .idle
    @Published var antigravityQuota: AntigravityQuotaSnapshot?
    @Published var antigravityCredits: AntigravityCreditsInfo?
    @Published var antigravityHistory: AntigravityLocalHistorySnapshot?
    @Published var resolvedAgyPath: String?

    // MARK: - 设置区表单状态

    @Published var settingsCursorToken: String = ""
    @Published var settingsCursorMessage: String = ""
    @Published var settingsAgyPath: String = ""
    @Published var settingsAgyMessage: String = ""

    // MARK: - 依赖与并发防重入

    let store = KeychainStore()
    let cursorProvider: CursorProvider
    let antigravityProvider: AntigravityProvider

    private var isFetchingCursor = false
    private var isFetchingAntigravity = false

    init() {
        self.cursorProvider = CursorProvider(store: store)
        self.antigravityProvider = AntigravityProvider(store: store)
        self.menuBarDisplayMode = store.loadMenuBarDisplayMode()
        self.includeCLITokens = store.loadIncludeCLITokens()
        self.agentOrder = store.loadAgentOrder()
        self.settingsAgyPath = store.loadCustomAgyPath() ?? ""
        self.resolvedAgyPath = antigravityProvider.resolvedCLIPath()
    }

    var isAnyLoading: Bool {
        cursorPhase == .loading || antigravityPhase == .loading
    }

    var headerSubtitle: String {
        var grok = "Grok (Cursor)"
        if let plan = cursorSnapshot?.planName ?? cursorSnapshot?.membership?.capitalized, !plan.isEmpty {
            grok = "Cursor \(plan)"
        }
        var parts: [String] = []
        for agent in agentOrder.macAgents {
            switch agent {
            case .grok: parts.append(grok)
            case .gemini: parts.append("Antigravity 2.0")
            case .gpt: break
            }
        }
        return parts.joined(separator: " · ")
    }

    // MARK: - 刷新调度（双端并发 + 缓存优先静默刷新）

    func refresh() {
        if cursorSnapshot == nil && cursorPhase != .loading {
            cursorPhase = .loading
        }
        if antigravityQuota == nil && antigravityPhase != .loading {
            antigravityPhase = .loading
        }
        Task { await fetchCursor(waitSecondary: false) }
        Task { await fetchAntigravity(waitCredits: false) }
    }

    /// 供截图/自测模式使用：并发等待两端完整数据（包含聚合拆分与 Credits）
    func loadAllData() async {
        async let c: Void = fetchCursor(waitSecondary: true)
        async let a: Void = fetchAntigravity(waitCredits: true)
        _ = await (c, a)
    }

    // MARK: - Cursor 拉取

    func refreshCursorOnly() {
        if cursorSnapshot == nil && cursorPhase != .loading {
            cursorPhase = .loading
        }
        Task { await fetchCursor(waitSecondary: false) }
    }

    private func fetchCursor(waitSecondary: Bool) async {
        guard !isFetchingCursor else {
            Diagnostics.log("Cursor fetch: 已在进行中，跳过")
            return
        }
        isFetchingCursor = true
        defer { isFetchingCursor = false }

        let hasCache = cursorSnapshot != nil
        let t0 = Date()
        let resolved = cursorProvider.auth.resolveToken()
        cursorTokenSource = resolved.source.displayText

        guard let token = resolved.token, !token.isEmpty else {
            Diagnostics.log("Cursor fetch: 未找到 accessToken")
            if !hasCache {
                cursorPhase = .failed("未找到 Cursor accessToken：可在 ⚙️ 设置粘贴 token，或先登录 Cursor 桌面端。")
                recomputeStatusTitle()
            }
            return
        }

        let usage: PeriodUsage
        do {
            usage = try await cursorProvider.fetchPeriodUsageWithTimeout(token: token)
        } catch {
            Diagnostics.log("Cursor fetch: 失败 -> \(error.localizedDescription) (耗时 \(Int(-t0.timeIntervalSinceNow))s)")
            if !hasCache {
                cursorPhase = .failed("Cursor 请求失败：\(error.localizedDescription)")
                recomputeStatusTitle()
            }
            return
        }

        let existingPlan = cursorSnapshot?.planName
        let existingBreakdown = cursorSnapshot?.breakdown
        cursorSnapshot = CursorSnapshot(
            usage: usage,
            planName: existingPlan,
            email: resolved.email ?? cursorSnapshot?.email,
            membership: resolved.membership ?? cursorSnapshot?.membership,
            tokenSource: resolved.source,
            breakdown: existingBreakdown,
            fetchedAt: Date()
        )
        cursorPhase = .loaded
        lastUpdated = Date()
        recomputeStatusTitle()
        Diagnostics.log("Cursor fetch: 主请求成功 (耗时 \(Int(-t0.timeIntervalSinceNow))s)")

        let loadSecondary: () async -> Void = { [weak self] in
            guard let self else { return }
            async let planResp = try? self.cursorProvider.api.fetchPlanInfo(token: token)
            async let aggResp = try? self.cursorProvider.api.fetchAggregatedUsageEvents(token: token)
            let (plan, agg) = await (planResp, aggResp)
            if let planName = plan?.planInfo?.planName, !planName.isEmpty {
                self.cursorSnapshot?.planName = planName
            }
            if let agg, let breakdown = CursorProvider.computeBreakdown(usage: usage, agg: agg) {
                self.cursorSnapshot?.breakdown = breakdown
            }
        }

        if waitSecondary {
            await loadSecondary()
        } else {
            Task { await loadSecondary() }
        }
    }

    // MARK: - Antigravity 2.0 拉取

    func refreshAntigravityOnly() {
        if antigravityQuota == nil && antigravityPhase != .loading {
            antigravityPhase = .loading
        }
        Task { await fetchAntigravity(waitCredits: false) }
    }

    private func fetchAntigravity(waitCredits: Bool) async {
        guard !isFetchingAntigravity else {
            Diagnostics.log("Antigravity fetch: 已在进行中，跳过")
            return
        }
        isFetchingAntigravity = true
        defer { isFetchingAntigravity = false }

        let hasCache = antigravityQuota != nil
        let t0 = Date()
        resolvedAgyPath = antigravityProvider.resolvedCLIPath()

        // 1) 毫秒级扫描本地 Antigravity 2.0 桌面端 + CLI 对话 SQLite Token 消耗
        let provider = self.antigravityProvider
        let localHistory = await Task.detached(priority: .utility) {
            provider.scanLocalHistory()
        }.value
        antigravityHistory = localHistory
        Diagnostics.log("Antigravity local history: desktop=\(localHistory.desktopSessionCount) dbs (\(localHistory.desktopAllTime.turns) turns), cli=\(localHistory.cliSessionCount) dbs")

        // 2) 调用官方 `agy -p /usage --output-format json` 拉取实时订阅配额
        do {
            let quota = try await antigravityProvider.fetchQuotaSummary()
            antigravityQuota = AntigravityQuotaSnapshot(
                groups: quota.groups,
                summaryDescription: quota.summaryDescription,
                credits: antigravityCredits ?? quota.credits,
                cliPath: quota.cliPath,
                cliVersion: quota.cliVersion,
                fetchedAt: quota.fetchedAt
            )
            antigravityPhase = .loaded
            lastUpdated = Date()
            recomputeStatusTitle()
            Diagnostics.log("Antigravity quota: 成功 (\(quota.groups.count) groups, 耗时 \(Int(-t0.timeIntervalSinceNow))s)")
        } catch {
            Diagnostics.log("Antigravity quota: 失败 -> \(error.localizedDescription) (耗时 \(Int(-t0.timeIntervalSinceNow))s)")
            if !hasCache {
                antigravityPhase = .failed(error.localizedDescription)
                recomputeStatusTitle()
            }
            return
        }

        // 3) 辅助拉取 AI Credits（失败静默忽略，不影响主配额展示）
        let loadCredits: () async -> Void = { [weak self] in
            guard let self else { return }
            if let credits = await self.antigravityProvider.fetchCredits() {
                self.antigravityCredits = credits
                if let q = self.antigravityQuota {
                    self.antigravityQuota = AntigravityQuotaSnapshot(
                        groups: q.groups,
                        summaryDescription: q.summaryDescription,
                        credits: credits,
                        cliPath: q.cliPath,
                        cliVersion: q.cliVersion,
                        fetchedAt: q.fetchedAt
                    )
                }
            }
        }

        if waitCredits {
            await loadCredits()
        } else {
            Task { await loadCredits() }
        }
    }

    // MARK: - 状态栏标题合成

    func recomputeStatusTitle() {
        let cursorText = cursorSnapshot?.compactPercentTitle
        let agyText = antigravityQuota?.compactPercentTitle

        switch menuBarDisplayMode {
        case .iconOnly:
            statusTitle = ""
        case .cursorOnly:
            statusTitle = cursorText ?? ""
        case .antigravityOnly:
            statusTitle = agyText ?? ""
        case .both:
            var parts: [String] = []
            for agent in agentOrder.macAgents {
                switch agent {
                case .grok:
                    if let c = cursorText { parts.append("C \(c)") }
                case .gemini:
                    if let a = agyText { parts.append("A \(a)") }
                case .gpt:
                    break
                }
            }
            statusTitle = parts.joined(separator: " · ")
        }
    }

    // MARK: - 设置操作

    func openSettings() {
        settingsCursorToken = ""
        settingsCursorMessage = ""
        settingsAgyPath = store.loadCustomAgyPath() ?? ""
        settingsAgyMessage = ""
        resolvedAgyPath = antigravityProvider.resolvedCLIPath()
        showSettings = true
    }

    func toggleSettings() {
        if showSettings {
            showSettings = false
        } else {
            openSettings()
        }
    }

    func setMenuBarDisplayMode(_ mode: MenuBarDisplayMode) {
        menuBarDisplayMode = mode
        store.saveMenuBarDisplayMode(mode)
        recomputeStatusTitle()
    }

    func setIncludeCLITokens(_ include: Bool) {
        includeCLITokens = include
        store.saveIncludeCLITokens(include)
    }

    func setAgentOrder(_ order: AgentOrder) {
        agentOrder = order
        store.saveAgentOrder(order)
        recomputeStatusTitle()
    }

    func moveAgent(at index: Int, delta: Int) {
        var next = agentOrder
        next.move(index: index, delta: delta)
        setAgentOrder(next)
    }

    func saveManualCursorToken() {
        let t = settingsCursorToken.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !t.isEmpty else {
            settingsCursorMessage = "token 为空，请粘贴后再保存"
            return
        }
        if store.saveCursorTokenToKeychain(t) {
            settingsCursorMessage = "已保存到 macOS 钥匙串 ✓（加密存储）"
            settingsCursorToken = ""
            refreshCursorOnly()
        } else if store.saveCursorTokenToFile(t) {
            settingsCursorMessage = "钥匙串不可用，已写入本机 600 权限配置文件"
            settingsCursorToken = ""
            refreshCursorOnly()
        } else {
            settingsCursorMessage = "保存失败：钥匙串与本地文件均不可用"
        }
    }

    func clearManualCursorToken() {
        let kc = store.clearCursorTokenFromKeychain()
        let file = store.clearCursorTokenFromFile()
        settingsCursorMessage = (kc || file) ? "已清除手动 token，将回退到 Cursor 本地自动读取" : "当前没有手动 token 可清除"
        refreshCursorOnly()
    }

    func saveCustomAgyPath() {
        let trimmed = settingsAgyPath.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmed.isEmpty {
            store.saveCustomAgyPath(nil)
            resolvedAgyPath = antigravityProvider.resolvedCLIPath()
            settingsAgyMessage = resolvedAgyPath != nil ? "已恢复自动检测 ✓" : "已清除自定义路径（未自动检测到 agy）"
            refreshAntigravityOnly()
            return
        }
        let expanded = (trimmed as NSString).expandingTildeInPath
        guard FileManager.default.isExecutableFile(atPath: expanded) else {
            settingsAgyMessage = "路径不存在或不可执行：\(trimmed)"
            return
        }
        store.saveCustomAgyPath(trimmed)
        resolvedAgyPath = antigravityProvider.resolvedCLIPath()
        settingsAgyMessage = "已保存 agy 路径 ✓"
        refreshAntigravityOnly()
    }

    func resetCustomAgyPath() {
        settingsAgyPath = ""
        store.saveCustomAgyPath(nil)
        resolvedAgyPath = antigravityProvider.resolvedCLIPath()
        settingsAgyMessage = resolvedAgyPath != nil ? "已恢复自动检测（\(resolvedAgyPath!)）" : "已重置，未在默认路径发现 agy"
        refreshAntigravityOnly()
    }
}
