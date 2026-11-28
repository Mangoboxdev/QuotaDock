#include "http_win.h"
#include "util.h"
#include <winhttp.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define MAX_HTTP_BODY_BYTES (2 * 1024 * 1024)

/* Extract host:port proxy string from environment variable if set */
static bool get_env_proxy_w(bool use_tls, wchar_t *out, size_t cap) {
    const wchar_t *vars_tls[]   = { L"HTTPS_PROXY", L"https_proxy", L"ALL_PROXY", L"all_proxy", NULL };
    const wchar_t *vars_plain[] = { L"HTTP_PROXY",  L"http_proxy",  L"ALL_PROXY", L"all_proxy", NULL };
    const wchar_t **vars = use_tls ? vars_tls : vars_plain;

    wchar_t raw[512];
    for (int i = 0; vars[i]; i++) {
        DWORD n = GetEnvironmentVariableW(vars[i], raw, 512);
        if (n > 0 && n < 512) {
            const wchar_t *p = raw;
            while (*p == L' ' || *p == L'\t') p++;
            /* Strip http:// or https:// prefix; WinHTTP named proxy doesn't take socks5:// cleanly */
            if (_wcsnicmp(p, L"socks", 5) == 0) continue;
            if (_wcsnicmp(p, L"http://", 7) == 0) p += 7;
            else if (_wcsnicmp(p, L"https://", 8) == 0) p += 8;
            if (!*p) continue;
            /* Copy up to trailing slash or whitespace */
            size_t j = 0;
            while (p[j] && p[j] != L'/' && p[j] != L' ' && p[j] != L'\t' &&
                   p[j] != L'\r' && p[j] != L'\n' && j + 1 < cap) {
                out[j] = p[j];
                j++;
            }
            out[j] = L'\0';
            if (j > 0) return true;
        }
    }
    return false;
}

/* Add CRLF-separated headers one line at a time because WINHTTP_ADDREQ_FLAG_REPLACE
   is only guaranteed to operate properly on a single header per call. */
static void add_request_headers_individually(HINTERNET hRequest, const wchar_t *headers) {
    const wchar_t *p = headers;
    while (p && *p) {
        while (*p == L'\r' || *p == L'\n') p++;
        if (!*p) break;
        const wchar_t *end = p;
        while (*end && *end != L'\r' && *end != L'\n') end++;
        size_t len = (size_t)(end - p);
        if (len > 0) {
            WinHttpAddRequestHeaders(hRequest, p, (DWORD)len,
                                     WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        }
        p = end;
    }
}

static HINTERNET open_session_with_proxy(bool bypass_proxy, bool use_tls) {
    const wchar_t *ua = L"QuotaDock/1.0";
    if (bypass_proxy) {
        return WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    wchar_t env_proxy[256] = {0};
    if (get_env_proxy_w(use_tls, env_proxy, 256)) {
        HINTERNET h = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_NAMED_PROXY, env_proxy, L"localhost;127.0.0.1;<local>", 0);
        if (h) return h;
    }
    /* Windows 8.1+ automatic system proxy (works with Clash/v2rayN/WinINET/PAC) */
    HINTERNET h = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (h) return h;
    return WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
}

bool http_win_send(const HttpRequest *req, HttpResponse *resp) {
    if (!req || !resp || !req->host || !req->path) return false;
    memset(resp, 0, sizeof(*resp));

    HINTERNET hSession = open_session_with_proxy(req->bypass_proxy, req->use_tls);
    if (!hSession) {
        resp->win_error = GetLastError();
        return false;
    }

    int timeout = (req->timeout_ms > 0) ? req->timeout_ms : 10000;
    WinHttpSetTimeouts(hSession, timeout, timeout, timeout, timeout);

    if (req->use_tls) {
        DWORD protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos))) {
            protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos));
        }
    }

    HINTERNET hConnect = WinHttpConnect(hSession, req->host, req->port, 0);
    if (!hConnect) {
        resp->win_error = GetLastError();
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD flags = req->use_tls ? WINHTTP_FLAG_SECURE : 0;
    const wchar_t *method = req->method ? req->method : L"GET";
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, method, req->path, NULL,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        resp->win_error = GetLastError();
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    /* Request automatic gzip/deflate decompression if supported */
    DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));

    if (req->use_tls && req->ignore_tls_err) {
        DWORD sec_flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA |
                          SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                          SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
                          SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_SECURITY_FLAGS, &sec_flags, sizeof(sec_flags));
    }

    if (req->headers && *req->headers) {
        add_request_headers_individually(hRequest, req->headers);
    }

    char empty_body[1] = {0};
    void *send_buf = (req->body && req->body_len > 0) ? (void *)(uintptr_t)req->body : (void *)empty_body;
    DWORD send_len = (req->body && req->body_len > 0) ? (DWORD)req->body_len : 0;

    BOOL sent = WinHttpSendRequest(
        hRequest,
        WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        send_buf,
        send_len,
        send_len,
        0
    );

    if (!sent) {
        resp->win_error = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    if (!WinHttpReceiveResponse(hRequest, NULL)) {
        resp->win_error = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
    resp->status_code = (int)status;

    size_t cap = 4096;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        resp->win_error = ERROR_OUTOFMEMORY;
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }
    buf[0] = '\0';

    bool read_ok = true;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
            resp->win_error = GetLastError();
            read_ok = false;
            break;
        }
        if (avail == 0) break;
        if (len + avail >= MAX_HTTP_BODY_BYTES) {
            avail = (DWORD)(MAX_HTTP_BODY_BYTES - len - 1);
            if (avail == 0) break;
        }
        if (len + avail + 1 > cap) {
            size_t ncap = cap * 2;
            while (ncap < len + avail + 1) ncap *= 2;
            char *nb = (char *)realloc(buf, ncap);
            if (!nb) {
                resp->win_error = ERROR_OUTOFMEMORY;
                read_ok = false;
                break;
            }
            buf = nb;
            cap = ncap;
        }
        DWORD got = 0;
        if (!WinHttpReadData(hRequest, buf + len, avail, &got)) {
            resp->win_error = GetLastError();
            read_ok = false;
            break;
        }
        if (got == 0) break;
        len += got;
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (!read_ok) {
        free(buf);
        return false;
    }
    buf[len] = '\0';
    resp->body = buf;
    resp->body_len = len;
    return true;
}

void http_response_free(HttpResponse *resp) {
    if (!resp) return;
    free(resp->body);
    resp->body = NULL;
    resp->body_len = 0;
}
