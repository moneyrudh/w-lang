// util/json.c: what the language server reads (an editor's messages, ide-info's answers) and
// writes. Built with AddressSanitizer + UBSan, so a bad read or cast fails it too.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util/json.h"

static int failed = 0, checked = 0;

#define CHECK(cond, what) do { checked++; if (!(cond)) { failed++; printf("FAIL  json: %s\n", what); } } while (0)

static JsonValue* parse(const char* text) {
    return json_parse(text, strlen(text));
}

// text -> json_write_bytes -> json_parse gives text back
static void round_trip(const char* text, size_t length, const char* what) {
    char* written = NULL;
    size_t size = 0;
    FILE* out = open_memstream(&written, &size);
    json_write_bytes(out, text, length);
    fclose(out);
    JsonValue* v = json_parse(written, size);
    CHECK(v && v->type == JSON_STRING && v->length == length && memcmp(v->string, text, length) == 0, what);
    json_free(v);
    free(written);
}

int main(void) {
    JsonValue* v = parse("{\"a\": [1, -2.5e3, true, false, null, \"x\"], \"b\": {}}");
    CHECK(v && v->type == JSON_OBJECT && v->count == 2, "an object");
    JsonValue* a = json_get(v, "a");
    CHECK(a && a->type == JSON_ARRAY && a->count == 6, "an array in it");
    CHECK(a && a->items[1]->number == -2500 && strcmp(a->items[1]->raw, "-2.5e3") == 0, "a number keeps how it was written");
    CHECK(a && a->items[2]->boolean && !a->items[3]->boolean && a->items[4]->type == JSON_NULL, "true, false, null");
    CHECK(json_get_string(a ? a->items[5] : NULL, "x") == NULL, "a member of something that isn't an object");
    json_free(v);

    v = parse("\"tab\\t quote\\\" slash\\/ \\u00e9 \\ud83d\\ude00 nul\\u0000end\"");
    static const char expected[] = "tab\t quote\" slash/ \xc3\xa9 \xf0\x9f\x98\x80 nul\0end";
    size_t expected_length = sizeof(expected) - 1;   // (counted by the compiler, NUL included)
    CHECK(v && v->type == JSON_STRING && v->length == expected_length && memcmp(v->string, expected, expected_length) == 0,
          "escapes, a surrogate pair, and a NUL inside (with its length)");
    json_free(v);

    // numbers: ints are read only within range (nothing out of range is cast)
    v = parse("{\"big\": 1e300, \"neg\": -5, \"ok\": 42, \"half\": 2.5, \"text\": \"7\"}");
    CHECK(json_get_int(v, "big", -1, 0, 1000) == -1, "1e300 isn't an int");
    CHECK(json_get_int(v, "neg", -1, 0, 1000) == -1, "below the range");
    CHECK(json_get_int(v, "ok", -1, 0, 1000) == 42, "in range");
    CHECK(json_get_int(v, "half", -1, 0, 1000) == 2, "2.5 is read as 2");
    CHECK(json_get_int(v, "text", -1, 0, 1000) == -1, "a string isn't an int");
    CHECK(json_get_int(v, "missing", -1, 0, 1000) == -1, "a missing member");
    json_free(v);

    // not JSON: NULL, never a crash
    const char* bad[] = { "", "{", "[1,", "{\"a\" 1}", "{\"a\":}", "tru", "\"open", "\"\\ud83d\"", "\"\\udc00\"", "\"\\x\"",
                          "01x", "1 2", "{\"a\":1,}", "[1,]", "\"a\nb\"", "\"\\u12\"", "-" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        JsonValue* b = parse(bad[i]);
        char what[64];
        snprintf(what, sizeof(what), "not JSON: %s", bad[i]);
        CHECK(b == NULL, what);
        json_free(b);
    }

    // nesting: 512 deep is fine, deeper isn't
    char deep[2 * 520 + 1];
    for (int depth = 512; depth <= 513; depth++) {
        for (int i = 0; i < depth; i++) deep[i] = '[';
        for (int i = 0; i < depth; i++) deep[depth + i] = ']';
        JsonValue* d = json_parse(deep, (size_t)(2 * depth));
        CHECK(depth == 512 ? d != NULL : d == NULL, depth == 512 ? "512 deep" : "513 deep");
        json_free(d);
    }

    // a long input is read in time linear in its length (each string allocates only itself)
    size_t count = 200000;
    char* many = malloc(count * 4 + 3);
    size_t n = 0;
    many[n++] = '[';
    for (size_t i = 0; i < count; i++) {
        memcpy(many + n, "\"a\",", 4);
        n += 4;
    }
    many[n - 1] = ']';
    v = json_parse(many, n);
    CHECK(v && v->count == (int)count, "200000 strings");
    json_free(v);
    free(many);

    round_trip("plain", 5, "a round trip: plain");
    round_trip("a\0b", 3, "a round trip: a NUL");
    round_trip("\"\\\n\t\x01", 5, "a round trip: escapes and a control character");
    round_trip("\xc3\xa9\xf0\x9f\x98\x80", 6, "a round trip: UTF-8");

    printf("%s  json: %d checks, %d failed\n", failed ? "FAIL" : "ok   ", checked, failed);
    return failed ? 1 : 0;
}
