# GGUsage 🚀📊

**macOS & Windows 原生 Grok (Cursor) & Antigravity 2.0 订阅用量与 Token 实时监控器 · A native macOS & Windows Liquid Glass monitor for Grok (Cursor) & Antigravity 2.0 usage**

> **Why "GGUsage"?**
> **G**rok & Anti**g**ravity — 前者代表 Cursor 的第一方 Grok/Composer 用量池与第三方池，后者代表 Google Gemini 的 Antigravity 2.0 桌面端与 CLI。

<p align="center">
  <a href="https://github.com/deepseek-ai/deepseek-harness" title="DeepSeek Harness 黑鲸"><img src="docs/badges/deepseek-harness-whale.svg" width="30" height="30" alt="DeepSeek Harness 黑鲸" /></a>
  <strong>&nbsp;evolved from CursorUsage · 由 CursorUsage 重组升级为 GGUsage&nbsp;</strong>
  <a href="http://yunxin.163.com/promotion/clawhive" title="ClawHive 帝王蟹（网易智企）"><img src="docs/badges/clawhive-crab.png" width="30" height="30" alt="ClawHive 帝王蟹" /></a>
</p>

Monitor both of your AI coding subscriptions side by side in a lightweight, zero-dependency native Liquid Glass UI — in the **macOS menu bar** (pure Swift + SwiftUI + Liquid Glass) or as a **Windows system tray + translucent floating HUD** (pure C++20 + Direct3D 11 + Direct2D 1.1 + DirectComposition + Windows 11 Acrylic):

- **Cursor · Grok**: **Cursor Models** (Grok / Composer) and **Other Models** pools in dollars and percent, plus billing cycle countdown.
- **Antigravity 2.0 · Gemini**: Live **5-hour & Weekly subscription quotas** across **Gemini Models** and **Claude & GPT**, **AI Credits**, plus real **Desktop local token consumption** (Today / 7-day / Input / Output / Thinking / Cache Read, hourly pulse sparkline & Top models).
- **GPT · Codex (Windows)**: Live **ChatGPT / Codex subscription remaining balance** (`%` remaining, reset countdown, Credits balance, reset credits & exclusive models) via local Codex login (`~/.codex/auth.json`), plus fast read-only local Codex token totals & Top models (`~/.codex/state_*.sqlite`).

用零第三方依赖的原生液态玻璃界面，在 **macOS 菜单栏**（纯 Swift + macOS 26 液态玻璃）或 **Windows 系统托盘 + 桌面液态玻璃悬浮窗**（纯 C++20 + Direct2D + DirectComposition + Windows 11 亚克力）中同时掌握多端订阅的实时消耗与余额：

- **Cursor · Grok**：**Cursor Models**（第一方 Grok/Composer 池）与 **Other Models**（第三方池）美元花费、百分比与计费周期倒计时。
- **Antigravity 2.0 · Gemini**：**Gemini Models** 与 **Claude & GPT** 实时 **5 小时窗口 / 每周配额**消耗与重置倒计时、**AI Credits** 余额，以及来自桌面端本地会话库的真实 **Token 消耗明细**（今日 / 近 7 天 / 新输入 / 输出 / 思考 / 缓存读、实时脉冲图与 Top 模型）。
- **GPT · Codex（Windows）**：自动复用本机 Codex / ChatGPT 登录态（`~/.codex/auth.json`），实时显示 **GPT 订阅剩余配额百分比**、重置倒计时、**Credits 余额**、**重置额度**与专属模型状态，并只读汇总 `~/.codex/state_*.sqlite` 本地 Token 消耗与近 7 天 Top 模型。

> ⚠️ **Unofficial tool** — not affiliated with Cursor, Google, or OpenAI. See [RESEARCH.md](RESEARCH.md) for API and local-database details.
> **非官方工具**，不隶属于 Cursor、Google 或 OpenAI。接口与本地数据解析细节见 [RESEARCH.md](RESEARCH.md)。

