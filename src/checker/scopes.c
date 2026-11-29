#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "checker/internal.h"
#include "diagnostics.h"
#include "names.h"

// variables form a stack; each scope remembers where the stack stood when it opened.
// scope_starts grows as needed: how deep blocks nest is limited by the parser
static Symbol* variables = NULL;
static Symbol** scope_starts = NULL;
static int scope_capacity = 0;
static int scope_depth = 0;

static FunctionSymbol* functions = NULL;

static void free_symbol(Symbol* symbol) {
    free(symbol->name);
    free(symbol);
}

void init_scopes(void) {
    variables = NULL;
    scope_depth = 0;
    functions = NULL;
}

void free_scopes(void) {
    enter_module_of(NULL);
    while (variables != NULL) {
        Symbol* next = variables->next;
        free_symbol(variables);
        variables = next;
    }
    scope_depth = 0;
    free(scope_starts);
    scope_starts = NULL;
    scope_capacity = 0;

    while (functions != NULL) {
        FunctionSymbol* next = functions->next;
        free(functions);
        functions = next;
    }
}

// ==================== variables ====================

void push_scope(void) {
    if (scope_depth >= scope_capacity) {
        scope_capacity = scope_capacity ? scope_capacity * 2 : 32;
        scope_starts = realloc(scope_starts, sizeof(Symbol*) * scope_capacity);
        if (!scope_starts) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
    }
    scope_starts[scope_depth++] = variables;
}

void pop_scope(void) {
    if (scope_depth == 0) return;
    Symbol* scope_start = scope_starts[--scope_depth];
    while (variables != scope_start) {
        Symbol* next = variables->next;
        free_symbol(variables);
        variables = next;
    }
}

// the module whose code is being checked (NULL: the main file). Its globals are the ones a
// plain name can mean there; the main file's globals mean nothing inside a module
static char* current_module = NULL;

bool declare_variable(const char* name, DataType type, SourceLocation where) {
    Symbol* scope_start = scope_depth > 0 ? scope_starts[scope_depth - 1] : NULL;
    for (Symbol* s = variables; s != scope_start; s = s->next) {
        if (strcmp(s->name, name) == 0) {
            return false;
        }
    }

    Symbol* symbol = malloc(sizeof(Symbol));
    symbol->name = strdup(name);
    symbol->type = type;
    symbol->is_global = scope_depth == 0;   // globals are declared before any function scope opens
    symbol->is_ref = false;
    symbol->decl = where;
    symbol->module = name_intern(current_module);
    symbol->next = variables;
    variables = symbol;
    return true;
}



void enter_module_of(const char* declared_name) {
    free(current_module);
    current_module = declared_name ? name_module(declared_name) : NULL;
    diagnostics_set_module(current_module);
}

Symbol* lookup_variable(const char* name) {
    // locals and parameters by their own name (the innermost first)
    for (Symbol* s = variables; s != NULL; s = s->next) {
        if (!s->is_global && strcmp(s->name, name) == 0) return s;
    }
    // globals by the name this module gives them: `speed` in lib/util.w is lib.util.speed. A
    // qualified name (util.speed, already lib.util.speed) is a global's own name
    char* global_name = strchr(name, '.') ? name_qualified(NULL, name) : name_qualified(current_module, name);
    Symbol* found = NULL;
    for (Symbol* s = variables; s != NULL && !found; s = s->next) {
        if (s->is_global && strcmp(s->name, global_name) == 0) found = s;
    }
    free(global_name);
    return found;
}

// ==================== functions ====================

bool declare_function(ASTNode* function) {
    if (lookup_function(function->data.function.name)) {
        return false;
    }

    FunctionSymbol* symbol = malloc(sizeof(FunctionSymbol));
    symbol->function = function;
    symbol->next = functions;
    functions = symbol;
    return true;
}

FunctionSymbol* lookup_function(const char* name) {
    for (FunctionSymbol* f = functions; f != NULL; f = f->next) {
        if (strcmp(f->function->data.function.name, name) == 0) {
            return f;
        }
    }
    return NULL;
}
