// wlang lsp: a language server (https://microsoft.github.io/language-server-protocol/) for
// editors, over stdin / stdout. It keeps each open file's text and runs `wlang ide-info` on it
// (a fresh process each time: nothing carries over between analyses), keeping the answer to
// publish the file's errors and answer hover and go-to-definition.
//
// A file is analyzed once the messages waiting have been read (several quick edits: one
// analysis, of the last text), and before a hover or definition is answered for it.
//
// Positions: the editor counts lines from 0 and characters in UTF-16 code units; ide-info counts
// lines from 1 and columns in bytes from 1. The file's text converts between them.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <poll.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <strings.h>

#include "driver.h"
#include "util/json.h"

extern char** environ;

#define MAX_MESSAGE (64 * 1024 * 1024)   // nothing an editor sends is this big: it's skipped
#define MAX_LINES 10000000                // a position past this is no position

// ==================== reading messages ====================

// stdin, read through a buffer of our own: whether more is waiting can then be told
static char in[65536];
static size_t in_start = 0, in_end = 0;

static int next_byte(void) {
    if (in_start == in_end) {
        ssize_t got;
        do {
            got = read(STDIN_FILENO, in, sizeof(in));
        } while (got < 0 && errno == EINTR);
        if (got <= 0) return -1;
        in_start = 0;
        in_end = (size_t)got;
    }
    return (unsigned char)in[in_start++];
}

static bool input_waiting(void) {
    if (in_start < in_end) return true;
    struct pollfd p = { STDIN_FILENO, POLLIN, 0 };
    return poll(&p, 1, 0) > 0;
}

// one header line (without its line end) into line; false at the end of input
static bool read_header_line(char* line, size_t size) {
    size_t n = 0;
    int c;
    while ((c = next_byte()) != -1 && c != '\n') {
        if (n + 1 < size) line[n++] = (char)c;   // (a longer line is cut: no header we read is long)
    }
    if (n > 0 && line[n - 1] == '\r') n--;
    line[n] = '\0';
    return c != -1;
}

// the next message's body (malloc'd, NUL-terminated), or NULL at the end of input. A message
// without a usable Content-Length, or too big, is skipped
static char* read_message(size_t* length_out) {
    while (1) {
        long length = -1;
        bool any_header = false;
        char line[1024];
        while (1) {
            if (!read_header_line(line, sizeof(line))) return NULL;
            if (line[0] == '\0') {
                if (any_header) break;
                continue;   // a blank line before any header
            }
            any_header = true;
            if (strncasecmp(line, "Content-Length:", 15) == 0) length = strtol(line + 15, NULL, 10);
        }
        if (length < 0) continue;   // no length: the headers are dropped, the next ones read
        char* body = length <= MAX_MESSAGE ? malloc((size_t)length + 1) : NULL;
        for (long i = 0; i < length; i++) {
            int c = next_byte();
            if (c == -1) {
                free(body);
                return NULL;
            }
            if (body) body[i] = (char)c;
        }
        if (!body) continue;   // too big: read and dropped
        body[length] = '\0';
        *length_out = (size_t)length;
        return body;
    }
}

// ==================== writing messages ====================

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

