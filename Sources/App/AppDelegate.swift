import AppKit
import SwiftUI
import Combine

/// 菜单栏面板窗口：无边框、非激活面板、可成为 key（支持设置区输入框）
final class MenuPanel: NSPanel {
    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { false }

    /// 液态玻璃模式的透明边距（容纳投影），0 = 传统模式
    var glassInset: CGFloat = 0

    /// 玻璃实际占用的屏幕区域（扣除透明边距）；点击判定用
    var glassScreenFrame: NSRect {
        guard glassInset > 0, let cv = contentView else { return frame }
        let inWindow = cv.convert(cv.bounds.insetBy(dx: glassInset, dy: glassInset), to: nil)
        return convertToScreen(inWindow)
    }
}

/// 液态玻璃专用宿主视图：透明边距区域的点击返回 nil（点击穿透，不进面板交互）
final class GlassHostingView<Content: View>: NSHostingView<Content> {
    var glassInset: CGFloat = 0

    override func hitTest(_ point: NSPoint) -> NSView? {
        let hit = super.hitTest(point)
        guard let hit, glassInset > 0 else { return hit }
        return bounds.insetBy(dx: glassInset, dy: glassInset).contains(point) ? hit : nil
    }
}

@MainActor
final class AppDelegate: NSObject, NSApplicationDelegate {

    private var statusItem: NSStatusItem?
    private var panel: MenuPanel?
    private let model = PanelModel()
    private var cancellables = Set<AnyCancellable>()
    private var backgroundTimer: Timer?
    private var openRefreshTimer: Timer?
    private var outsideClickMonitor: Any?
    private var keyMonitor: Any?

    // MARK: - 生命周期

