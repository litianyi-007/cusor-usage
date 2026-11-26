import SwiftUI

// MARK: - 面板背景（macOS 26 液态玻璃 + 旧版回退 + 截图拟真底）

struct PanelBackdrop: ViewModifier {
    var imitation = false

    @ViewBuilder
    func body(content: Content) -> some View {
        if imitation {
            content.background(GlassBackdropImitation())
        } else if #available(macOS 26.0, *) {
            content
                .glassEffect(.regular, in: RoundedRectangle(cornerRadius: 24, style: .continuous))
                .shadow(color: .black.opacity(0.28), radius: 12, x: 0, y: 6)
        } else {
            content
                .background(
                    RoundedRectangle(cornerRadius: 14, style: .continuous)
                        .fill(Color(nsColor: .windowBackgroundColor))
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 14, style: .continuous)
                        .stroke(Color.primary.opacity(0.08), lineWidth: 1)
                )
        }
    }
}

private struct GlassBackdropImitation: View {
    var body: some View {
        RoundedRectangle(cornerRadius: 24, style: .continuous)
            .fill(LinearGradient(
                colors: [
                    Color(red: 0.16, green: 0.18, blue: 0.27).opacity(0.90),
                    Color(red: 0.10, green: 0.11, blue: 0.18).opacity(0.94),
                ],
                startPoint: .topLeading,
                endPoint: .bottomTrailing
            ))
            .overlay(
                RoundedRectangle(cornerRadius: 24, style: .continuous)
                    .fill(LinearGradient(
                        colors: [Color.white.opacity(0.14), Color.clear],
                        startPoint: .top,
                        endPoint: UnitPoint(x: 0.5, y: 0.28)
                    ))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 24, style: .continuous)
                    .strokeBorder(Color.white.opacity(0.20), lineWidth: 1)
            )
            .overlay(
                RoundedRectangle(cornerRadius: 23, style: .continuous)
                    .strokeBorder(Color.black.opacity(0.25), lineWidth: 1)
                    .padding(1)
            )
    }
}

// MARK: - 通用玻璃子组件

struct HairlineDivider: View {
    var verticalPadding: CGFloat = 9

    var body: some View {
        Rectangle()
            .fill(Color.primary.opacity(0.07))
            .frame(height: 1)
            .padding(.vertical, verticalPadding)
    }
}

struct GlassCard<Content: View>: View {
    let content: Content

    init(@ViewBuilder content: () -> Content) {
        self.content = content()
    }

    var body: some View {
        content
            .padding(11)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .fill(Color.primary.opacity(0.045))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .strokeBorder(Color.primary.opacity(0.07), lineWidth: 0.8)
            )
    }
}

struct MeterRow: View {
    let title: String
    let percent: Double
    let detail: String
    var accentOverride: Color? = nil

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(title)
                    .font(.subheadline.weight(.medium))
                    .lineLimit(1)
                Spacer(minLength: 4)
                Text(detail)
                    .font(.caption)
                    .monospacedDigit()
                    .foregroundColor(.secondary)
                    .lineLimit(1)
            }
            MeterBar(percent: percent, tint: tint)
        }
    }

    private var tint: Color {
        if percent >= 85 { return .red }
        if percent >= 60 { return .orange }
        return accentOverride ?? .green
    }
}

struct MeterBar: View {
    let percent: Double
    let tint: Color

    var body: some View {
        GeometryReader { geo in
            ZStack(alignment: .leading) {
                Capsule()
                    .fill(Color.primary.opacity(0.10))
                    .overlay(Capsule().strokeBorder(Color.primary.opacity(0.08), lineWidth: 0.8))

                let clamped = Formatting.clampPercent(percent)
                let barWidth = clamped <= 0.01 ? 0 : max(6, geo.size.width * clamped / 100.0)
                if barWidth > 0 {
                    Capsule()
                        .fill(LinearGradient(
                            colors: [tint.opacity(0.92), tint],
                            startPoint: .top,
                            endPoint: .bottom
                        ))
                        .frame(width: barWidth)
                        .overlay(
                            Capsule()
                                .fill(LinearGradient(
                                    colors: [Color.white.opacity(0.28), Color.white.opacity(0.02)],
                                    startPoint: .top,
                                    endPoint: UnitPoint(x: 0.5, y: 0.4)
                                ))
                        )
                        .overlay(Capsule().strokeBorder(Color.white.opacity(0.22), lineWidth: 0.5))
                }
            }
        }
        .frame(height: 7.5)
    }
}

struct MetricPill: View {
    let label: String
    let value: String
    var tint: Color = .primary

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(label)
                .font(.caption2)
                .foregroundColor(.secondary)
                .lineLimit(1)
            Text(value)
                .font(.caption.weight(.semibold))
                .monospacedDigit()
                .foregroundColor(tint)
                .lineLimit(1)
        }
        .padding(.horizontal, 8)
        .padding(.vertical, 5)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .fill(Color.primary.opacity(0.045))
        )
    }
}

extension View {
    var any: AnyView { AnyView(self) }
}
