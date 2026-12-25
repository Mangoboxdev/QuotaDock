#include "language.h"
#include <windows.h>
#include <stdio.h>

/* Only the UI thread uses the selected locale. Provider workers keep canonical labels. */
static UiLanguage current_language = UI_LANGUAGE_CHINESE;

void ui_set_language(UiLanguage language) {
    current_language = language;
}

UiLanguage ui_get_language(void) {
    return current_language;
}

const wchar_t *ui_text(const wchar_t *chinese, const wchar_t *english) {
    return current_language == UI_LANGUAGE_ENGLISH ? english : chinese;
}

static const wchar_t *const provider_text[][2] = {
    {L"本月", L"Monthly"},
    {L"每周", L"Weekly"},
    {L"5小时", L"5 hours"},
    {L"每日", L"Daily"},
    {L"配额", L"Quota"},
    {L"Gemini 模型", L"Gemini models"},
    {L"长周期", L"Long term"},
    {L"Sonnet 周限", L"Sonnet wk"},
    {L"Opus 周限", L"Opus wk"},
    {L"高级请求", L"Premium"},
    {L"对话", L"Chat"},
    {L"补全", L"Completion"},
    {L"不限量", L"Unlimited"},
    {L"Harness 余额", L"Harness balance"},
    {L"API 余额", L"API balance"},
    {L"Auto 池", L"Auto pool"},
    {L"API 池", L"API pool"},
    {L"总计", L"Total"},
    {L"总用量", L"Total usage"},
    {L"月度", L"Monthly"},
    {L"正在读取额度...", L"Reading quotas..."},
    {L"额度已重置，等待更新", L"Quota reset. Waiting for an update."},
    {L"无法定位用户主目录", L"User home directory unavailable"},
    {L"未找到 ~/.codex/auth.json（请先登录 Codex）", L"Sign in to Codex to read your quota"},
    {L"auth.json 解析失败", L"Could not read auth.json"},
    {L"Codex 未登录 OAuth 订阅账号", L"No Codex OAuth subscription login"},
    {L"Codex 登录已过期，请重新运行 codex 刷新", L"Open Codex to renew its login"},
    {L"响应 JSON 格式异常", L"Unexpected JSON response"},
    {L"未返回配额窗口数据", L"No quota windows returned"},
    {L"未检测到 Antigravity 登录或运行中的客户端", L"Open and sign in to Antigravity"},
    {L"Antigravity 登录不可用，请打开客户端后刷新", L"Open Antigravity to refresh its login"},
    {L"暂时无法读取 Antigravity 额度", L"Antigravity quota is temporarily unavailable"},
    {L"未检测到订阅凭证（请运行 claude login）", L"No subscription credentials. Run claude login."},
    {L"请求过于频繁 (HTTP 429)，已自动退避", L"Rate limit reached. Retrying later."},
    {L"Claude OAuth 已过期，请重新登录", L"Sign in to Claude again"},
    {L"未检测到 GitHub Copilot 登录凭证", L"No GitHub Copilot login found"},
    {L"未开通 Copilot 或登录已过期", L"Copilot access or login unavailable"},
    {L"未返回 Copilot 配额快照", L"No Copilot quota details returned"},
    {L"未检测到 DeepSeek Harness 登录或 DEEPSEEK_API_KEY", L"Sign in to DeepSeek Harness or set DEEPSEEK_API_KEY"},
    {L"DeepSeek 登录已过期，请重新登录 Harness", L"Sign in to DeepSeek Harness again"},
    {L"未检测到 Grok Build CLI (~/.grok/bin/grok.exe)", L"Grok Build CLI was not found"},
    {L"无法启动 grok agent stdio", L"Could not start grok agent stdio"},
    {L"Grok 未登录（请运行 grok login）", L"No Grok login found. Run grok login."},
    {L"Grok 未登录或本地服务暂不可用", L"Grok login or local service unavailable"},
    {L"Grok 未开通订阅池或暂无配额", L"Grok subscription quota unavailable"},
    {L"未返回 Grok 订阅配额数据", L"No Grok quota details returned"},
    {L"未检测到 Cursor 登录凭证", L"No Cursor login found"},
    {L"Cursor 登录已过期，请重新打开 Cursor 刷新", L"Open Cursor to renew its login"},
    {L"当前 Cursor 账号无订阅配额数据", L"No quota for this Cursor account"},
    {L"未检测到 OpenCode Go 订阅凭证", L"No OpenCode Go subscription credentials"},
    {L"未开通 OpenCode Go 或凭证已失效", L"OpenCode Go access or login unavailable"},
    {L"未返回 OpenCode Go 订阅窗口", L"No OpenCode Go quota windows returned"},
    {L"未检测到 Kimi Code 登录凭证", L"No Kimi Code login found"},
    {L"Kimi Code 登录已过期，请重新登录", L"Sign in to Kimi Code again"},
    {L"当前 Kimi 账号未返回配额窗口", L"No quota windows for this Kimi account"},
    {L"未配置 MINIMAX_API_KEY", L"Set MINIMAX_API_KEY"},
    {L"未开通 MiniMax Coding Plan 或 Key 无效", L"MiniMax subscription or API key unavailable"},
    {L"未返回 MiniMax 配额数据", L"No MiniMax quota details returned"}
};

const wchar_t *ui_provider_text(const wchar_t *text, wchar_t *buffer, size_t cap) {
    if (current_language != UI_LANGUAGE_ENGLISH) return text;

    for (size_t i = 0; i < ARRAYSIZE(provider_text); i++) {
        if (wcscmp(text, provider_text[i][0]) == 0) return provider_text[i][1];
    }
    if (!cap) return text;

    static const wchar_t *const prefixes[][2] = {
        {L"网络请求失败 (错误码 ", L"Network request failed (error "},
        {L"接口返回 HTTP ", L"Request returned HTTP "}
    };
    for (size_t i = 0; i < ARRAYSIZE(prefixes); i++) {
        size_t n = wcslen(prefixes[i][0]);
        if (wcsncmp(text, prefixes[i][0], n) == 0) {
            _snwprintf(buffer, cap, L"%ls%ls", prefixes[i][1], text + n);
            buffer[cap - 1] = L'\0';
            return buffer;
        }
    }

    static const wchar_t unlimited_suffix[] = L" · 不限量";
    size_t len = wcslen(text);
    size_t suffix_len = ARRAYSIZE(unlimited_suffix) - 1;
    if (len > suffix_len && wcscmp(text + len - suffix_len, unlimited_suffix) == 0) {
        _snwprintf(buffer, cap, L"%.*ls · Unlimited", (int)(len - suffix_len), text);
        buffer[cap - 1] = L'\0';
        return buffer;
    }

    const wchar_t *end = text;
    while (*end >= L'0' && *end <= L'9') end++;
    if (end != text && (wcscmp(end, L"小时") == 0 || wcscmp(end, L"分钟") == 0)) {
        const wchar_t *unit = *end == L'小' ? L"h" : L"m";
        _snwprintf(buffer, cap, L"%.*ls %ls", (int)(end - text), text, unit);
        buffer[cap - 1] = L'\0';
        return buffer;
    }
    return text;
}
