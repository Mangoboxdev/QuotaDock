#ifndef JSON_MIN_H
#define JSON_MIN_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    JSON_NULL = 0,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonType;

typedef struct JsonVal JsonVal;

typedef struct {
    char    *key;
    JsonVal *val;
} JsonPair;

struct JsonVal {
    JsonType type;
    union {
        bool   b;
        double num;
        char  *str;
        struct {
            JsonVal **items;
            size_t    count;
            size_t    cap;
        } arr;
        struct {
            JsonPair *pairs;
            size_t    count;
            size_t    cap;
        } obj;
    } u;
};

JsonVal       *json_parse(const char *src);
void           json_free(JsonVal *v);

const JsonVal *json_get(const JsonVal *obj, const char *key);
const JsonVal *json_at(const JsonVal *arr, size_t index);
size_t         json_len(const JsonVal *v);

const char    *json_as_str(const JsonVal *v);
bool           json_as_num(const JsonVal *v, double *out);
bool           json_as_bool(const JsonVal *v, bool *out);

#endif /* JSON_MIN_H */
