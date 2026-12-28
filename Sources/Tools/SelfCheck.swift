import Foundation
import Security

/// 无头自测：同时验证 Cursor (Grok) 与 Antigravity 2.0 桌面端数据链路，以及安全存储。
/// 绝不打印任何 token，也绝不覆盖用户真实的钥匙串/配置文件。
enum SelfCheck {

    static func run() -> Int32 {
        var lines: [String] = []
        var failed = false
        let store = KeychainStore()
        let cursorProvider = CursorProvider(store: store)
        let agyProvider = AntigravityProvider(store: store)

        lines.append("=== GGUsage Self-Check (Grok / Cursor & Antigravity 2.0) ===")

        // MARK: 1) Cursor (Grok) 验证
        lines.append("")
        lines.append("[Cursor · Grok]")
        let resolved = cursorProvider.auth.resolveToken()
        var cursorOK = false
        switch resolved.source {
        case .manual:
            lines.append("  [ok] token 来源：手动保存")
        case .auto:
            let email = resolved.email.map { " (email: \($0))" } ?? ""
            let plan = resolved.membership.map { " (plan: \($0))" } ?? ""
            lines.append("  [ok] token 来源：Cursor 本地自动读取\(email)\(plan)")
        case .none:
            lines.append("  [warn] 未找到 Cursor accessToken（无手动 token，也未检测到本机 Cursor 登录态）")
        }

        if let token = resolved.token {
            let res = runAsync(timeout: 40) {
                do {
                    let usage = try await cursorProvider.fetchPeriodUsageWithTimeout(token: token)
                    var out: [String] = []
                    out.append("  [ok] GetCurrentPeriodUsage HTTP 200")
                    if let pu = usage.planUsage {
                        out.append(String(format: "  [ok] Cursor Models (autoPercentUsed): %.2f%%", pu.autoPercentUsed ?? -1))
                        out.append(String(format: "  [ok] Other Models (apiPercentUsed): %.2f%%", pu.apiPercentUsed ?? -1))
                    } else {
                        out.append("  [warn] 响应中没有 planUsage（账户形态可能与按量套餐不同）")
                    }
                    if let s = usage.billingCycleStart, let e = usage.billingCycleEnd {
                        out.append("  [ok] 计费周期: \(Formatting.msDate(s)) → \(Formatting.msDate(e))")
                    }
                    if let info = try? await cursorProvider.api.fetchPlanInfo(token: token)?.planInfo {
                        let amount = (info.includedAmountCents ?? 0) / 100
                        out.append("  [ok] GetPlanInfo: \(info.planName ?? "?") \(info.price ?? "") (included $\(String(format: "%.2f", amount)))")
                    }
                    if let agg = try? await cursorProvider.api.fetchAggregatedUsageEvents(token: token) {
                        if let breakdown = CursorProvider.computeBreakdown(usage: usage, agg: agg) {
                            let spend = usage.planUsage?.totalSpend ?? -1
                            let diff = abs(breakdown.totalCents - spend)
                            out.append(String(
                                format: "  [ok] GetAggregatedUsageEvents: Cursor $%.2f / Other $%.2f (合计 $%.2f, 误差 $%.2f)",
                                breakdown.cursorCents / 100, breakdown.otherCents / 100, breakdown.totalCents / 100, diff / 100
                            ))
                            if let top = breakdown.topModels.first {
                                out.append(String(format: "  [ok] Top 模型: %@ $%.2f", top.name, top.cents / 100))
                            }
                        } else {
                            out.append("  [ok] GetAggregatedUsageEvents: 本周期暂无聚合消耗明细")
                        }
                    }
                    return (out.joined(separator: "\n"), false, true)
                } catch {
                    return ("  [FAIL] Cursor API 请求失败: \(error.localizedDescription)", true, false)
                }
            }
            if res.failed { failed = true }
            cursorOK = res.ok
            lines.append(res.output)
        }

        // MARK: 2) Antigravity 2.0 验证
        lines.append("")
        lines.append("[Antigravity 2.0 · Gemini]")
        var agyOK = false
        let localHistory = agyProvider.scanLocalHistory()
        lines.append(
            "  [ok] 本地对话库扫描: 桌面端 \(localHistory.desktopSessionCount) 库"
                + "（今日 \(Formatting.tokens(localHistory.desktopToday.totalTokens)) / 7天 \(Formatting.tokens(localHistory.desktopLast7Days.totalTokens)) / 累计 \(Formatting.tokens(localHistory.desktopAllTime.totalTokens)) tokens）"
                + "，CLI \(localHistory.cliSessionCount) 库"
        )
        if let top = localHistory.topModelsAll7Days.first ?? localHistory.topModelsAllAllTime.first {
            lines.append("  [ok] 本地消耗最高模型: \(top.model) (\(Formatting.tokens(top.totals.totalTokens)) tokens, \(top.totals.turns) 轮)")
        }

        if let bin = agyProvider.resolvedCLIPath() {
            lines.append("  [ok] agy CLI 路径: \(bin)")
            let res = runAsync(timeout: 45) {
                do {
                    let quota = try await agyProvider.fetchQuotaSummary()
                    var out: [String] = []
                    out.append("  [ok] agy /usage 成功 (v\(quota.cliVersion ?? "?"), \(quota.groups.count) 个配额组)")
                    for g in quota.groups {
                        let summary = g.buckets.map { b -> String in
                            let used = b.usageKnown ? Formatting.percent1(b.usedPercent) : "n/a"
                            let cd = b.countdownText.map { " (\($0)重置)" } ?? ""
                            return "\(b.windowKind.shortLabel) 已用 \(used)\(cd)"
                        }.joined(separator: " | ")
                        out.append("       - \(g.displayTitle): \(summary)")
                    }
                    if let compact = quota.compactPercentTitle {
                        out.append("  [ok] Antigravity 状态栏标题片段: A \(compact)")
                    }
                    if let credits = await agyProvider.fetchCredits() {
                        out.append("  [ok] agy /credits: remaining_credits = \(credits.remainingCredits)")
                    } else {
                        out.append("  [warn] agy /credits 未返回数据（不影响主配额展示）")
                    }
                    return (out.joined(separator: "\n"), false, true)
                } catch {
                    return ("  [FAIL] Antigravity /usage 失败: \(error.localizedDescription)", true, false)
                }
            }
            if res.failed { failed = true }
            agyOK = res.ok
            lines.append(res.output)
        } else {
            lines.append("  [warn] 未检测到 agy CLI（本地 Token 历史仍可用；安装 agy 可显示实时 5h/周配额）")
        }

        // MARK: 3) 钥匙串与配置文件隔离读写自检（绝不破坏真实配置）
        lines.append("")
        lines.append("[Storage]")
        let kcOK = probeIsolatedKeychain()
        lines.append(kcOK
            ? "  [ok] macOS 钥匙串隔离读写/清除正常"
            : "  [warn] 钥匙串不可用（受限沙箱环境属预期；本机直接运行时正常）")

        let fileOK = probeIsolatedConfigFile()
        lines.append(fileOK
            ? "  [ok] 600 权限本地配置文件隔离读写正常"
            : "  [FAIL] 本地配置文件写入失败")
        if !fileOK { failed = true }

        // 若两端均未拉到有效数据，给出明确失败状态
        if !cursorOK && !agyOK && !localHistory.hasAnyData {
            lines.append("")
            lines.append("[FAIL] Cursor 与 Antigravity 2.0 均未获取到有效数据")
            failed = true
        }

        print(lines.joined(separator: "\n"))
        return failed ? 1 : 0
    }

