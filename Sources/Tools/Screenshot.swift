import AppKit
import SwiftUI

/// 产品截图与 App 图标生成器。
/// 用法：
/// - `GGUsage --screenshot <输出目录> [--with-settings]`
/// - `GGUsage --icon <输出路径.png>`
/// - `GGUsage --icns <输出路径.icns>`
enum Screenshot {

    private static func waitMainActor(_ timeout: TimeInterval, _ work: @escaping () async -> Void) {
        let sem = DispatchSemaphore(value: 0)
        Task { @MainActor in
            await work()
            sem.signal()
        }
        let deadline = Date().addingTimeInterval(timeout)
        while sem.wait(timeout: .now() + 0.05) == .timedOut {
            if Date() > deadline { break }
            RunLoop.main.run(until: Date().addingTimeInterval(0.05))
        }
    }

    static func screenshotSync() -> Int32 {
        var code: Int32 = 1
        waitMainActor(120) { @MainActor in
            code = await Screenshot.run()
        }
        return code
    }

    static func iconSync(to url: URL) -> Bool {
        var ok = false
        waitMainActor(30) { @MainActor in
            ok = Screenshot.renderIcon(to: url)
        }
        return ok
    }

    static func icnsSync(to url: URL) -> Bool {
        var ok = false
        waitMainActor(30) { @MainActor in
            ok = Screenshot.renderIcns(to: url)
        }
        return ok
    }

    @MainActor
    static func run() async -> Int32 {
        let args = CommandLine.arguments
        guard let idx = args.firstIndex(of: "--screenshot"), idx + 1 < args.count else {
            print("用法: GGUsage --screenshot <输出目录> [--with-settings]")
            return 1
        }
        let outDir = URL(fileURLWithPath: args[idx + 1], isDirectory: true)
        let withSettings = args.contains("--with-settings")

        _ = NSApplication.shared
        NSApp.appearance = NSAppearance(named: .darkAqua)

        let model = PanelModel()
        await model.loadAllData()

        try? FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)

        var ok = true

        // 1) 总览面板（Cursor + Antigravity 2.0 同屏）
        model.activeTab = .overview
        model.showSettings = false
        ok = render(
            view: UsagePanelView(model: model, imitationBackdrop: true),
            to: outDir.appendingPathComponent("panel.png"),
            size: CGSize(width: 820, height: 760)
        ) && ok

        // 2) Antigravity 2.0 详情面板
        model.activeTab = .antigravity
        model.showSettings = false
        ok = render(
            view: UsagePanelView(model: model, imitationBackdrop: true),
            to: outDir.appendingPathComponent("panel-antigravity.png"),
            size: CGSize(width: 820, height: 740)
        ) && ok

        // 3) 设置展开面板
        if withSettings {
            model.activeTab = .overview
            model.showSettings = true
            ok = render(
                view: UsagePanelView(model: model, imitationBackdrop: true),
                to: outDir.appendingPathComponent("panel-settings.png"),
                size: CGSize(width: 820, height: 1060)
            ) && ok
        }

        // 4) 菜单栏实时条
        let barTitle = model.statusTitle.isEmpty ? "C 0%/0% · A 3%/1%" : model.statusTitle
        ok = renderMenubar(
            to: outDir.appendingPathComponent("menubar.png"),
            title: barTitle
        ) && ok

