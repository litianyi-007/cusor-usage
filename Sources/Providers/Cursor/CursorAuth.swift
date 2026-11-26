import Foundation
import SQLite3

/// Cursor 本地登录态（只读 SQLite）
struct LocalCursorAuth {
    var accessToken: String?
    var refreshToken: String?
    var email: String?
    var membershipType: String?
}

enum CursorTokenSource: String {
    case manual = "manual"
    case auto = "auto"
    case none = "none"

    var displayText: String {
        switch self {
        case .manual: return "手动保存"
        case .auto: return "Cursor 本地自动读取"
        case .none: return "未配置"
        }
    }
}

struct ResolvedCursorToken {
    let token: String?
    let source: CursorTokenSource
    let email: String?
    let membership: String?
}

/// Cursor 认证解析：手动钥匙串 → 本地 600 配置文件 → Cursor 本地 state.vscdb 只读读取
final class CursorAuth {

    private let store: KeychainStore
    private let fileManager = FileManager.default

    init(store: KeychainStore) {
        self.store = store
    }

    private var cursorStateDBPaths: [String] {
        [
            NSHomeDirectory() + "/Library/Application Support/Cursor/User/globalStorage/state.vscdb",
            NSHomeDirectory() + "/.config/Cursor/User/globalStorage/state.vscdb",
        ]
    }

    func readLocalAuth() -> LocalCursorAuth? {
        guard let path = cursorStateDBPaths.first(where: { fileManager.fileExists(atPath: $0) }) else {
            return nil
        }
        var db: OpaquePointer?
        guard sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, nil) == SQLITE_OK, let db else {
            return nil
        }
        defer { sqlite3_close(db) }
        sqlite3_busy_timeout(db, 2000)

        func get(_ key: String) -> String? {
            var stmt: OpaquePointer?
            defer { sqlite3_finalize(stmt) }
            guard sqlite3_prepare_v2(db, "SELECT value FROM ItemTable WHERE key = ? LIMIT 1", -1, &stmt, nil) == SQLITE_OK else {
                return nil
            }
            sqlite3_bind_text(stmt, 1, key, -1, unsafeBitCast(-1, to: sqlite3_destructor_type.self))
            guard sqlite3_step(stmt) == SQLITE_ROW, let col = sqlite3_column_text(stmt, 0) else {
                return nil
            }
            return String(cString: UnsafeRawPointer(col).assumingMemoryBound(to: CChar.self))
        }

        return LocalCursorAuth(
            accessToken: get("cursorAuth/accessToken"),
            refreshToken: get("cursorAuth/refreshToken"),
            email: get("cursorAuth/cachedEmail"),
            membershipType: get("cursorAuth/stripeMembershipType")
        )
    }

    func resolveToken() -> ResolvedCursorToken {
        Diagnostics.diagnose("CursorAuth.resolveToken: 开始")
        if let kc = store.loadCursorTokenFromKeychain(), !kc.isEmpty {
            Diagnostics.diagnose("CursorAuth.resolveToken: 命中钥匙串")
            return ResolvedCursorToken(token: kc, source: .manual, email: nil, membership: nil)
        }
        if let fileToken = store.loadCursorTokenFromFile(), !fileToken.isEmpty {
            Diagnostics.diagnose("CursorAuth.resolveToken: 命中本地文件")
            return ResolvedCursorToken(token: fileToken, source: .manual, email: nil, membership: nil)
        }
        if let local = readLocalAuth(), let t = local.accessToken, !t.isEmpty {
            Diagnostics.diagnose("CursorAuth.resolveToken: 命中 Cursor 本地")
            return ResolvedCursorToken(
                token: t,
                source: .auto,
                email: local.email,
                membership: local.membershipType
            )
        }
        Diagnostics.diagnose("CursorAuth.resolveToken: 全部未命中")
        return ResolvedCursorToken(token: nil, source: .none, email: nil, membership: nil)
    }
}
