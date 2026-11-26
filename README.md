# GGUsage 🚀📊

**macOS 菜单栏 Grok (Cursor) & Antigravity 2.0 订阅用量实时查看器 · A native macOS menu bar monitor for Grok (Cursor) & Antigravity 2.0 usage**

> **Why "GGUsage"?**
> **G**rok & Anti**g**ravity — 前者代表 Cursor 的新老板与第一方 Grok/Composer 用量池，后者代表 Google Gemini 的 Antigravity 2.0 桌面端与 CLI。

<p align="center">
  <a href="https://github.com/deepseek-ai/deepseek-harness" title="DeepSeek Harness 黑鲸"><img src="docs/badges/deepseek-harness-whale.svg" width="30" height="30" alt="DeepSeek Harness 黑鲸" /></a>
  <strong>&nbsp;evolved from CursorUsage · 由 CursorUsage 重组升级为 GGUsage&nbsp;</strong>
  <a href="http://yunxin.163.com/promotion/clawhive" title="ClawHive 帝王蟹（网易智企）"><img src="docs/badges/clawhive-crab.png" width="30" height="30" alt="ClawHive 帝王蟹" /></a>
</p>

Click the menu bar **GG** icon to view both of your AI coding subscriptions side by side in one Liquid Glass panel:
- **Cursor · Grok**: **Cursor Models** (Grok / Composer) and **Other Models** pools in dollars and percent, plus billing cycle countdown.
- **Antigravity 2.0 · Gemini**: Live **5-hour & Weekly subscription quotas** across **Gemini Models** and **Claude & GPT**, **AI Credits**, plus real **Desktop local token consumption** (Today / 7-day / Input / Output / Thinking / Cache Read & Top models).

点击菜单栏双 **G** 图标，在一张液态玻璃面板中同时掌握两大订阅的实时消耗：
- **Cursor · Grok**：**Cursor Models**（第一方 Grok/Composer 池）与 **Other Models**（第三方池）美元花费、百分比与计费周期倒计时。
- **Antigravity 2.0 · Gemini**：**Gemini Models** 与 **Claude & GPT** 实时 **5 小时窗口 / 每周配额**消耗与重置倒计时、**AI Credits** 余额，以及来自桌面端本地会话库的真实 **Token 消耗明细**（今日 / 近 7 天 / 新输入 / 输出 / 思考 / 缓存读与 Top 模型）。

> ⚠️ **Unofficial tool** — not affiliated with Cursor or Google. See [RESEARCH.md](RESEARCH.md) for API and local-database details.
> **非官方工具**，不隶属于 Cursor 或 Google。接口与本地数据解析细节见 [RESEARCH.md](RESEARCH.md)。

---

## Screenshots · 截图

| Overview · 总览面板 | Antigravity 2.0 Detail · 详情页 | Settings · 设置面板 | Menu bar · 菜单栏 |
|---|---|---|---|
| ![overview panel](docs/screenshots/panel.png) | ![antigravity detail](docs/screenshots/panel-antigravity.png) | ![settings panel](docs/screenshots/panel-settings.png) | ![menubar](docs/screenshots/menubar.png) |

*Screenshots rendered from live data on this machine (Cursor Ultra + Antigravity 2.0 Desktop). · 截图由本机真实数据渲染（Cursor Ultra + Antigravity 2.0 桌面端）。*

> ✨ **macOS 26+ Liquid Glass** — adopts Apple's native `glassEffect` material on macOS 26+ (wallpaper-tinted translucency, edge highlights, 24pt continuous corners, floating shadow, click-through margins); gracefully falls back to a classic solid card on macOS 12–25.
>
> ✨ **macOS 26+ 液态玻璃**——在 macOS 26+ 上使用原生 `glassEffect` 材质（随壁纸取色、边缘高光、24pt 连续圆角、柔和悬浮投影与透明边距穿透）；macOS 12–25 自动回退经典卡片。

---

## Features · 功能

