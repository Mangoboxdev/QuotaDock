#ifndef UTIL_H
#define UTIL_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* UTF-8 <-> UTF-16 helpers (caller frees non-NULL return) */
wchar_t *utf8_to_wide(const char *s);
char    *wide_to_utf8(const wchar_t *ws);
void     utf8_to_wide_buf(const char *s, wchar_t *out, int out_cch);

/* File reading (returns NUL-terminated heap buffer; caller frees) */
char    *read_file_all_w(const wchar_t *path, size_t max_bytes);

/* Home & executable directory helpers */
bool     get_user_home_w(wchar_t *out, size_t cap);
bool     get_codex_home_w(wchar_t *out, size_t cap);
bool     get_exe_dir_w(wchar_t *out, size_t cap);
bool     get_exe_path_w(wchar_t *out, size_t cap);

/* Windows Credential Manager read (returns heap UTF-8 NUL-terminated string; caller frees) */
char    *credman_read_utf8(const wchar_t *target);

/* Enumerate Windows Credential Manager generic targets and read the first entry whose
   target name contains `must_contain` (and optionally `also_contain`, case-insensitive).
   Automatically decodes "go-keyring-base64:" wrapped credentials. Caller frees return. */
char    *credman_find_utf8(const wchar_t *must_contain, const wchar_t *also_contain);

/* Read a single UTF-8 TEXT column from a SQLite database file in read-only mode using
   Windows 10/11 built-in winsqlite3.dll (zero external DLL dependency).
   If bind1 != NULL, binds it to parameter ?1. Caller frees return. */
char    *sqlite_query_text_w(const wchar_t *db_path, const char *sql, const char *bind1);

/* Base64 decode (returns heap NUL-terminated buffer; caller frees) */
char    *base64_decode_str(const char *b64, size_t *out_len);

/* Parse ISO-8601 timestamp (UTC 'Z' or +/-HH:MM offset) into Unix epoch seconds.
   Returns 0.0 on failure. */
double   parse_iso8601_utc(const char *iso);

/* Current wall clock Unix epoch seconds */
double   now_unix_secs(void);

/* Format countdown (resets_at - now) in concise Chinese like "2小时15分" / "4天21小时" */
void     format_reset_countdown(double resets_at, double now_secs, wchar_t *out, size_t cap);

/* Format short clock time HH:MM for "上次更新" */
void     format_clock_hm(time_t t, wchar_t *out, size_t cap);

/* Format whole wallet units for a narrow dial. Returns an empty string if it cannot fit. */
void     format_balance_integer(double balance, wchar_t *out, size_t cap);

/* Case-insensitive substring check (ASCII) */
bool     str_icontains(const char *haystack, const char *needle);

/* Check if a Windows process PID is alive */
bool     is_pid_alive(DWORD pid);

#endif /* UTIL_H */
