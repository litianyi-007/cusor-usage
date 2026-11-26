import SwiftUI

/// Antigravity 2.0 桌面端订阅配额与本地 Token 消耗视图
struct AntigravitySectionView: View {
    @ObservedObject var model: PanelModel
    var detailed: Bool = false

    private let geminiAccent = Color(red: 0.16, green: 0.80, blue: 0.68)
    private let partnerAccent = Color(red: 0.30, green: 0.62, blue: 0.98)

    var body: some View {
        GlassCard {
            VStack(alignment: .leading, spacing: 9) {
                sectionHeader
                quotaContent
                if let history = model.antigravityHistory, history.hasAnyData {
                    localTokenSection(history)
                }
            }
        }
    }

    private var sectionHeader: some View {
        HStack(spacing: 7) {
            Image(nsImage: BrandIcon.makeAntigravityBadge(size: 18))
                .resizable()
                .frame(width: 18, height: 18)
            Text("Antigravity 2.0")
                .font(.subheadline.weight(.semibold))
            Spacer()
            if case .loading = model.antigravityPhase {
                ProgressView().controlSize(.mini)
            } else {
                HStack(spacing: 5) {
                    if let credits = model.antigravityCredits ?? model.antigravityQuota?.credits {
                        Text("Credits \(creditsText(credits.remainingCredits))")
                            .font(.caption2.weight(.medium))
                            .monospacedDigit()
                            .padding(.horizontal, 6)
                            .padding(.vertical, 1.5)
                            .background(Capsule().fill(Color.primary.opacity(0.07)))
                            .foregroundColor(.secondary)
                    }
                    if let v = model.antigravityQuota?.cliVersion {
                        Text("agy \(v)")
                            .font(.caption2)
                            .foregroundColor(.secondary)
                    }
                }
            }
        }
    }

    // MARK: - 订阅配额（5h 窗口 + 每周配额）

    @ViewBuilder
    private var quotaContent: some View {
        switch model.antigravityPhase {
        case .loading where model.antigravityQuota == nil:
            HStack {
                Spacer()
                ProgressView("正在读取 Antigravity 订阅配额…")
                    .controlSize(.small)
                Spacer()
            }
            .padding(.vertical, 8)

        case .failed(let msg) where model.antigravityQuota == nil:
            VStack(alignment: .leading, spacing: 6) {
                Label("Antigravity 配额暂不可用", systemImage: "exclamationmark.triangle.fill")
                    .font(.caption.weight(.semibold))
                    .foregroundColor(.orange)
                Text(msg)
                    .font(.caption2)
                    .foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                HStack(spacing: 6) {
                    Button("重试") { model.refreshAntigravityOnly() }.controlSize(.mini)
                    Button("设置 agy 路径") { model.openSettings() }.controlSize(.mini)
                }
            }

        default:
            if let quota = model.antigravityQuota {
                quotaGroupsView(quota)
            } else {
                Text("暂无 Antigravity 订阅配额数据")
                    .font(.caption)
                    .foregroundColor(.secondary)
            }
        }
    }

    private func quotaGroupsView(_ quota: AntigravityQuotaSnapshot) -> some View {
        let allUntouched = quota.groups.allSatisfy(\.isUntouched)

        return VStack(alignment: .leading, spacing: 8) {
            ForEach(quota.groups) { group in
                let isPartner = group.displayTitle.lowercased().contains("claude") || group.displayTitle.lowercased().contains("gpt")
                // 总览模式下，若某池完全未消耗且已有其他已消耗池，用单行紧凑显示节省空间；详单页签始终完整展开
                if !detailed && !allUntouched && group.isUntouched {
                    compactUntouchedGroupRow(group)
                } else {
                    expandedGroupView(group, accent: isPartner ? partnerAccent : geminiAccent)
                }
            }
        }
    }

    private func expandedGroupView(_ group: AntigravityQuotaGroup, accent: Color) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            if detailed {
                HStack {
                    Text(group.displayTitle)
                        .font(.caption.weight(.semibold))
                        .foregroundColor(.secondary)
                    Spacer()
                    if let models = group.modelsSummary {
                        Text(models)
                            .font(.caption2)
                            .foregroundColor(.secondary.opacity(0.85))
                            .lineLimit(1)
                            .truncationMode(.tail)
                    }
                }
            }

