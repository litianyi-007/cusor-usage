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
