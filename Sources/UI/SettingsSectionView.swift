import SwiftUI

/// 内联设置区（避免 transient 面板与独立 sheet 冲突）
struct SettingsSectionView: View {
    @ObservedObject var model: PanelModel
    /// 截图模式（ImageRenderer 不支持 AppKit TextField/SecureField，使用等样式只读占位渲染）
    var imitationFields: Bool = false

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("GGUsage 设置").font(.headline)
                Spacer()
                Button { model.showSettings = false } label: {
                    Image(systemName: "chevron.down")
                }
                .controlSize(.small)
                .help("收起设置")
            }

            // 1) 菜单栏显示模式（纯 SwiftUI 玻璃胶囊切换，原生交互且无渲染兼容问题）
            VStack(alignment: .leading, spacing: 5) {
                Text("菜单栏显示")
                    .font(.caption.weight(.semibold))
                    .foregroundColor(.secondary)
                HStack(spacing: 4) {
                    ForEach(MenuBarDisplayMode.allCases) { mode in
                        let selected = model.menuBarDisplayMode == mode
                        Button {
                            model.setMenuBarDisplayMode(mode)
                        } label: {
                            Text(mode.label)
                                .font(.caption2.weight(selected ? .semibold : .regular))
                                .foregroundColor(selected ? .primary : .secondary)
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 4.5)
                                .background(
                                    RoundedRectangle(cornerRadius: 7, style: .continuous)
                                        .fill(selected ? Color.primary.opacity(0.14) : Color.clear)
                                )
                                .overlay(
                                    RoundedRectangle(cornerRadius: 7, style: .continuous)
                                        .strokeBorder(selected ? Color.primary.opacity(0.12) : Color.clear, lineWidth: 0.6)
                                )
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(3)
                .background(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .fill(Color.primary.opacity(0.05))
                )
            }

            HairlineDivider(verticalPadding: 2)

            VStack(alignment: .leading, spacing: 5) {
                Text("Agent 显示顺序")
                    .font(.caption.weight(.semibold))
                    .foregroundColor(.secondary)
                ForEach(Array(model.agentOrder.ids.enumerated()), id: \.offset) { index, agent in
                    HStack(spacing: 6) {
                        Text("\(index + 1)  \(agent.displayName)")
                            .font(.caption)
                        Spacer()
                        Button("↑") { model.moveAgent(at: index, delta: -1) }
                            .controlSize(.small)
                            .disabled(index == 0)
                        Button("↓") { model.moveAgent(at: index, delta: 1) }
                            .controlSize(.small)
                            .disabled(index == model.agentOrder.ids.count - 1)
                    }
                    .padding(.horizontal, 8)
                    .padding(.vertical, 4)
                    .background(
                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                            .fill(Color.primary.opacity(0.045))
                    )
                }
            }

            HairlineDivider(verticalPadding: 2)

            ForEach(model.agentOrder.macAgents) { agent in
                switch agent {
                case .grok:
                    grokSettings
                case .gemini:
                    geminiSettings
                case .gpt:
                    EmptyView()
                }
                HairlineDivider(verticalPadding: 2)
            }

            Text("所有凭据仅保存在本机 macOS 钥匙串或仓库外 600 权限配置文件；本地数据库均以只读方式打开。")
                .font(.caption2)
                .foregroundColor(.secondary.opacity(0.85))
                .fixedSize(horizontal: false, vertical: true)
        }
        .padding(11)
        .background(
            RoundedRectangle(cornerRadius: 12, style: .continuous)
                .fill(Color.primary.opacity(0.045))
        )
        .padding(.top, 8)
    }

    private var grokSettings: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Cursor Token（\(model.cursorTokenSource)）")
                .font(.caption.weight(.semibold))
                .foregroundColor(.secondary)
            if imitationFields {
                fakeInputField(placeholder: "粘贴 Cursor accessToken（可选，默认自动读取）")
            } else {
                SecureField("粘贴 Cursor accessToken（可选，默认自动读取）", text: $model.settingsCursorToken)
                    .textFieldStyle(.roundedBorder)
                    .font(.system(.caption, design: .monospaced))
            }
            HStack(spacing: 6) {
                Button("保存到钥匙串") { model.saveManualCursorToken() }
                    .controlSize(.small)
                Button("自动读取本地") { model.clearManualCursorToken() }
                    .controlSize(.small)
            }
            if !model.settingsCursorMessage.isEmpty {
                Text(model.settingsCursorMessage)
                    .font(.caption2)
                    .foregroundColor(.accentColor)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
    }

    private var geminiSettings: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Antigravity 2.0 数据源")
                .font(.caption.weight(.semibold))
                .foregroundColor(.secondary)

            Text(model.resolvedAgyPath.map { "agy CLI：\((($0) as NSString).abbreviatingWithTildeInPath)" } ?? "agy CLI：未检测到（请安装 agy 或手动指定）")
                .font(.caption2)
                .foregroundColor(.secondary)
                .lineLimit(1)
                .truncationMode(.middle)

            HStack(spacing: 6) {
                if imitationFields {
                    fakeInputField(placeholder: "自定义 agy 路径（留空自动发现）")
                } else {
                    TextField("自定义 agy 路径（留空自动发现）", text: $model.settingsAgyPath)
                        .textFieldStyle(.roundedBorder)
                        .font(.system(.caption2, design: .monospaced))
                }
                Button("保存") { model.saveCustomAgyPath() }
                    .controlSize(.small)
                Button("自动") { model.resetCustomAgyPath() }
                    .controlSize(.small)
            }

            Toggle(isOn: Binding(
                get: { model.includeCLITokens },
                set: { model.setIncludeCLITokens($0) }
            )) {
                Text("本地 Token 统计包含 CLI 会话（~/.gemini/antigravity-cli）")
                    .font(.caption2)
                    .foregroundColor(.secondary)
            }
            .toggleStyle(.checkbox)

            if !model.settingsAgyMessage.isEmpty {
                Text(model.settingsAgyMessage)
                    .font(.caption2)
                    .foregroundColor(.accentColor)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
    }

    private func fakeInputField(placeholder: String) -> some View {
        Text(placeholder)
            .font(.system(.caption2, design: .monospaced))
            .foregroundColor(.secondary.opacity(0.75))
            .lineLimit(1)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.horizontal, 8)
            .padding(.vertical, 5)
            .background(
                RoundedRectangle(cornerRadius: 6, style: .continuous)
                    .fill(Color.primary.opacity(0.06))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 6, style: .continuous)
                    .strokeBorder(Color.primary.opacity(0.14), lineWidth: 0.7)
            )
    }
}