        return ok ? 0 : 1
    }

    @MainActor
    private static func render<Content: View>(view: Content, to url: URL, size: CGSize) -> Bool {
        let content = ZStack {
            LinearGradient(
                colors: [
                    Color(red: 0.08, green: 0.10, blue: 0.18),
                    Color(red: 0.03, green: 0.04, blue: 0.08),
                ],
                startPoint: .topLeading,
                endPoint: .bottomTrailing
            )
            view
                .shadow(color: .black.opacity(0.55), radius: 32, y: 16)
        }
        .frame(width: size.width, height: size.height)
        .environment(\.colorScheme, .dark)

        let renderer = ImageRenderer(content: content)
        renderer.scale = 2
        guard let image = renderer.nsImage,
              let tiff = image.tiffRepresentation,
              let rep = NSBitmapImageRep(data: tiff),
              let png = rep.representation(using: .png, properties: [:]) else {
            print("[screenshot] 渲染失败: \(url.lastPathComponent)")
            return false
        }
        do {
            try png.write(to: url)
            print("[screenshot] 已写出 \(url.path)")
            return true
        } catch {
            print("[screenshot] 写入失败: \(error.localizedDescription)")
            return false
        }
    }

    @MainActor
    private static func renderMenubar(to url: URL, title: String) -> Bool {
        let font = NSFont.monospacedDigitSystemFont(ofSize: 30, weight: .semibold)
        let attrs: [NSAttributedString.Key: Any] = [
            .font: font,
            .foregroundColor: NSColor.white,
        ]
        let attrStr = NSAttributedString(string: title, attributes: attrs)
        let textSize = attrStr.size()
        let width = max(260, ceil(24 + 54 + 14 + textSize.width + 26))
        let height: CGFloat = 88

        let img = NSImage(size: NSSize(width: width, height: height))
        img.lockFocus()
        NSColor(white: 0.09, alpha: 1).setFill()
        NSRect(x: 0, y: 0, width: width, height: height).fill()
        BrandIcon.makeGGIcon(size: 54).draw(in: NSRect(x: 22, y: 17, width: 54, height: 54))
        attrStr.draw(at: NSPoint(x: 86, y: (height - textSize.height) / 2))
        img.unlockFocus()

        guard let tiff = img.tiffRepresentation,
              let rep = NSBitmapImageRep(data: tiff),
              let png = rep.representation(using: .png, properties: [:]) else {
            return false
        }
        try? png.write(to: url)
        print("[screenshot] 已写出 \(url.path)")
        return true
    }

    @MainActor
    static func renderIcon(to url: URL) -> Bool {
        let master = BrandIcon.makeAppIcon(size: 1024)
        guard let tiff = master.tiffRepresentation,
              let rep = NSBitmapImageRep(data: tiff),
              let png = rep.representation(using: .png, properties: [:]) else {
            return false
        }
        do {
            try png.write(to: url)
            print("[screenshot] 已写出 \(url.path)")
            return true
        } catch {
            print("[screenshot] 图标写入失败: \(error.localizedDescription)")
            return false
        }
    }

    @MainActor
    static func renderIcns(to url: URL) -> Bool {
        let master = BrandIcon.makeAppIcon(size: 1024)
        let entries: [(type: String, size: Int)] = [
            ("icp4", 16), ("icp5", 32), ("icp6", 64),
            ("ic07", 128), ("ic08", 256), ("ic09", 512), ("ic10", 1024),
        ]
        var chunks: [Data] = []
        for entry in entries {
            let resized = NSImage(size: NSSize(width: entry.size, height: entry.size))
            resized.lockFocus()
            master.draw(
                in: NSRect(x: 0, y: 0, width: entry.size, height: entry.size),
                from: .zero,
                operation: .copy,
                fraction: 1
            )
            resized.unlockFocus()
            guard let tiff = resized.tiffRepresentation,
                  let rep = NSBitmapImageRep(data: tiff),
                  let png = rep.representation(using: .png, properties: [:]) else {
                return false
            }
            var chunk = Data()
            chunk.append(Data(entry.type.utf8))
            withUnsafeBytes(of: UInt32(png.count + 8).bigEndian) { chunk.append(contentsOf: $0) }
            chunk.append(png)
            chunks.append(chunk)
        }
        var data = Data()
        data.append(Data("icns".utf8))
        withUnsafeBytes(of: UInt32(8 + chunks.reduce(0) { $0 + $1.count }).bigEndian) { data.append(contentsOf: $0) }
        for c in chunks { data.append(c) }
        do {
            try data.write(to: url)
            print("[screenshot] 已写出 \(url.path) (\(entries.count) 个尺寸)")
            return true
        } catch {
            print("[screenshot] icns 写入失败: \(error.localizedDescription)")
            return false
        }
    }
}
