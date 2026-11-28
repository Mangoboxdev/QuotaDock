# QuotaDock

[![Build Windows Portable](https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml/badge.svg)](https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml)
[![Latest Release](https://img.shields.io/github/v/release/Mangoboxdev/QuotaDock)](https://github.com/Mangoboxdev/QuotaDock/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

面向 Windows 的纯 **C11** 轻量便携版 AI 订阅额度桌面浮窗，支持 **10 大主流 AI 编程订阅/余额平台**（Codex、反重力 Antigravity、Claude、GitHub Copilot、DeepSeek、Grok、Cursor、OpenCode Go、Kimi Code、MiniMax Code），内置并发拉取、1% 精度匀速建议剩余线白点、自动隐藏未登录项、四边磁吸、贴边自动收起与开机自启。

<p align="center">
  <img src="docs/preview_dock_dark.png" alt="Dark vertical dock" height="320" />
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="docs/preview_card_dark.png" alt="Two-column overview card" height="320" />
</p>
<p align="center">
  <img src="docs/preview_dock_light_h.png" alt="Light horizontal dock" height="68" />
</p>

## 核心特性

- **极简纯 C11、零第三方依赖**：单文件 `QuotaDock.exe` 仅约 **175 KB**，仅调用 Windows 原生 `Win32 / GDI+ / WinHTTP / Credential Manager` 及系统内置 `winsqlite3.dll`，无需 .NET、Node.js 或 Electron。
- **10 大平台多线程并发拉取**：全部平台并行刷新（通常 2–3 秒完成），互不阻塞；支持右键菜单逐项勾选并默认开启「**自动隐藏未登录项**」，浮窗只显示你已接入的订阅。
- **上下双圆弧 + 1% 精度建议用量白点**：
  - **上弧**：短周期窗口（如 5 小时滚动窗口 / Cursor Auto 池）
  - **下弧**：长周期窗口（如每周 / 月度高级请求 / Cursor API 池 / DeepSeek 余额健康度）
  - **颜色提示**：剩余 `≥ 30%` 绿色（`#31CF76`）、`10%–29%` 橙色（`#FF9412`）、`< 10%` 红色（`#FD2F3B`）；DeepSeek 余额模式在详情卡片直接显示人民币/美元总余额与充值/赠送明细。
  - **智能双列总览**：当总览卡片展示 5 个及以上平台时自动切换为双列网格，高分屏与 1080p 均不溢屏。
- **四边实时磁吸 & 贴边自动收起**：
  - 拖动靠近屏幕任意四边（含任务栏上沿）自动实时磁吸对齐可见胶囊边缘，支持多显示器（含副屏负坐标）与 Per-Monitor V2 高分屏缩放。
  - 支持在菜单中预设或**弹窗自定义秒数**：
    - **浮窗贴边自动收起**：鼠标移开设定秒数后通过 150ms 缓动动画缩成带各平台状态小点的极简贴边细条，鼠标贴边即刻滑出。
    - **详情卡片自动隐藏**：鼠标移开三个点 / 圆环 / 卡片后按自定义秒数自动隐藏（默认 `0.5 秒`）。
- **便携免安装 + 一键开机自启**：所有配置保存在程序同目录 `QuotaDock.ini`；开机自启写入当前用户 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`，移动便携目录后自动同步路径。

## 下载与使用

前往 [**Releases 页面**](https://github.com/Mangoboxdev/QuotaDock/releases/latest) 下载 `QuotaDock-Portable-win64.zip`（或直接下载单文件 `QuotaDock.exe`），解压后双击运行即可。

### 交互说明

- **悬停「三个点」**：弹出已接入订阅的总览卡片，移开后按自定义时间自动隐藏（默认 `0.5 秒`）。
- **悬停单个圆环**：无焦点弹出该平台详情卡片。
- **单击圆环 / 托盘图标**：展开或收起全部订阅总览（点击卡片右上角刷新图标可立即刷新）。
- **按住拖动**：自由移动浮窗位置，靠近屏幕四边自动实时磁吸并记忆坐标。
- **右键浮窗 / 右键托盘图标**：切换竖排/横排、85%/100%/120% 尺寸、深浅主题、显示订阅项（含「自动隐藏未登录项」）、自动收起秒数、建议用量白点、始终置顶、锁定位置、边缘吸附、开机自启。

## 支持平台与凭证自动识别（零手动配置）

所有凭证仅在本地内存读取并直接发往官方接口，绝不上传或写入日志：

| 平台 | 自动识别来源 | 数据接口与指标 |
| --- | --- | --- |
| **Codex** | `%CODEX_HOME%\auth.json` 或 `%USERPROFILE%\.codex\auth.json` | `chatgpt.com/backend-api/wham/usage`（5 小时 + 每周） |
| **反重力 (Antigravity)** | Windows 凭据管理器 `gemini:antigravity` / `~/.gemini/...` + 本地守护进程 `hub_*.json` 非破坏性兜底 | Cloud Code Assist `retrieveUserQuotaSummary`（Gemini & Claude/GPT 5 小时 + 每周） |
| **Claude** | `CLAUDE_CODE_OAUTH_TOKEN` → Windows 凭据管理器 `Claude Code-credentials` → `~/.claude/.credentials.json` | `api.anthropic.com/api/oauth/usage`（5 小时 + 每周 + Sonnet/Opus） |
| **GitHub Copilot** | `COPILOT_GITHUB_TOKEN` → Windows 凭据管理器（`copilot-cli` / `gh:github.com`）→ `github-copilot/{apps,hosts}.json` → `GH_TOKEN` / `GITHUB_TOKEN` | `api.github.com/copilot_internal/user`（月度高级请求剩余比例、次数与重置日） |
| **DeepSeek** | `~/.dsh/.credentials.yaml`（DeepSeek Harness 平台登录态）→ `DEEPSEEK_API_KEY` | `platform.deepseek.com/api/v0/users/get_user_summary` & `api.deepseek.com/user/balance`（CNY/USD 充值与赠送余额） |
| **Grok (Grok Build)** | `%GROK_HOME%\bin\grok.exe` 或 `~/.grok/bin/grok.exe`（复用 `grok login` 登录态） | 无窗口 ACP 管道 `_x.ai/billing`（周期信用池百分比与重置时间） |
| **Cursor** | `%APPDATA%\Cursor\auth.json` → `%APPDATA%\Cursor\User\globalStorage\state.vscdb`（只读 `winsqlite3.dll`） | `api2.cursor.sh` `GetCurrentPeriodUsage`（Auto 池 / API 池 / 总用量与计费周期） |
| **OpenCode Go** | `~/.local/share/opencode/opencode.db` → `auth.json` → `OPENCODE_API_KEY` | `opencode.ai/zen/go/v1/usage`（5 小时 + 每周 + 每月） |
| **Kimi Code** | `~/.kimi/config.toml` + `~/.kimi/credentials/<name>.json` → `KIMI_CODE_API_KEY` | `api.kimi.com/coding/v1/usages`（5 小时 + 每周 + 每月） |
| **MiniMax Code** *(默认隐藏，菜单勾选启用)* | `MINIMAX_API_KEY`（可选 `MINIMAX_API_HOST`）→ `~/.minimax/{config,credentials}.json` | `minimaxi.com` / `minimax.io` `coding_plan/remains`（5 小时 + 每周） |

> 自动识别 Windows 系统代理（含 Clash / v2rayN / PAC 等）与 `HTTPS_PROXY` / `HTTP_PROXY` 环境变量；本机回环 RPC 自动直连。

## 从源码编译

需要 Windows + MinGW-w64（`gcc`、`windres`、`mingw32-make`）：

```powershell
mingw32-make -j4
```

运行单元测试：

```powershell
gcc -std=c11 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -finput-charset=UTF-8 -fexec-charset=UTF-8 tests/test_core.c src/config.c src/json_min.c src/util.c src/svg_path.c -lgdiplus -ladvapi32 -lcrypt32 -lm -o build/test_core.exe
.\build\test_core.exe
```

## License

[MIT](LICENSE)
