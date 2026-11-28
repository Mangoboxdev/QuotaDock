# QuotaDock

[![Build Windows Portable](https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml/badge.svg)](https://github.com/Mangoboxdev/QuotaDock/actions/workflows/build.yml)
[![Latest Release](https://img.shields.io/github/v/release/Mangoboxdev/QuotaDock)](https://github.com/Mangoboxdev/QuotaDock/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

面向 Windows 的纯 **C11** 轻量便携版 AI 订阅额度桌面浮窗，实时查看 **Codex**、**反重力 (Antigravity)**、**Claude** 三大订阅的 5 小时滚动窗口与每周配额，内置「匀速建议剩余线白点」、四边实时磁吸、贴边自动收起与开机自启。

<p align="center">
  <img src="docs/preview_dock_dark.png" alt="Dark vertical dock" height="220" />
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="docs/preview_card_dark.png" alt="Quota detail card" height="320" />
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="docs/preview_dock_light_h.png" alt="Light horizontal dock" height="82" />
</p>

## 核心特性

- **极简纯 C11、零外部依赖**：单文件 `QuotaDock.exe` 仅约 **166 KB**，运行内存约 **16 MB**，仅调用 Windows 原生 `Win32 / GDI+ / WinHTTP / Credential Manager`，无需 .NET、Node.js 或 Electron。
- **便携免安装**：所有配置保存在程序同目录 `QuotaDock.ini`，复制到任意路径或 U 盘即开即用。
- **上下双圆弧 + 1% 精度建议用量白点**：
  - **上弧**：5 小时滚动窗口剩余额度（从左 `0%` → 右 `100%`）
  - **下弧**：每周（7 天）剩余额度（从左 `0%` → 右 `100%`）
  - **颜色提示**：剩余 `≥ 30%` 绿色（`#31CF76`）、`10%–29%` 橙色（`#FF9412`）、`< 10%` 红色（`#FD2F3B`）；未登录/读取失败显示上下对称虚线弧。
  - **白点标尺**：按当前时间距重置的剩余时间比例 $\text{leftMins} / \text{durationMins} \times 100\%$ 计算，精确以 **1% 刻度**沿圆弧与进度条实时移动——绿色弧长超过白点代表消耗偏省、额度宽裕；落后于白点代表消耗偏快。
- **四边实时磁吸 & 贴边自动收起**：
  - 拖动靠近屏幕任意四边（含任务栏上沿）自动实时磁吸对齐可见胶囊边缘，支持多显示器（含副屏负坐标）与 Per-Monitor V2 高分屏缩放。
  - 支持在菜单中预设或**弹窗自定义秒数**：
    - **浮窗贴边自动收起**：鼠标移开设定秒数后通过 150ms 缓动动画缩成带订阅状态小点的极简贴边细条，鼠标贴边即刻滑出。
    - **详情卡片自动隐藏**：鼠标移开三个点 / 圆环 / 卡片后按自定义秒数自动隐藏（默认 `0.5 秒`）。
- **一键开机自启**：写入当前用户 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`，移动便携目录后自动同步更新启动路径。

## 下载与使用

前往 [**Releases 页面**](https://github.com/Mangoboxdev/QuotaDock/releases/latest) 下载 `QuotaDock-Portable-win64.zip`（或直接下载单文件 `QuotaDock.exe`），解压后双击运行即可。

### 交互说明

- **悬停「三个点」**：弹出全部订阅总览卡片，移开后按自定义时间自动隐藏（默认 `0.5 秒`）。
- **悬停单个圆环**：无焦点弹出该订阅详情卡片。
- **单击圆环 / 托盘图标**：展开或收起全部订阅总览（点击卡片右上角刷新图标可立即刷新）。
- **按住拖动**：自由移动浮窗位置，靠近屏幕四边自动实时磁吸并记忆坐标。
- **右键浮窗 / 右键托盘图标**：切换竖排/横排、85%/100%/120% 尺寸、深浅主题、显示订阅项、自动收起秒数、建议用量白点、始终置顶、锁定位置、边缘吸附、开机自启。

## 订阅凭证自动识别（零手动配置）

所有凭证仅在本地内存读取并直接发往官方接口，绝不上传或写入日志：

| 订阅 | 自动识别来源 | 数据接口 |
| --- | --- | --- |
| **Codex** | `%CODEX_HOME%\auth.json` 或 `%USERPROFILE%\.codex\auth.json` | `chatgpt.com/backend-api/wham/usage` |
| **反重力 (Antigravity)** | 优先 Windows 凭据管理器 `gemini:antigravity` / `~/.gemini/antigravity/antigravity-oauth-token` / `~/.gemini/oauth_creds.json`；若云端失效自动回退本机运行中的 `~/.gemini/antigravity/daemon/hub_*.json` | Cloud Code Assist (`retrieveUserQuotaSummary`) + 本地 `GetUserStatus` 双引擎 |
| **Claude** | `CLAUDE_CODE_OAUTH_TOKEN` → Windows 凭据管理器 `Claude Code-credentials/claude-code-user`（含分片 Base64 重组）→ `%CLAUDE_CONFIG_DIR%\.credentials.json` / `%USERPROFILE%\.claude\.credentials.json` | `api.anthropic.com/api/oauth/usage`（含 HTTP 429 自动指数退避） |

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
