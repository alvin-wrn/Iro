/* JSON reader (into an arena) and writer (into a string buffer). */
#ifndef IRO_CORE_JSON_H
#define IRO_CORE_JSON_H

#include "core/str.h"

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUM, JSON_STR, JSON_ARR, JSON_OBJ } JsonType;

typedef struct Json Json;
struct Json {
    JsonType type;
    int count;              /* children */
    const char *key;        /* inside an object */
    const char *str;
    double num;             /* also 0 / 1 for booleans */
    Json *child, *next;
};

typedef struct { Arena arena; Json *root; } JsonDoc;

bool json_parse(JsonDoc *d, const char *text, size_t n);
void json_free(JsonDoc *d);

/* All accept NULL and wrong types, and then answer with the default. */
const Json *json_get(const Json *obj, const char *key);
const char *json_str(const Json *obj, const char *key, const char *def);
double json_num(const Json *obj, const char *key, double def);
bool json_bool(const Json *obj, const char *key, bool def);
#define json_each(it, parent) for (const Json *it = (parent) ? (parent)->child : NULL; it; it = it->next)

/* Writer: key is NULL inside arrays and for the root. */
typedef struct { StrBuf sb; int depth; bool comma; } JsonOut;
void jw_begin(JsonOut *w, const char *key, char bracket);   /* '{' or '[' */
void jw_end(JsonOut *w, char bracket);                      /* '}' or ']' */
void jw_str(JsonOut *w, const char *key, const char *v);
void jw_num(JsonOut *w, const char *key, double v);
void jw_bool(JsonOut *w, const char *key, bool v);

#endif
