#include <stdlib.h>
#include <string.h>

#include "util/json.h"

#define MAX_DEPTH 512

typedef struct {
    const char* p;
    const char* end;
    int depth;
} Reader;

static void* allocate(size_t size) {
    void* memory = calloc(1, size);
    if (!memory) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    return memory;
}

static void skip_space(Reader* r) {
    while (r->p < r->end && (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' || *r->p == '\r')) r->p++;
}

static bool take(Reader* r, const char* word) {
    size_t length = strlen(word);
    if ((size_t)(r->end - r->p) < length || strncmp(r->p, word, length) != 0) return false;
    r->p += length;
    return true;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// four hex digits after \u, or -1
static long read_hex4(Reader* r) {
    if (r->end - r->p < 4) return -1;
    long value = 0;
    for (int i = 0; i < 4; i++) {
        int digit = hex_digit(r->p[i]);
        if (digit < 0) return -1;
        value = value * 16 + digit;
    }
    r->p += 4;
    return value;
}

static void put_utf8(char** out, unsigned long cp) {
    char* o = *out;
    if (cp < 0x80) {
        *o++ = (char)cp;
    } else if (cp < 0x800) {
        *o++ = (char)(0xC0 | (cp >> 6));
        *o++ = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        *o++ = (char)(0xE0 | (cp >> 12));
        *o++ = (char)(0x80 | ((cp >> 6) & 0x3F));
        *o++ = (char)(0x80 | (cp & 0x3F));
    } else {
        *o++ = (char)(0xF0 | (cp >> 18));
        *o++ = (char)(0x80 | ((cp >> 12) & 0x3F));
        *o++ = (char)(0x80 | ((cp >> 6) & 0x3F));
        *o++ = (char)(0x80 | (cp & 0x3F));
    }
    *out = o;
}

// a string, after its opening quote: malloc'd (its length in *length), or NULL
static char* read_string(Reader* r, size_t* length) {
    // the decoded text is never longer than the escaped one, which ends at the next quote that
    // isn't escaped (allocating only that much keeps a long input linear)
    const char* start = r->p;
    const char* close = start;
    while (close < r->end && *close != '"') close += *close == '\\' ? 2 : 1;
    if (close > r->end) close = r->end;
    char* text = allocate((size_t)(close - start) + 1);
    char* o = text;
    while (r->p < r->end && *r->p != '"') {
        unsigned char c = (unsigned char)*r->p;
        if (c < 0x20) break;   // control characters must be escaped
        if (c != '\\') {
            *o++ = *r->p++;
            continue;
        }
        r->p++;
        if (r->p >= r->end) break;
        char e = *r->p++;
        switch (e) {
            case '"': *o++ = '"'; break;
            case '\\': *o++ = '\\'; break;
            case '/': *o++ = '/'; break;
            case 'b': *o++ = '\b'; break;
            case 'f': *o++ = '\f'; break;
            case 'n': *o++ = '\n'; break;
            case 'r': *o++ = '\r'; break;
            case 't': *o++ = '\t'; break;
            case 'u': {
                long cp = read_hex4(r);
                if (cp < 0) goto bad;
                if (cp >= 0xD800 && cp <= 0xDBFF) {   // a surrogate pair
                    long low = (r->end - r->p >= 2 && r->p[0] == '\\' && r->p[1] == 'u') ? (r->p += 2, read_hex4(r)) : -1;
                    if (low < 0xDC00 || low > 0xDFFF) goto bad;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    goto bad;
                }
                put_utf8(&o, (unsigned long)cp);
                break;
            }
            default:
                goto bad;
        }
    }
    if (r->p >= r->end || *r->p != '"') goto bad;
    r->p++;
    *o = '\0';
    if (length) *length = (size_t)(o - text);
    return text;
bad:
    free(text);
    return NULL;
}

static JsonValue* read_value(Reader* r);

static void add_item(JsonValue* v, JsonValue* item, char* key) {
    if ((v->count & (v->count - 1)) == 0) {   // 0, 1, 2, 4, 8 ...: grow
        int capacity = v->count ? v->count * 2 : 1;
        v->items = realloc(v->items, sizeof(JsonValue*) * (size_t)capacity);
        if (v->type == JSON_OBJECT) v->keys = realloc(v->keys, sizeof(char*) * (size_t)capacity);
        if (!v->items || (v->type == JSON_OBJECT && !v->keys)) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
    }
    v->items[v->count] = item;
    if (v->type == JSON_OBJECT) v->keys[v->count] = key;
    v->count++;
}

static JsonValue* read_value(Reader* r) {
    skip_space(r);
    if (r->p >= r->end) return NULL;
    JsonValue* v = allocate(sizeof(JsonValue));
    char c = *r->p;
    if (c == '{' || c == '[') {
        if (++r->depth > MAX_DEPTH) goto bad;
        bool object = c == '{';
        v->type = object ? JSON_OBJECT : JSON_ARRAY;
        r->p++;
        skip_space(r);
        if (r->p < r->end && *r->p == (object ? '}' : ']')) {
            r->p++;
            r->depth--;
            return v;
        }
        while (1) {
            char* key = NULL;
            if (object) {
                skip_space(r);
                if (r->p >= r->end || *r->p != '"') goto bad;
                r->p++;
                key = read_string(r, NULL);
                if (!key) goto bad;
                skip_space(r);
                if (r->p >= r->end || *r->p != ':') {
                    free(key);
                    goto bad;
                }
                r->p++;
            }
            JsonValue* item = read_value(r);
            if (!item) {
                free(key);
                goto bad;
            }
            add_item(v, item, key);
            skip_space(r);
            if (r->p < r->end && *r->p == ',') {
                r->p++;
                continue;
            }
            if (r->p < r->end && *r->p == (object ? '}' : ']')) {
                r->p++;
                break;
            }
            goto bad;
        }
        r->depth--;
        return v;
    }
    if (c == '"') {
        r->p++;
        v->type = JSON_STRING;
        v->string = read_string(r, &v->length);
        if (!v->string) goto bad;
        return v;
    }
    if (take(r, "true")) {
        v->type = JSON_BOOL;
        v->boolean = true;
        return v;
    }
    if (take(r, "false")) {
        v->type = JSON_BOOL;
        return v;
    }
    if (take(r, "null")) {
        v->type = JSON_NULL;
        return v;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        // copied out: strtod needs a terminated string
        const char* start = r->p;
        while (r->p < r->end && strchr("+-0123456789.eE", *r->p)) r->p++;
        size_t length = (size_t)(r->p - start);
        char* number = allocate(length + 1);
        memcpy(number, start, length);
        char* stop;
        v->number = strtod(number, &stop);
        bool ok = stop == number + length && length > 0;
        if (!ok) {
            free(number);
            goto bad;
        }
        v->raw = number;
        v->length = length;
        v->type = JSON_NUMBER;
        return v;
    }
bad:
    json_free(v);
    return NULL;
}

JsonValue* json_parse(const char* text, size_t length) {
    Reader r = { text, text + length, 0 };
    JsonValue* v = read_value(&r);
    skip_space(&r);
    if (v && r.p != r.end) {   // something after the value
        json_free(v);
        return NULL;
    }
    return v;
}

void json_free(JsonValue* v) {
    if (!v) return;
    for (int i = 0; i < v->count; i++) {
        json_free(v->items[i]);
        if (v->keys) free(v->keys[i]);
    }
    free(v->items);
    free(v->keys);
    free(v->string);
    free(v->raw);
    free(v);
}

JsonValue* json_get(const JsonValue* object, const char* key) {
    if (!object || object->type != JSON_OBJECT) return NULL;
    for (int i = 0; i < object->count; i++) {
        if (strcmp(object->keys[i], key) == 0) return object->items[i];
    }
    return NULL;
}

const char* json_get_string(const JsonValue* object, const char* key) {
    JsonValue* v = json_get(object, key);
    return v && v->type == JSON_STRING ? v->string : NULL;
}

double json_get_number(const JsonValue* object, const char* key, double fallback) {
    JsonValue* v = json_get(object, key);
    return v && v->type == JSON_NUMBER ? v->number : fallback;
}

// how many bytes the UTF-8 character at c takes, or 0 if it isn't valid UTF-8 (RFC 3629: no
// overlong forms, no surrogates, nothing past U+10FFFF)
static int utf8_length(const unsigned char* c) {
    if (c[0] < 0x80) return 1;
    int length;
    unsigned char low = 0x80, high = 0xBF;   // the second byte's range
    if (c[0] >= 0xC2 && c[0] <= 0xDF) {
        length = 2;
    } else if (c[0] >= 0xE0 && c[0] <= 0xEF) {
        length = 3;
        if (c[0] == 0xE0) low = 0xA0;    // overlong
        if (c[0] == 0xED) high = 0x9F;   // surrogates
    } else if (c[0] >= 0xF0 && c[0] <= 0xF4) {
        length = 4;
        if (c[0] == 0xF0) low = 0x90;    // overlong
        if (c[0] == 0xF4) high = 0x8F;   // past U+10FFFF
    } else {
        return 0;
    }
    if (c[1] < low || c[1] > high) return 0;
    for (int i = 2; i < length; i++) {
        if ((c[i] & 0xC0) != 0x80) return 0;
    }
    return length;
}

int json_get_int(const JsonValue* object, const char* key, int fallback, int low, int high) {
    JsonValue* v = json_get(object, key);
    if (!v || v->type != JSON_NUMBER || !(v->number >= low && v->number <= high)) return fallback;   // (NaN too)
    return (int)v->number;
}

void json_write_string(FILE* out, const char* text) {
    json_write_bytes(out, text, strlen(text));
}

void json_write_bytes(FILE* out, const char* text, size_t total) {
    fputc('"', out);
    const unsigned char* end = (const unsigned char*)text + total;
    for (const unsigned char* c = (const unsigned char*)text; c < end;) {
        if (*c == 0) {
            fputs("\\u0000", out);
            c++;
            continue;
        }
        int length = utf8_length(c);
        if (length == 0) {
            fputs("\\ufffd", out);
            c++;
            continue;
        }
        if (length > 1) {   // one valid UTF-8 character, as it is
            for (int i = 0; i < length; i++) fputc(c[i], out);
            c += length;
            continue;
        }
        switch (*c) {
            case '"':  fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out); break;
            case '\r': fputs("\\r", out); break;
            case '\t': fputs("\\t", out); break;
            default:
                if (*c < 0x20 || *c == 0x7F) fprintf(out, "\\u%04x", *c);
                else fputc(*c, out);
        }
        c++;
    }
    fputc('"', out);
}