---

## Screenshots · 截图

### macOS · 菜单栏液态玻璃

| Overview · 总览面板 | Antigravity 2.0 Detail · 详情页 | Settings · 设置面板 | Menu bar · 菜单栏 |
|---|---|---|---|
| ![overview panel](docs/screenshots/panel.png) | ![antigravity detail](docs/screenshots/panel-antigravity.png) | ![settings panel](docs/screenshots/panel-settings.png) | ![menubar](docs/screenshots/menubar.png) |

> ✨ **macOS 26+ Liquid Glass** — adopts Apple's native `glassEffect` material on macOS 26+ (wallpaper-tinted translucency, edge highlights, 24pt continuous corners, floating shadow, click-through margins); gracefully falls back to a classic solid card on macOS 12–25.

### Windows · 原生系统托盘 & 液态玻璃悬浮窗

| Floating Pill · 悬浮胶囊 | Overview · 展开总览 | GPT · 订阅余额 | Antigravity · 详情页 | Settings · 偏好设置 |
|---|---|---|---|---|
| ![win pill](docs/screenshots/win-hud-pill.png) | ![win overview](docs/screenshots/win-hud-overview.png) | ![win gpt](docs/screenshots/win-hud-gpt.png) | ![win antigravity](docs/screenshots/win-hud-antigravity.png) | ![win settings](docs/screenshots/win-settings.png) |

> ✨ **Windows 11 Native Liquid Acrylic & DirectComposition** — single ~687 KB C++20 native `.exe`, supports **Liquid Acrylic** (`DWMSBT_TRANSIENTWINDOW`), **Mica Alt** (`DWMSBT_TABBEDWINDOW`), and **Pure Frost Glass** (per-pixel alpha capsule with click-through margins); spring physics, rolling tabular counters, cursor-tracking specular highlights, live `+delta` token pulse, and **0% settled idle CPU/GPU**.

*Screenshots rendered from live data (Cursor Ultra + Antigravity 2.0 Desktop + GPT Pro Lite / Codex). · 截图均由本机真实数据渲染。*

---

## Features · 功能

