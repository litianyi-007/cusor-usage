# 调研结论：Cursor (Grok) 与 Antigravity 2.0 用量数据来源

> 更新时间：2026-11（均在本机实测验证）。

---

## 第一部分：Cursor · Grok 用量接口与 Token

### 1. 接口协议：Connect RPC v1（JSON over HTTP）

| 项 | 值 |
|---|---|
| 协议 | **Connect RPC v1，JSON 传输** |
| 主端点 | `POST https://api2.cursor.sh/aiserver.v1.DashboardService/GetCurrentPeriodUsage` |
| 辅助端点 | `POST .../GetPlanInfo`、`POST .../GetAggregatedUsageEvents` |
| 鉴权 | `Authorization: Bearer <accessToken>` |
| 必需头 | `Content-Type: application/json`、`Connect-Protocol-Version: 1` |

### 2. 双用量池语义（官方口径）

依据 Cursor 官方文档（`usage-limits` / `pricing`），订阅套餐只有两个月用量池：

| 用量池 | 百分比字段 | 美元花费来源 |
|---|---|---|
| **Cursor Models**（第一方：Grok / Composer） | `planUsage.autoPercentUsed` | `GetAggregatedUsageEvents` 中 `tier == 2` 模型 `totalCents` 求和 |
| **Other Models**（第三方：Claude / GPT 等） | `planUsage.apiPercentUsed` | `GetAggregatedUsageEvents` 中 `tier == 1` 模型 `totalCents` 求和 |

归属优先级：服务端 `tier` 字段（权威） → `autoBucketModels` 清单 → 名称前缀（`cursor-`/`composer`/`vega`/`grok`）。

### 3. Token 来源与存储

- **自动读取（默认）**：`~/Library/Application Support/Cursor/User/globalStorage/state.vscdb`（SQLite `ItemTable`：`cursorAuth/accessToken`、`cachedEmail`、`stripeMembershipType`），严格 `SQLITE_OPEN_READONLY` 只读。
- **手动配置**：保存在 macOS 钥匙串 `com.ggusage.menubar`（兜底 `~/Library/Application Support/GGUsage/config.json`，`chmod 600`），并兼容只读回退旧版 `com.cursorusage.menubar`。

---

## 第二部分：Antigravity 2.0 桌面端订阅配额与 Token 消耗

Antigravity 2.0 的配额与本地消耗采用**双源互补**架构：

### 1. 官方订阅配额与 AI Credits：`agy` CLI 非交互 JSON 模式

Google 在 Antigravity CLI `v1.1.11+` 中正式提供了非交互用量报告命令（本机实测 `agy v1.5.18`）：

```bash
AGY_CLI_DISABLE_AUTO_UPDATE=true agy -p /usage --output-format json --print-timeout 30s
AGY_CLI_DISABLE_AUTO_UPDATE=true agy -p /credits --output-format json --print-timeout 25s
```

- **零 Token 消耗**：实测返回 `"num_turns": 0`, `"duration_seconds": 0`, `"usage": {"total_tokens": 0}`，不发送任何模型提示词，不消耗订阅配额。
- **与 Antigravity 2.0 桌面端同源**：桌面端与 `agy` CLI 共享同一 Google 账号的订阅配额池，桌面端对话消耗会实时反映到 `/usage` 的 `remaining_fraction` 与 `reset_time` 中。
- **返回结构（本机实测）**：

```jsonc
{
  "status": "SUCCESS",
  "num_turns": 0,
  "command": {
    "name": "usage",
    "data": {
      "groups": [
        {
          "name": "Gemini Models",
          "description": "Models within this group: Gemini 4 Neon, Gemini 4 Carbon, Gemini 4 Argon, Gemini 4 Hydrogen, ...",
          "buckets": [
            {
              "id": "gemini-weekly",
              "name": "Weekly Limit Remaining",
              "window": "weekly",
              "remaining_fraction": 0.973,
              "reset_time": "2026-12-03T12:05:23Z"
            },
            {
              "id": "gemini-5h",
              "name": "Five Hour Limit Remaining",
              "window": "5h",
              "remaining_fraction": 0.892,
              "reset_time": "2026-11-26T17:05:23Z"
            }
          ]
        },
        {
          "name": "Claude and GPT models",
          "buckets": [
            { "id": "3p-weekly", "window": "weekly", "remaining_fraction": 1, "reset_time": "1970-01-01T00:00:00Z" },
            { "id": "3p-5h",     "window": "5h",     "remaining_fraction": 1, "reset_time": "1970-01-01T00:00:00Z" }
          ]
        }
      ]
    }
  }
}
```

