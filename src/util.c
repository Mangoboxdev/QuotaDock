#include "util.h"
#include "language.h"
#include <wincred.h>
#include <wincrypt.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <wctype.h>
#include <math.h>
#include <time.h>

wchar_t *utf8_to_wide(const char *s) {
    if (!s) return NULL;
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (need <= 0) return NULL;
    wchar_t *ws = (wchar_t *)malloc((size_t)need * sizeof(wchar_t));
    if (!ws) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, need);
    return ws;
}

char *wide_to_utf8(const wchar_t *ws) {
    if (!ws) return NULL;
    int need = WideCharToMultiByte(CP_UTF8, 0, ws, -1, NULL, 0, NULL, NULL);
    if (need <= 0) return NULL;
    char *s = (char *)malloc((size_t)need);
    if (!s) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, s, need, NULL, NULL);
    return s;
}

void utf8_to_wide_buf(const char *s, wchar_t *out, int out_cch) {
    if (!out || out_cch <= 0) return;
    out[0] = L'\0';
    if (!s || !*s) return;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out, out_cch);
    out[out_cch - 1] = L'\0';
}

char *read_file_all_w(const wchar_t *path, size_t max_bytes) {
    if (!path) return NULL;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;

    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || (uint64_t)sz.QuadPart > max_bytes) {
        CloseHandle(h);
        return NULL;
    }
    size_t len = (size_t)sz.QuadPart;
    char *buf = (char *)malloc(len + 1);
    if (!buf) {
        CloseHandle(h);
        return NULL;
    }
    size_t total = 0;
    while (total < len) {
        DWORD chunk = 0;
        DWORD want = (DWORD)((len - total > 65536) ? 65536 : (len - total));
        if (!ReadFile(h, buf + total, want, &chunk, NULL)) {
            free(buf);
            CloseHandle(h);
            return NULL;
        }
        if (chunk == 0) break;
        total += chunk;
    }
    CloseHandle(h);
    buf[total] = '\0';
    return buf;
}

bool get_user_home_w(wchar_t *out, size_t cap) {
    if (!out || cap == 0) return false;
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", out, (DWORD)cap);
    if (n > 0 && n < cap) return true;
    wchar_t drive[16] = {0}, path[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"HOMEDRIVE", drive, 16) > 0 &&
        GetEnvironmentVariableW(L"HOMEPATH", path, MAX_PATH) > 0) {
        _snwprintf(out, cap, L"%ls%ls", drive, path);
        out[cap - 1] = L'\0';
        return true;
    }
    return false;
}

bool get_exe_path_w(wchar_t *out, size_t cap) {
    if (!out || cap == 0) return false;
    DWORD n = GetModuleFileNameW(NULL, out, (DWORD)cap);
    return (n > 0 && n < cap);
}

bool get_codex_home_w(wchar_t *out, size_t cap) {
    DWORD len = GetEnvironmentVariableW(L"CODEX_HOME", out, (DWORD)cap);
    if (len > 0) return len < cap;
    wchar_t home[MAX_PATH];
    if (!get_user_home_w(home, ARRAYSIZE(home))) return false;
    int n = _snwprintf(out, cap, L"%ls\\.codex", home);
    return n > 0 && (size_t)n < cap;
}

bool get_exe_dir_w(wchar_t *out, size_t cap) {
    if (!get_exe_path_w(out, cap)) return false;
    wchar_t *slash = wcsrchr(out, L'\\');
    if (!slash) slash = wcsrchr(out, L'/');
    if (slash) *slash = L'\0';
    return true;
}

static bool looks_like_utf16le_ascii(const BYTE *buf, DWORD sz) {
    if (!buf || sz < 4 || (sz & 1) != 0) return false;
    DWORD check = (sz < 32) ? sz : 32;
    DWORD pairs = 0;
    for (DWORD i = 0; i < check; i += 2) {
        BYTE lo = buf[i], hi = buf[i + 1];
        if (lo == 0 && hi == 0) break; /* NUL terminator */
        if (hi != 0 || lo < 0x09 || lo > 0x7E) return false;
        pairs++;
    }
    return pairs >= 2;
}

static char *cred_blob_to_utf8(const BYTE *blob, DWORD sz) {
    if (!blob || sz == 0) return NULL;
    char *out = NULL;
    bool has_u16_bom = (sz >= 2 && (sz & 1) == 0 && blob[0] == 0xFF && blob[1] == 0xFE);
    if (has_u16_bom || looks_like_utf16le_ascii(blob, sz)) {
        if (has_u16_bom) { blob += 2; sz -= 2; }
        size_t wlen = sz / 2;
        wchar_t *tmp = (wchar_t *)malloc((wlen + 1) * sizeof(wchar_t));
        if (tmp) {
            memcpy(tmp, blob, wlen * 2);
            tmp[wlen] = L'\0';
            out = wide_to_utf8(tmp);
            free(tmp);
        }
    } else {
        out = (char *)malloc((size_t)sz + 1);
        if (out) {
            memcpy(out, blob, sz);
            out[sz] = '\0';
        }
    }
    return out;
}

