#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <errno.h>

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
    const char* slash = strrchr(input_path, '/');
    char* main_path = realpath(input_path, NULL);
    int folder_length = slash ? (int)(slash - input_path) + 1 : 0;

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
        size_t path_size = (size_t)folder_length + strlen(file) + 1;
        char* path = malloc(path_size);
        if (!path) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        snprintf(path, path_size, "%.*s%s", folder_length, input_path, file);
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
            report_error(use->line, "No module '%s': there's no file %s", use->written, file);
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

bool transpile(const char* input_path, FILE* output, Libraries* libraries) {
    FILE* input = fopen(input_path, "r");
    if (!input) {
        fprintf(stderr, "wlang: can't open '%s': %s\n", input_path, strerror(errno));
        return false;
    }

    type_registry_init();
    token_registry_init();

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
    if (ast && error_count() == 0 && output) {
        generate_code(output, ast);
    }

    if (!ast && error_count() == 0) {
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

    token_registry_cleanup();
    type_registry_cleanup();
    user_types_cleanup();

    return ok;
}
