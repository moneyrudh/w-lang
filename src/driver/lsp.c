// wlang lsp: a language server (https://microsoft.github.io/language-server-protocol/) for
// editors, over stdin / stdout. It keeps each open file's text, and on every change runs
// `wlang ide-info` on it (a fresh process each time: nothing carries over between analyses)
// and keeps the answer, to publish its errors and answer hover and go-to-definition.
//
// Positions: the editor counts lines from 0 and characters in UTF-16 code units; ide-info counts
// lines from 1 and columns in bytes from 1. The file's text converts between them.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <spawn.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <strings.h>

#include "driver.h"
#include "util/json.h"

extern char** environ;

// ==================== messages ====================

// one message's body (malloc'd, NUL-terminated), or NULL at the end of input
static char* read_message(size_t* length_out) {
    long length = -1;
    char header[1024];
    while (fgets(header, sizeof(header), stdin)) {
        if (strcmp(header, "\r\n") == 0 || strcmp(header, "\n") == 0) {
            if (length < 0) continue;   // a blank line before any header: skip it
            break;
        }
        if (strncasecmp(header, "Content-Length:", 15) == 0) length = strtol(header + 15, NULL, 10);
    }
    if (length < 0 || feof(stdin)) return NULL;
    if (length > 64 * 1024 * 1024) return NULL;   // nothing an editor sends is this big
    char* body = malloc((size_t)length + 1);
    if (!body) return NULL;
    if (fread(body, 1, (size_t)length, stdin) != (size_t)length) {
        free(body);
        return NULL;
    }
    body[length] = '\0';
    *length_out = (size_t)length;
    return body;
}

// a message: the JSON written by `write` into a buffer, then sent with its header
static void send(void (*write)(FILE* out, void* data), void* data) {
    char* body = NULL;
    size_t length = 0;
    FILE* out = open_memstream(&body, &length);
    if (!out) return;
    write(out, data);
    fclose(out);
    fprintf(stdout, "Content-Length: %zu\r\n\r\n", length);
    fwrite(body, 1, length, stdout);
    fflush(stdout);
    free(body);
}

// an id as the request had it (a number or a string)
static void write_id(FILE* out, JsonValue* id) {
    if (id && id->type == JSON_STRING) {
        json_write_string(out, id->string);
    } else if (id && id->type == JSON_NUMBER) {
        fprintf(out, "%.0f", id->number);
    } else {
        fputs("null", out);
    }
}

typedef struct {
    JsonValue* id;
    const char* result;   // raw JSON
} Reply;

static void write_reply(FILE* out, void* data) {
    Reply* reply = data;
    fputs("{\"jsonrpc\":\"2.0\",\"id\":", out);
    write_id(out, reply->id);
    fprintf(out, ",\"result\":%s}", reply->result);
}

static void reply(JsonValue* id, const char* result) {
    Reply r = { id, result };
    send(write_reply, &r);
}

typedef struct {
    JsonValue* id;
    int code;
    const char* message;
} ErrorReply;

static void write_error(FILE* out, void* data) {
    ErrorReply* e = data;
    fputs("{\"jsonrpc\":\"2.0\",\"id\":", out);
    write_id(out, e->id);
    fprintf(out, ",\"error\":{\"code\":%d,\"message\":", e->code);
    json_write_string(out, e->message);
    fputs("}}", out);
}

static void reply_error(JsonValue* id, int code, const char* message) {
    ErrorReply e = { id, code, message };
    send(write_error, &e);
}

// ==================== files and uris ====================

// file:///a%20b/c.w -> /a b/c.w (malloc'd); other schemes stay as they are
static char* uri_to_path(const char* uri) {
    const char* p = strncmp(uri, "file://", 7) == 0 ? uri + 7 : uri;
    char* path = malloc(strlen(p) + 1);
    if (!path) exit(1);
    char* o = path;
    for (; *p; p++) {
        if (*p == '%' && p[1] && p[2]) {
            char hex[3] = { p[1], p[2], 0 };
            *o++ = (char)strtol(hex, NULL, 16);
            p += 2;
        } else {
            *o++ = *p;
        }
    }
    *o = '\0';
    return path;
}

