# QuotaDock

[![Build Windows Portable](https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml/badge.svg)](https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml)
[![Latest Release](https://img.shields.io/github/v/release/Mangoboxdev/QuotaDock)](https://github.com/Mangoboxdev/QuotaDock/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

QuotaDock 是一款 Windows 便携额度浮窗。可以集中查看 Codex、Antigravity、Claude、GitHub Copilot 等 10 个平台的剩余额度和重置时间，也能跟踪 DeepSeek 余额与日／周预算。界面支持简体中文和 English。

<p align="center">
  <img src="docs/preview-v1.1.5-dock-vertical.png" alt="深色竖排浮窗，DeepSeek 表盘下方显示整数余额" width="71" />
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="docs/preview-v1.1.5-overview-zh.png" alt="简体中文双列总览，含 Antigravity 分组额度和 DeepSeek 预算条" width="670" />
</p>
<p align="center"><sub>v1.1.5 简体中文界面，图中为示例额度</sub></p>

<details>
<summary>查看英文面板和浅色横排浮窗</summary>

<p align="center">
  <img src="docs/preview-v1.1.5-overview-en.png" alt="English quota overview with Antigravity and DeepSeek daily budget" width="400" />
</p>
<p align="center">
  <img src="docs/preview-v1.1.5-dock-horizontal.png" alt="浅色横排浮窗" width="600" />
</p>
</details>

## 核心特性

- 单文件 `QuotaDock.exe` 使用 C11、Windows 原生 `Win32 / GDI+ / WinHTTP / Credential Manager` 和系统内置 `winsqlite3.dll`。
- **并行读取与自动隐藏**。首次加载时，各平台一读到额度就显示。未登录或读取失败的项目默认从浮窗和详情隐藏，恢复后重新显示。可在右键菜单逐项勾选订阅。
- **额度仪表和 1% 精度建议用量白点**
  - 双周期使用上下双弧。100° 上弧显示短周期或 Cursor Auto 池，208° 下弧显示长周期或 Cursor API 池。
  - 单周期和余额使用 270° 油量仪表，左下 0%，经顶部到右下 100%。
  - **订阅额度颜色**按剩余比例显示。绿色 `≥ 30%`，橙色 `10%–29%`，红色 `< 10%`。
  - Antigravity 使用官方图标，分组显示 Gemini 与 Claude / GPT 的 5 小时和每周额度。
  - DeepSeek 表盘下沿显示整数余额，彩弧以本机记录的最高余额为满格。详情用额度条显示余额和剩余预算，金额精确到分。
  - 总览显示 5 个及以上平台时自动使用双列。浮窗和总览随显示器工作区调整大小。
- **四边实时磁吸 & 贴边自动收起**：
  - 拖动靠近屏幕任意四边（含任务栏上沿）自动实时磁吸对齐可见胶囊边缘，支持多显示器（含副屏负坐标）与 Per-Monitor V2 高分屏缩放。
  - 支持在菜单中预设或**弹窗自定义秒数**：
    - **浮窗贴边自动收起**：鼠标移开设定秒数后通过 150ms 缓动动画缩成带各平台状态小点的极简贴边细条，鼠标贴边即刻滑出。
    - **详情卡片自动隐藏**：鼠标移开三个点 / 圆环 / 卡片后按自定义秒数自动隐藏（默认 `0.5 秒`）。
- **便携免安装和开机自启**。设置保存在同目录的 `QuotaDock.ini`。右键开启「开机自动启动」，程序会在登录 Windows 后启动。如果菜单显示「Windows 已禁用」，点击即可进入系统的启动应用设置。移动便携目录后，手动运行程序可修复失效的自启路径。

## 下载与使用

解压便携包后双击 `QuotaDock.exe`。也可直接使用单文件 EXE。更新时可以继续使用原目录中的 `QuotaDock.ini`。

[下载 Windows 便携包 ZIP](https://github.com/Mangoboxdev/QuotaDock/releases/latest/download/QuotaDock-Portable-win64.zip) · [下载单文件 EXE](https://github.com/Mangoboxdev/QuotaDock/releases/latest/download/QuotaDock.exe) · [查看版本说明](https://github.com/Mangoboxdev/QuotaDock/releases/latest)

### 交互说明

- **悬停「三个点」**：弹出已接入订阅的总览卡片，移开后按自定义时间自动隐藏（默认 `0.5 秒`）。
- **悬停单个圆环**：无焦点弹出该平台详情卡片。
- **切换界面语言**。右键浮窗或托盘图标，在「语言 / Language」中选择简体中文或 English。选择会在下次启动时恢复。
- **单击圆环 / 托盘图标**：展开或收起全部订阅总览（点击卡片右上角刷新图标可立即刷新）。
- **按住拖动**：自由移动浮窗位置，靠近屏幕四边自动实时磁吸并记忆坐标。
- **右键浮窗 / 右键托盘图标**：切换竖排/横排、85%/100%/120% 尺寸、深浅主题、显示订阅项（含「自动隐藏不可用项」）、自动收起秒数、建议用量白点、始终置顶、锁定位置、边缘吸附、开机自启。

### DeepSeek 日预算和周预算

- 右键打开「DeepSeek 预算」，可切换日预算、周预算或关闭预算提示，并分别填写人民币和美元金额。默认显示人民币日预算 ¥2.50，周预算预设 ¥50.50，美元预算可按需设置。
- 按本地时间每日零点及周一零点开始新周期。白点表示按预算匀速消耗到此刻应剩的余额，绿色表示在建议进度内，橙色表示消耗偏快，红色表示已超预算。预算条右侧显示剩余预算和设定金额。
- Harness 有累计费用时采用费用增量，只有余额时按余额变化估算。预算值前的 `≈` 表示估算或本周期记录不完整。记录随 `QuotaDock.ini` 保存，更换登录凭证时重新建立基线。

## 支持平台与凭证自动识别（零手动配置）

所有凭证仅在本地内存读取并直接发往官方接口，绝不上传或写入日志：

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

> 自动识别 Windows 系统代理（含 Clash / v2rayN / PAC 等）与 `HTTPS_PROXY` / `HTTP_PROXY` 环境变量；本机回环 RPC 自动直连。

## 从源码编译

需要 Windows + MinGW-w64（`gcc`、`windres`、`mingw32-make`）：

```powershell
mingw32-make -j4
```

运行单元测试：

```powershell
mingw32-make test
```

## License

[MIT](LICENSE)
