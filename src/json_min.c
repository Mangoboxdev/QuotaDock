#include "json_min.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#define JSON_MAX_DEPTH 64

typedef struct {
    const char *p;
    int         depth;
} JsonParser;

static void skip_ws(JsonParser *jp) {
    while (*jp->p == ' ' || *jp->p == '\t' || *jp->p == '\r' || *jp->p == '\n') {
        jp->p++;
    }
}

static JsonVal *val_new(JsonType type) {
    JsonVal *v = (JsonVal *)calloc(1, sizeof(JsonVal));
    if (v) v->type = type;
    return v;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_hex4(const char *s, unsigned int *out) {
    unsigned int v = 0;
    for (int i = 0; i < 4; i++) {
        int d = hex_val(s[i]);
        if (d < 0) return false;
        v = (v << 4) | (unsigned int)d;
    }
    *out = v;
    return true;
}

static bool buf_push(char **buf, size_t *len, size_t *cap, char ch) {
    if (*len + 2 > *cap) {
        size_t ncap = (*cap == 0) ? 64 : (*cap * 2);
        char *nb = (char *)realloc(*buf, ncap);
        if (!nb) return false;
        *buf = nb;
        *cap = ncap;
    }
    (*buf)[(*len)++] = ch;
    (*buf)[*len] = '\0';
    return true;
}

static bool buf_push_utf8(char **buf, size_t *len, size_t *cap, unsigned int cp) {
    if (cp < 0x80) {
        return buf_push(buf, len, cap, (char)cp);
    } else if (cp < 0x800) {
        return buf_push(buf, len, cap, (char)(0xC0 | (cp >> 6))) &&
               buf_push(buf, len, cap, (char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        return buf_push(buf, len, cap, (char)(0xE0 | (cp >> 12))) &&
               buf_push(buf, len, cap, (char)(0x80 | ((cp >> 6) & 0x3F))) &&
               buf_push(buf, len, cap, (char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        return buf_push(buf, len, cap, (char)(0xF0 | (cp >> 18))) &&
               buf_push(buf, len, cap, (char)(0x80 | ((cp >> 12) & 0x3F))) &&
               buf_push(buf, len, cap, (char)(0x80 | ((cp >> 6) & 0x3F))) &&
               buf_push(buf, len, cap, (char)(0x80 | (cp & 0x3F)));
    }
    return true;
}

static char *parse_string_raw(JsonParser *jp) {
    if (*jp->p != '"') return NULL;
    jp->p++;
    char *buf = (char *)malloc(64);
    if (!buf) return NULL;
    size_t len = 0, cap = 64;
    buf[0] = '\0';

    while (*jp->p) {
        char c = *jp->p++;
        if (c == '"') return buf;
        if (c == '\\') {
            char e = *jp->p++;
            if (!e) { free(buf); return NULL; }
            switch (e) {
                case '"':  if (!buf_push(&buf, &len, &cap, '"'))  { free(buf); return NULL; } break;
                case '\\': if (!buf_push(&buf, &len, &cap, '\\')) { free(buf); return NULL; } break;
                case '/':  if (!buf_push(&buf, &len, &cap, '/'))  { free(buf); return NULL; } break;
                case 'b':  if (!buf_push(&buf, &len, &cap, '\b')) { free(buf); return NULL; } break;
                case 'f':  if (!buf_push(&buf, &len, &cap, '\f')) { free(buf); return NULL; } break;
                case 'n':  if (!buf_push(&buf, &len, &cap, '\n')) { free(buf); return NULL; } break;
                case 'r':  if (!buf_push(&buf, &len, &cap, '\r')) { free(buf); return NULL; } break;
                case 't':  if (!buf_push(&buf, &len, &cap, '\t')) { free(buf); return NULL; } break;
                case 'u': {
                    unsigned int cp = 0;
                    if (!parse_hex4(jp->p, &cp)) { free(buf); return NULL; }
                    jp->p += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && jp->p[0] == '\\' && jp->p[1] == 'u') {
                        unsigned int lo = 0;
                        if (parse_hex4(jp->p + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                            jp->p += 6;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                        }
                    }
                    if (!buf_push_utf8(&buf, &len, &cap, cp)) { free(buf); return NULL; }
                    break;
                }
                default:
                    free(buf);
                    return NULL;
            }
        } else {
            if ((unsigned char)c < 0x20 || !buf_push(&buf, &len, &cap, c)) {
                free(buf);
                return NULL;
            }
        }
    }
    free(buf);
    return NULL;
}

static JsonVal *parse_value(JsonParser *jp);

static JsonVal *parse_array(JsonParser *jp) {
    jp->p++; /* skip '[' */
    JsonVal *arr = val_new(JSON_ARRAY);
    if (!arr) return NULL;
    skip_ws(jp);
    if (*jp->p == ']') {
        jp->p++;
        return arr;
    }
    while (*jp->p) {
        skip_ws(jp);
        JsonVal *item = parse_value(jp);
        if (!item) { json_free(arr); return NULL; }
        if (arr->u.arr.count >= arr->u.arr.cap) {
            size_t ncap = arr->u.arr.cap ? arr->u.arr.cap * 2 : 8;
            JsonVal **ni = (JsonVal **)realloc(arr->u.arr.items, ncap * sizeof(JsonVal *));
            if (!ni) { json_free(item); json_free(arr); return NULL; }
            arr->u.arr.items = ni;
            arr->u.arr.cap = ncap;
        }
        arr->u.arr.items[arr->u.arr.count++] = item;
        skip_ws(jp);
        if (*jp->p == ',') {
            jp->p++;
            continue;
        }
        if (*jp->p == ']') {
            jp->p++;
            return arr;
        }
        json_free(arr);
        return NULL;
    }
    json_free(arr);
    return NULL;
}

static JsonVal *parse_object(JsonParser *jp) {
    jp->p++; /* skip '{' */
    JsonVal *obj = val_new(JSON_OBJECT);
    if (!obj) return NULL;
    skip_ws(jp);
    if (*jp->p == '}') {
        jp->p++;
        return obj;
    }
    while (*jp->p) {
        skip_ws(jp);
        char *key = parse_string_raw(jp);
        if (!key) { json_free(obj); return NULL; }
        skip_ws(jp);
        if (*jp->p != ':') { free(key); json_free(obj); return NULL; }
        jp->p++;
        skip_ws(jp);
        JsonVal *val = parse_value(jp);
        if (!val) { free(key); json_free(obj); return NULL; }

        if (obj->u.obj.count >= obj->u.obj.cap) {
            size_t ncap = obj->u.obj.cap ? obj->u.obj.cap * 2 : 8;
            JsonPair *np = (JsonPair *)realloc(obj->u.obj.pairs, ncap * sizeof(JsonPair));
            if (!np) { free(key); json_free(val); json_free(obj); return NULL; }
            obj->u.obj.pairs = np;
            obj->u.obj.cap = ncap;
        }
        obj->u.obj.pairs[obj->u.obj.count].key = key;
        obj->u.obj.pairs[obj->u.obj.count].val = val;
        obj->u.obj.count++;

        skip_ws(jp);
        if (*jp->p == ',') {
            jp->p++;
            continue;
        }
        if (*jp->p == '}') {
            jp->p++;
            return obj;
        }
        json_free(obj);
        return NULL;
    }
    json_free(obj);
    return NULL;
}

static JsonVal *parse_value(JsonParser *jp) {
    if (jp->depth > JSON_MAX_DEPTH) return NULL;
    skip_ws(jp);
    char c = *jp->p;
    if (!c) return NULL;

    if (c == '{') {
        jp->depth++;
        JsonVal *v = parse_object(jp);
        jp->depth--;
        return v;
    }
    if (c == '[') {
        jp->depth++;
        JsonVal *v = parse_array(jp);
        jp->depth--;
        return v;
    }
    if (c == '"') {
        char *s = parse_string_raw(jp);
        if (!s) return NULL;
        JsonVal *v = val_new(JSON_STRING);
        if (!v) { free(s); return NULL; }
        v->u.str = s;
        return v;
    }
    if (strncmp(jp->p, "true", 4) == 0) {
        jp->p += 4;
        JsonVal *v = val_new(JSON_BOOL);
        if (v) v->u.b = true;
        return v;
    }
    if (strncmp(jp->p, "false", 5) == 0) {
        jp->p += 5;
        JsonVal *v = val_new(JSON_BOOL);
        if (v) v->u.b = false;
        return v;
    }
    if (strncmp(jp->p, "null", 4) == 0) {
        jp->p += 4;
        return val_new(JSON_NULL);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        /* Strictly validate RFC 8259 decimal number syntax so strtod never parses 0x/inf/nan */
        const char *q = jp->p;
        if (*q == '-') q++;
        if (*q == '0') {
            q++;
        } else if (*q >= '1' && *q <= '9') {
            while (*q >= '0' && *q <= '9') q++;
        } else {
            return NULL;
        }
        if (*q == '.') {
            q++;
            if (!(*q >= '0' && *q <= '9')) return NULL;
            while (*q >= '0' && *q <= '9') q++;
        }
        if (*q == 'e' || *q == 'E') {
            q++;
            if (*q == '+' || *q == '-') q++;
            if (!(*q >= '0' && *q <= '9')) return NULL;
            while (*q >= '0' && *q <= '9') q++;
        }
        char *end = NULL;
        double d = strtod(jp->p, &end);
        if (end != q || !isfinite(d)) return NULL;
        jp->p = q;
        JsonVal *v = val_new(JSON_NUMBER);
        if (v) v->u.num = d;
        return v;
    }
    return NULL;
}

JsonVal *json_parse(const char *src) {
    if (!src) return NULL;
    /* Skip UTF-8 BOM if present */
    if ((unsigned char)src[0] == 0xEF &&
        (unsigned char)src[1] == 0xBB &&
        (unsigned char)src[2] == 0xBF) {
        src += 3;
    }
    JsonParser jp = { src, 0 };
    JsonVal *v = parse_value(&jp);
    if (!v) return NULL;
    skip_ws(&jp);
    if (*jp.p != '\0') {
        json_free(v);
        return NULL;
    }
    return v;
}

void json_free(JsonVal *v) {
    if (!v) return;
    switch (v->type) {
        case JSON_STRING:
            free(v->u.str);
            break;
        case JSON_ARRAY:
            for (size_t i = 0; i < v->u.arr.count; i++) json_free(v->u.arr.items[i]);
            free(v->u.arr.items);
            break;
        case JSON_OBJECT:
            for (size_t i = 0; i < v->u.obj.count; i++) {
                free(v->u.obj.pairs[i].key);
                json_free(v->u.obj.pairs[i].val);
            }
            free(v->u.obj.pairs);
            break;
        default:
            break;
    }
    free(v);
}

const JsonVal *json_get(const JsonVal *obj, const char *key) {
    if (!obj || obj->type != JSON_OBJECT || !key) return NULL;
    for (size_t i = 0; i < obj->u.obj.count; i++) {
        if (strcmp(obj->u.obj.pairs[i].key, key) == 0) {
            return obj->u.obj.pairs[i].val;
        }
    }
    return NULL;
}

const JsonVal *json_at(const JsonVal *arr, size_t index) {
    if (!arr || arr->type != JSON_ARRAY || index >= arr->u.arr.count) return NULL;
    return arr->u.arr.items[index];
}

size_t json_len(const JsonVal *v) {
    if (!v) return 0;
    if (v->type == JSON_ARRAY) return v->u.arr.count;
    if (v->type == JSON_OBJECT) return v->u.obj.count;
    return 0;
}

const char *json_as_str(const JsonVal *v) {
    if (!v || v->type != JSON_STRING) return NULL;
    return v->u.str;
}

bool json_as_num(const JsonVal *v, double *out) {
    if (!v || !out) return false;
    if (v->type == JSON_NUMBER && isfinite(v->u.num)) {
        *out = v->u.num;
        return true;
    }
    return false;
}

bool json_as_bool(const JsonVal *v, bool *out) {
    if (!v || !out || v->type != JSON_BOOL) return false;
    *out = v->u.b;
    return true;
}
