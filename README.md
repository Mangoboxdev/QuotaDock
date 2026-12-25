<h1 align="center">QuotaDock</h1>

<p align="center">把 10 个 AI 平台的剩余额度、重置时间和 DeepSeek 预算放在 Windows 桌面上。</p>

<p align="center">
  <a href="https://github.com/Mangoboxdev/QuotaDock/releases/latest"><img alt="最新版本" src="https://img.shields.io/github/v/release/Mangoboxdev/QuotaDock?label=Windows%20x64" /></a>
  <a href="https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml"><img alt="Windows 构建" src="https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml/badge.svg?branch=main" /></a>
  <a href="LICENSE"><img alt="MIT 许可证" src="https://img.shields.io/badge/License-MIT-green.svg" /></a>
</p>

<p align="center">
  <a href="https://github.com/Mangoboxdev/QuotaDock/releases/latest/download/QuotaDock-Portable-win64.zip"><strong>下载 Windows 便携包</strong></a>
  &nbsp; · &nbsp; <a href="https://github.com/Mangoboxdev/QuotaDock/releases/latest/download/QuotaDock.exe">单文件 EXE</a>
  &nbsp; · &nbsp; <a href="https://github.com/Mangoboxdev/QuotaDock/releases/tag/v1.2.2">v1.2.2 更新说明</a>
</p>

<p align="center">
  <img src="docs/preview-antigravity-dark.png" alt="横排圆环浮窗与 Antigravity 详情，按 Gemini 和 Claude / GPT 分组" width="365" />
  &nbsp;&nbsp;
  <img src="docs/preview-overview.png" alt="Codex、Antigravity、GitHub Copilot 和 DeepSeek 的额度总览" width="317" />
</p>
<p align="center"><sub>v1.2.2 · 圆环浮窗默认 100%，弹出卡片默认 75%。所有截图都使用示例数据。</sub></p>

## 快速上手

1. 解压便携包，双击 `QuotaDock.exe`。无需安装。升级时先从托盘退出旧版，再替换程序，保留原来的 `QuotaDock.ini`。
2. 右键浮窗或托盘图标，打开「显示订阅项」，勾选需要查看的平台。程序会尝试复用本机已有的登录。首次使用时，请先登录对应平台。
3. 悬停圆环看单个平台的详情，悬停三个点看总览。点击卡片右上角的刷新按钮，详情只查当前平台，总览查询所有勾选的平台。

右键打开「浮窗布局与尺寸」即可**分别调整大小**。选择「圆环浮窗」调整圆环和贴边细条，选择「弹出卡片」调整总览和详情。两项都可选择 75%、85%、100% 或 120%。

<details>
<summary>查看更多截图 · 深浅主题、横竖布局、英文界面和十平台总览</summary>

<p align="center">
  <img src="docs/preview-dock-light.png" alt="浅色横排浮窗" width="282" />
</p>
<p align="center">
  <img src="docs/preview-antigravity.png" alt="浅色 Antigravity 详情" width="357" />
  &nbsp;&nbsp;
  <img src="docs/preview-overview-en.png" alt="英文额度总览" width="246" />
</p>
<p align="center">
  <img src="docs/preview-codex.png" alt="Codex 的 5 小时和每周剩余额度" width="340" />
  &nbsp;&nbsp;
  <img src="docs/preview-deepseek.png" alt="DeepSeek 余额和日预算" width="340" />
</p>
<p align="center">
  <img src="docs/preview-dock.png" alt="深色竖排浮窗" width="72" />
  &nbsp;
  <img src="docs/preview-all.png" alt="十个平台的双列总览" width="620" />
</p>
</details>

## 智能刷新与启动

各平台独立查询，先收到的结果先显示。后台刷新时会保留当前读数。新安装和沿用旧版默认 2 分钟间隔的用户会自动启用智能刷新，也可在右键菜单「自动刷新频率」中选择固定 1、2 或 5 分钟。

