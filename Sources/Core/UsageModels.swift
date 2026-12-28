import Foundation

/// 单个 Provider 的加载状态机
enum LoadPhase: Equatable {
    case idle
    case loading
    case loaded
    case failed(String)
}

/// 面板顶部视图切换页签
enum PanelTab: String, CaseIterable, Identifiable {
    case overview = "overview"
    case cursor = "cursor"
    case antigravity = "antigravity"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .overview: return "总览"
        case .cursor: return "Cursor"
        case .antigravity: return "Antigravity"
        }
    }
}

/// Grok / Gemini / GPT。macOS 面板目前只展示 Grok 与 Gemini，但仍保存完整三端顺序。
enum AgentId: String, CaseIterable, Identifiable {
    case grok
    case gemini
    case gpt

    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .grok: return "Grok"
        case .gemini: return "Gemini"
        case .gpt: return "GPT"
        }
    }

    var panelTab: PanelTab? {
        switch self {
        case .grok: return .cursor
        case .gemini: return .antigravity
        case .gpt: return nil
        }
    }
}

/// 三端显示顺序。缺省或非法值回退为 Grok → Gemini → GPT。
struct AgentOrder: Equatable {
    var ids: [AgentId]

    static let `default` = AgentOrder(ids: [.grok, .gemini, .gpt])

    init(ids: [AgentId]) {
        self.ids = AgentOrder.normalized(ids)
    }

    static func parse(_ raw: String?) -> AgentOrder {
        guard let raw, !raw.isEmpty else { return .default }
        let parts = raw
            .lowercased()
            .split(whereSeparator: { $0 == "," || $0 == " " || $0 == ";" || $0 == "|" })
            .compactMap { AgentId(rawValue: String($0)) }
        return AgentOrder(ids: parts)
    }

    var serialized: String {
        ids.map(\.rawValue).joined(separator: ",")
    }

    var macAgents: [AgentId] {
        ids.filter { $0 != .gpt }
    }

    var orderedPanelTabs: [PanelTab] {
        [.overview] + macAgents.compactMap(\.panelTab)
    }

    mutating func move(index: Int, delta: Int) {
        let dest = index + delta
        guard ids.indices.contains(index), ids.indices.contains(dest) else { return }
        ids.swapAt(index, dest)
    }

    private static func normalized(_ ids: [AgentId]) -> [AgentId] {
        var seen = Set<AgentId>()
        var out: [AgentId] = []
        for id in ids where seen.insert(id).inserted {
            out.append(id)
        }
        if out.count == AgentId.allCases.count && seen.count == AgentId.allCases.count {
            return out
        }
        return AgentId.allCases
    }
}