// an id exactly as the request had it (a number as written, or a string)
static void write_id(FILE* out, JsonValue* id) {
    if (id && id->type == JSON_STRING) {
        json_write_string(out, id->string);
    } else if (id && id->type == JSON_NUMBER && id->raw) {
        fputs(id->raw, out);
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

// line `line` (0-based) of text (NULs are text: its length says where it ends), and the line's
// length in bytes
static const char* line_of(const char* text, size_t text_length, int line, size_t* length) {
    const char* p = text;
    const char* end = text + text_length;
    for (int i = 0; i < line && p; i++) {
        p = memchr(p, '\n', (size_t)(end - p));
        if (p) p++;
    }
    if (!p) {
        *length = 0;
        return "";
    }
    const char* newline = memchr(p, '\n', (size_t)(end - p));
    *length = newline ? (size_t)(newline - p) : (size_t)(end - p);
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

static bool same_file(const char* a, const char* b) {
    if (strcmp(a, b) == 0) return true;
    char* ra = realpath(a, NULL);
    char* rb = realpath(b, NULL);
    bool same = ra && rb && strcmp(ra, rb) == 0;
    free(ra);
    free(rb);
    return same;
}

// ==================== open files ====================

typedef struct {
    char* uri;
    char* path;
    char* text;
    size_t length;
    bool dirty;          // changed since its last analysis
    JsonValue* info;     // the last analysis that worked (NULL: none yet)
    char* failure;       // why the last one didn't (NULL: it did)
} Document;

static Document* documents = NULL;
static int document_count = 0;
static char* wlang_path = NULL;   // this program: ide-info is it too

static Document* find_document(const char* uri) {
    for (int i = 0; uri && i < document_count; i++) {
        if (strcmp(documents[i].uri, uri) == 0) return &documents[i];
    }
    return NULL;
}

static Document* document_of(JsonValue* params) {
    return find_document(json_get_string(json_get(params, "textDocument"), "uri"));
}

static char* message_of(const char* format, int value) {
    char* text = NULL;
    size_t size = 0;
    FILE* m = open_memstream(&text, &size);
    if (!m) return NULL;
    fprintf(m, format, value);
    fclose(m);
    return text;
}

// runs `wlang ide-info path` with the text on its stdin: its JSON, or NULL with *failure saying why
static JsonValue* run_ide_info(const char* path, const char* text, size_t text_length, char** failure) {
    *failure = NULL;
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
        *failure = message_of("couldn't start wlang (error %d)", spawned);
        return NULL;
    }

    // ide-info reads all its input before it writes anything, so writing first can't deadlock.
    // (A child that dies early: the write fails with EPIPE, as SIGPIPE is ignored)
    size_t left = text_length;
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
    char chunk[65536];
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
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}

    JsonValue* info = output && WIFEXITED(status) && WEXITSTATUS(status) == 0 ? json_parse(output, length) : NULL;
    free(output);
    if (!info) {
        if (WIFSIGNALED(status)) {
            *failure = message_of("wlang ide-info crashed (signal %d)", WTERMSIG(status));
        } else if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
            *failure = message_of("wlang ide-info failed (exit code %d)", WEXITSTATUS(status));
        } else {
            *failure = message_of("wlang ide-info gave no answer%.0d", 0);
        }
    }
    return info;
}

// ==================== diagnostics ====================

static void write_line_range(FILE* out, Document* doc, int line) {
    size_t length;
    const char* l = line_of(doc->text, doc->length, line, &length);
    fprintf(out, "{\"start\":{\"line\":%d,\"character\":0},\"end\":{\"line\":%d,\"character\":%d}}", line, line,
            bytes_to_utf16(l, length, (int)length));
}

static void write_one_diagnostic(FILE* out, Document* doc, int line, const char* message, bool* first) {
    fputs(*first ? "" : ",", out);
    *first = false;
    fputs("{\"range\":", out);
    write_line_range(out, doc, line);
    fputs(",\"severity\":1,\"source\":\"wlang\",\"message\":", out);
    json_write_string(out, message);
    fputc('}', out);
}

