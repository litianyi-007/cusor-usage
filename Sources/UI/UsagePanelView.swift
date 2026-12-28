import SwiftUI

/// GGUsage 主面板：macOS 26 液态玻璃 + Grok (Cursor) & Antigravity 2.0 双端监控
struct UsagePanelView: View {
    @ObservedObject var model: PanelModel

    /// 截图模式：ImageRenderer 无法合成原生 `.glassEffect` 的 Metal 图层，使用拟真玻璃底
    var imitationBackdrop = false

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            header
            tabSwitcher
            HairlineDivider(verticalPadding: 8)
            content
            if model.showSettings {
                SettingsSectionView(model: model, imitationFields: imitationBackdrop)
            }
            HairlineDivider(verticalPadding: 8)
            footer
        }
        .padding(15)
        .frame(width: 372)
        .modifier(PanelBackdrop(imitation: imitationBackdrop))
    }

    // MARK: - 头部

    private var header: some View {
        HStack(spacing: 9) {
            Image(nsImage: BrandIcon.makeGGIcon(size: 32))
                .resizable()
                .frame(width: 32, height: 32)
            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 5) {
                    Text("GGUsage")
                        .font(.headline)
                    Text("Grok & Antigravity")
                        .font(.caption2.weight(.medium))
                        .foregroundColor(.secondary)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 1.5)
                        .background(Capsule().fill(Color.primary.opacity(0.07)))
                }
                Text(model.headerSubtitle)
                    .font(.caption2)
                    .foregroundColor(.secondary)
                    .lineLimit(1)
            }
            Spacer()
            if model.isAnyLoading {
                ProgressView().controlSize(.small)
            }
        }
    }

    // MARK: - 页签切换（总览 first，随后按保存的 Agent 顺序）

    private var tabSwitcher: some View {
        HStack(spacing: 4) {
            ForEach(model.agentOrder.orderedPanelTabs) { tab in
                let isSelected = model.activeTab == tab
                Button {
                    withAnimation(.easeInOut(duration: 0.14)) {
                        model.activeTab = tab
                    }
                } label: {
                    Text(tab.title)
                        .font(.caption.weight(isSelected ? .semibold : .medium))
                        .foregroundColor(isSelected ? .primary : .secondary)
                        .frame(maxWidth: .infinity)
                        .padding(.vertical, 5)
                        .background(
                            RoundedRectangle(cornerRadius: 8, style: .continuous)
                                .fill(isSelected ? Color.primary.opacity(0.11) : Color.clear)
                        )
                        .overlay(
                            RoundedRectangle(cornerRadius: 8, style: .continuous)
                                .strokeBorder(isSelected ? Color.primary.opacity(0.10) : Color.clear, lineWidth: 0.6)
                        )
                }
                .buttonStyle(.plain)
            }
        }
        .padding(3)
        .background(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .fill(Color.primary.opacity(0.045))
        )
        .padding(.top, 10)
    }

    // MARK: - 内容区域

    @ViewBuilder
    private var content: some View {
        switch model.activeTab {
        case .overview:
            VStack(alignment: .leading, spacing: 9) {
                ForEach(model.agentOrder.macAgents) { agent in
                    switch agent {
                    case .grok:
                        CursorSectionView(model: model, detailed: false)
                    case .gemini:
                        AntigravitySectionView(model: model, detailed: false)
                    case .gpt:
                        EmptyView()
                    }
                }
            }
        case .cursor:
            CursorSectionView(model: model, detailed: true)
        case .antigravity:
            AntigravitySectionView(model: model, detailed: true)
        }
    }

    // MARK: - 底部操作栏

    private var footer: some View {
        HStack(spacing: 8) {
            Button(action: { model.refresh() }) {
                Label("刷新", systemImage: "arrow.clockwise")
            }
            .controlSize(.small)

            Spacer()

            Text(model.lastUpdated.map { "更新于 " + Formatting.timeText($0) } ?? "未更新")
                .font(.caption2)
                .monospacedDigit()
                .foregroundColor(.secondary)

            Button(action: { model.toggleSettings() }) {
                Image(systemName: model.showSettings ? "gearshape.fill" : "gearshape")
                    .foregroundColor(model.showSettings ? .accentColor : .primary)
            }
            .controlSize(.small)
            .help(model.showSettings ? "收起设置" : "设置")

            Button(action: { NSApplication.shared.terminate(nil) }) {
                Image(systemName: "power")
            }
            .controlSize(.small)
            .help("退出 GGUsage")
        }
    }
}