- **关键边界处理**：
  1. **防自动更新**：必须注入 `AGY_CLI_DISABLE_AUTO_UPDATE=true`（小写字符串 `true`）。
  2. **防后台弹浏览器**：在隔离临时目录内注入返回失败的 `open` 占位脚本到 `PATH` 最前并设 `BROWSER=/usr/bin/false`，避免未登录时后台轮询弹出 OAuth 浏览器窗口。
  3. **哨兵重置时间**：未消耗的池会返回 `1970-01-01T00:00:00Z`，过滤 `< 2000-01-01` 视为“满额 / 无活动重置窗口”。
  4. **Proto3 零值省略**：当某池完全耗尽（`remaining_fraction == 0`）时，proto3 JSON 可能省略该字段；结合 `response` TSV 文本中的 `0%` 或未来 `reset_time` 还原为 `100%` 已用。
  5. **Credits 端点**：`/credits` 返回 `{"command":{"name":"credits","data":{"remaining_credits":0,"upgrade_uri":"..."}}}`，作为辅助数据展示。

### 2. Antigravity 2.0 桌面端本地 Token 消耗：SQLite + Protobuf

官方 `/usage` 仅提供百分比配额（按综合工作量折算），不返回原始 Token 数；而 Antigravity 2.0 桌面端与 CLI 会将每轮生成的精确 Token 计数保存在本地会话数据库中：

- **桌面端目录**：`~/.gemini/antigravity/conversations/*.db`（支持 `GEMINI_CLI_HOME` 环境变量）
- **CLI 目录**：`~/.gemini/antigravity-cli/conversations/*.db`（可在设置中勾选是否并入统计）

#### 数据库表与 Protobuf 字段映射（参考 `ccusage` / `tokscale` 并在本机实测验证）

- `trajectory_metadata_blob.data`：`#2` → 会话创建时间 `Timestamp{#1: seconds, #2: nanos}`
- `steps.metadata`：
  - `#8` / `#1` → 步骤时间戳 `Timestamp`
  - `#9` → `ModelUsage`（`#28` 为重试数组，每项 `#2` 为 `ModelUsage`）
  - `#24` → `ModelInfo`（`#12` / `#8` 模型名，`#1` 模型枚举 ID）
- `gen_metadata.data`：
  - `#1` → `chatModel`：
    - `#21`（首选显示名，如 `"Gemini 4 Neon (XHigh)"`）、`#19`（机器 ID）、`#3`（模型枚举 ID）
    - `#4` → `ModelUsage`（`#17` 为重试数组，每项 `#2` 为 `ModelUsage`）
    - `#9.#4` → 可选生成时间戳
- `ModelUsage` 内部字段：
  - `#1`：模型枚举 ID（**非 Token 数**）
  - `#2`：新输入 Token（`input_tokens`）
  - `#3`：总输出 Token（`total_output_tokens`）
  - `#4`：缓存写入 Token（`cache_creation_tokens`）
  - `#5`：缓存读取 Token（`cache_read_tokens`）
  - `#9`：思考/推理 Token（`reasoning_tokens`）
  - `#10`：可见文本输出 Token（`visible_output_tokens`）
  - `#7` / `#11` / `#12`：`message_id` / `response_id` / `provider_assigned_message_id`（用于 `steps` 与 `gen_metadata` 合并去重，绝不重复计数）

#### macOS SQLite WAL 只读注意点

Antigravity 干净关闭对话后会删除 `-wal` / `-shm` sidecar，macOS 系统 SQLite 对无 sidecar 的 WAL 文件直接 `SQLITE_OPEN_READONLY` 可能报 `unable to open database file`。GGUsage 在确认不存在 `-wal` 文件的前提下，对这类文件回退使用 `file:<encoded>?immutable=1` 只读打开，既成功读取又绝不生成 sidecar 或修改原库。

---

## 第三部分：已知限制与优雅降级

1. **两端完全解耦**：仅使用 Cursor 或仅使用 Antigravity 2.0 的用户，未安装/未登录的一端会给出友好提示，不影响另一端正常工作与菜单栏显示。
2. **未安装 `agy` CLI 时**：本地 Antigravity 2.0 桌面端对话库 Token 消耗仍可正常扫描显示；安装并登录 `agy` 后即可补全实时 5h/周订阅配额。
3. **非官方接口稳定性**：Cursor Connect RPC 与本地 Protobuf 字段均可能随客户端更新演进，所有解码路径均做了防御性容错与降级处理。