// textDocument/publishDiagnostics: this file's errors on their lines; errors in the modules it
// uses on its first line, saying where they are; an analysis that failed, on its first line
static void write_diagnostics(FILE* out, void* data) {
    Document* doc = data;
    fputs("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":", out);
    json_write_string(out, doc->uri);
    fputs(",\"diagnostics\":[", out);
    bool first = true;
    if (doc->failure) {
        char* text = NULL;
        size_t size = 0;
        FILE* m = open_memstream(&text, &size);
        if (m) {
            fprintf(m, "W couldn't check this file: %s", doc->failure);
            fclose(m);
            write_one_diagnostic(out, doc, 0, text, &first);
            free(text);
        }
    }
    JsonValue* list = doc->failure ? NULL : json_get(doc->info, "diagnostics");
    for (int i = 0; list && list->type == JSON_ARRAY && i < list->count; i++) {
        JsonValue* d = list->items[i];
        const char* file = json_get_string(d, "file");
        const char* message = json_get_string(d, "message");
        int line = json_get_int(d, "line", 1, 0, MAX_LINES);
        if (!message) continue;
        bool here = !file || same_file(file, doc->path);
        if (here) {
            write_one_diagnostic(out, doc, line > 0 ? line - 1 : 0, message, &first);
            continue;
        }
        char* text = NULL;
        size_t size = 0;
        FILE* m = open_memstream(&text, &size);
        if (!m) continue;
        fprintf(m, "In %s on line %d: %s", file, line, message);
        fclose(m);
        write_one_diagnostic(out, doc, 0, text, &first);
        free(text);
    }
    fputs("]}}", out);
}

// analyzes a changed file and publishes its errors (a failed analysis keeps the last answer
// for hovers, and says so)
static void analyze_document(Document* doc) {
    if (!doc->dirty) return;
    doc->dirty = false;
    char* failure;
    JsonValue* info = run_ide_info(doc->path, doc->text, doc->length, &failure);
    free(doc->failure);
    doc->failure = failure;
    if (info) {
        json_free(doc->info);
        doc->info = info;
    }
    send(write_diagnostics, doc);
}

static void analyze_changed(void) {
    for (int i = 0; i < document_count; i++) analyze_document(&documents[i]);
}

// ==================== hover and definition ====================

// the symbol under a position (0-based line, UTF-16 character), or NULL
static JsonValue* symbol_at(Document* doc, int line, int character) {
    if (line < 0 || character < 0) return NULL;
    size_t length;
    const char* text = line_of(doc->text, doc->length, line, &length);
    int column = utf16_to_bytes(text, length, character) + 1;   // ide-info's 1-based bytes
    JsonValue* symbols = json_get(doc->info, "symbols");
    for (int i = 0; symbols && symbols->type == JSON_ARRAY && i < symbols->count; i++) {
        JsonValue* s = symbols->items[i];
        int l = json_get_int(s, "line", 0, 0, MAX_LINES);
        int c = json_get_int(s, "column", 0, 0, MAX_LINES);
        int n = json_get_int(s, "length", 0, 0, MAX_LINES);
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
    int line = json_get_int(s, "line", 1, 1, MAX_LINES) - 1;
    int column = json_get_int(s, "column", 1, 1, MAX_LINES) - 1;
    int length = json_get_int(s, "length", 0, 0, MAX_LINES);
    size_t line_length;
    const char* text = line_of(doc->text, doc->length, line, &line_length);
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

// a file's text: an open file's (what the editor has), else the disk's; its length in *length
static char* text_of(const char* path, size_t* length) {
    for (int i = 0; i < document_count; i++) {
        if (same_file(documents[i].path, path)) {
            *length = documents[i].length;
            char* copy = malloc(documents[i].length + 1);
            if (copy) memcpy(copy, documents[i].text, documents[i].length + 1);
            return copy;
        }
    }
    FILE* f = fopen(path, "r");
    if (!f) return NULL;
    char* text = NULL;
    FILE* t = open_memstream(&text, length);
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
    int line = json_get_int(def, "line", 1, 1, MAX_LINES) - 1;
    int column = json_get_int(def, "column", 1, 1, MAX_LINES) - 1;
    size_t text_length = 0;
    char* text = text_of(file, &text_length);
    int character = column;
    if (text) {
        size_t length;
        const char* l = line_of(text, text_length, line, &length);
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

static void set_text(Document* doc, JsonValue* text) {
    char* copy = malloc(text->length + 1);
    if (!copy) return;
    memcpy(copy, text->string, text->length + 1);
    free(doc->text);
    doc->text = copy;
    doc->length = text->length;
    doc->dirty = true;
}

static void open_document(JsonValue* params) {
    JsonValue* item = json_get(params, "textDocument");
    const char* uri = json_get_string(item, "uri");
    JsonValue* text = json_get(item, "text");
    if (!uri || !text || text->type != JSON_STRING) return;
    Document* doc = find_document(uri);
    if (!doc) {
        Document* grown = realloc(documents, sizeof(Document) * (size_t)(document_count + 1));
        if (!grown) return;
        documents = grown;
        doc = &documents[document_count++];
        memset(doc, 0, sizeof(*doc));
        doc->uri = strdup(uri);
        doc->path = uri_to_path(uri);
        // a buffer that isn't a file (untitled:Untitled-1): a path from here, as ide-info makes it
        if (doc->path[0] != '/') {
            char folder[4096];
            if (getcwd(folder, sizeof(folder))) {
                size_t size = strlen(folder) + strlen(doc->path) + 2;
                char* absolute = malloc(size);
                if (absolute) {
                    snprintf(absolute, size, "%s/%s", folder, doc->path);
                    free(doc->path);
                    doc->path = absolute;
                }
            }
        }
    }
    set_text(doc, text);
}

static void change_document(JsonValue* params) {
    Document* doc = document_of(params);
    JsonValue* changes = json_get(params, "contentChanges");
    if (!doc || !changes || changes->type != JSON_ARRAY || changes->count == 0) return;
    // full sync: the last change is the whole text
    JsonValue* text = json_get(changes->items[changes->count - 1], "text");
    if (text && text->type == JSON_STRING) set_text(doc, text);
}

static void close_document(JsonValue* params) {
    Document* doc = document_of(params);
    if (!doc) return;
    // its errors go away with it
    json_free(doc->info);
    doc->info = NULL;
    free(doc->failure);
    doc->failure = NULL;
    send(write_diagnostics, doc);
    free(doc->uri);
    free(doc->path);
    free(doc->text);
    *doc = documents[--document_count];
}

static void answer(JsonValue* id, JsonValue* params, void (*write)(FILE*, void*)) {
    Document* doc = document_of(params);
    if (doc) analyze_document(doc);   // what it says now, not before the last change
    JsonValue* position = json_get(params, "position");
    JsonValue* symbol = doc ? symbol_at(doc, json_get_int(position, "line", -1, 0, MAX_LINES),
                                        json_get_int(position, "character", -1, 0, MAX_LINES)) : NULL;
    if (!symbol) {
        reply(id, "null");
        return;
    }
    Answer a = { id, doc, symbol };
    send(write, &a);
}

int lsp_main(void) {
    // a child that dies before reading its input mustn't take the server with it
    signal(SIGPIPE, SIG_IGN);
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
        if (!message || message->type != JSON_OBJECT) {
            reply_error(NULL, -32700, "the message isn't a JSON object");
            json_free(message);
            continue;
        }
        JsonValue* method_value = json_get(message, "method");
        const char* method = method_value && method_value->type == JSON_STRING ? method_value->string : NULL;
        JsonValue* id = json_get(message, "id");
        bool is_request = id && (id->type == JSON_NUMBER || id->type == JSON_STRING);   // (else a notification: no answer)
        JsonValue* params = json_get(message, "params");
        if (!method) {
            // a response to something we never asked, or a request without a method
            if (method_value && is_request) reply_error(id, -32600, "the method isn't a string");
        } else if (strcmp(method, "initialize") == 0) {
            if (is_request) reply(id, CAPABILITIES);
        } else if (strcmp(method, "shutdown") == 0) {
            shut_down = true;
            if (is_request) reply(id, "null");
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
            if (is_request) answer(id, params, write_hover);
        } else if (strcmp(method, "textDocument/definition") == 0) {
            if (is_request) answer(id, params, write_definition);
        } else if (is_request) {
            reply_error(id, -32601, "not supported");
        }
        json_free(message);
        // nothing more waiting: analyze what changed (several quick edits make one analysis)
        if (!input_waiting()) analyze_changed();
    }

    for (int i = 0; i < document_count; i++) {
        free(documents[i].uri);
        free(documents[i].path);
        free(documents[i].text);
        free(documents[i].failure);
        json_free(documents[i].info);
    }
    free(documents);
    free(wlang_path);
    return shut_down ? 0 : 1;
}