| English | 中文 |
|---|---|
| 🖥️ **Cross-platform pure native** — macOS pure Swift (`AppKit` + `SwiftUI` + `Security` + `SQLite3`) & Windows pure C++20 (`Win32` + `D3D11` + `D2D1` + `DirectComposition` + `DirectWrite` + `WinHTTP` + `winsqlite3`), zero third-party dependencies | 🖥️ **双平台纯原生零依赖**——macOS 纯 Swift（菜单栏常驻，无 Dock 图标）；Windows 纯 C++20 单文件 `.exe`（~687 KB，系统托盘 + 桌面悬浮窗），零 Electron / WebView2 |
| 🪟 **Windows Floating Glass HUD & System Tray** — morphs smoothly between a **Compact Floating Pill** (`Cursor · AG 5h/周 · GPT 余额 · 今日 Token` + live sparkline & `+delta` toast) and an **Expanded 4-Tab Glass Panel** (`Overview / Cursor / Antigravity / GPT`); drag & magnetic edge snap, always-on-top, click-through lock, dark Win11 tray menu, and dedicated Acrylic Settings window | 🪟 **Windows 液态玻璃悬浮窗与系统托盘**——悬浮胶囊 ⇄ 四页签玻璃详单（`总览 / Cursor / Antigravity / GPT`）平滑切换，支持滚轮滚动、自由拖拽贴边吸附、窗口置顶、鼠标穿透锁定、Windows 11 原生深色托盘菜单与独立亚克力偏好设置页 |
| 🟢 **GPT · Codex subscription balance (Windows)** — live remaining quota `%`, reset countdown, **Credits** balance, reset credits & exclusive model availability via `chatgpt.com/backend-api/wham/usage` (reusing `~/.codex/auth.json` read-only, with offline tail fallback), plus sub-millisecond SQLite token stats from `~/.codex/state_*.sqlite` | 🟢 **GPT · Codex 订阅余额（Windows）**——只读复用 `~/.codex/auth.json` 实时查询 `chatgpt.com/backend-api/wham/usage`，展示剩余配额百分比、重置倒计时、**Credits 余额**与重置额度（离线自动回退最新会话末尾缓存），并只读读取 `~/.codex/state_*.sqlite` 统计今日 / 7 天 / 累计 Token 与 Top 模型 |
| 🎨 **macOS Menu bar resident (GG emblem)** — abstract dual-**G** color icon + customizable status text (`C 0%/0% · A 11%/3%`, Cursor only, Antigravity only, or icon only), no Dock icon (`LSUIElement`) | 🎨 **macOS 菜单栏常驻（双 G 徽标）**——抽象派双 **G** 彩色图标 + 可切换菜单栏显示（`双端 / 仅 Cursor / 仅 Antigravity / 仅图标`），无 Dock 图标 |
| ⚖️ **Cursor · Grok dual pools** — `Cursor Models` (`autoPercentUsed`, `tier == 2`) & `Other Models` (`apiPercentUsed`, `tier == 1`), exact dollar spend from `GetAggregatedUsageEvents`, Top models & billing cycle | ⚖️ **Cursor · Grok 双池监控**——`Cursor Models`（第一方 Grok/Composer 池）与 `Other Models`（第三方池）百分比与精确美元花费、Top 模型及周期倒计时 |
| 🌌 **Antigravity 2.0 subscription quota** — live **5-hour** & **Weekly** limits + reset countdowns for `Gemini Models`, `Claude & GPT`, and versioned groups, plus **AI Credits** via official zero-token `agy -p /usage --output-format json` & `/credits` | 🌌 **Antigravity 2.0 订阅配额**——通过官方零 token 消耗的 `agy -p /usage --output-format json` 与 `/credits` 实时读取 `Gemini Models` / `Claude & GPT` 等分组的 **5h 窗口 / 每周配额**、重置倒计时与 **AI Credits** |
| 🧮 **Antigravity 2.0 Desktop token consumption** — read-only SQLite + minimal protobuf parser for `~/.gemini/antigravity/conversations/*.db` (and optional CLI sessions) with incremental `.db`/`.db-wal` caching: **Today / 7-day / All-time** tokens, **Input / Output / Thinking / Cache Read**, hourly sparkline & **Top models** | 🧮 **Antigravity 2.0 桌面端 Token 消耗**——只读解析 `~/.gemini/antigravity/conversations/*.db`（可选含 CLI 会话）并支持 `.db`/`.db-wal` 增量缓存，实时展示**今日 / 近 7 天 / 累计** Token、**新输入 / 输出 / 思考 / 缓存读**明细、小时脉冲图与 Top 模型 |
| ⚡ **High performance & smooth motion** — cache-first concurrent silent refresh; Windows event-driven animation engine sleeps at **0% idle CPU/GPU** once springs settle, with Full Dynamic / Balanced / Eco performance profiles | ⚡ **性能与动效兼顾**——缓存优先双端并发静默刷新；Windows 按需帧调度弹簧引擎静止 **0% CPU/GPU**，并支持极致动效 / 轻量流畅 / 极简节能三档切换 |

---

## Quick Start · 快速开始

### macOS

Requirements · 环境要求：
- macOS 12+（**macOS 26+ 启用液态玻璃面板**）
- Xcode Command Line Tools (`swiftc`, Xcode 26+ SDK for Liquid Glass)
- Cursor signed in locally (or manual accessToken in ⚙️ settings) and/or Antigravity 2.0 Desktop + `agy` CLI (`>= 1.1.11`) signed in

