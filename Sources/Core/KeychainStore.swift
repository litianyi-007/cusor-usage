import Foundation
import Security

/// 菜单栏标题显示模式
enum MenuBarDisplayMode: String, CaseIterable, Identifiable {
    case both = "both"
    case cursorOnly = "cursor"
    case antigravityOnly = "antigravity"
    case iconOnly = "icon"

    var id: String { rawValue }

    var label: String {
        switch self {
        case .both: return "双端"
        case .cursorOnly: return "仅 Cursor"
        case .antigravityOnly: return "仅 Antigravity"
        case .iconOnly: return "仅图标"
        }
    }
}

/// 安全的凭据与配置存储：
/// 1) macOS 钥匙串（service: `com.ggusage.menubar`），首选保存手动 token
/// 2) 本地配置文件 `~/Library/Application Support/GGUsage/config.json`（chmod 600，仓库外）
/// 3) 兼容旧版 CursorUsage（只读迁移：若新版未配置，自动回退读取旧钥匙串/配置文件）
final class KeychainStore {

    private let service = "com.ggusage.menubar"
    private let legacyService = "com.cursorusage.menubar"
    private let cursorTokenAccount = "cursorAccessToken"
    private let legacyCursorTokenAccount = "accessToken"
    private let fileManager = FileManager.default

