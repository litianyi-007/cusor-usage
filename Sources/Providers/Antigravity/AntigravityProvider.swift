import Foundation

/// Antigravity 2.0 Provider：整合官方 CLI 订阅配额/Credits 与本地桌面端 Token 历史统计
final class AntigravityProvider {

    let cli: AntigravityCLIClient
    let history = AntigravityLocalHistory()

    init(store: KeychainStore) {
        self.cli = AntigravityCLIClient(store: store)
    }

    func scanLocalHistory() -> AntigravityLocalHistorySnapshot {
        history.scan()
    }

    func fetchQuotaSummary() async throws -> AntigravityQuotaSnapshot {
        try await cli.fetchQuotaSummary()
    }

    func fetchCredits() async -> AntigravityCreditsInfo? {
        await cli.fetchCredits()
    }

    func resolvedCLIPath() -> String? {
        cli.resolveBinaryPath()
    }
}
