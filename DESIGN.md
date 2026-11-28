# GGUsage 架构与实现方案

## 1. 项目重组与命名

**GGUsage** 由原单文件平铺结构的 `CursorUsage` 重组而来，寓意 **Grok & Antigravity** 双端订阅消耗监控：
- **第一个 G — Grok (Cursor)**：监控 Cursor 套餐两个官方用量池（`Cursor Models` 第一方 Grok/Composer 池、`Other Models` 第三方 API 池）、精确美元花费、Top 模型与计费周期。
- **第二个 G — Antigravity (Google Gemini)**：监控 Antigravity 2.0 桌面端与 CLI 共享的订阅配额（5 小时滚动窗口 + 每周配额 + 重置倒计时 + AI Credits），并直接读取 Antigravity 2.0 桌面端本地会话 SQLite 数据库呈现真实 Token 消耗明细（今日 / 近 7 天 / 累计，含新输入、输出、思考、缓存读与 Top 模型）。

## 2. 技术选型：零第三方依赖原生 Swift

- **技术栈**：纯 Swift（`AppKit` + `SwiftUI` + `Security` + `SQLite3`），无需 SPM/Xcode 工程与任何外部依赖，由 `Makefile` 通过 `find Sources -name '*.swift'` 一次性编译为单二进制 `GGUsage.app`。
- **系统目标**：macOS 12+（macOS 26+ 原生启用 Liquid Glass `.glassEffect`；macOS 12–25 自动回退经典卡片）。`LSUIElement = true`，纯菜单栏常驻，无 Dock 图标。

## 3. 重组后的模块划分

```text
Sources/
├── App/                           应用入口、窗口生命周期、菜单栏挂载与定时器
│   ├── main.swift
│   ├── AppDelegate.swift
│   └── Info.plist.template
├── Core/                          跨 Provider 共享基础设施
│   ├── Diagnostics.swift          NSLog + app.log
│   ├── Formatting.swift           美元 / 百分比 / Token 缩写 / ISO-8601 / 倒计时
│   ├── KeychainStore.swift        钥匙串 + 600 配置文件 + 旧版 CursorUsage 兼容回退
│   └── UsageModels.swift          LoadPhase / PanelTab
├── Providers/
│   ├── Cursor/                    Cursor · Grok 提供方（Connect RPC v1 + SQLite 只读 auth）
│   │   ├── CursorAPI.swift
│   │   ├── CursorAuth.swift
│   │   └── CursorProvider.swift
│   └── Antigravity/               Antigravity 2.0 提供方（官方 agy JSON + 本地 SQLite Protobuf）
│       ├── AntigravityModels.swift
│       ├── AntigravityCLIClient.swift
│       ├── AntigravityLocalHistory.swift
│       └── AntigravityProvider.swift
├── State/
│   └── PanelModel.swift           @MainActor 双端并发状态机（缓存优先静默刷新）
├── UI/                            SwiftUI + CoreGraphics 视觉层
│   ├── BrandIcon.swift            双 G 抽象图标、Provider 迷你徽标、1024px .icns
│   ├── MeterViews.swift           PanelBackdrop (Liquid Glass) / GlassCard / MeterRow / MetricPill
│   ├── CursorSectionView.swift
│   ├── AntigravitySectionView.swift
│   ├── SettingsSectionView.swift
│   └── UsagePanelView.swift
└── Tools/                         无头自测与截图/图标工具
    ├── SelfCheck.swift
    └── Screenshot.swift
```

## 4. 核心数据流与并发策略

```text
点击菜单栏 GG 图标 / 定时刷新（打开 60s · 后台 5min）
  └─ PanelModel.refresh() 并发派发两条独立流水线（缓存优先静默刷新，互不阻塞）
      ├── [流水线 A · Cursor (Grok)]
      │     1) CursorAuth.resolveToken()：GGUsage 钥匙串 → 旧版 CursorUsage 钥匙串 → 本地 600 配置 → Cursor state.vscdb 只读
      │     2) CursorProvider.fetchPeriodUsageWithTimeout()：POST api2.cursor.sh/.../GetCurrentPeriodUsage（25s 硬超时）
      │     3) 异步补充 GetPlanInfo 与 GetAggregatedUsageEvents（按 tier == 2 / 1 拆分双池美元与 Top 模型）
      │
      └── [流水线 B · Antigravity 2.0 (Gemini)]
            1) AntigravityLocalHistory.scan()（后台线程 ~15ms）：
               只读扫描 ~/.gemini/antigravity/conversations/*.db（桌面端）与 antigravity-cli/conversations/*.db（CLI），
               对无 -wal 的干净 WAL 库自动回退 immutable=1 只读打开；极简 Protobuf wire 解析 steps.metadata + gen_metadata.data
               并按 response_id / message_id 去重，立即输出今日 / 近 7 天 / 累计 Token 与 Top 模型。
            2) AntigravityCLIClient.fetchQuotaSummary()：
               在隔离临时目录执行官方 `agy -p /usage --output-format json`（零 token 消耗、AGY_CLI_DISABLE_AUTO_UPDATE=true、
               阻断 open/BROWSER 弹窗、1 MiB 输出上限、35s 硬超时），解析 Gemini Models / Claude & GPT 等分组的 5h 与周配额。
            3) 异步补充 `agy -p /credits --output-format json` 获取 AI Credits 余额。
```

