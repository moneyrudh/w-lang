#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdio.h>

#include "codegen/internal.h"
#include "codegen/c_syntax.h"
#include "language/type_registry.h"
#include "names.h"

// ==================== mangling helper ====================

const char* mangle_identifier(const char* w_name, bool is_function) {
    // Special case: entry point w() becomes main
    if (strcmp(w_name, "w") == 0 && is_function) {
        return C_MAIN;
    }

    // Mangle: W__name_v (variables) or W__name_f (functions); a module's name without its dots
    // (W__3lib4util_speed_v, names.h). The buffer grows to fit: a long name is never cut short
    static char* buffer = NULL;
    static size_t capacity = 0;
    size_t needed = 2 * strlen(w_name) + 16;   // the C form is at most twice as long
    if (needed > capacity) {
        char* grown = realloc(buffer, needed);
        if (!grown) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        buffer = grown;
        capacity = needed;
    }
    char* c_part = malloc(needed);
    if (!c_part) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    name_for_c(w_name, c_part, needed);
    snprintf(buffer, capacity, "W__%s_%c", c_part, is_function ? 'f' : 'v');
    free(c_part);
    return buffer;
}

// a temporary for a declaration that shadows an outer variable: W__name_init (no _v suffix, so
// it can't collide with a W variable)
// a pod's field: W__x_m
const char* mangle_field(const char* w_name) {
    static char buffer[512];
    snprintf(buffer, sizeof(buffer), "W__%s_m", w_name);
    return buffer;
}

// a variable as an expression: W__x_v, or (*W__x_v) for a ref parameter (a pointer to the
// caller's variable)
const char* variable_c_name(const char* w_name, bool is_ref) {
    const char* name = mangle_identifier(w_name, false);
    if (!is_ref) return name;
    static char buffer[520];
    snprintf(buffer, sizeof(buffer), C_DEREF_FORMAT, name);
    return buffer;
}

const char* mangle_init_temp(const char* w_name) {
    static char buffer[512];
    snprintf(buffer, sizeof(buffer), "W__%s_init", w_name);
    return buffer;
}

// ==================== output helpers ====================

void emit_indent(FILE* out, int level) {
    for (int i = 0; i < level; i++) {
        fprintf(out, C_INDENT);
    }
}

void emit_c_includes(FILE* out) {
    fprintf(out, C_INCLUDES_BLOCK);
}

// ==================== function generation ====================

// "type name, type name" or "void". Every W function but main() first takes the caller's
// line (int W__line), for traces
static void emit_parameter_list(FILE* out, const char* name, Parameter* params, int param_count) {
    bool call_line = strcmp(name, C_MAIN) != 0;
    if (param_count == 0 && !call_line) {
        fprintf(out, C_VOID);
        return;
    }

    if (call_line) {
        fprintf(out, C_CALL_LINE_PARAM);
    }
    for (Parameter* param = params; param != NULL; param = param->next) {
        if (param != params || call_line) {
            fprintf(out, C_COMMA);
        }
        fprintf(out, "%s%s %s", get_c_type_from_enum(param->type), param->is_ref ? C_POINTER : "",
                mangle_identifier(param->name, false));
    }
}

void emit_function_signature(FILE* out, const char* return_type, const char* name,
                             Parameter* params, int param_count) {
    fprintf(out, "%s %s" C_LPAREN, return_type, name);
    emit_parameter_list(out, name, params, param_count);
    fprintf(out, C_RPAREN C_LBRACE);
}

void emit_function_declaration(FILE* out, const char* return_type, const char* name,
                                Parameter* params, int param_count) {
    fprintf(out, "%s %s" C_LPAREN, return_type, name);
    emit_parameter_list(out, name, params, param_count);
    fprintf(out, C_RPAREN C_SEMICOLON_NL);
}

// ==================== type conversion ====================

void emit_cast(FILE* out, DataType from_type, DataType to_type) {
    if (from_type == to_type) return;

    fprintf(out, C_LPAREN "%s" C_RPAREN, get_c_type_from_enum(to_type));
}

// ==================== operator formatting ====================

static const char* binary_operator_strings[] = {
    [OP_ADD] = C_PLUS,
    [OP_SUB] = C_MINUS,
    [OP_MUL] = C_MULTIPLY,
    [OP_DIV] = C_DIVIDE,
    [OP_MOD] = C_MODULO,
    [OP_EQ]  = C_EQUAL,
    [OP_NE]  = C_NOT_EQUAL,
    [OP_LT]  = C_LESS,
    [OP_GT]  = C_GREATER,
    [OP_LE]  = C_LESS_EQUAL,
    [OP_GE]  = C_GREATER_EQUAL,
    [OP_AND] = C_AND,
    [OP_OR]  = C_OR,
};

const char* get_binary_operator_string(OperatorType op) {
    const char* str = binary_operator_strings[op];
    return str ? str : C_SPACE;
}
