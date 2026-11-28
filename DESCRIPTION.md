# GGUsage — Product Description · 产品说明

> 双语产品描述：可用于 GitHub 仓库简介、发布页与项目介绍。Bilingual listing copy.
> GGUsage is an unofficial tool and is not affiliated with, endorsed by, or connected to Cursor or Google.
> 本工具为个人开源工具，与 Cursor 或 Google 无任何隶属或背书关系。

---

## English

**Name:** GGUsage (*Grok & Antigravity Usage*)
**Tagline:** Native macOS & Windows Liquid Glass monitor for Grok (Cursor) & Antigravity 2.0 subscription quotas and real-time token consumption.

**GitHub Short Description (one-liner):**
Native macOS menu bar & Windows floating Liquid Glass HUD monitor for Cursor (Grok) and Antigravity 2.0 — live subscription quotas, dollar spend, reset countdowns, and real-time local token consumption.

**What it does:**
GGUsage tracks both of your AI coding subscriptions side by side with zero third-party dependencies — in the **macOS menu bar** (pure Swift + macOS 26 Liquid Glass) and on **Windows** (pure C++20 + Direct3D 11 + Direct2D 1.1 + DirectComposition + Windows 11 Acrylic system tray & floating HUD):

- **Cursor · Grok**: Real-time **Cursor Models** (first-party Grok / Composer pool) and **Other Models** (third-party pool) percentages & exact dollar spend, Top models by spend, billing cycle countdown, and on-demand limits.
- **Antigravity 2.0 · Gemini**: Real-time **5-hour window** and **Weekly** subscription quotas + reset countdowns across **Gemini Models**, **Claude & GPT**, and dynamic groups, **AI Credits** balance (via official zero-token `agy -p /usage` & `/credits`), plus **Desktop local token consumption** (Today / 7-day / All-time, Input / Output / Thinking / Cache Read, live hourly sparkline & Top models parsed read-only from `~/.gemini/antigravity/conversations/*.db`).
- **Windows Floating HUD & Tray**: Morphing translucent capsule pill ⇄ expanded 3-tab Liquid Glass panel, Windows 11 Acrylic / Mica Alt / Pure Frost Glass materials, spring physics & rolling counters with **0% settled idle CPU**, mouse-tracking glass specular highlights, magnetic edge snapping, click-through lock, dark Win11 tray menu, and dedicated Acrylic Settings window.
- **Privacy & zero dependencies**: Pure Swift on macOS (Keychain storage) & pure C++20 on Windows (~583 KB standalone `.exe`, Windows Credential Manager + DPAPI storage); strictly read-only SQLite access, no telemetry.

---

## 中文

**名称：** GGUsage（寓意：**G**rok & Anti**g**ravity 消耗）
**标语：** macOS & Windows 双端原生液态玻璃监控器，一键掌握 Grok (Cursor) 与 Antigravity 2.0 订阅配额与实时 Token 消耗。

**一句话简介（可用于 GitHub Description）：**
零依赖原生 macOS 菜单栏 & Windows 液态玻璃悬浮窗/系统托盘监控工具，同屏实时展示 Cursor (Grok) 双池额度与 Antigravity 2.0 (Gemini) 订阅配额、重置倒计时与本地 Token 消耗。

**功能亮点：**
GGUsage 同时提供 **macOS 菜单栏原生版**（纯 Swift + macOS 26 液态玻璃）与 **Windows 桌面悬浮窗 + 系统托盘原生版**（纯 C++20 + Direct3D 11 + Direct2D 1.1 + DirectComposition + Windows 11 亚克力，单文件 ~583 KB）：

- **Cursor · Grok**：实时展示 **Cursor Models**（第一方 Grok / Composer 池）与 **Other Models**（第三方池）百分比与精确美元花费、Top 模型、计费周期倒计时与按量付费预算。
- **Antigravity 2.0 · Gemini**：通过官方零 Token 消耗的 `agy -p /usage --output-format json` 与 `/credits` 实时读取 **Gemini Models**、**Claude & GPT** 等池的 **5 小时窗口 / 每周配额**、重置倒计时与 **AI Credits**；同时只读解析 `~/.gemini/antigravity/conversations/*.db`（支持增量缓存），实时展示桌面端**今日 / 近 7 天 / 累计** Token 消耗（含新输入、输出、思考、缓存读、小时脉冲图与 Top 模型）。
- **Windows 原生悬浮体验**：悬浮胶囊 ⇄ 三页签液态玻璃详单平滑切换，支持**液态亚克力 / 云母玻璃 / 纯透磨砂**三种材质、阻尼弹簧与数字滚动动画、鼠标跟随玻璃高光、实时 `+delta` 增量脉冲、屏幕边缘磁吸、鼠标穿透锁定、Windows 11 深色系统托盘菜单与独立亚克力设置页；弹簧收敛后 **0% CPU 闲置功耗**。
- **零依赖与隐私安全**：macOS 钥匙串 / Windows 凭据管理器 + DPAPI 加密保存手动凭据，所有本地数据库均严格只读打开、无任何遥测。