## 5. UI 与交互设计

- **菜单栏标题**：支持 4 种模式（可在设置中即时切换并持久化）：
  - `双端`（默认）：`C 0%/0% · A 11%/3%`（左侧 Cursor 两池 %，右侧 Antigravity 最高 5h% / 周%；仅一端可用时自动省略另一端）
  - `仅 Cursor`：`0%/0%`
  - `仅 Antigravity`：`11%/3%`
  - `仅图标`：仅显示彩色双 G 图标
- **三页签玻璃面板**（宽 `372pt`）：
  - **总览**：一屏同时呈现 Cursor · Grok 双池卡片 + Antigravity 2.0 订阅配额（未消耗池自动折叠为单行）与本地 Token 摘要卡片。
  - **Cursor**：完整展示 Cursor 两池、Top 5 模型、周期输入/输出 Token 与按量付费预算。
  - **Antigravity**：完整展开所有模型分组（含组内模型列表）、5h 与周配额倒计时、AI Credits、近 7 天新输入/输出/思考/缓存读四维明细及 Top 5 本地模型。
- **macOS 26 液态玻璃**：
  - 窗口采用无边框 `NSPanel`（`hasShadow = false`），根视图挂载 `.glassEffect(.regular, in: RoundedRectangle(cornerRadius: 24, style: .continuous))` 与 SwiftUI `.shadow`；四周留透明边距并通过 `GlassHostingView.hitTest` 穿透点击。
  - 截图模式（`--screenshot`）因 `ImageRenderer` 无法合成原生 Metal 玻璃图层与 AppKit 文本框，提供等比例深色拟真玻璃底与纯 SwiftUI 占位输入框，保证真实窗口与产品图均无异常渲染。

## 6. 安全与验证

- **凭据隔离**：`SelfCheck` 使用独立测试 service（`com.ggusage.menubar.selfcheck`）与临时 `GGUSAGE_HOME` 目录验证读写，绝不覆盖用户真实钥匙串或配置。
- **只读数据库访问**：Cursor `state.vscdb` 与 Antigravity 对话 `.db` 均以 `SQLITE_OPEN_READONLY` 打开，绝不回写，也不触发 WAL/SHM sidecar 生成。
- **验证命令**：`make app && plutil -lint build/Info.plist && make selfcheck && make screenshots`。

---

## 7. Windows 原生版架构（`Windows/`）

为在 Windows 10/11 上兼顾极致性能、真正透明感与丝滑动态动画，Windows 版采用零第三方依赖的 **C++20 + Win32 + Direct3D 11 + Direct2D 1.1 + DirectComposition + DirectWrite + Windows 11 DWM Acrylic** 架构，单文件 Release 产物约 `583 KB`：

- **渲染与透明材质（`DwmGlass` + `FloatingHudWindow`）**：
  - 使用 `WS_EX_NOREDIRECTIONBITMAP` + `IDXGISwapChain1(DXGI_ALPHA_MODE_PREMULTIPLIED, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)` 零拷贝提交至 `IDCompositionTarget`，并在 `WS_POPUP | WS_THICKFRAME` + `WM_NCCALCSIZE(0)` 下启用原生 `DWMSBT_TRANSIENTWINDOW`（液态亚克力）与 `DWMSBT_TABBEDWINDOW`（云母玻璃），同时提供 `PureFrostGlass` 逐像素 Alpha 胶囊模式。
- **按需动效与 0% 闲置功耗（`Animation.h`）**：
  - 阻尼弹簧物理引擎（`SpringValue`）驱动悬浮胶囊 ⇄ 展开面板尺寸变形、页签滑块与悬停高光；等宽数字滚动器（`RollingValue` + DirectWrite `tnum`）平滑过渡 Token 与百分比；弹簧全部收敛后自动 `KillTimer` 停止帧调度，静止待机 **0% CPU/GPU**。
- **实时本地 Token 增量缓存（`AntigravityLocalHistory`）**：
  - 严格通过系统内置 `winsqlite3.dll` 以只读（含无 `-wal` 时 `immutable=1`）方式解析会话库，按 `.db` + `.db-wal` 的 `(size, mtime)` 建立内存缓存，每 10 秒增量扫描检测实时 Token 增长并触发悬浮窗流光脉冲与 `+delta` 提示。
- **系统托盘与独立设置页（`TrayIcon` + `SettingsWindow`）**：
  - `Shell_NotifyIconW`（v4）按 DPI 矢量生成彩色双 G 图标，通过 `uxtheme` 深色模式启用 Windows 11 原生深色右键菜单并监听 `TaskbarCreated` 自动恢复；偏好设置页采用亚克力玻璃 Direct2D 控件 + 原生暗色 Win32 `EDIT`（完整支持中文输入法与剪贴板），支持 Windows 凭据管理器 + DPAPI 加密存储与 `HKCU\...\Run` 开机自启。
- **验证命令**：`.\Windows\build.ps1 -Config Release -SelfCheck -Screenshots`。