    /// 应用配置目录（可用环境变量 `GGUSAGE_HOME` 覆盖，自测用，避免污染真实用户配置）
    var appSupportDir: URL {
        if let override = ProcessInfo.processInfo.environment["GGUSAGE_HOME"], !override.isEmpty {
            return URL(fileURLWithPath: override, isDirectory: true)
        }
        let base = fileManager.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSHomeDirectory()).appendingPathComponent("Library/Application Support")
        return base.appendingPathComponent("GGUsage", isDirectory: true)
    }

    private var legacyAppSupportDir: URL {
        let base = fileManager.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSHomeDirectory()).appendingPathComponent("Library/Application Support")
        return base.appendingPathComponent("CursorUsage", isDirectory: true)
    }

    private var configFile: URL { appSupportDir.appendingPathComponent("config.json") }
    private var legacyConfigFile: URL { legacyAppSupportDir.appendingPathComponent("config.json") }

    /// 判断当前是否处于自定义隔离目录（如 `--selfcheck` 测试）
    private var isHomeOverridden: Bool {
        if let override = ProcessInfo.processInfo.environment["GGUSAGE_HOME"], !override.isEmpty {
            return true
        }
        return false
    }

    // MARK: - 钥匙串通用读写

    private func saveToKeychain(service: String, account: String, value: String) -> Bool {
        let baseQuery: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
        ]
        SecItemDelete(baseQuery as CFDictionary)
        let attrs: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
            kSecValueData as String: Data(value.utf8),
            kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlock,
        ]
        return SecItemAdd(attrs as CFDictionary, nil) == errSecSuccess
    }

    private func loadFromKeychain(service: String, account: String) -> String? {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
            kSecReturnData as String: true,
            kSecMatchLimit as String: kSecMatchLimitOne,
        ]
        var item: CFTypeRef?
        guard SecItemCopyMatching(query as CFDictionary, &item) == errSecSuccess,
              let data = item as? Data else { return nil }
        return String(data: data, encoding: .utf8)
    }

    private func deleteFromKeychain(service: String, account: String) -> Bool {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
        ]
        return SecItemDelete(query as CFDictionary) == errSecSuccess
    }

    // MARK: - Cursor 手动 Token（钥匙串）

    func saveCursorTokenToKeychain(_ token: String) -> Bool {
        saveToKeychain(service: service, account: cursorTokenAccount, value: token)
    }

    func loadCursorTokenFromKeychain() -> String? {
        if let current = loadFromKeychain(service: service, account: cursorTokenAccount), !current.isEmpty {
            return current
        }
        if !isHomeOverridden,
           let legacy = loadFromKeychain(service: legacyService, account: legacyCursorTokenAccount),
           !legacy.isEmpty {
            return legacy
        }
        return nil
    }

    func clearCursorTokenFromKeychain() -> Bool {
        let clearedNew = deleteFromKeychain(service: service, account: cursorTokenAccount)
        let clearedLegacy = isHomeOverridden ? false : deleteFromKeychain(service: legacyService, account: legacyCursorTokenAccount)
        return clearedNew || clearedLegacy
    }

    // MARK: - 本地 600 权限配置文件

    private func loadConfig(at url: URL) -> [String: String]? {
        guard let data = try? Data(contentsOf: url),
              let dict = try? JSONSerialization.jsonObject(with: data) as? [String: String] else {
            return nil
        }
        return dict
    }

    private func saveConfig(_ dict: [String: String]) -> Bool {
        do {
            try fileManager.createDirectory(
                at: appSupportDir,
                withIntermediateDirectories: true,
                attributes: [.posixPermissions: 0o700]
            )
            try? fileManager.setAttributes([.posixPermissions: 0o700], ofItemAtPath: appSupportDir.path)
            let data = try JSONSerialization.data(withJSONObject: dict, options: [.prettyPrinted, .sortedKeys])
            try data.write(to: configFile, options: .atomic)
            try? fileManager.setAttributes([.posixPermissions: 0o600], ofItemAtPath: configFile.path)
            return true
        } catch {
            return false
        }
    }

    func loadValue(forKey key: String) -> String? {
        if let v = loadConfig(at: configFile)?[key], !v.isEmpty {
            return v
        }
        return nil
    }

    @discardableResult
    func saveValue(_ value: String?, forKey key: String) -> Bool {
        var dict = loadConfig(at: configFile) ?? [:]
        if let value, !value.isEmpty {
            dict[key] = value
        } else {
            dict.removeValue(forKey: key)
        }
        return saveConfig(dict)
    }

    // MARK: - Cursor 手动 Token（文件兜底）

    func saveCursorTokenToFile(_ token: String) -> Bool {
        saveValue(token, forKey: "cursorAccessToken")
    }

    func loadCursorTokenFromFile() -> String? {
        if let v = loadConfig(at: configFile)?["cursorAccessToken"], !v.isEmpty { return v }
        if let v = loadConfig(at: configFile)?["accessToken"], !v.isEmpty { return v }
        if !isHomeOverridden,
           let legacy = loadConfig(at: legacyConfigFile)?["accessToken"], !legacy.isEmpty {
            return legacy
        }
        return nil
    }

    func clearCursorTokenFromFile() -> Bool {
        var changed = false
        if var dict = loadConfig(at: configFile) {
            if dict.removeValue(forKey: "cursorAccessToken") != nil { changed = true }
            if dict.removeValue(forKey: "accessToken") != nil { changed = true }
            if changed { _ = saveConfig(dict) }
        }
        return changed
    }

    // MARK: - 偏好设置（菜单栏样式 / Antigravity CLI 路径 / Token 统计范围）

    func loadMenuBarDisplayMode() -> MenuBarDisplayMode {
        guard let raw = loadValue(forKey: "menuBarDisplayMode"),
              let mode = MenuBarDisplayMode(rawValue: raw) else {
            return .both
        }
        return mode
    }

    func saveMenuBarDisplayMode(_ mode: MenuBarDisplayMode) {
        _ = saveValue(mode.rawValue, forKey: "menuBarDisplayMode")
    }

    func loadCustomAgyPath() -> String? {
        loadValue(forKey: "agyCLIPath")
    }

    @discardableResult
    func saveCustomAgyPath(_ path: String?) -> Bool {
        saveValue(path?.trimmingCharacters(in: .whitespacesAndNewlines), forKey: "agyCLIPath")
    }

    func loadIncludeCLITokens() -> Bool {
        loadValue(forKey: "includeAntigravityCLITokens") != "false"
    }

    func saveIncludeCLITokens(_ include: Bool) {
        _ = saveValue(include ? "true" : "false", forKey: "includeAntigravityCLITokens")
    }

    func loadAgentOrder() -> AgentOrder {
        AgentOrder.parse(loadValue(forKey: "agentOrder"))
    }

    func saveAgentOrder(_ order: AgentOrder) {
        _ = saveValue(order.serialized, forKey: "agentOrder")
    }
}