static bool wcs_icontains(const wchar_t *haystack, const wchar_t *needle) {
    if (!haystack || !needle || !*needle) return false;
    size_t nlen = wcslen(needle);
    for (const wchar_t *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && towlower(p[i]) == towlower(needle[i])) i++;
        if (i == nlen) return true;
    }
    return false;
}

static char *unwrap_go_keyring_base64(char *raw) {
    if (!raw) return NULL;
    const char *prefix = "go-keyring-base64:";
    size_t plen = strlen(prefix);
    if (strncmp(raw, prefix, plen) == 0) {
        char *decoded = base64_decode_str(raw + plen, NULL);
        free(raw);
        return decoded;
    }
    return raw;
}

char *credman_read_utf8(const wchar_t *target) {
    if (!target || !*target) return NULL;
    PCREDENTIALW pcred = NULL;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &pcred) || !pcred) {
        return NULL;
    }
    char *out = cred_blob_to_utf8(pcred->CredentialBlob, pcred->CredentialBlobSize);
    CredFree(pcred);
    return unwrap_go_keyring_base64(out);
}

char *credman_find_utf8(const wchar_t *must_contain, const wchar_t *also_contain) {
    if (!must_contain || !*must_contain) return NULL;
    DWORD count = 0;
    PCREDENTIALW *creds = NULL;
    if (!CredEnumerateW(NULL, 0, &count, &creds) || !creds) {
        return NULL;
    }
    char *out = NULL;
    for (DWORD i = 0; i < count; i++) {
        PCREDENTIALW c = creds[i];
        if (!c || c->Type != CRED_TYPE_GENERIC || !c->TargetName) continue;
        if (!wcs_icontains(c->TargetName, must_contain)) continue;
        if (also_contain && *also_contain && !wcs_icontains(c->TargetName, also_contain)) continue;
        char *val = cred_blob_to_utf8(c->CredentialBlob, c->CredentialBlobSize);
        val = unwrap_go_keyring_base64(val);
        if (val && *val) {
            out = val;
            break;
        }
        free(val);
    }
    CredFree(creds);
    return out;
}

/* Minimal winsqlite3.dll dynamic bindings (built into Windows 10/11 System32) */
typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;
typedef int (WINAPI *sqlite3_open_v2_fn)(const char *, sqlite3 **, int, const char *);
typedef int (WINAPI *sqlite3_close_v2_fn)(sqlite3 *);
typedef int (WINAPI *sqlite3_busy_timeout_fn)(sqlite3 *, int);
typedef int (WINAPI *sqlite3_prepare_v2_fn)(sqlite3 *, const char *, int, sqlite3_stmt **, const char **);
typedef int (WINAPI *sqlite3_bind_text_fn)(sqlite3_stmt *, int, const char *, int, void (*)(void *));
typedef int (WINAPI *sqlite3_step_fn)(sqlite3_stmt *);
typedef const unsigned char *(WINAPI *sqlite3_column_text_fn)(sqlite3_stmt *, int);
typedef int (WINAPI *sqlite3_column_bytes_fn)(sqlite3_stmt *, int);
typedef int (WINAPI *sqlite3_finalize_fn)(sqlite3_stmt *);

#define QD_SQLITE_OK            0
#define QD_SQLITE_ROW           100
#define QD_SQLITE_OPEN_READONLY 0x00000001
#define QD_SQLITE_TRANSIENT     ((void (*)(void *))-1)

typedef struct {
    HMODULE                mod;
    sqlite3_open_v2_fn     open_v2;
    sqlite3_close_v2_fn    close_v2;
    sqlite3_busy_timeout_fn busy_timeout;
    sqlite3_prepare_v2_fn  prepare_v2;
    sqlite3_bind_text_fn   bind_text;
    sqlite3_step_fn        step;
    sqlite3_column_text_fn column_text;
    sqlite3_column_bytes_fn column_bytes;
    sqlite3_finalize_fn    finalize;
    bool                   loaded;
} WinSqliteApi;

