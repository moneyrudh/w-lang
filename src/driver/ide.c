// wlang ide-info: what an editor needs to know about a file, as JSON (the language server,
// `wlang lsp`, runs it on every change). The file's text comes on stdin, so what hasn't been
// saved counts; its path says where it is, for its modules.
//
//   { "diagnostics": [ { "file": "/abs/path.w", "line": 3, "message": "..." } ],
//     "symbols": [ { "line": 5, "column": 9, "length": 5, "hover": "x: num",
//                    "definition": { "file": "/abs/path.w", "line": 2, "column": 9 } } ] }
//
// Lines and columns are 1-based; columns count bytes. Symbols are only this file's names: each
// use of a variable, function, pod or field, and each declaration.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver.h"
#include "ast.h"
#include "diagnostics.h"
#include "names.h"
#include "user_types.h"
#include "language/type_registry.h"

static FILE* out;
static bool first_symbol;

// ==================== JSON ====================

// how many bytes the UTF-8 character at c takes, or 0 if it isn't valid UTF-8
static int utf8_length(const unsigned char* c) {
    int length = c[0] < 0x80 ? 1 : (c[0] & 0xE0) == 0xC0 ? 2 : (c[0] & 0xF0) == 0xE0 ? 3 : (c[0] & 0xF8) == 0xF0 ? 4 : 0;
    if (length == 2 && c[0] < 0xC2) return 0;   // overlong
    for (int i = 1; i < length; i++) {
        if ((c[i] & 0xC0) != 0x80) return 0;
    }
    return length;
}

