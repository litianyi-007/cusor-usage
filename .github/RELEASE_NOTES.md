# GGUsage v1.0.0

## What's new · 更新内容

- 🏷️ **项目更名与架构重组**：从 `CursorUsage` 正式更名为 **GGUsage**（寓意 **Grok & Antigravity** 消耗），源码按 `App / Core / Providers / State / UI / Tools` 模块化重组，并设计全新抽象派双 **G** 彩色图标与 `.icns`
- 🌌 **新增 Antigravity 2.0 桌面端订阅配额与 Token 消耗监控**：
  - 通过官方零 Token 消耗的 `agy -p /usage --output-format json` 与 `/credits` 实时读取 **Gemini Models** / **Claude & GPT** 等分组的 **5h 窗口 / 每周配额**、重置倒计时与 **AI Credits**
  - 新增纯 Swift 只读 SQLite + Protobuf 解析器，毫秒级统计 `~/.gemini/antigravity/conversations/*.db`（可选含 CLI 会话）的**今日 / 近 7 天 / 累计** Token 消耗（新输入 / 输出 / 思考 / 缓存读与 Top 模型）
- 🗂️ **三页签液态玻璃面板 + 可自定义菜单栏显示**：支持**总览 / Cursor / Antigravity** 一键切换，菜单栏支持**双端 (`C 0%/0% · A 11%/3%`) / 仅 Cursor / 仅 Antigravity / 仅图标**四种模式
- 🔄 **无感迁移兼容**：新钥匙串与配置目录迁移至 `com.ggusage.menubar` / `~/Library/Application Support/GGUsage/`，若已配置旧版 `CursorUsage` 手动 token 会自动兼容回退读取
- 🧪 **双端自测与零警告编译**：`make selfcheck` 同时校验 Cursor API、Antigravity 2.0 配额/本地 Token 与隔离存储（不覆盖用户真实配置），Swift 6 严格并发零警告

## Install · 安装

- Download `GGUsage-1.0.0-macOS.zip` (or `.dmg`), unzip, and move `GGUsage.app` to `/Applications`.
- 下载 zip/dmg，解压后把 `GGUsage.app` 拖入「应用程序」。

> ⚠️ The app is **ad-hoc signed** (local build, not notarized). On first launch, right-click the app → **Open**, or run:
> `xattr -dr com.apple.quarantine /Applications/GGUsage.app`
> 应用为 ad-hoc 签名（未公证）。首次打开如被 Gatekeeper 拦截：右键应用 →「打开」，或终端执行上述 `xattr` 命令。

## Notes · 说明

- Unofficial tool, not affiliated with Cursor or Google. 非官方工具，不隶属于 Cursor 或 Google。
- Liquid Glass panel requires macOS 26+; earlier macOS versions (12–25) fall back to a classic card automatically.
- All credentials stay in macOS Keychain or outside-repo `0600` config files; local SQLite databases are opened strictly read-only.