static void write_uri(FILE* out, const char* path) {
    // file:// and the path, with what a uri can't hold %-escaped
    char* uri = NULL;
    size_t size = 0;
    FILE* u = open_memstream(&uri, &size);
    if (!u) return;
    fputs("file://", u);
    for (const unsigned char* c = (const unsigned char*)path; *c; c++) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("/-._~", *c)) {
            fputc(*c, u);
        } else {
            fprintf(u, "%%%02X", *c);
        }
    }
    fclose(u);
    json_write_string(out, uri);
    free(uri);
}

// the text of line `line` (0-based) of text, and its length in bytes
static const char* line_of(const char* text, int line, size_t* length) {
    const char* p = text;
    for (int i = 0; i < line && p; i++) {
        p = strchr(p, '\n');
        if (p) p++;
    }
    if (!p) {
        *length = 0;
        return "";
    }
    const char* end = strchr(p, '\n');
    *length = end ? (size_t)(end - p) : strlen(p);
    if (*length > 0 && p[*length - 1] == '\r') (*length)--;
    return p;
}

// UTF-16 code units -> bytes, along one line (and back)
static int utf16_to_bytes(const char* line, size_t length, int units) {
    size_t i = 0;
    int counted = 0;
    while (i < length && counted < units) {
        unsigned char c = (unsigned char)line[i];
        int bytes = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        counted += bytes == 4 ? 2 : 1;
        i += (size_t)bytes;
    }
    return (int)(i > length ? length : i);
}

static int bytes_to_utf16(const char* line, size_t length, int bytes) {
    int units = 0;
    for (size_t i = 0; i < length && (int)i < bytes;) {
        unsigned char c = (unsigned char)line[i];
        int n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        units += n == 4 ? 2 : 1;
        i += (size_t)n;
    }
    return units;
}

// ==================== open files ====================

typedef struct {
    char* uri;
    char* path;
    char* text;
    JsonValue* info;   // ide-info's answer for this text (NULL if it couldn't run)
} Document;

static Document* documents = NULL;
static int document_count = 0;
static char* wlang_path = NULL;   // this program: ide-info is it too

static Document* find_document(const char* uri) {
    for (int i = 0; i < document_count; i++) {
        if (strcmp(documents[i].uri, uri) == 0) return &documents[i];
    }
    return NULL;
}