// a JSON string. JSON is UTF-8, so a byte that isn't (a file can have any) becomes U+FFFD
static void json_string(const char* text) {
    fputc('"', out);
    for (const unsigned char* c = (const unsigned char*)text; *c;) {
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

// ==================== what to show ====================

// a type as files write it (shapes.Circle, vec[num])
static char* type_text(DataType type) {
    return diagnostics_display(get_wlang_type_from_enum(type));
}

// a name as files write it: lib.shapes.area -> shapes.area
static char* name_text(const char* name) {
    return diagnostics_display(name);
}

static char* format(const char* fmt, const char* a, const char* b) {
    size_t size = strlen(fmt) + strlen(a) + strlen(b) + 1;
    char* text = malloc(size);
    if (!text) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    snprintf(text, size, fmt, a, b);
    return text;
}

// "name: type"
static char* typed(const char* name, DataType type) {
    char* shown_name = name_text(name);
    char* shown_type = type_text(type);
    char* text = format("%s: %s", shown_name, shown_type);
    free(shown_name);
    free(shown_type);
    return text;
}

// "name: ref type" for a ref parameter, else "name: type"
static char* typed_ref(const char* name, DataType type, bool is_ref) {
    if (!is_ref) return typed(name, type);
    char* shown_name = name_text(name);
    char* shown_type = type_text(type);
    char* text = format("%s: ref %s", shown_name, shown_type);
    free(shown_name);
    free(shown_type);
    return text;
}

// fun name(a: num, b: ref Ball): real (ext fun for C's)
static char* signature(ASTNode* function) {
    char* text = NULL;
    size_t size = 0;
    FILE* s = open_memstream(&text, &size);
    if (!s) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    char* name = name_text(function->data.function.name);
    fprintf(s, "%sfun %s(", function->data.function.c_name ? "ext " : "", name);
    free(name);
    for (Parameter* p = function->data.function.parameters; p; p = p->next) {
        char* type = type_text(p->type);
        fprintf(s, "%s%s: %s%s", p == function->data.function.parameters ? "" : ", ", p->name,
                p->is_ref ? "ref " : "", type);
        free(type);
    }
    fputc(')', s);
    if (function->data.function.return_type != TYPE_ZIL) {
        char* type = type_text(function->data.function.return_type);
        fprintf(s, ": %s", type);
        free(type);
    }
    fclose(s);
    return text;
}

// pod Name, then its fields
static char* pod_text(ASTNode* pod) {
    char* text = NULL;
    size_t size = 0;
    FILE* s = open_memstream(&text, &size);
    if (!s) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    char* name = name_text(pod->data.pod.name);
    fprintf(s, "pod %s", name);
    free(name);
    for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
        char* type = type_text(f->type);
        fprintf(s, "\n    %s: %s", f->name, type);
        free(type);
    }
    fclose(s);
    return text;
}

// ==================== symbols ====================

// one name in this file: where it's written, what it is, and (when known) where it's declared.
// Takes ownership of hover
static void symbol(int line, int column, int length, char* hover, const char* def_module, int def_line, int def_column) {
    if (line <= 0 || column <= 0 || length <= 0 || !hover) {
        free(hover);
        return;
    }
    fprintf(out, "%s\n    { \"line\": %d, \"column\": %d, \"length\": %d, \"hover\": ", first_symbol ? "" : ",",
            line, column, length);
    first_symbol = false;
    json_string(hover);
    free(hover);
    if (def_line > 0) {
        char* file = module_source_path(def_module);
        fputs(", \"definition\": { \"file\": ", out);
        json_string(file ? file : "");
        fprintf(out, ", \"line\": %d, \"column\": %d }", def_line, def_column);
        free(file);
    }
    fputs(" }", out);
}

// the module a top-level name belongs to (interned), from its qualified name
static const char* module_of(const char* name) {
    char* module = name_module(name);
    const char* interned = name_intern(module);
    free(module);
    return interned;
}

// the written part of a name (speed in lib.util.speed)
static int plain_length(const char* name) {
    const char* dot = strrchr(name, '.');
    return (int)strlen(dot ? dot + 1 : name);
}

static void walk(ASTNode* node);

static void walk_list(ASTNode* list) {
    for (ASTNode* n = list; n; n = n->next) walk(n);
}

static void walk(ASTNode* node) {
    if (!node) return;
    switch (node->type) {
        case NODE_VARIABLE: {
            if (node->data.variable.decl.line == 0) break;   // undefined: its error says so
            int length = node->data.variable.length ? node->data.variable.length : plain_length(node->data.variable.name);
            char* hover = typed_ref(node->data.variable.name, node->expr_type, node->data.variable.is_ref);
            symbol(node->location.line, node->location.column, length, hover, node->data.variable.decl_module,
                   node->data.variable.decl.line, node->data.variable.decl.column);
            break;
        }
        case NODE_FUNCTION_CALL: {
            ASTNode* callee = node->data.function_call.callee;
            int length = node->data.function_call.name_length ? node->data.function_call.name_length
                                                              : plain_length(node->data.function_call.name);
            if (callee && callee->type == NODE_POD_DECL) {
                symbol(node->location.line, node->location.column, length, pod_text(callee),
                       module_of(callee->data.pod.name), callee->data.pod.name_loc.line, callee->data.pod.name_loc.column);
            } else if (callee) {
                symbol(node->location.line, node->location.column, length, signature(callee),
                       module_of(callee->data.function.name), callee->data.function.name_loc.line,
                       callee->data.function.name_loc.column);
            }
            for (int i = 0; i < node->data.function_call.arg_count; i++) walk(node->data.function_call.args[i]);
            break;
        }
        case NODE_FIELD_ACCESS: {
            walk(node->data.field_access.object);
            Parameter* field = node->data.field_access.field_decl;
            ASTNode* pod = node->data.field_access.field_pod;
            const char* name = node->data.field_access.field;
            if (field && pod) {
                symbol(node->location.line, node->location.column, (int)strlen(name), typed(name, field->type),
                       module_of(pod->data.pod.name), field->line, field->column);
            } else if (strcmp(name, "len") == 0 && node->expr_type == TYPE_NUM) {
                symbol(node->location.line, node->location.column, 3, format("len: num%s%s", "", ""), NULL, 0, 0);
            }
            break;
        }
        case NODE_METHOD_CALL: {
            walk(node->data.method_call.object);
            const char* name = node->data.method_call.name;
            DataType item = vec_element_type(node->data.method_call.object->expr_type);
            if (item != TYPE_ERROR) {
                char* item_type = type_text(item);
                bool adds = strcmp(name, "add") == 0 || strcmp(name, "add_front") == 0;
                symbol(node->location.line, node->location.column, (int)strlen(name),
                       format(adds ? "%s(item: %s)" : "%s(): %s", name, item_type), NULL, 0, 0);
                free(item_type);
            }
            for (int i = 0; i < node->data.method_call.arg_count; i++) walk(node->data.method_call.args[i]);
            break;
        }
        case NODE_INDEX:
            walk(node->data.index.object);
            walk(node->data.index.index);
            break;
        case NODE_VEC_LITERAL:
            for (int i = 0; i < node->data.vec_literal.count; i++) walk(node->data.vec_literal.items[i]);
            break;
        case NODE_BINARY_EXPR:
            walk(node->data.binary_expr.left);
            walk(node->data.binary_expr.right);
            break;
        case NODE_UNARY_EXPR:
            walk(node->data.unary_expr.operand);
            break;
        case NODE_VAR_DECLARATION: {
            SourceLocation at = node->data.var_declaration.name_loc;
            walk(node->data.var_declaration.init_expr);
            symbol(at.line, at.column, plain_length(node->data.var_declaration.name),
                   typed(node->data.var_declaration.name, node->data.var_declaration.type),
                   module_of(node->data.var_declaration.name), at.line, at.column);
            break;
        }
        case NODE_ASSIGNMENT: {
            if (node->data.assignment.target_field) {
                walk(node->data.assignment.target_field);
            } else {
                int length = node->data.assignment.target_length ? node->data.assignment.target_length
                                                                 : plain_length(node->data.assignment.target);
                symbol(node->location.line, node->location.column, length,
                       typed_ref(node->data.assignment.target, node->data.assignment.target_type,
                                 node->data.assignment.target_is_ref),
                       node->data.assignment.target_module, node->data.assignment.target_decl.line,
                       node->data.assignment.target_decl.column);
            }
            walk(node->data.assignment.value);
            break;
        }
        case NODE_LOG:
            for (int i = 0; i < node->data.log.arg_count; i++) walk(node->data.log.args[i]);
            break;
        case NODE_RETURN:
            walk(node->data.return_statement.expression);
            break;
        case NODE_IF:
            for (ASTNode* b = node; b; b = b->data.if_statement.else_branch) {
                walk(b->data.if_statement.condition);
                walk_list(b->data.if_statement.body);
            }
            break;
        case NODE_LOOP: {
            walk(node->data.loop_statement.condition);
            walk(node->data.loop_statement.iterable);
            const char* item = node->data.loop_statement.item;
            if (item) {
                SourceLocation at = node->data.loop_statement.item_loc;
                symbol(at.line, at.column, (int)strlen(item), typed(item, node->data.loop_statement.item_type), NULL,
                       0, 0);
            }
            const char* index = node->data.loop_statement.index;
            if (index) {
                SourceLocation at = node->data.loop_statement.index_loc;
                symbol(at.line, at.column, (int)strlen(index), typed(index, TYPE_NUM), NULL, 0, 0);
            }
            walk_list(node->data.loop_statement.body);
            break;
        }
        default:
            break;
    }
}

// this file's own functions, globals and pods (a module's have its name in theirs)
static void walk_program(ASTNode* program) {
    for (ASTNode* pod = program->data.program.pods; pod; pod = pod->next) {
        if (strchr(pod->data.pod.name, '.')) continue;
        SourceLocation at = pod->data.pod.name_loc;
        symbol(at.line, at.column, (int)strlen(pod->data.pod.name), pod_text(pod), NULL, at.line, at.column);
        for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
            symbol(f->line, f->column, (int)strlen(f->name), typed(f->name, f->type), NULL, f->line, f->column);
        }
    }
    for (ASTNode* global = program->data.program.globals; global; global = global->next) {
        if (strchr(global->data.var_declaration.name, '.')) continue;
        walk(global);
    }
    for (ASTNode* f = program->data.program.functions; f; f = f->next) {
        if (strchr(f->data.function.name, '.')) continue;
        SourceLocation at = f->data.function.name_loc;
        symbol(at.line, at.column, (int)strlen(f->data.function.name), signature(f), NULL, at.line, at.column);
        for (Parameter* p = f->data.function.parameters; p; p = p->next) {
            symbol(p->line, p->column, (int)strlen(p->name), typed_ref(p->name, p->type, p->is_ref), NULL, p->line,
                   p->column);
        }
        walk_list(f->data.function.body);
    }
}