| English | 中文 |
|---|---|
| 🎨 **Menu bar resident (GG emblem)** — abstract dual-**G** color icon + customizable status text (`C 0%/0% · A 11%/3%`, Cursor only, Antigravity only, or icon only), no Dock icon (`LSUIElement`) | 🎨 **菜单栏常驻（双 G 徽标）**——抽象派双 **G** 彩色图标 + 可切换菜单栏显示（`C 0%/0% · A 11%/3%` / 仅 Cursor / 仅 Antigravity / 仅图标），无 Dock 图标 |
| ⚖️ **Cursor · Grok dual pools** — `Cursor Models` (`autoPercentUsed`, `tier == 2`) & `Other Models` (`apiPercentUsed`, `tier == 1`), exact dollar spend from `GetAggregatedUsageEvents`, Top models & billing cycle | ⚖️ **Cursor · Grok 双池监控**——`Cursor Models`（第一方 Grok/Composer 池）与 `Other Models`（第三方池）百分比与精确美元花费、Top 模型及周期倒计时 |
| 🌌 **Antigravity 2.0 subscription quota** — live **5-hour** & **Weekly** limits + reset countdowns for `Gemini Models`, `Claude & GPT`, and versioned groups (e.g. `Gemini 4 Argon`), plus **AI Credits** via official zero-token `agy -p /usage --output-format json` & `/credits` | 🌌 **Antigravity 2.0 订阅配额**——通过官方零 token 消耗的 `agy -p /usage --output-format json` 与 `/credits` 实时读取 `Gemini Models` / `Claude & GPT` 等分组的 **5h 窗口 / 每周配额**、重置倒计时与 **AI Credits** |
| 🧮 **Antigravity 2.0 Desktop token consumption** — read-only SQLite + minimal protobuf parser for `~/.gemini/antigravity/conversations/*.db` (and optional CLI sessions): **Today / 7-day / All-time** tokens, **Input / Output / Thinking / Cache Read** breakdown, and **Top models** | 🧮 **Antigravity 2.0 桌面端 Token 消耗**——只读解析 `~/.gemini/antigravity/conversations/*.db`（可选含 CLI 会话），毫秒级展示**今日 / 近 7 天 / 累计** Token、**新输入 / 输出 / 思考 / 缓存读**明细与 Top 模型 |
| 🗂️ **Overview + Provider Tabs** — switch smoothly between **Overview**, **Cursor**, and **Antigravity** inside one compact panel | 🗂️ **总览 + 分端详单**——面板内一键切换**总览 / Cursor / Antigravity**，兼顾一屏总览与深度明细 |
| ⚡ **Cache-first silent refresh** — instant display of cached data on open, concurrent background refresh, every 60 s while open, every 5 min in background; each provider degrades independently | ⚡ **缓存优先静默刷新**——打开秒显缓存、双端并发静默更新、打开期间每 60s / 后台每 5min 刷新；两端互不影响、独立降级 |
| 🔐 **Zero dependencies & privacy-first** — pure Swift (AppKit + SwiftUI + Security + SQLite3), Keychain storage (`com.ggusage.menubar`, auto-migrates legacy `CursorUsage` tokens), read-only DB access | 🔐 **零依赖与隐私优先**——纯 Swift 实现，钥匙串加密存储（兼容读取旧版 `CursorUsage` 手动 token），所有本地数据库严格只读 |

---

## Quick Start · 快速开始

Requirements · 环境要求：
- macOS 12+（**macOS 26+ 启用液态玻璃面板**）
- Xcode Command Line Tools (`swiftc`, Xcode 26+ SDK for Liquid Glass)
- Cursor signed in locally (or manual accessToken in ⚙️ settings) and/or Antigravity 2.0 Desktop + `agy` CLI (`>= 1.1.11`) signed in

```bash
git clone https://github.com/litianyi-007/cusor-usage.git
cd cusor-usage

make selfcheck   # headless check: Cursor API + Antigravity /usage & /credits + Desktop SQLite + isolated storage
                 # 无头自测：Cursor 真实接口 + Antigravity 配额/Credits + 桌面端本地 Token + 存储隔离校验
./run.sh         # build + package + launch GGUsage.app
                 # 构建 + 打包 + 启动菜单栏应用
```

| Command · 命令 | What it does · 作用 |
|---|---|
| `make build` | Compile `build/GGUsage` + generate `build/Info.plist` from `VERSION` |
| `make version` | Show current app name / version / build number / tag |
| `make app` | Bundle `build/GGUsage.app` (with generated dual-G `.icns` icon) |
| `make package` | Build **zip + dmg** release artifacts (`build/GGUsage-<ver>-macOS.*`) |
| `make selfcheck` | Headless verification across Cursor & Antigravity 2.0 |
| `make screenshots` | Render product screenshots to `docs/screenshots/` |
| `make run` | Build & launch `build/GGUsage.app` |
| `./run.sh` | One-shot: build + bundle + launch |

To quit: click the power button at the bottom right of the panel, or `pkill GGUsage`.
退出：点击面板右下角电源键，或执行 `pkill GGUsage`。

---

## How It Works · 工作原理

### 1. Cursor · Grok

Protocol: **Connect RPC v1 (JSON over HTTP)** to `https://api2.cursor.sh/aiserver.v1.DashboardService/{GetCurrentPeriodUsage,GetPlanInfo,GetAggregatedUsageEvents}`.

| Pool · 池 | Percent field · 百分比字段 | Dollar source · 美元来源 |
|---|---|---|
| **Cursor Models**（第一方：Grok / Composer） | `planUsage.autoPercentUsed` | `GetAggregatedUsageEvents` sum of `tier == 2` models |
| **Other Models**（第三方：Claude / GPT 等） | `planUsage.apiPercentUsed` | `GetAggregatedUsageEvents` sum of `tier == 1` models |

