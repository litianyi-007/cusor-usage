import SwiftUI

/// Cursor (Grok) 用量区块：支持「总览紧凑卡片」与「Cursor 详单页签」两种形态
struct CursorSectionView: View {
    @ObservedObject var model: PanelModel
    var detailed: Bool = false

    var body: some View {
        GlassCard {
            VStack(alignment: .leading, spacing: 8) {
                sectionHeader
                sectionBody
            }
        }
    }

    private var sectionHeader: some View {
        HStack(spacing: 7) {
            Image(nsImage: BrandIcon.makeCursorBadge(size: 18))
                .resizable()
                .frame(width: 18, height: 18)
            Text("Cursor · Grok")
                .font(.subheadline.weight(.semibold))
            Spacer()
            if case .loading = model.cursorPhase {
                ProgressView().controlSize(.mini)
            } else if let snap = model.cursorSnapshot {
                Text(snap.subtitle)
                    .font(.caption2)
                    .foregroundColor(.secondary)
                    .lineLimit(1)
                    .truncationMode(.middle)
            }
        }
    }

    @ViewBuilder
    private var sectionBody: some View {
        switch model.cursorPhase {
        case .loading where model.cursorSnapshot == nil:
            HStack {
                Spacer()
                ProgressView("正在拉取 Cursor 用量…")
                    .controlSize(.small)
                Spacer()
            }
            .padding(.vertical, 10)

        case .failed(let msg) where model.cursorSnapshot == nil:
            VStack(alignment: .leading, spacing: 6) {
                Label("Cursor 加载失败", systemImage: "exclamationmark.triangle.fill")
                    .font(.caption.weight(.semibold))
                    .foregroundColor(.orange)
                Text(msg)
                    .font(.caption2)
                    .foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                HStack(spacing: 6) {
                    Button("重试") { model.refreshCursorOnly() }.controlSize(.mini)
                    Button("配置 Token") { model.openSettings() }.controlSize(.mini)
                }
            }

        default:
            if let snap = model.cursorSnapshot {
                cursorContent(snap)
            } else {
                Text("暂无 Cursor 数据，点击刷新")
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .padding(.vertical, 4)
            }
        }
    }

    private func cursorContent(_ snap: CursorSnapshot) -> some View {
        let usage = snap.usage
        let pools = snap.breakdown

        return VStack(alignment: .leading, spacing: 8) {
            MeterRow(
                title: "Cursor Models",
                percent: usage.planUsage?.autoPercentUsed ?? 0,
                detail: poolDetail(cents: pools?.cursorCents, percent: usage.planUsage?.autoPercentUsed),
                accentOverride: Color(red: 0.42, green: 0.54, blue: 0.98)
            )
            MeterRow(
                title: "Other Models",
                percent: usage.planUsage?.apiPercentUsed ?? 0,
                detail: poolDetail(cents: pools?.otherCents, percent: usage.planUsage?.apiPercentUsed),
                accentOverride: Color(red: 0.78, green: 0.42, blue: 0.94)
            )

            if let breakdown = pools, breakdown.totalTokens > 0, detailed {
                HStack(spacing: 6) {
                    MetricPill(label: "周期输入", value: Formatting.tokens(breakdown.totalInputTokens))
                    MetricPill(label: "周期输出", value: Formatting.tokens(breakdown.totalOutputTokens))
                    MetricPill(label: "周期花费", value: Formatting.cents(breakdown.totalCents))
                }
            }

            if let top = pools?.topModels, !top.isEmpty {
                topModelsBlock(Array(top.prefix(detailed ? 5 : 2)))
            }

            cycleRow(usage)

            if let onDemand = usage.spendLimitUsage {
                onDemandRow(onDemand)
            }
        }
    }

    private func poolDetail(cents: Double?, percent: Double?) -> String {
        var parts: [String] = []
        if let c = cents, c > 0 {
            parts.append("已用 \(Formatting.cents(c))")
        }
        if let p = percent {
            parts.append(Formatting.percent1(p))
        }
        return parts.isEmpty ? "—" : parts.joined(separator: " · ")
    }

    private func topModelsBlock(_ rows: [(name: String, cents: Double)]) -> some View {
        VStack(alignment: .leading, spacing: 2.5) {
            Text("Top 模型（按花费）")
                .font(.caption2.weight(.semibold))
                .foregroundColor(.secondary)
            ForEach(rows, id: \.name) { m in
                HStack {
                    Text(m.name)
                        .font(.caption2)
                        .lineLimit(1)
                        .truncationMode(.middle)
                    Spacer()
                    Text(Formatting.cents(m.cents))
                        .font(.caption2)
                        .monospacedDigit()
                        .foregroundColor(.secondary)
                }
            }
        }
        .padding(.top, 2)
    }

    private func cycleRow(_ usage: PeriodUsage) -> some View {
        let start = Formatting.msDate(usage.billingCycleStart)
        let end = Formatting.msDate(usage.billingCycleEnd)
        let days = Formatting.daysUntil(usage.billingCycleEnd)
        return HStack(spacing: 4) {
            Image(systemName: "calendar")
                .font(.caption2)
                .foregroundColor(.secondary)
            Text("\(start) → \(end)")
                .font(.caption2)
                .monospacedDigit()
                .foregroundColor(.secondary)
            Spacer()
            if let d = days {
                Text("\(d) 天后重置")
                    .font(.caption2)
                    .monospacedDigit()
                    .foregroundColor(.secondary)
            }
        }
    }

    private func onDemandRow(_ sl: SpendLimitUsage) -> some View {
        var lines: [String] = []
        if let p = sl.pooledLimit, p > 0 {
            lines.append("团队池：\(Formatting.cents(sl.pooledUsed ?? 0)) / \(Formatting.cents(p))")
        }
        if let i = sl.individualLimit, i > 0 {
            lines.append("个人按量：\(Formatting.cents(sl.individualUsed ?? 0)) / \(Formatting.cents(i))")
        }
        if lines.isEmpty { return EmptyView().any }
        return VStack(alignment: .leading, spacing: 2) {
            ForEach(lines, id: \.self) {
                Text($0)
                    .font(.caption2)
                    .foregroundColor(.secondary)
            }
        }
        .padding(.top, 1)
        .any
    }
}
