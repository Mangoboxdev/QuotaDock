#ifndef HTTP_WIN_H
#define HTTP_WIN_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int    status_code;    /* HTTP status (e.g. 200, 401, 429), or 0 on transport error */
    DWORD  win_error;      /* GetLastError() on transport failure */
    char  *body;           /* NUL-terminated response body; caller frees with http_response_free */
    size_t body_len;
} HttpResponse;

typedef struct {
    const wchar_t *method;        /* L"GET" or L"POST" */
    const wchar_t *host;          /* e.g. L"chatgpt.com" or L"127.0.0.1" */
    uint16_t       port;          /* 443, 80, or custom local port */
    bool           use_tls;       /* true for HTTPS */
    bool           ignore_tls_err;/* true only for local self-signed servers (127.0.0.1) */
    bool           bypass_proxy;  /* true for localhost / 127.0.0.1 */
    const wchar_t *path;          /* e.g. L"/backend-api/wham/usage" */
    const wchar_t *headers;       /* Extra CRLF-separated headers (may be NULL) */
    const char    *body;          /* Optional POST body (UTF-8) */
    size_t         body_len;
    int            timeout_ms;    /* e.g. 10000 */
    ULONGLONG      deadline_tick; /* Absolute GetTickCount64 deadline, or zero for default timeouts. */
} HttpRequest;

bool http_win_send(const HttpRequest *req, HttpResponse *resp);
void http_response_free(HttpResponse *resp);

#endif /* HTTP_WIN_H */
