#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

#include "driver.h"
#include "ast.h"
#include "lexer.h"
#include "parser.h"
#include "checker.h"
#include "codegen.h"
#include "diagnostics.h"
#include "user_types.h"
#include "names.h"
#include "language/type_registry.h"
#include "language/token_registry.h"

// ==================== modules ====================

// one file's program: lexed and parsed on its own (the lexer starts fresh for each file)
static ASTNode* parse_file(FILE* input, const char* module) {
    yyin = input;
    parser_set_module(module);
    diagnostics_set_module(module);
    ASTNode* program = parse();
    lexer_cleanup();
    return program;
}

// ==================== where modules are ====================

static char* main_folder = NULL;     // the main file's folder, "" or ending in '/'
static char* stdlib_dir = NULL;      // standard_library_dir(), or NULL

// modules found in the standard library: their files, and C files to compile with them
static struct StdModule { char* id; char* path; } * std_modules = NULL;
static int std_count = 0;
static char** c_sources = NULL;
static int c_source_count = 0;

static bool file_exists(const char* path) {
    return access(path, R_OK) == 0;
}

static char* join3(const char* a, const char* b, const char* c) {
    size_t size = strlen(a) + strlen(b) + strlen(c) + 1;
    char* joined = malloc(size);
    if (!joined) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    snprintf(joined, size, "%s%s%s", a, b, c);
    return joined;
}

static const char* std_module_path(const char* id) {
    for (int i = 0; i < std_count; i++) {
        if (strcmp(std_modules[i].id, id) == 0) return std_modules[i].path;
    }
    return NULL;
}

// a standard module's id (0std.raylib, 0std.sub.x), its file in the standard library
static char* register_std_module(const char* id) {
    if (!stdlib_dir) return NULL;
    const char* rest = id + strlen(STD_MODULE_PREFIX) + 1;   // after "0std."
    char* file = module_file(rest);
    char* path = join3(stdlib_dir, "/", file);
    free(file);
    if (!file_exists(path)) {
        free(path);
        return NULL;
    }
    if (std_module_path(id)) {
        free(path);
        return name_qualified(NULL, id);
    }
    struct StdModule* grown = realloc(std_modules, sizeof(struct StdModule) * (size_t)(std_count + 1));
    if (!grown) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    std_modules = grown;
    std_modules[std_count].id = name_qualified(NULL, id);
    std_modules[std_count].path = path;
    diagnostics_set_module_file(id, path);   // its errors show where it really is
    std_count++;
    return name_qualified(NULL, id);
}

// `use written` from a file in `folder`. In the program's files: the file next to it if there is
// one, else the standard library's (0std.written: every file using it means the same module, and
// no file of the program's can have that id). In a standard module: only the standard library,
// so the program's files can't replace what it uses
static char* resolve_module(const char* folder, const char* written) {
    if (is_std_module(folder)) {
        char* id = name_qualified(folder, written);
        char* found = register_std_module(id);
        free(found);
        return id;
    }
    char* local = name_qualified(folder, written);
    char* local_file = module_file(local);
    char* local_path = join3(main_folder, "", local_file);
    bool here = file_exists(local_path);
    free(local_file);
    free(local_path);
    if (here) return local;

    char* std_id = name_qualified(STD_MODULE_PREFIX, written);
    char* found = register_std_module(std_id);
    free(std_id);
    if (!found) return local;
    free(local);
    return found;
}

// a standard module's C helper: NAME.c next to NAME.w
static void add_c_source(const char* w_path) {
    size_t length = strlen(w_path);
    char* c_path = join3(w_path, "", "");
    c_path[length - 1] = 'c';   // .w -> .c
    if (!file_exists(c_path)) {
        free(c_path);
        return;
    }
    char** grown = realloc(c_sources, sizeof(char*) * (size_t)(c_source_count + 1));
    if (!grown) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    c_sources = grown;
    c_sources[c_source_count++] = c_path;
}

static void forget_module_paths(void) {
    for (int i = 0; i < std_count; i++) {
        free(std_modules[i].id);
        free(std_modules[i].path);
    }
    free(std_modules);
    std_modules = NULL;
    std_count = 0;
    for (int i = 0; i < c_source_count; i++) free(c_sources[i]);
    free(c_sources);
    c_sources = NULL;
    c_source_count = 0;
    free(main_folder);
    main_folder = NULL;
    free(stdlib_dir);
    stdlib_dir = NULL;
    parser_set_resolver(NULL);
}