// ==================== the output ====================

static const char* analyzed_path;

static void write_diagnostics(void) {
    const Diagnostic* list;
    int count = diagnostics_collected(&list);
    char* main_file = realpath(analyzed_path, NULL);
    fputs("  \"diagnostics\": [", out);
    for (int i = 0; i < count; i++) {
        // a module's errors name its file from the main file's folder (or a standard module's path)
        char* file = NULL;
        if (!list[i].file) {
            file = main_file ? strdup(main_file) : strdup(analyzed_path);
        } else if (list[i].file[0] == '/') {
            file = strdup(list[i].file);
        } else {
            const char* slash = strrchr(analyzed_path, '/');
            size_t size = (slash ? (size_t)(slash - analyzed_path) + 1 : 0) + strlen(list[i].file) + 1;
            char* joined = malloc(size);
            if (joined) snprintf(joined, size, "%.*s%s", slash ? (int)(slash - analyzed_path) + 1 : 0, analyzed_path, list[i].file);
            file = joined ? realpath(joined, NULL) : NULL;
            if (!file) file = joined; else free(joined);
        }
        fprintf(out, "%s\n    { \"file\": ", i ? "," : "");
        json_string(file ? file : "");
        fprintf(out, ", \"line\": %d, \"message\": ", list[i].line);
        json_string(list[i].message);
        fputs(" }", out);
        free(file);
    }
    fputs(count ? "\n  ]" : "]", out);
    free(main_file);
}

static bool symbols_written = false;

static void inspect(ASTNode* program, void* data) {
    (void)data;
    fputs("{\n  \"symbols\": [", out);
    first_symbol = true;
    walk_program(program);
    fputs(first_symbol ? "],\n" : "\n  ],\n", out);
    symbols_written = true;
}

// too many errors: the process ends, but what's known still goes out
static void before_exit(void) {
    if (!symbols_written) fputs("{\n  \"symbols\": [],\n", out);
    write_diagnostics();
    fputs("\n}\n", out);
    fflush(out);
}

int ide_info(const char* path, FILE* source_in, FILE* output) {
    // the file's text, as it is in the editor
    char* source = NULL;
    size_t length = 0;
    FILE* buffer = open_memstream(&source, &length);
    if (!buffer) return 1;
    char chunk[4096];
    size_t got;
    while ((got = fread(chunk, 1, sizeof(chunk), source_in)) > 0) fwrite(chunk, 1, got, buffer);
    fclose(buffer);

    out = output;
    analyzed_path = path;
    diagnostics_collect(before_exit);
    analyze(path, source, inspect, NULL);
    if (!symbols_written) fputs("{\n  \"symbols\": [],\n", out);
    write_diagnostics();
    fputs("\n}\n", out);
    free(source);
    return 0;
}
