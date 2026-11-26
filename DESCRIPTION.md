# GGUsage — Product Description · 产品说明

> 双语产品描述：可用于发布页与项目简介。Bilingual listing copy.
> GGUsage is an unofficial tool and is not affiliated with, endorsed by, or connected to Cursor or Google.
> 本工具为个人开源工具，与 Cursor 或 Google 无任何隶属或背书关系。

---

## English

**Name:** GGUsage (*Grok & Antigravity Usage*)
**Tagline:** Grok (Cursor) & Antigravity 2.0 usage, one click away in the macOS menu bar.

**Short description (one-liner):**
A lightweight, native macOS Liquid Glass menu bar monitor for both **Cursor (Grok)** and **Antigravity 2.0 (Gemini)** — live subscription quotas, dollar spend, reset countdowns, and local Desktop token consumption at a glance.

**What it does:**
GGUsage lives quietly in your macOS menu bar with a vibrant dual-**G** icon (`C 0%/0% · A 11%/3%`). Click it to open a compact Liquid Glass panel with **Overview**, **Cursor**, and **Antigravity** tabs:

- **Cursor · Grok**: Real-time **Cursor Models** (first-party Grok / Composer pool) and **Other Models** (third-party pool) percentages & exact dollar spend, Top models by spend, billing cycle countdown, and on-demand limits.
- **Antigravity 2.0 · Gemini**: Real-time **5-hour window** and **Weekly** subscription quotas + reset countdowns across **Gemini Models**, **Claude & GPT**, and dynamic groups, **AI Credits** balance (via official zero-token `agy -p /usage` & `/credits`), plus **Desktop local token consumption** (Today / 7-day / All-time, Input / Output / Thinking / Cache Read, and Top models parsed read-only from `~/.gemini/antigravity/conversations/*.db`).
- **Privacy & zero dependencies**: Pure Swift (AppKit + SwiftUI + Security + SQLite3), Keychain-backed credentials (`com.ggusage.menubar`, seamless read fallback from legacy `CursorUsage`), strictly read-only SQLite access, no telemetry.

---

## 中文

**名称：** GGUsage（寓意：**G**rok & Anti**g**ravity 消耗）
**标语：** 菜单栏一键掌握 Grok (Cursor) 与 Antigravity 2.0 双端订阅消耗。

**一句话简介：**
零依赖原生 macOS 液态玻璃菜单栏监控工具，同屏展示 **Cursor (Grok)** 双池额度与 **Antigravity 2.0 (Gemini)** 桌面端订阅配额、重置倒计时与真实 Token 消耗明细。

**功能亮点：**
GGUsage 以抽象派双 **G** 图标常驻菜单栏，实时显示双端百分比（如 `C 0%/0% · A 11%/3%`，支持在设置中切换为双端 / 仅 Cursor / 仅 Antigravity / 仅图标）。点击展开液态玻璃面板，内置**总览 / Cursor / Antigravity** 三页签：

- **Cursor · Grok**：实时展示 **Cursor Models**（第一方 Grok / Composer 池）与 **Other Models**（第三方池）百分比与精确美元花费、Top 模型、计费周期倒计时与按量付费预算。
- **Antigravity 2.0 · Gemini**：通过官方零 Token 消耗的 `agy -p /usage --output-format json` 与 `/credits` 实时读取 **Gemini Models**、**Claude & GPT** 等池的 **5 小时窗口 / 每周配额**、重置倒计时与 **AI Credits**；同时只读解析 `~/.gemini/antigravity/conversations/*.db`，毫秒级展示桌面端**今日 / 近 7 天 / 累计** Token 消耗（含新输入、输出、思考、缓存读与 Top 模型）。
- **零依赖与隐私安全**：纯 Swift 实现，macOS 26+ 原生 `glassEffect` 液态玻璃（低版本自动回退），钥匙串加密保存（兼容旧版 `CursorUsage` 配置），所有本地数据库严格只读、无任何遥测。