| 使用场景 | 智能刷新如何工作 |
| --- | --- |
| 持续使用 Codex | 监听 Windows 会话目录变动通知，合并连续写入，距上次查询完成至少 10 秒再查。不会打开会话文件。 |
| Antigravity 本地服务可用 | 约每 10 秒查询一次。优先读取本地额度汇总，缺少的周期可用同一账号的数据补齐。 |
| 打开详情或总览 | 按需更新可见平台，持续查看时多数平台约每 15 秒查询一次。 |
| 空闲或唤醒 | 多数平台空闲时约每分钟查询，Claude 和 Grok 约每 2 分钟查询。电脑从睡眠恢复时会触发检查。 |
| 网络异常或平台限流 | 仅受影响的平台延后重试。重复请求会合并，手动刷新也遵守限流等待时间。 |

这些间隔决定程序何时发起查询。额度变化何时显示还取决于平台记账速度和网络耗时。

### 没开 Codex 或 Antigravity，也能看额度吗？

本机登录仍有效时，QuotaDock 可以直接查询云端。若已有同一账号的有效缓存，启动时会先显示上次读数，再在后台更新。**灰色额度条旁会标明缓存时间**。不同周期分别到期，到达重置时间后旧读数自动失效。

<p align="center">
  <img src="docs/preview-cache.png" alt="Codex 已刷新，Antigravity 显示两小时前的灰色缓存，缺失周期显示暂无数据" width="352" />
</p>

- 本地服务不可用且登录过期时，若检测到相应的 Antigravity CLI 登录，可在后台尝试运行 `agy usage --json`。无需专门安装 CLI。
- 第一次使用、登录失效且没有缓存时，先登录对应客户端再刷新。想查看未连接的平台，可在「显示订阅项」中取消「自动隐藏不可用项」。

## 读懂仪表

- **上下两段圆弧**分别表示短周期和长周期剩余额度。Cursor 对应 Auto 池和 API 池。单周期和余额使用一段圆弧。
- **白点**表示按当前周期匀速使用时建议剩余的额度。彩条超过白点，说明还有余量。订阅剩余至少 30% 时显示绿色，10% 至 29% 显示橙色，低于 10% 显示红色。
- **DeepSeek** 圆环下方显示整数余额。详情精确到分，同时显示剩余预算和设定金额。右键「DeepSeek 预算」可设置人民币或美元的日预算、周预算，也可关闭提示。

<details>
<summary>DeepSeek 预算怎么算</summary>

默认启用人民币日预算 ¥2.50，周预算预设 ¥50.50。按本地时间每日零点或周一零点进入新周期。白点表示到此刻建议剩余的余额，绿色表示在建议进度内，橙色表示消耗较快，红色表示已超预算。

Harness 提供累计费用时，按费用增量统计消耗。只有余额时按余额变化估算。`≈` 表示估算或本周期记录不完整。更换登录凭证后重新建立基线。

</details>

## 浮窗和托盘

| 操作 | 效果 |
| --- | --- |
| 单击浮窗或托盘图标 | 打开或收起总览。显示 5 个及以上平台时优先排成两列，窄屏会自动调整。 |
| 拖动浮窗到屏幕边缘 | 吸附到任意一边并记住位置。支持多显示器与独立 DPI 缩放。 |
| 开启贴边自动收起 | 鼠标移开后收成带状态点的[贴边细条](docs/preview_collapsed_edge.png)，靠近后展开。详情卡片默认在移开 0.5 秒后隐藏，两处时间可分别设置。 |
| 右键浮窗或托盘图标 | 切换横竖排、深浅主题、简体中文或 English，也可设置置顶、锁定位置、开机自启和建议用量白点。 |

## 支持的平台

只需为想查看的平台准备登录或 API 密钥。下表列出程序会查找的本地来源和读取的指标。