    func applicationDidFinishLaunching(_ notification: Notification) {
        setupStatusItem()
        Diagnostics.diagnose("didFinishLaunching: statusItem 就绪")
        setupPanel()
        Diagnostics.diagnose("didFinishLaunching: panel 就绪")
        setupMonitors()
        Diagnostics.diagnose("didFinishLaunching: monitors 就绪")

        // 状态栏标题同步双端百分比
        model.$statusTitle
            .receive(on: RunLoop.main)
            .sink { [weak self] title in
                MainActor.assumeIsolated {
                    self?.statusItem?.button?.title = title.isEmpty ? "" : " " + title
                }
            }
            .store(in: &cancellables)

        // 面板内容变化（加载完成/切换页签/设置展开等）→ 自动重排尺寸与位置
        model.objectWillChange
            .receive(on: RunLoop.main)
            .sink { [weak self] _ in
                DispatchQueue.main.async { self?.relayoutPanel() }
            }
            .store(in: &cancellables)

        Diagnostics.diagnose("didFinishLaunching: sinks 就绪，准备 refresh")
        model.refresh()

        // 后台每 5 分钟刷新一次，保持状态栏百分比新鲜
        backgroundTimer = Timer.scheduledTimer(withTimeInterval: 300, repeats: true) { [weak self] _ in
            Task { @MainActor in
                self?.model.refresh()
            }
        }

        // 调试：GGUSAGE_AUTOSHOW=1 时启动后自动弹出面板
        let env = ProcessInfo.processInfo.environment
        if env["GGUSAGE_AUTOSHOW"] == "1" || env["CURSORUSAGE_AUTOSHOW"] == "1" {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) { [weak self] in
                if env["GGUSAGE_AUTOSHOW_SETTINGS"] == "1" || env["CURSORUSAGE_AUTOSHOW_SETTINGS"] == "1" {
                    self?.model.openSettings()
                }
                self?.showPanel()
            }
        }
    }

    // MARK: - 状态栏

    private func setupStatusItem() {
        let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        if let button = item.button {
            // GG 抽象派双 G 彩色图标（不设 template 以保留双端渐变）
            button.image = BrandIcon.makeGGIcon(size: 18)
            button.image?.isTemplate = false
            button.imagePosition = .imageLeading
            button.title = ""
            button.action = #selector(togglePanel(_:))
            button.target = self
        }
        statusItem = item
    }

    // MARK: - 面板（自定位，替代 NSPopover：位置可控、内容变化自动重排）

    private func setupPanel() {
        let p = MenuPanel(
            contentRect: NSRect(x: 0, y: 0, width: 376, height: 520),
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )
        p.level = .statusBar
        p.isOpaque = false
        p.backgroundColor = .clear
        p.isMovableByWindowBackground = false
        p.hidesOnDeactivate = false
        p.becomesKeyOnlyIfNeeded = true

        if #available(macOS 26.0, *) {
            // 液态玻璃模式：关闭 AppKit hasShadow，交由 SwiftUI .shadow 绘制
            p.hasShadow = false
            let hosting = GlassHostingView(rootView: AnyView(
                UsagePanelView(model: model)
                    .padding(.top, 10)
                    .padding(.leading, 20)
                    .padding(.trailing, 20)
                    .padding(.bottom, 24)
            ))
            hosting.glassInset = 20
            p.glassInset = 20
            p.contentView = hosting
        } else {
            p.hasShadow = true
            p.contentViewController = NSHostingController(rootView: AnyView(UsagePanelView(model: model)))
        }
        panel = p
        Diagnostics.log("初始化面板完成")
    }

    @objc private func togglePanel(_ sender: Any?) {
        guard let panel else { return }
        if panel.isVisible {
            hidePanel()
        } else {
            showPanel()
        }
    }

    private func showPanel() {
        guard let panel, let button = statusItem?.button else { return }
        NSApp.activate(ignoringOtherApps: true)
        model.refresh()
        layoutPanel(panel: panel, button: button)
        panel.makeKeyAndOrderFront(nil)
        startOpenRefreshTimer()
    }

    private func hidePanel() {
        guard let panel, panel.isVisible else { return }
        stopOpenRefreshTimer()
        panel.orderOut(nil)
    }

    private func startOpenRefreshTimer() {
        stopOpenRefreshTimer()
        // 面板打开期间每 60s 静默刷新一次
        openRefreshTimer = Timer.scheduledTimer(withTimeInterval: 60, repeats: true) { [weak self] _ in
            Task { @MainActor in
                self?.model.refresh()
            }
        }
    }

    private func stopOpenRefreshTimer() {
        openRefreshTimer?.invalidate()
        openRefreshTimer = nil
    }

    /// 面板可见时的异步重排
    private func relayoutPanel() {
        guard let panel, panel.isVisible, let button = statusItem?.button else { return }
        layoutPanel(panel: panel, button: button)
    }

    /// 按内容 fittingSize 调整尺寸并定位到状态栏按钮正下方
    private func layoutPanel(panel: MenuPanel, button: NSStatusBarButton) {
        let fitting = panel.contentView?.fittingSize ?? NSSize(width: 376, height: 420)
        let width = max(340, min(fitting.width, 430))
        let maxH = (button.window?.screen?.visibleFrame.height ?? 900) - 40
        let height = max(180, min(fitting.height, min(maxH, 860)))
        let size = NSSize(width: width, height: height)
        if abs(panel.frame.width - size.width) > 1 || abs(panel.frame.height - size.height) > 1 {
            panel.setContentSize(size)
        }
        positionPanel(panel: panel, button: button)
    }

    /// 定位：按钮中点在菜单栏正下方，屏幕内钳制
    private func positionPanel(panel: MenuPanel, button: NSStatusBarButton) {
        guard let window = button.window else {
            panel.center()
            return
        }
        let buttonScreenFrame = window.convertToScreen(button.convert(button.bounds, to: nil))
        let screenFrame = window.screen?.visibleFrame ?? NSScreen.main?.visibleFrame
            ?? NSRect(x: 0, y: 0, width: 1440, height: 900)
        let size = panel.frame.size
        var x = buttonScreenFrame.midX - size.width / 2
        x = min(max(x, screenFrame.minX + 8), screenFrame.maxX - size.width - 8)
        let y = buttonScreenFrame.minY - size.height - 8 + (panel.glassInset > 0 ? 8 : 0)
        panel.setFrameOrigin(NSPoint(x: x, y: y))
    }

    // MARK: - 事件监控（点击外部关闭 / Esc 关闭）

    private func setupMonitors() {
        outsideClickMonitor = NSEvent.addGlobalMonitorForEvents(matching: [.leftMouseDown, .rightMouseDown]) { [weak self] event in
            DispatchQueue.main.async {
                guard let self, let panel = self.panel, panel.isVisible else { return }
                let point = event.locationInWindow
                if !panel.glassScreenFrame.contains(point) {
                    self.hidePanel()
                }
            }
        }
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self] event in
            if event.keyCode == 53 {
                self?.hidePanel()
                return nil
            }
            return event
        }
        NotificationCenter.default.addObserver(
            forName: NSApplication.didResignActiveNotification,
            object: nil,
            queue: .main
        ) { [weak self] _ in
            Task { @MainActor in self?.hidePanel() }
        }
    }
}
