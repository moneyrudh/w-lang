#ifndef WLANG_JSON_H
#define WLANG_JSON_H

#include <stdbool.h>
#include <stdio.h>

// A small JSON reader and writer, for the language server (wlang lsp): it reads the editor's
// messages and wlang ide-info's output. Values are a tree; json_free frees one.

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } JsonType;

typedef struct JsonValue {
    JsonType type;
    bool boolean;
    double number;
    char* string;                 // JSON_STRING: UTF-8, NUL-terminated (a \u0000 ends it early)
    struct JsonValue** items;     // JSON_ARRAY: values; JSON_OBJECT: values of keys[i]
    char** keys;                  // JSON_OBJECT
    int count;
} JsonValue;

// the value in text[0..length), or NULL if it isn't valid JSON (or nests past 512 levels)
JsonValue* json_parse(const char* text, size_t length);
void json_free(JsonValue* value);

// an object's member (NULL if it's not an object or has none by that name)
JsonValue* json_get(const JsonValue* object, const char* key);
// a member's string / number, or the fallback when it isn't one
const char* json_get_string(const JsonValue* object, const char* key);
double json_get_number(const JsonValue* object, const char* key, double fallback);

// writes text as a JSON string (quotes and escapes; bytes that aren't UTF-8 become U+FFFD)
void json_write_string(FILE* out, const char* text);

#endif
