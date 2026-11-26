import Foundation

/// GGUsage 日志与诊断工具：
/// - 运行日志写入 `~/Library/Application Support/GGUsage/app.log`（可用 `GGUSAGE_LOG` 覆盖）
/// - 同时输出到 NSLog 便于通过 Console.app / log stream 排障
/// - 绝不打印任何 token 或凭据内容
enum Diagnostics {

    static var logFileURL: URL {
        if let env = ProcessInfo.processInfo.environment["GGUSAGE_LOG"], !env.isEmpty {
            return URL(fileURLWithPath: env)
        }
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSHomeDirectory()).appendingPathComponent("Library/Application Support")
        return base.appendingPathComponent("GGUsage/app.log")
    }

    static func log(_ message: String) {
        let line = "[\(nowText())] \(message)"
        NSLog("[GGUsage] %@", line)
        try? FileManager.default.createDirectory(
            at: logFileURL.deletingLastPathComponent(),
            withIntermediateDirectories: true
        )
        if let handle = try? FileHandle(forWritingTo: logFileURL) {
            handle.seekToEndOfFile()
            handle.write(Data((line + "\n").utf8))
            try? handle.close()
        } else {
            try? Data((line + "\n").utf8).write(to: logFileURL, options: .atomic)
        }
    }

    /// 极简诊断日志：仅走 NSLog（不依赖文件写入）
    static func diagnose(_ message: String) {
        NSLog("[GGUsage:diag] %@", message)
    }

    private static func nowText() -> String {
        let f = DateFormatter()
        f.dateFormat = "yyyy-MM-dd HH:mm:ss.SSS"
        return f.string(from: Date())
    }
}