    private static func probeIsolatedKeychain() -> Bool {
        let probeService = "com.ggusage.menubar.selfcheck"
        let probeAccount = "probe-\(UUID().uuidString)"
        let probeValue = "ok-\(UUID().uuidString)"
        let baseQuery: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: probeService,
            kSecAttrAccount as String: probeAccount,
        ]
        SecItemDelete(baseQuery as CFDictionary)
        var addQuery = baseQuery
        addQuery[kSecValueData as String] = Data(probeValue.utf8)
        addQuery[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlock
        guard SecItemAdd(addQuery as CFDictionary, nil) == errSecSuccess else { return false }

        var readQuery = baseQuery
        readQuery[kSecReturnData as String] = true
        readQuery[kSecMatchLimit as String] = kSecMatchLimitOne
        var item: CFTypeRef?
        let ok = SecItemCopyMatching(readQuery as CFDictionary, &item) == errSecSuccess
            && (item as? Data).flatMap({ String(data: $0, encoding: .utf8) }) == probeValue
        SecItemDelete(baseQuery as CFDictionary)
        return ok
    }

    private static func probeIsolatedConfigFile() -> Bool {
        let tmpDir = FileManager.default.temporaryDirectory
            .appendingPathComponent("ggusage-selfcheck-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: tmpDir) }
        setenv("GGUSAGE_HOME", tmpDir.path, 1)
        defer { unsetenv("GGUSAGE_HOME") }

        let tempStore = KeychainStore()
        let probe = "probe-\(UUID().uuidString)"
        let saved = tempStore.saveCursorTokenToFile(probe)
        let loaded = tempStore.loadCursorTokenFromFile() == probe
        let cleared = tempStore.clearCursorTokenFromFile()
        let defaultOrder = tempStore.loadAgentOrder() == .default
        tempStore.saveAgentOrder(AgentOrder.parse("gpt,gemini,grok"))
        let customOrder = tempStore.loadAgentOrder().serialized == "gpt,gemini,grok"
            && tempStore.loadAgentOrder().orderedPanelTabs == [.overview, .antigravity, .cursor]
        let invalidFallsBack = AgentOrder.parse("grok,grok,gpt") == .default
        return saved && loaded && cleared && defaultOrder && customOrder && invalidFallsBack
    }

    private static func runAsync(
        timeout: TimeInterval,
        _ body: @escaping () async -> (output: String, failed: Bool, ok: Bool)
    ) -> (output: String, failed: Bool, ok: Bool) {
        let sem = DispatchSemaphore(value: 0)
        var result: (output: String, failed: Bool, ok: Bool) = ("  [FAIL] 超时", true, false)
        Task {
            result = await body()
            sem.signal()
        }
        _ = sem.wait(timeout: .now() + timeout)
        return result
    }
}