| 平台 | 自动识别来源 | 数据接口与指标 |
| --- | --- | --- |
| **Codex** | `%CODEX_HOME%\auth.json` 或 `%USERPROFILE%\.codex\auth.json` | `chatgpt.com/backend-api/wham/usage`（5 小时 + 每周） |
| **Antigravity** | Windows 凭据管理器 `gemini:antigravity` / `~/.gemini/...` 或已登录的本地客户端 | 云端或本地客户端的完整额度汇总（Gemini 和 Claude/GPT 5 小时及每周） |
| **Claude** | `CLAUDE_CODE_OAUTH_TOKEN` → Windows 凭据管理器 `Claude Code-credentials` → `~/.claude/.credentials.json` | `api.anthropic.com/api/oauth/usage`（5 小时 + 每周 + Sonnet/Opus） |
| **GitHub Copilot** | `COPILOT_GITHUB_TOKEN` → Windows 凭据管理器（`copilot-cli` / `gh:github.com`）→ `github-copilot/{apps,hosts}.json` → `GH_TOKEN` / `GITHUB_TOKEN` | `api.github.com/copilot_internal/user`（月度高级请求剩余比例、次数与重置日） |
| **DeepSeek** | `~/.dsh/.credentials.yaml`（DeepSeek Harness 平台登录态）→ `DEEPSEEK_API_KEY` | `platform.deepseek.com/api/v0/users/get_user_summary` & `api.deepseek.com/user/balance`（CNY/USD 充值与赠送余额） |
| **Grok (Grok Build)** | `%GROK_HOME%\bin\grok.exe` 或 `~/.grok/bin/grok.exe`（复用 `grok login` 登录态） | 无窗口 ACP 管道 `_x.ai/billing`（周期信用池百分比与重置时间） |
| **Cursor** | `%APPDATA%\Cursor\auth.json` → `%APPDATA%\Cursor\User\globalStorage\state.vscdb`（只读 `winsqlite3.dll`） | `api2.cursor.sh` `GetCurrentPeriodUsage`（Auto 池 / API 池 / 总用量与计费周期） |
| **OpenCode Go** | `~/.local/share/opencode/opencode.db` → `auth.json` → `OPENCODE_API_KEY` | `opencode.ai/zen/go/v1/usage`（5 小时 + 每周 + 每月） |
| **Kimi Code** | `~/.kimi/config.toml` + `~/.kimi/credentials/<name>.json` → `KIMI_CODE_API_KEY` | `api.kimi.com/coding/v1/usages`（5 小时 + 每周 + 每月） |
| **MiniMax Code** *(默认隐藏，菜单勾选启用)* | `MINIMAX_API_KEY`（可选 `MINIMAX_API_HOST`）→ `~/.minimax/{config,credentials}.json` | `minimaxi.com` / `minimax.io` `coding_plan/remains`（5 小时 + 每周） |

程序会尝试读取 Windows 系统代理和 `HTTPS_PROXY` / `HTTP_PROXY`。本机回环请求直连。

## 本地数据与迁移

- 配置、窗口位置和 DeepSeek 预算记录保存在 `QuotaDock.ini`。程序目录不可写时会改用 `%APPDATA%\QuotaDock`。右键「打开便携配置目录」可定位实际文件。
- Codex 和 Antigravity 的额度快照使用 Windows DPAPI 加密，读取时校验账号。缓存中不保存登录令牌。退出程序后可删除 `QuotaDock-Codex.cache` 和 `QuotaDock-Antigravity.cache`。
- 分享便携包时只需提供 EXE 和[使用说明](docs/使用说明.txt)。请勿分发个人 INI 或缓存。已开启自启的用户移动程序目录后，手动运行一次可修复登记路径。

## 从源码构建

使用 Windows 和 MinGW-w64，需提供 `gcc`、`windres` 和 `mingw32-make`。程序使用 C11、Win32、GDI+ 和 WinHTTP，读取 Cursor 数据时调用系统的 `winsqlite3.dll`。

```powershell
mingw32-make -j4
mingw32-make test
mingw32-make preview
```

可执行文件位于 `build/QuotaDock.exe`。`preview` 使用内置示例数据在 `build/preview/` 下离线生成界面截图。

## 许可证

[MIT](LICENSE)