// a's list, then b's (b is emptied)
static ASTNode* append_list(ASTNode* a, ASTNode** b) {
    ASTNode* joined = a;
    if (!a) {
        joined = *b;
    } else {
        ASTNode* last = a;
        while (last->next) last = last->next;
        last->next = *b;
    }
    *b = NULL;
    return joined;
}

static bool loaded(char** modules, int count, const char* module) {
    for (int i = 0; i < count; i++) {
        if (strcmp(modules[i], module) == 0) return true;
    }
    return false;
}

// every module the program uses, and the ones they use, each file once: their functions,
// globals and pods join the program's (with their module's names, so nothing clashes).
// A module's file is its id's path from the main file's folder: lib.util is lib/util.w
static void load_modules(ASTNode* program, const char* input_path) {
    char* main_path = realpath(input_path, NULL);

    char** modules = NULL;
    int count = 0, capacity = 0;
    UseLine* pending = program->data.program.uses;   // the queue: each file's use lines in turn
    UseLine** queue_end = &program->data.program.uses;
    while (*queue_end) queue_end = &(*queue_end)->next;

    for (UseLine* use = pending; use; use = use->next) {
        if (loaded(modules, count, use->module)) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 8;
            modules = realloc(modules, sizeof(char*) * (size_t)capacity);
            if (!modules) {
                fprintf(stderr, "Out of memory\n");
                exit(1);
            }
        }
        modules[count++] = use->module;
        diagnostics_add_module(use->module);

        char* file = module_file(use->module);
        const char* std_path = std_module_path(use->module);
        char* path = std_path ? join3(std_path, "", "") : join3(main_folder, "", file);
        if (std_path) add_c_source(std_path);
        // the main file itself (`use game` in game.w): it's already the program
        char* resolved = realpath(path, NULL);
        bool is_main = resolved && main_path && strcmp(resolved, main_path) == 0;
        free(resolved);
        if (is_main) {
            diagnostics_set_module(use->from);
            report_error(use->line, "'%s' is the program's main file: it can't be used as a module", use->written);
            free(path);
            free(file);
            continue;
        }
        FILE* input = fopen(path, "r");
        if (!input) {
            diagnostics_set_module(use->from);
            if (stdlib_dir || is_std_module(use->module)) {
                report_error(use->line, "No module '%s': there's no file %s", use->written, file);
            } else {
                report_error(use->line, "No module '%s': there's no file %s (and wlang's standard library "
                             "wasn't found next to it)", use->written, file);
            }
            free(path);
            free(file);
            continue;
        }
        ASTNode* module = parse_file(input, use->module);
        fclose(input);
        free(path);
        free(file);
        if (!module) continue;

        program->data.program.functions = append_list(program->data.program.functions, &module->data.program.functions);
        program->data.program.globals = append_list(program->data.program.globals, &module->data.program.globals);
        program->data.program.pods = append_list(program->data.program.pods, &module->data.program.pods);
        // its ext lib lines join the program's
        ExtLibrary** end = &program->data.program.libraries;
        while (*end) end = &(*end)->next;
        *end = module->data.program.libraries;
        module->data.program.libraries = NULL;
        // its use lines go to the end of the queue
        *queue_end = module->data.program.uses;
        module->data.program.uses = NULL;
        while (*queue_end) queue_end = &(*queue_end)->next;
        free_ast(module);
    }
    free(modules);
    free(main_path);
}

void libraries_free(Libraries* libraries) {
    for (int i = 0; i < libraries->count; i++) free(libraries->names[i]);
    free(libraries->names);
    libraries->names = NULL;
    libraries->count = 0;
}

// each library once
static void collect_libraries(ASTNode* program, Libraries* libraries) {
    libraries->names = NULL;
    libraries->count = 0;
    for (ExtLibrary* l = program->data.program.libraries; l; l = l->next) {
        bool seen = false;
        for (int i = 0; i < libraries->count; i++) seen |= strcmp(libraries->names[i], l->name) == 0;
        if (seen) continue;
        char** grown = realloc(libraries->names, sizeof(char*) * (size_t)(libraries->count + 1));
        char* name = strdup(l->name);
        if (!grown || !name) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        libraries->names = grown;
        libraries->names[libraries->count++] = name;
    }
}