// runs `wlang ide-info path` with the text on its stdin; its JSON, or NULL
static JsonValue* run_ide_info(const char* path, const char* text) {
    int to_child[2], from_child[2];
    if (pipe(to_child) != 0) return NULL;
    if (pipe(from_child) != 0) {
        close(to_child[0]);
        close(to_child[1]);
        return NULL;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, to_child[0], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, from_child[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, to_child[1]);
    posix_spawn_file_actions_addclose(&actions, from_child[0]);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    char* argv[] = { wlang_path, "ide-info", (char*)path, NULL };
    pid_t pid;
    int spawned = posix_spawn(&pid, wlang_path, &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(to_child[0]);
    close(from_child[1]);
    if (spawned != 0) {
        close(to_child[1]);
        close(from_child[0]);
        return NULL;
    }

    // ide-info reads all its input before it writes anything, so writing first can't deadlock
    size_t left = strlen(text);
    const char* p = text;
    while (left > 0) {
        ssize_t wrote = write(to_child[1], p, left);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) break;
        p += wrote;
        left -= (size_t)wrote;
    }
    close(to_child[1]);

    char* output = NULL;
    size_t length = 0;
    char chunk[8192];
    ssize_t got;
    while ((got = read(from_child[0], chunk, sizeof(chunk))) != 0) {
        if (got < 0) {
            if (errno == EINTR) continue;
            break;
        }
        char* grown = realloc(output, length + (size_t)got + 1);
        if (!grown) break;
        output = grown;
        memcpy(output + length, chunk, (size_t)got);
        length += (size_t)got;
    }
    close(from_child[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    JsonValue* info = output ? json_parse(output, length) : NULL;
    free(output);
    return info;
}

// ==================== diagnostics ====================

typedef struct {
    Document* doc;
} Publish;

static bool same_file(const char* a, const char* b) {
    if (strcmp(a, b) == 0) return true;
    char* ra = realpath(a, NULL);
    char* rb = realpath(b, NULL);
    bool same = ra && rb && strcmp(ra, rb) == 0;
    free(ra);
    free(rb);
    return same;
}

static void write_line_range(FILE* out, const char* text, int line) {
    size_t length;
    const char* l = line_of(text, line, &length);
    fprintf(out, "{\"start\":{\"line\":%d,\"character\":0},\"end\":{\"line\":%d,\"character\":%d}}", line, line,
            bytes_to_utf16(l, length, (int)length));
}

// textDocument/publishDiagnostics: this file's errors on their lines; errors in the modules it
// uses on its first line, saying where they are
static void write_diagnostics(FILE* out, void* data) {
    Document* doc = ((Publish*)data)->doc;
    fputs("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":", out);
    json_write_string(out, doc->uri);
    fputs(",\"diagnostics\":[", out);
    JsonValue* list = json_get(doc->info, "diagnostics");
    bool first = true;
    for (int i = 0; list && list->type == JSON_ARRAY && i < list->count; i++) {
        JsonValue* d = list->items[i];
        const char* file = json_get_string(d, "file");
        const char* message = json_get_string(d, "message");
        int line = (int)json_get_number(d, "line", 1);
        if (!message) continue;
        bool here = file && same_file(file, doc->path);
        fputs(first ? "" : ",", out);
        first = false;
        fputs("{\"range\":", out);
        write_line_range(out, doc->text, here && line > 0 ? line - 1 : 0);
        fputs(",\"severity\":1,\"source\":\"wlang\",\"message\":", out);
        if (here || !file) {
            json_write_string(out, message);
        } else {
            char* text = NULL;
            size_t size = 0;
            FILE* m = open_memstream(&text, &size);
            if (m) {
                fprintf(m, "In %s on line %d: %s", file, line, message);
                fclose(m);
                json_write_string(out, text);
                free(text);
            }
        }
        fputc('}', out);
    }
    fputs("]}}", out);
}

static void analyze_and_publish(Document* doc) {
    json_free(doc->info);
    doc->info = run_ide_info(doc->path, doc->text);
    Publish p = { doc };
    send(write_diagnostics, &p);
}

// ==================== hover and definition ====================

// the symbol under a position (0-based line, UTF-16 character), or NULL
static JsonValue* symbol_at(Document* doc, int line, int character) {
    size_t length;
    const char* text = line_of(doc->text, line, &length);
    int column = utf16_to_bytes(text, length, character) + 1;   // ide-info's 1-based bytes
    JsonValue* symbols = json_get(doc->info, "symbols");
    for (int i = 0; symbols && symbols->type == JSON_ARRAY && i < symbols->count; i++) {
        JsonValue* s = symbols->items[i];
        int l = (int)json_get_number(s, "line", 0);
        int c = (int)json_get_number(s, "column", 0);
        int n = (int)json_get_number(s, "length", 0);
        if (l == line + 1 && c <= column && column < c + n) return s;
    }
    return NULL;
}

typedef struct {
    JsonValue* id;
    Document* doc;
    JsonValue* symbol;
} Answer;

static void write_range_of(FILE* out, Document* doc, JsonValue* s) {
    int line = (int)json_get_number(s, "line", 1) - 1;
    int column = (int)json_get_number(s, "column", 1) - 1;
    int length = (int)json_get_number(s, "length", 0);
    size_t line_length;
    const char* text = line_of(doc->text, line, &line_length);
    fprintf(out, "{\"start\":{\"line\":%d,\"character\":%d},\"end\":{\"line\":%d,\"character\":%d}}", line,
            bytes_to_utf16(text, line_length, column), line, bytes_to_utf16(text, line_length, column + length));
}

static void write_hover(FILE* out, void* data) {
    Answer* a = data;
    fputs("{\"jsonrpc\":\"2.0\",\"id\":", out);
    write_id(out, a->id);
    const char* hover = json_get_string(a->symbol, "hover");
    if (!hover) {
        fputs(",\"result\":null}", out);
        return;
    }
    char* markdown = NULL;
    size_t size = 0;
    FILE* m = open_memstream(&markdown, &size);
    if (!m) return;
    fprintf(m, "```w\n%s\n```", hover);
    fclose(m);
    fputs(",\"result\":{\"contents\":{\"kind\":\"markdown\",\"value\":", out);
    json_write_string(out, markdown);
    free(markdown);
    fputs("},\"range\":", out);
    write_range_of(out, a->doc, a->symbol);
    fputs("}}", out);
}

// the text of a file the definition is in: an open file's (what the editor has), else the disk's
static char* text_of(const char* path) {
    for (int i = 0; i < document_count; i++) {
        if (same_file(documents[i].path, path)) return strdup(documents[i].text);
    }
    FILE* f = fopen(path, "r");
    if (!f) return NULL;
    char* text = NULL;
    size_t size = 0;
    FILE* t = open_memstream(&text, &size);
    if (t) {
        char chunk[8192];
        size_t got;
        while ((got = fread(chunk, 1, sizeof(chunk), f)) > 0) {
            fwrite(chunk, 1, got, t);
            if (got < sizeof(chunk)) break;   // the end (or an error): no more reads
        }
        fclose(t);
    }
    fclose(f);
    return text;
}

static void write_definition(FILE* out, void* data) {
    Answer* a = data;
    fputs("{\"jsonrpc\":\"2.0\",\"id\":", out);
    write_id(out, a->id);
    JsonValue* def = json_get(a->symbol, "definition");
    const char* file = json_get_string(def, "file");
    if (!def || !file || !*file) {
        fputs(",\"result\":null}", out);
        return;
    }
    int line = (int)json_get_number(def, "line", 1) - 1;
    int column = (int)json_get_number(def, "column", 1) - 1;
    char* text = text_of(file);
    int character = column;
    if (text) {
        size_t length;
        const char* l = line_of(text, line, &length);
        character = bytes_to_utf16(l, length, column);
        free(text);
    }
    // a file the editor has open: by its own uri (the same file can have two paths: links)
    const char* open_uri = NULL;
    for (int i = 0; i < document_count && !open_uri; i++) {
        if (same_file(documents[i].path, file)) open_uri = documents[i].uri;
    }
    fputs(",\"result\":{\"uri\":", out);
    if (open_uri) {
        json_write_string(out, open_uri);
    } else {
        write_uri(out, file);
    }
    fprintf(out, ",\"range\":{\"start\":{\"line\":%d,\"character\":%d},\"end\":{\"line\":%d,\"character\":%d}}}}",
            line, character, line, character);
}

// ==================== the server ====================

static const char* const CAPABILITIES =
    "{\"capabilities\":{\"textDocumentSync\":1,\"hoverProvider\":true,\"definitionProvider\":true},"
    "\"serverInfo\":{\"name\":\"wlang\"}}";

static void open_document(JsonValue* params) {
    JsonValue* item = json_get(params, "textDocument");
    const char* uri = json_get_string(item, "uri");
    const char* text = json_get_string(item, "text");
    if (!uri || !text) return;
    Document* doc = find_document(uri);
    if (!doc) {
        Document* grown = realloc(documents, sizeof(Document) * (size_t)(document_count + 1));
        if (!grown) return;
        documents = grown;
        doc = &documents[document_count++];
        doc->uri = strdup(uri);
        doc->path = uri_to_path(uri);
        doc->text = NULL;
        doc->info = NULL;
    }
    free(doc->text);
    doc->text = strdup(text);
    analyze_and_publish(doc);
}

static void change_document(JsonValue* params) {
    const char* uri = json_get_string(json_get(params, "textDocument"), "uri");
    Document* doc = uri ? find_document(uri) : NULL;
    JsonValue* changes = json_get(params, "contentChanges");
    if (!doc || !changes || changes->type != JSON_ARRAY || changes->count == 0) return;
    // full sync: the last change is the whole text
    const char* text = json_get_string(changes->items[changes->count - 1], "text");
    if (!text) return;
    free(doc->text);
    doc->text = strdup(text);
    analyze_and_publish(doc);
}

static void close_document(JsonValue* params) {
    const char* uri = json_get_string(json_get(params, "textDocument"), "uri");
    Document* doc = uri ? find_document(uri) : NULL;
    if (!doc) return;
    // its errors go away with it
    json_free(doc->info);
    doc->info = NULL;
    Publish p = { doc };
    send(write_diagnostics, &p);
    free(doc->uri);
    free(doc->path);
    free(doc->text);
    *doc = documents[--document_count];
}

static void answer(JsonValue* id, JsonValue* params, void (*write)(FILE*, void*)) {
    const char* uri = json_get_string(json_get(params, "textDocument"), "uri");
    Document* doc = uri ? find_document(uri) : NULL;
    JsonValue* position = json_get(params, "position");
    JsonValue* symbol = doc ? symbol_at(doc, (int)json_get_number(position, "line", -1),
                                        (int)json_get_number(position, "character", -1)) : NULL;
    if (!symbol) {
        reply(id, "null");
        return;
    }
    Answer a = { id, doc, symbol };
    send(write, &a);
}

int lsp_main(void) {
    wlang_path = wlang_executable_path();
    if (!wlang_path) {
        fprintf(stderr, "wlang lsp: can't find wlang itself\n");
        return 1;
    }
    bool shut_down = false;
    size_t length;
    char* body;
    while ((body = read_message(&length))) {
        JsonValue* message = json_parse(body, length);
        free(body);
        if (!message) {
            reply_error(NULL, -32700, "the message isn't JSON");
            continue;
        }
        const char* method = json_get_string(message, "method");
        JsonValue* id = json_get(message, "id");
        JsonValue* params = json_get(message, "params");
        if (!method) {
            // a response to something we never asked: nothing to do
        } else if (strcmp(method, "initialize") == 0) {
            reply(id, CAPABILITIES);
        } else if (strcmp(method, "shutdown") == 0) {
            shut_down = true;
            reply(id, "null");
        } else if (strcmp(method, "exit") == 0) {
            json_free(message);
            break;
        } else if (strcmp(method, "textDocument/didOpen") == 0) {
            open_document(params);
        } else if (strcmp(method, "textDocument/didChange") == 0) {
            change_document(params);
        } else if (strcmp(method, "textDocument/didClose") == 0) {
            close_document(params);
        } else if (strcmp(method, "textDocument/hover") == 0) {
            answer(id, params, write_hover);
        } else if (strcmp(method, "textDocument/definition") == 0) {
            answer(id, params, write_definition);
        } else if (id) {
            reply_error(id, -32601, "not supported");
        }
        json_free(message);
    }

    for (int i = 0; i < document_count; i++) {
        free(documents[i].uri);
        free(documents[i].path);
        free(documents[i].text);
        json_free(documents[i].info);
    }
    free(documents);
    free(wlang_path);
    return shut_down ? 0 : 1;
}