static WinSqliteApi g_sql = {0};
static INIT_ONCE    g_sql_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_winsqlite_once(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    HMODULE m = LoadLibraryExW(L"winsqlite3.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) m = LoadLibraryW(L"winsqlite3.dll");
    if (!m) return TRUE;
    g_sql.mod          = m;
    g_sql.open_v2      = (sqlite3_open_v2_fn)(void *)GetProcAddress(m, "sqlite3_open_v2");
    g_sql.close_v2     = (sqlite3_close_v2_fn)(void *)GetProcAddress(m, "sqlite3_close_v2");
    g_sql.busy_timeout = (sqlite3_busy_timeout_fn)(void *)GetProcAddress(m, "sqlite3_busy_timeout");
    g_sql.prepare_v2   = (sqlite3_prepare_v2_fn)(void *)GetProcAddress(m, "sqlite3_prepare_v2");
    g_sql.bind_text    = (sqlite3_bind_text_fn)(void *)GetProcAddress(m, "sqlite3_bind_text");
    g_sql.step         = (sqlite3_step_fn)(void *)GetProcAddress(m, "sqlite3_step");
    g_sql.column_text  = (sqlite3_column_text_fn)(void *)GetProcAddress(m, "sqlite3_column_text");
    g_sql.column_bytes = (sqlite3_column_bytes_fn)(void *)GetProcAddress(m, "sqlite3_column_bytes");
    g_sql.finalize     = (sqlite3_finalize_fn)(void *)GetProcAddress(m, "sqlite3_finalize");
    g_sql.loaded = (g_sql.open_v2 && g_sql.close_v2 && g_sql.prepare_v2 &&
                    g_sql.bind_text && g_sql.step && g_sql.column_text &&
                    g_sql.column_bytes && g_sql.finalize);
    return TRUE;
}

char *sqlite_query_text_w(const wchar_t *db_path, const char *sql, const char *bind1) {
    if (!db_path || !*db_path || !sql || !*sql) return NULL;
    if (GetFileAttributesW(db_path) == INVALID_FILE_ATTRIBUTES) return NULL;

    InitOnceExecuteOnce(&g_sql_once, init_winsqlite_once, NULL, NULL);
    if (!g_sql.loaded) return NULL;

    char *path_u8 = wide_to_utf8(db_path);
    if (!path_u8) return NULL;

    sqlite3 *db = NULL;
    int rc = g_sql.open_v2(path_u8, &db, QD_SQLITE_OPEN_READONLY, NULL);
    free(path_u8);
    if (rc != QD_SQLITE_OK || !db) {
        if (db) g_sql.close_v2(db);
        return NULL;
    }
    if (g_sql.busy_timeout) g_sql.busy_timeout(db, 200);

    sqlite3_stmt *stmt = NULL;
    char *result = NULL;
    if (g_sql.prepare_v2(db, sql, -1, &stmt, NULL) == QD_SQLITE_OK && stmt) {
        bool bind_ok = true;
        if (bind1) {
            bind_ok = (g_sql.bind_text(stmt, 1, bind1, -1, QD_SQLITE_TRANSIENT) == QD_SQLITE_OK);
        }
        if (bind_ok && g_sql.step(stmt) == QD_SQLITE_ROW) {
            const unsigned char *txt = g_sql.column_text(stmt, 0);
            int nbytes = g_sql.column_bytes(stmt, 0);
            if (txt && nbytes > 0) {
                result = (char *)malloc((size_t)nbytes + 1);
                if (result) {
                    memcpy(result, txt, (size_t)nbytes);
                    result[nbytes] = '\0';
                }
            }
        }
        g_sql.finalize(stmt);
    }
    g_sql.close_v2(db);
    return result;
}

char *base64_decode_str(const char *b64, size_t *out_len) {
    if (!b64) return NULL;
    DWORD in_len = (DWORD)strlen(b64);
    DWORD need = 0;
    if (!CryptStringToBinaryA(b64, in_len, CRYPT_STRING_BASE64, NULL, &need, NULL, NULL)) {
        return NULL;
    }
    char *buf = (char *)malloc((size_t)need + 1);
    if (!buf) return NULL;
    if (!CryptStringToBinaryA(b64, in_len, CRYPT_STRING_BASE64, (BYTE *)buf, &need, NULL, NULL)) {
        free(buf);
        return NULL;
    }
    buf[need] = '\0';
    if (out_len) *out_len = (size_t)need;
    return buf;
}

/* Howard Hinnant civil-from-days / days-from-civil algorithm (exact UTC epoch, no TZ issues) */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= (m <= 2);
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? (unsigned)-3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

double parse_iso8601_utc(const char *iso) {
    if (!iso) return 0.0;
    int Y = 0, M = 0, D = 0, h = 0, m = 0, s = 0;
    int consumed = 0;
    char sep = 0;
    if (sscanf(iso, "%d-%d-%d%c%d:%d:%d%n", &Y, &M, &D, &sep, &h, &m, &s, &consumed) < 7 ||
        (sep != 'T' && sep != 't' && sep != ' ')) {
        return 0.0;
    }
    if (Y < 1970 || M < 1 || M > 12 || D < 1 || D > 31 || h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 60) {
        return 0.0;
    }
    const char *p = iso + consumed;
    double frac = 0.0;
    if (*p == '.') {
        p++;
        double scale = 0.1;
        while (*p >= '0' && *p <= '9') {
            frac += (*p - '0') * scale;
            scale *= 0.1;
            p++;
        }
    }
    int tz_offset_secs = 0;
    if (*p == 'Z' || *p == 'z') {
        tz_offset_secs = 0;
    } else if (*p == '+' || *p == '-') {
        int sign = (*p == '+') ? 1 : -1;
        p++;
        if (p[0] >= '0' && p[0] <= '9') {
            int tzh = 0, tzm = 0;
            bool ok_tz = false;
            if (sscanf(p, "%2d:%2d", &tzh, &tzm) == 2) ok_tz = true;
            else if (sscanf(p, "%2d%2d", &tzh, &tzm) >= 1) ok_tz = true;
            if (ok_tz && tzh >= 0 && tzh <= 23 && tzm >= 0 && tzm <= 59) {
                tz_offset_secs = sign * (tzh * 3600 + tzm * 60);
            }
        }
    }
    int64_t days = days_from_civil(Y, (unsigned)M, (unsigned)D);
    int64_t secs = days * 86400LL + (int64_t)h * 3600LL + (int64_t)m * 60LL + (int64_t)s - (int64_t)tz_offset_secs;
    return (double)secs + frac;
}

double now_unix_secs(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    /* FILETIME is 100-ns intervals since 1601-01-01; Unix epoch is 11644473600s later */
    const double EPOCH_DIFF = 11644473600.0;
    return ((double)u.QuadPart / 10000000.0) - EPOCH_DIFF;
}

void format_reset_countdown(double resets_at, double now_secs, wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = L'\0';
    if (resets_at <= 0.0) return;
    double diff = resets_at - now_secs;
    if (!isfinite(diff) || diff <= 0.0) {
        _snwprintf(out, cap, ui_text(L"即将重置", L"Soon"));
        out[cap - 1] = L'\0';
        return;
    }
    if (diff > 365.0 * 86400.0 * 10.0) {
        wcsncpy(out, ui_text(L"长期有效", L"Long-term"), cap - 1);
        out[cap - 1] = L'\0';
        return;
    }
    int64_t total_mins = (int64_t)ceil(diff / 60.0);
    int64_t days = total_mins / 1440;
    int64_t hours = (total_mins % 1440) / 60;
    int64_t mins = total_mins % 60;
    if (days > 0) {
        if (hours > 0) _snwprintf(out, cap, ui_text(L"%lld天%lld时", L"%lldd %lldh"), (long long)days, (long long)hours);
        else           _snwprintf(out, cap, ui_text(L"%lld天", L"%lldd"), (long long)days);
    } else if (hours > 0) {
        if (mins > 0)  _snwprintf(out, cap, ui_text(L"%lld时%lld分", L"%lldh %lldm"), (long long)hours, (long long)mins);
        else           _snwprintf(out, cap, ui_text(L"%lld小时", L"%lldh"), (long long)hours);
    } else {
        _snwprintf(out, cap, ui_text(L"%lld分钟", L"%lldm"), (long long)(mins > 0 ? mins : 1));
    }
    out[cap - 1] = L'\0';
}

void format_clock_hm(time_t t, wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    if (t <= 0) { out[0] = L'\0'; return; }
    struct tm lt;
    if (localtime_s(&lt, &t) != 0) {
        out[0] = L'\0';
        return;
    }
    _snwprintf(out, cap, L"%02d:%02d", lt.tm_hour, lt.tm_min);
    out[cap - 1] = L'\0';
}

void format_balance_integer(double balance, wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = L'\0';
    if (!isfinite(balance)) return;

    double whole = trunc(balance);
    int n = _snwprintf(out, cap, L"%.0f", whole == 0.0 ? 0.0 : whole);
    if (n < 0 || (size_t)n >= cap) out[0] = L'\0';
}

bool str_icontains(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) return false;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

bool is_pid_alive(DWORD pid) {
    if (pid == 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        /* ERROR_ACCESS_DENIED means process exists but is protected */
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    DWORD code = 0;
    BOOL ok = GetExitCodeProcess(h, &code);
    CloseHandle(h);
    return ok && code == STILL_ACTIVE;
}