// the file of a module (NULL: the main file), as a path: a standard module's, or the main
// file's folder plus its id's path. malloc'd. Only while a run's tables are alive
static const char* current_main_path = NULL;

char* module_source_path(const char* module) {
    if (!module) {
        char* path = realpath(current_main_path, NULL);
        if (path || current_main_path[0] == '/') return path ? path : strdup(current_main_path);
        char folder[PATH_MAX];   // not on disk yet (a new file): its path from here
        return getcwd(folder, sizeof(folder)) ? join3(folder, "/", current_main_path) : strdup(current_main_path);
    }
    const char* std_path = std_module_path(module);
    if (std_path) return name_qualified(NULL, std_path);
    char* file = module_file(module);
    char* relative = join3(main_folder, "", file);
    free(file);
    char* absolute = realpath(relative, NULL);
    if (!absolute) return relative;
    free(relative);
    return absolute;
}

// one run: the main file (from input, or from source when it's not NULL), its modules, the
// checker; then C into output (NULL: none), or the checked program to inspect
static bool run(const char* input_path, const char* source, size_t source_length, FILE* output,
                Libraries* libraries, void (*inspect)(ASTNode* program, void* data), void* data) {
    // the editor's text, all of it (a NUL byte is text too); an empty one is an empty file
    FILE* input = !source ? fopen(input_path, "r")
                : source_length == 0 ? fopen("/dev/null", "r")
                : fmemopen((void*)source, source_length, "r");
    if (!input) {
        fprintf(stderr, "wlang: can't open '%s': %s\n", input_path, strerror(errno));
        return false;
    }
    current_main_path = input_path;

    type_registry_init();
    token_registry_init();

    // where modules are: next to the file using them, else in the standard library
    const char* slash = strrchr(input_path, '/');
    main_folder = slash ? strndup(input_path, (size_t)(slash - input_path) + 1) : strdup("");
    stdlib_dir = standard_library_dir();
    parser_set_resolver(resolve_module);

    // lex + parse (the main file, then the modules it uses) -> check -> generate. Each stage
    // runs only if the ones before it reported no errors, so a syntax error never cascades
    // into type errors.
    ast = parse_file(input, NULL);
    fclose(input);
    if (ast) {
        load_modules(ast, input_path);
    }
    if (ast && error_count() == 0) {
        check_program(ast);
    }
    diagnostics_set_module(NULL);
    if (ast && inspect) {
        inspect(ast, data);
    }
    if (ast && error_count() == 0 && output) {
        codegen_set_c_includes(c_sources, c_source_count);
        generate_code(output, ast);
        codegen_set_c_includes(NULL, 0);
    }

    if (!ast && error_count() == 0 && !inspect) {
        fprintf(stderr, "Failed to parse program.\n");
    }
    bool ok = ast && error_count() == 0;
    if (libraries) {
        libraries->names = NULL;
        libraries->count = 0;
        libraries->has_ext_functions = false;
        if (ok) {
            collect_libraries(ast, libraries);
            for (ASTNode* f = ast->data.program.functions; f; f = f->next) {
                libraries->has_ext_functions |= f->data.function.c_name != NULL;
            }
        }
    }

    free_ast(ast);
    ast = NULL;
    parser_set_module(NULL);
    diagnostics_cleanup();
    forget_module_paths();
    names_cleanup();
    current_main_path = NULL;

    token_registry_cleanup();
    type_registry_cleanup();
    user_types_cleanup();

    return ok;
}

bool transpile(const char* input_path, FILE* output, Libraries* libraries) {
    return run(input_path, NULL, 0, output, libraries, NULL, NULL);
}

bool analyze(const char* path, const char* source, size_t length, void (*inspect)(ASTNode* program, void* data),
             void* data) {
    checker_require_entry_point(false);
    parser_allow_w_calls(true);   // a module's file, checked on its own, may call its w()
    bool ok = run(path, source, length, NULL, NULL, inspect, data);
    parser_allow_w_calls(false);
    return ok;
}