            ForEach(group.buckets) { bucket in
                let title = detailed
                    ? "\(bucket.windowKind.shortLabel)"
                    : "\(shortGroupPrefix(group.displayTitle)) · \(bucket.windowKind.shortLabel)"
                MeterRow(
                    title: title,
                    percent: bucket.usageKnown ? bucket.usedPercent : 0,
                    detail: bucketDetail(bucket),
                    accentOverride: accent
                )
            }
        }
    }

    private func compactUntouchedGroupRow(_ group: AntigravityQuotaGroup) -> some View {
        HStack {
            Text(group.displayTitle)
                .font(.caption)
                .foregroundColor(.secondary)
            Spacer()
            Text("5h 0% · 周 0%（剩余 100%）")
                .font(.caption2)
                .monospacedDigit()
                .foregroundColor(.secondary)
        }
        .padding(.horizontal, 8)
        .padding(.vertical, 4)
        .background(
            RoundedRectangle(cornerRadius: 7, style: .continuous)
                .fill(Color.primary.opacity(0.03))
        )
    }

    private func shortGroupPrefix(_ displayTitle: String) -> String {
        if displayTitle == "Gemini Models" { return "Gemini" }
        return displayTitle
    }

    private func bucketDetail(_ bucket: AntigravityQuotaBucket) -> String {
        guard bucket.usageKnown else { return "不可用" }
        var parts = ["已用 \(Formatting.percent1(bucket.usedPercent))"]
        if let cd = bucket.countdownText {
            parts.append("\(cd)重置")
        } else if bucket.usedPercent < 0.05 {
            parts.append("满额")
        }
        return parts.joined(separator: " · ")
    }

    private func creditsText(_ val: Double) -> String {
        if abs(val - val.rounded()) < 0.001 {
            return String(format: "%.0f", val)
        }
        return String(format: "%.1f", val)
    }

    // MARK: - 桌面端本地 Token 消耗统计

    private func localTokenSection(_ history: AntigravityLocalHistorySnapshot) -> some View {
        let includeCLI = model.includeCLITokens
        let today = history.today(includeCLI: includeCLI)
        let week = history.last7Days(includeCLI: includeCLI)
        let all = history.allTime(includeCLI: includeCLI)
        let topModels = history.topModels7Days(includeCLI: includeCLI).isEmpty
            ? history.topModelsAllTime(includeCLI: includeCLI)
            : history.topModels7Days(includeCLI: includeCLI)

        return VStack(alignment: .leading, spacing: 7) {
            HairlineDivider(verticalPadding: 2)

            HStack {
                Text(includeCLI ? "本地 Token 消耗（桌面端 + CLI）" : "桌面端 Token 消耗")
                    .font(.caption2.weight(.semibold))
                    .foregroundColor(.secondary)
                Spacer()
                Text("\(history.desktopSessionCount) 桌面会话")
                    .font(.caption2)
                    .foregroundColor(.secondary.opacity(0.85))
            }

            HStack(spacing: 6) {
                MetricPill(
                    label: "今日 Token",
                    value: Formatting.tokens(today.totalTokens),
                    tint: today.totalTokens > 0 ? geminiAccent : .secondary
                )
                MetricPill(
                    label: "近 7 天",
                    value: Formatting.tokens(week.totalTokens)
                )
                MetricPill(
                    label: "累计 (\(all.turns)轮)",
                    value: Formatting.tokens(all.totalTokens)
                )
            }

            if detailed {
                let target = week.turns > 0 ? week : all
                let scope = week.turns > 0 ? "近 7 天明细" : "累计明细"
                VStack(alignment: .leading, spacing: 4) {
                    Text(scope)
                        .font(.caption2.weight(.semibold))
                        .foregroundColor(.secondary)
                    HStack(spacing: 6) {
                        MetricPill(label: "新输入", value: Formatting.tokens(target.inputTokens))
                        MetricPill(label: "输出", value: Formatting.tokens(target.outputTokens))
                        MetricPill(label: "思考", value: Formatting.tokens(target.thinkingTokens))
                        MetricPill(label: "缓存读", value: Formatting.tokens(target.cacheReadTokens))
                    }
                }
            }

            if !topModels.isEmpty {
                VStack(alignment: .leading, spacing: 2.5) {
                    Text("Top 模型（本地 Token）")
                        .font(.caption2.weight(.semibold))
                        .foregroundColor(.secondary)
                    ForEach(Array(topModels.prefix(detailed ? 5 : 2))) { row in
                        HStack(spacing: 6) {
                            Text(row.model)
                                .font(.caption2)
                                .lineLimit(1)
                                .truncationMode(.middle)
                            Spacer()
                            Text(Formatting.tokens(row.totals.totalTokens))
                                .font(.caption2.weight(.medium))
                                .monospacedDigit()
                                .foregroundColor(.secondary)
                            if detailed {
                                Text("(\(row.totals.turns)轮)")
                                    .font(.caption2)
                                    .monospacedDigit()
                                    .foregroundColor(.secondary.opacity(0.75))
                            }
                        }
                    }
                }
            }
        }
    }
}