```bash
git clone https://github.com/litianyi-007/cusor-usage.git
cd cusor-usage

make selfcheck   # headless check: Cursor API + Antigravity /usage & /credits + Desktop SQLite + isolated storage
./run.sh         # build + package + launch GGUsage.app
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

To quit on macOS: click the power button at the bottom right of the panel, or `pkill GGUsage`.

### Windows

Requirements · 环境要求：
- Windows 10 2004+ / **Windows 11（推荐，原生启用液态亚克力与云母玻璃）**
- Building from source: Visual Studio 2022 (C++ Desktop workload) + Windows 10/11 SDK + CMake + Ninja
- Cursor signed in locally (`%APPDATA%\Cursor\User\globalStorage\state.vscdb`, or manual token in Settings), Antigravity 2.0 Desktop + `agy.exe`, and/or OpenAI Codex Desktop/CLI (`~/.codex/auth.json`) signed in

```powershell
git clone https://github.com/litianyi-007/cusor-usage.git
cd cusor-usage

# Build + headless self-check + render high-DPI Windows screenshots
.\Windows\build.ps1 -Config Release -SelfCheck -Screenshots

# One-shot: build + launch GGUsage.exe (system tray + floating HUD)
.\Windows\run.ps1
```

| Command / Flag · 命令与参数 | What it does · 作用 |
|---|---|
| `.\Windows\build.ps1 -Config Release` | Compile standalone native `Windows\build\GGUsage.exe` (~687 KB) |
| `.\Windows\build.ps1 -SelfCheck` | Run headless verification (Cursor API + Antigravity CLI/SQLite + GPT/Codex + CredMan/DPAPI) |
| `.\Windows\build.ps1 -Screenshots` | Render 2x high-DPI Windows showcase PNGs to `docs\screenshots\win-*.png` |
| `.\Windows\run.ps1` | Build & launch system tray + floating HUD (`-Expanded` / `-Settings` optional) |
| `GGUsage.exe --ico <path>` | Generate multi-resolution Windows `.ico` (16–256px) |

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
| **Subscription Quotas & Credits**（5h / 周配额、重置倒计时、AI Credits） | Official CLI print mode: `agy -p /usage --output-format json` & `/credits` | Zero tokens consumed (`num_turns: 0`, `total_tokens: 0`); runs in an isolated temp dir with `AGY_CLI_DISABLE_AUTO_UPDATE=true` (macOS browser guard / Windows `CREATE_NO_WINDOW` + Job Object timeout) |
| **Desktop Token Consumption**（今日 / 近 7 天 / 累计 Token、输入 / 输出 / 思考 / 缓存读、Top 模型） | Read-only SQLite: `~/.gemini/antigravity/conversations/*.db` (+ optional `~/.gemini/antigravity-cli/conversations/*.db`) | Zero-dependency minimal protobuf wire decoder (`steps.metadata` + `gen_metadata.data`, deduplicated by `response_id`/`message_id`); `SQLITE_OPEN_READONLY` with `immutable=1` fallback |

### 3. GPT · Codex (Windows)

| Data · 数据 | Source · 来源 | Notes · 说明 |
|---|---|---|
| **Subscription Balance & Credits**（剩余配额 %、重置倒计时、Credits、重置额度） | `GET https://chatgpt.com/backend-api/wham/usage` using local `~/.codex/auth.json` OAuth token (`ChatGPT-Account-Id`) | Strictly read-only; if offline or token expired, falls back in <1ms to reading only the tail 256 KB of the latest `~/.codex/sessions/**/*.jsonl` for cached `rate_limits` |
| **Local Codex Token Stats**（今日 / 近 7 天 / 累计 Token、Top 模型） | Read-only SQLite: latest `~/.codex/state_*.sqlite` (`threads` table) | Instant metadata query with `(size, mtime)` + `-wal` incremental cache — never scans multi-GB `.jsonl` transcripts |

Full protocol & schema notes → [RESEARCH.md](RESEARCH.md) · 完整调研见 [RESEARCH.md](RESEARCH.md)
Architecture & UI design → [DESIGN.md](DESIGN.md) · 架构设计见 [DESIGN.md](DESIGN.md)

---

## Security & Privacy · 安全与隐私

| Item · 项 | Details · 说明 |
|---|---|
| **Cursor Token (macOS)** | Auto-reads `~/Library/Application Support/Cursor/User/globalStorage/state.vscdb` (`SQLITE_OPEN_READONLY`); manual token saved to macOS Keychain (`com.ggusage.menubar`) with fallback to `~/Library/Application Support/GGUsage/config.json` (`chmod 600`). |
| **Cursor Token (Windows)** | Auto-reads `%APPDATA%\Cursor\User\globalStorage\state.vscdb` (`SQLITE_OPEN_READONLY` via built-in `winsqlite3.dll`); manual token encrypted in **Windows Credential Manager** (`GGUsage/cursorAccessToken`) with **DPAPI (`CryptProtectData`)** fallback in `%LOCALAPPDATA%\GGUsage\config.json`. |
| **Antigravity 2.0** | Invokes only the local official `agy` binary with `AGY_CLI_DISABLE_AUTO_UPDATE=true`; reads local conversation `.db` files strictly read-only without creating WAL/SHM sidecars. |
| **GPT · Codex (Windows)** | Strictly read-only access to `~/.codex/auth.json` (or custom path in Settings) and `~/.codex/state_*.sqlite`; OAuth tokens are held in memory only for `/wham/usage` requests and are never logged, copied, or modified. |
| **No Telemetry / No Leaks** | Zero telemetry; tokens are never logged or committed to the repo; runtime logs live in `~/Library/Application Support/GGUsage/app.log` (macOS) / `%LOCALAPPDATA%\GGUsage\app.log` (Windows). |

---

## Project Structure · 项目结构

```text
├── VERSION                                  single source of truth version shared by macOS & Windows
├── Makefile / run.sh                        macOS build, package (.zip/.dmg), selfcheck & screenshots
├── Sources/                                 macOS native Swift (AppKit + SwiftUI + Liquid Glass)
│   ├── App/                                 main.swift, AppDelegate.swift, Info.plist.template
│   ├── Core/                                Diagnostics, Formatting, KeychainStore, UsageModels
│   ├── Providers/{Cursor,Antigravity}/      Connect RPC v1, agy CLI JSON, SQLite + Protobuf parser
│   ├── State/                               PanelModel.swift
│   ├── UI/                                  BrandIcon, MeterViews, Cursor/Antigravity/Settings/UsagePanel
│   └── Tools/                               SelfCheck.swift, Screenshot.swift
└── Windows/                                 Windows native C++20 (Win32 + D3D11 + D2D1 + DirectComposition)
    ├── CMakeLists.txt                       CMake build configuration (injects ../VERSION)
    ├── build.ps1 / run.ps1                  MSVC build, --selfcheck, --screenshot & launcher scripts
    ├── res/                                 Per-Monitor V2 DPI manifest, VersionInfo RC & multi-res GGUsage.ico
    └── src/
        ├── App/main.cpp                     wWinMain, desktop-scoped single-instance, --selfcheck/--screenshot/--ico
        ├── Core/                            Json, Formatting, Diagnostics, ConfigStore (CredMan + DPAPI + Startup)
        ├── Providers/{Cursor,Antigravity,Codex}/ WinHTTP Connect RPC, Job-Object agy CLI, winsqlite3 + Protobuf, ChatGPT /wham/usage & Codex state SQLite
        ├── State/AppState.*                 thread-safe multi-provider state machine & live token delta detector
        ├── UI/                              DwmGlass, Animation, BrandIcon, Theme, TrayIcon, FloatingHudWindow, SettingsWindow
        └── Tools/                           SelfCheck.*, Screenshot.*
```

## License · 许可

MIT — see [LICENSE](LICENSE).