### 2. Antigravity 2.0 · Gemini

GGUsage combines **two complementary, sanctioned sources** for Antigravity 2.0:

| Data · 数据 | Source · 来源 | Notes · 说明 |
|---|---|---|
| **Subscription Quotas & Credits**（5h / 周配额、重置倒计时、AI Credits） | Official CLI print mode: `agy -p /usage --output-format json` & `/credits` | Zero tokens consumed (`num_turns: 0`, `total_tokens: 0`); runs in an isolated temp dir with `AGY_CLI_DISABLE_AUTO_UPDATE=true` and browser-launch guard |
| **Desktop Token Consumption**（今日 / 近 7 天 / 累计 Token、输入 / 输出 / 思考 / 缓存读、Top 模型） | Read-only SQLite: `~/.gemini/antigravity/conversations/*.db` (+ optional `~/.gemini/antigravity-cli/conversations/*.db`) | Pure Swift minimal protobuf wire decoder (`steps.metadata` + `gen_metadata.data`, deduplicated by `response_id`/`message_id`); `SQLITE_OPEN_READONLY` with `immutable=1` fallback for cleanly closed WAL DBs |

Full protocol & schema notes → [RESEARCH.md](RESEARCH.md) · 完整调研见 [RESEARCH.md](RESEARCH.md)
Architecture & UI design → [DESIGN.md](DESIGN.md) · 架构设计见 [DESIGN.md](DESIGN.md)

---

## Security & Privacy · 安全与隐私

| Item · 项 | Details · 说明 |
|---|---|
| **Cursor Token** | Auto-reads `~/Library/Application Support/Cursor/User/globalStorage/state.vscdb` (`SQLITE_OPEN_READONLY`); manual token saved to macOS Keychain (`com.ggusage.menubar`) with fallback to `~/Library/Application Support/GGUsage/config.json` (`chmod 600`). Seamlessly reads legacy `com.cursorusage.menubar` tokens if present. |
| **Antigravity 2.0** | Invokes only the local official `agy` binary with `AGY_CLI_DISABLE_AUTO_UPDATE=true` and a stubbed `open`/`BROWSER` guard; reads local conversation `.db` files strictly read-only without creating WAL/SHM sidecars. |
| **No Telemetry / No Leaks** | Zero telemetry; tokens are never logged or committed to the repo; runtime logs live in `~/Library/Application Support/GGUsage/app.log`. |

---

## Project Structure · 项目结构

```text
Sources/
├── App/
│   ├── main.swift                         entry: --selfcheck / --screenshot / --icon / --icns / GUI
│   ├── AppDelegate.swift                  status bar item, self-positioned Liquid Glass panel, timers
│   └── Info.plist.template                .app bundle metadata (version injected from VERSION)
├── Core/
│   ├── Diagnostics.swift                  NSLog + ~/Library/Application Support/GGUsage/app.log
│   ├── Formatting.swift                   USD / percent / compact token / ISO-8601 / countdown formatters
│   ├── KeychainStore.swift                Keychain + 600-perm config.json (with CursorUsage fallback)
│   └── UsageModels.swift                  shared LoadPhase & PanelTab enums
├── Providers/
│   ├── Cursor/
│   │   ├── CursorAPI.swift                Connect RPC v1 client + Codable models
│   │   ├── CursorAuth.swift               Keychain / file / Cursor state.vscdb read-only resolver
│   │   └── CursorProvider.swift           hard-timeout fetch + tier-based dual-pool breakdown
│   └── Antigravity/
│       ├── AntigravityModels.swift        quota groups/buckets, credits, local token history models
│       ├── AntigravityCLIClient.swift     safe official `agy -p /usage` & `/credits` JSON runner
│       ├── AntigravityLocalHistory.swift  read-only SQLite + minimal protobuf wire token parser
│       └── AntigravityProvider.swift      Antigravity 2.0 unified provider facade
├── State/
│   └── PanelModel.swift                   @MainActor dual-provider state machine + cache-first refresh
├── UI/
│   ├── BrandIcon.swift                    abstract dual-G menu bar icon, provider badges, 1024px app icon
│   ├── MeterViews.swift                   Liquid Glass PanelBackdrop, GlassCard, MeterRow, MetricPill
│   ├── CursorSectionView.swift            Cursor · Grok compact & detailed usage views
│   ├── AntigravitySectionView.swift       Antigravity 2.0 quota, credits & desktop token views
│   ├── SettingsSectionView.swift          menu bar mode, Cursor token & Antigravity CLI/history settings
│   └── UsagePanelView.swift               main Liquid Glass panel with Overview / Cursor / Antigravity tabs
└── Tools/
    ├── SelfCheck.swift                    headless dual-provider & isolated storage verification
    └── Screenshot.swift                   dark-mode Liquid Glass product screenshots & .icns generator
```

## License · 许可

MIT — see [LICENSE](LICENSE).
