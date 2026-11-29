// Strings in the generated C (DECISIONS.md, D2): W code never frees anything, so the C does.
//
//  - Every str variable (local, parameter, global) owns its own heap copy of its text.
//    Assigning frees the old text (after copying the new one); a local's text is freed when
//    its block ends, and before ret / stop / skip leave the block.
//  - A join (a + b) or a call that returns a str makes a temporary: it's recorded in a list
//    and freed after the statement that made it (W__temps_free back to the function's mark).
//  - ret copies a str result, frees the function's temporaries and variables, then hands the
//    copy to the caller as one of the caller's temporaries.
//
// A pod with a str field (here or in a pod inside it) owns text too, and is treated exactly like
// a str (pods.c emits its W__Ball_p_copy / _free / _set / _temp): storing it makes a deep copy,
// its variable frees it, and a returned one is a temporary. Every other pod is a plain value.
//
// Memory stays flat in loops: nothing lives longer than its variable or statement.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "codegen/internal.h"
#include "codegen/c_syntax.h"
#include "language/type_registry.h"
#include "user_types.h"

// ==================== the runtime emitted into programs that use str ====================

// plain (not static) functions: compilers don't warn about unused ones, and the generated
// program is a single file, so the names can't clash
static const char* const STRING_RUNTIME =
    "// ---- W strings: every str variable owns a copy; joins and str results are temporaries ----\n"
    "// a temporary: a str, or a vec's reference (released by its own function)\n"
    "typedef struct { void* item; void (*release)(void*); } W__temp_entry;\n"
    "static W__temp_entry* W__temps = NULL;\n"
    "static size_t W__temps_count = 0, W__temps_capacity = 0;\n"
    "\n"
    "void W__out_of_memory(void) {\n"
    "    fputs(\"W: out of memory\\n\", stderr);\n"
    "    exit(1);\n"
    "}\n"
    "\n"
    "char* W__str_copy(const char* s) {\n"
    "    size_t size = strlen(s) + 1;\n"
    "    char* copy = malloc(size);\n"
    "    if (!copy) W__out_of_memory();\n"
    "    memcpy(copy, s, size);\n"
    "    return copy;\n"
    "}\n"
    "\n"
    "void W__temp_any(void* item, void (*release)(void*)) {\n"
    "    if (W__temps_count == W__temps_capacity) {\n"
    "        W__temps_capacity = W__temps_capacity ? W__temps_capacity * 2 : 16;\n"
    "        W__temps = realloc(W__temps, W__temps_capacity * sizeof(W__temp_entry));\n"
    "        if (!W__temps) W__out_of_memory();\n"
    "    }\n"
    "    W__temps[W__temps_count++] = (W__temp_entry){ item, release };\n"
    "}\n"
    "\n"
    "void W__release_text(void* s) {\n"
    "    free(s);\n"
    "}\n"
    "\n"
    "char* W__temp(char* s) {\n"
    "    W__temp_any(s, W__release_text);\n"
    "    return s;\n"
    "}\n"
    "\n"
    "size_t W__temps_mark(void) {\n"
    "    return W__temps_count;\n"
    "}\n"
    "\n"
    "void W__temps_free(size_t mark) {\n"
    "    while (W__temps_count > mark) {\n"
    "        W__temp_entry temp = W__temps[--W__temps_count];\n"
    "        temp.release(temp.item);\n"
    "    }\n"
    "}\n"
    "\n"
    "char* W__str_join(const char* a, const char* b) {\n"
    "    size_t a_length = strlen(a), b_length = strlen(b);\n"
    "    char* joined = malloc(a_length + b_length + 1);\n"
    "    if (!joined) W__out_of_memory();\n"
    "    memcpy(joined, a, a_length);\n"
    "    memcpy(joined + a_length, b, b_length + 1);\n"
    "    return W__temp(joined);\n"
    "}\n"
    "\n"
    "// copy first: the new value may be the old one, or part of it\n"
    "void W__str_set(char** variable, const char* value) {\n"
    "    char* copy = W__str_copy(value);\n"
    "    free(*variable);\n"
    "    *variable = copy;\n"
    "}\n"
    "// ---- end of W strings ----\n\n";

// ==================== owned types: str, and pods that contain one ====================

bool type_owns_memory(DataType type) {
    if (type == TYPE_STR || is_vec_type(type)) return true;
    ASTNode* pod = is_user_type(type) ? user_type_pod(type) : NULL;
    return pod && pod->data.pod.owns_memory;
}

static void emit_op_name(FILE* output, DataType type, const char* str_op, const char* pod_format) {
    if (type == TYPE_STR) {
        fputs(str_op, output);
    } else {
        fprintf(output, pod_format, user_type_c_name(type));
    }
}

void emit_copy_open(FILE* output, DataType type) {
    emit_op_name(output, type, C_STR_COPY, C_POD_COPY_FORMAT);
    fputs(C_LPAREN, output);
}

void emit_temp_open(FILE* output, DataType type) {
    emit_op_name(output, type, C_TEMP, C_POD_TEMP_FORMAT);
    fputs(C_LPAREN, output);
}

void emit_set_open(FILE* output, DataType type) {
    emit_op_name(output, type, C_STR_SET, C_POD_SET_FORMAT);
    fputs(C_LPAREN C_ADDRESS_OF, output);
}

void emit_owned_free(FILE* output, DataType type, const char* name) {
    emit_op_name(output, type, C_FREE, C_POD_FREE_FORMAT);
    fprintf(output, C_LPAREN "%s" C_RPAREN C_SEMICOLON_NL, name);
}

// ==================== finding what makes temporaries ====================

static bool is_str_join(ASTNode* expr) {
    return expr->type == NODE_BINARY_EXPR && expr->expr_type == TYPE_STR &&
           expr->data.binary_expr.operator == OP_ADD;
}

bool expression_makes_temps(ASTNode* expr) {
    if (!expr) return false;
    switch (expr->type) {
        case NODE_VARIABLE:
            // a global str, or a ref str (which may be a global's slot), is read through a copy;
            // so is a pod that owns text
            return (expr->data.variable.is_global || expr->data.variable.is_ref) && type_owns_memory(expr->expr_type);
        case NODE_BINARY_EXPR:
            return is_str_join(expr) || expression_makes_temps(expr->data.binary_expr.left) ||
                   expression_makes_temps(expr->data.binary_expr.right);
        case NODE_UNARY_EXPR:
            return expression_makes_temps(expr->data.unary_expr.operand);
        case NODE_VEC_LITERAL:
            if (expr->data.vec_literal.count > 0) return true;   // a new vec, a temporary
            return false;
        case NODE_INDEX:
        case NODE_FIELD_ACCESS: {
            // a field or item of a global or ref is read in place; only one that owns memory is
            // copied. Otherwise the object's own reads count (a global read through a copy)
            bool in_place = read_in_place(expr);
            if (in_place && type_owns_memory(expr->expr_type)) return true;
            for (ASTNode* p = expr; p->type == NODE_FIELD_ACCESS || p->type == NODE_INDEX;
                 p = p->type == NODE_INDEX ? p->data.index.object : p->data.field_access.object) {
                if (p->type == NODE_INDEX && expression_makes_temps(p->data.index.index)) return true;
                if (!in_place && p->type == NODE_FIELD_ACCESS && expression_makes_temps(p->data.field_access.object)) return true;
                if (!in_place && p->type == NODE_INDEX && expression_makes_temps(p->data.index.object)) return true;
            }
            return false;
        }
        case NODE_METHOD_CALL: {
            // pop hands over an owned item as a temporary
            DataType item = vec_element_type(expr->data.method_call.object->expr_type);
            if (expr->data.method_call.arg_count == 0 && type_owns_memory(item)) return true;
            for (int i = 0; i < expr->data.method_call.arg_count; i++) {
                if (expression_makes_temps(expr->data.method_call.args[i])) return true;
            }
            return expression_makes_temps(expr->data.method_call.object);
        }
        case NODE_FUNCTION_CALL:
            // a call's str (or text-owning pod) result is a temporary; a pod value isn't
            if (!expr->data.function_call.is_pod_literal && type_owns_memory(expr->expr_type)) return true;
            for (int i = 0; i < expr->data.function_call.arg_count; i++) {
                if (expression_makes_temps(expr->data.function_call.args[i])) return true;
            }
            return false;
        default:
            return false;
    }
}

// log prints a top-level join as its pieces side by side, so only the pieces can make temps
static bool log_arg_makes_temps(ASTNode* arg) {
    if (is_str_join(arg)) {
        return log_arg_makes_temps(arg->data.binary_expr.left) ||
               log_arg_makes_temps(arg->data.binary_expr.right);
    }
    return expression_makes_temps(arg);
}

// the statement's own expressions (not the statements in its bodies)
bool statement_makes_temps(ASTNode* s) {
    switch (s->type) {
        case NODE_VAR_DECLARATION:
            return expression_makes_temps(s->data.var_declaration.init_expr);
        case NODE_ASSIGNMENT:
            return expression_makes_temps(s->data.assignment.value);
        case NODE_LOG: {
            // with a pod among the values, each value (a join too) is worked out on its own
            // first (statements.c), so a join makes a temporary there
            bool has_pod = false;
            for (int i = 0; i < s->data.log.arg_count; i++) {
                has_pod |= is_user_type(s->data.log.args[i]->expr_type);
            }
            for (int i = 0; i < s->data.log.arg_count; i++) {
                ASTNode* arg = s->data.log.args[i];
                if (has_pod ? expression_makes_temps(arg) : log_arg_makes_temps(arg)) return true;
            }
            return false;
        }
        case NODE_RETURN:
            return expression_makes_temps(s->data.return_statement.expression);
        case NODE_IF:
            for (ASTNode* branch = s; branch; branch = branch->data.if_statement.else_branch) {
                if (expression_makes_temps(branch->data.if_statement.condition)) return true;
            }
            return false;
        case NODE_LOOP:
            return expression_makes_temps(s->data.loop_statement.condition) ||
                   expression_makes_temps(s->data.loop_statement.iterable);
        case NODE_SKIP:
        case NODE_STOP:
            return false;
        default:
            return expression_makes_temps(s);   // an expression statement (a call)
    }
}

// any statement in the list, or in the bodies inside it
static bool statements_make_temps(ASTNode* statements) {
    for (ASTNode* s = statements; s; s = s->next) {
        if (statement_makes_temps(s)) return true;
        if (s->type == NODE_IF) {
            for (ASTNode* branch = s; branch; branch = branch->data.if_statement.else_branch) {
                if (statements_make_temps(branch->data.if_statement.body)) return true;
            }
        } else if (s->type == NODE_LOOP && statements_make_temps(s->data.loop_statement.body)) {
            return true;
        }
    }
    return false;
}

// ==================== does the program use str at all ====================

static bool expression_uses_str(ASTNode* expr) {
    if (!expr) return false;
    if (expr->expr_type == TYPE_STR) return true;
    switch (expr->type) {
        case NODE_BINARY_EXPR:
            return expression_uses_str(expr->data.binary_expr.left) ||
                   expression_uses_str(expr->data.binary_expr.right);
        case NODE_UNARY_EXPR:
            return expression_uses_str(expr->data.unary_expr.operand);
        case NODE_FIELD_ACCESS:
            return expression_uses_str(expr->data.field_access.object);
        case NODE_FUNCTION_CALL:
            for (int i = 0; i < expr->data.function_call.arg_count; i++) {
                if (expression_uses_str(expr->data.function_call.args[i])) return true;
            }
            return false;
        default:
            return false;
    }
}

static bool statements_use_str(ASTNode* statements) {
    for (ASTNode* s = statements; s; s = s->next) {
        switch (s->type) {
            case NODE_VAR_DECLARATION:
                if (s->data.var_declaration.type == TYPE_STR ||
                    expression_uses_str(s->data.var_declaration.init_expr)) return true;
                break;
            case NODE_ASSIGNMENT:
                if (expression_uses_str(s->data.assignment.value)) return true;
                break;
            case NODE_LOG:
                for (int i = 0; i < s->data.log.arg_count; i++) {
                    if (expression_uses_str(s->data.log.args[i])) return true;
                }
                break;
            case NODE_RETURN:
                if (expression_uses_str(s->data.return_statement.expression)) return true;
                break;
            case NODE_IF:
                for (ASTNode* branch = s; branch; branch = branch->data.if_statement.else_branch) {
                    if (expression_uses_str(branch->data.if_statement.condition) ||
                        statements_use_str(branch->data.if_statement.body)) return true;
                }
                break;
            case NODE_LOOP:
                if (expression_uses_str(s->data.loop_statement.iterable) ||
                    expression_uses_str(s->data.loop_statement.condition) ||
                    statements_use_str(s->data.loop_statement.body)) return true;
                break;
            default:
                if (expression_uses_str(s)) return true;
                break;
        }
    }
    return false;
}

static bool function_uses_str(ASTNode* function) {
    if (function->data.function.return_type == TYPE_STR) return true;
    for (Parameter* p = function->data.function.parameters; p; p = p->next) {
        if (p->type == TYPE_STR) return true;
    }
    return statements_use_str(function->data.function.body);
}

bool program_uses_str(ASTNode* program) {
    // a vec: its functions use the runtime's temporaries
    for (int i = 0; i < user_types_count(); i++) {
        if (is_vec_type((DataType)(TYPE_USER_BASE + i))) return true;
    }
    // a pod with a str field: its copy / free functions use the runtime
    for (ASTNode* pod = program->data.program.pods; pod; pod = pod->next) {
        if (pod->data.pod.owns_memory) return true;
    }
    for (ASTNode* g = program->data.program.globals; g; g = g->next) {
        if (g->data.var_declaration.type == TYPE_STR) return true;
    }
    for (ASTNode* f = program->data.program.functions; f; f = f->next) {
        if (function_uses_str(f)) return true;
    }
    return false;
}

void emit_string_runtime(FILE* output) {
    fputs(STRING_RUNTIME, output);
}

// ==================== the current function's owned variables ====================

// a str variable shadowed by an inner one: while the inner scope is open, the outer one is freed
// (by ret / stop / skip) through an alias, since both have the same C name
typedef struct {
    int owned_index;        // the outer variable's entry in fn.owned
    char* name;             // its real C name, put back when the inner scope closes
    int scope;              // the scope that holds the inner variable
} Rename;

static struct {
    bool has_mark;          // the function declared W__fmark (it makes temps or returns a str)
    char** owned;           // mangled names of the str variables alive right now, innermost last
    DataType* owned_types;  // each one's type: str, or a pod that owns text
    int owned_count, owned_capacity;
    int* scope_starts;      // where each open scope's variables begin in `owned`
    int scope_count, scope_capacity;
    int* loop_scopes;       // the scope index of each enclosing loop's body
    int loop_count, loop_capacity;
    Rename* renames;        // outer variables currently known by an alias, innermost last
    int rename_count, rename_capacity;
    int alias_counter;      // makes alias names unique within the function
} fn;

static void* grow(void* array, int* capacity, size_t element_size) {
    *capacity = *capacity ? *capacity * 2 : 16;
    array = realloc(array, element_size * (size_t)*capacity);
    if (!array) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    return array;
}

void strings_begin_function(FILE* output, ASTNode* function, int indent_level) {
    fn.owned_count = fn.scope_count = fn.loop_count = fn.rename_count = fn.alias_counter = 0;
    fn.has_mark = function->data.function.return_type == TYPE_STR ||
                  statements_make_temps(function->data.function.body);

    if (fn.has_mark) {
        emit_indent(output, indent_level);
        fprintf(output, C_SIZE_T " " C_FUNCTION_MARK C_ASSIGN C_TEMPS_MARK_CALL C_SEMICOLON_NL);
    }

    // the function's own scope: its str parameters (and pods with text) become copies it owns.
    // A ref stays the caller's: assigning it replaces the caller's value, and the caller frees it
    strings_open_scope();
    for (Parameter* p = function->data.function.parameters; p; p = p->next) {
        if (!type_owns_memory(p->type) || p->is_ref) continue;
        const char* name = mangle_identifier(p->name, false);
        emit_indent(output, indent_level);
        fprintf(output, "%s" C_ASSIGN, name);
        emit_copy_open(output, p->type);
        fprintf(output, "%s" C_RPAREN C_SEMICOLON_NL, name);
        strings_own(name, p->type);
    }
}

void strings_end_function(void) {
    for (int i = 0; i < fn.owned_count; i++) free(fn.owned[i]);
    for (int i = 0; i < fn.rename_count; i++) free(fn.renames[i].name);
    fn.owned_count = fn.scope_count = fn.loop_count = fn.rename_count = 0;
}

void strings_open_scope(void) {
    if (fn.scope_count == fn.scope_capacity) {
        fn.scope_starts = grow(fn.scope_starts, &fn.scope_capacity, sizeof(int));
    }
    fn.scope_starts[fn.scope_count++] = fn.owned_count;
}

static void emit_frees_down_to(FILE* output, int indent_level, int first) {
    for (int i = fn.owned_count - 1; i >= first; i--) {
        emit_indent(output, indent_level);
        emit_owned_free(output, fn.owned_types[i], fn.owned[i]);
    }
}

static void forget_scope(void) {
    int scope = --fn.scope_count;
    int first = fn.scope_starts[scope];
    for (int i = first; i < fn.owned_count; i++) free(fn.owned[i]);
    fn.owned_count = first;

    // outer variables shadowed in this scope get their own names back
    while (fn.rename_count > 0 && fn.renames[fn.rename_count - 1].scope == scope) {
        Rename* r = &fn.renames[--fn.rename_count];
        free(fn.owned[r->owned_index]);
        fn.owned[r->owned_index] = r->name;
    }
}

void strings_close_scope(FILE* output, int indent_level) {
    emit_frees_down_to(output, indent_level, fn.scope_starts[fn.scope_count - 1]);
    forget_scope();
}

void strings_discard_scope(void) {
    forget_scope();
}

void strings_shadow(FILE* output, int indent_level, const char* mangled_name) {
    int outer = -1;
    for (int i = fn.owned_count - 1; i >= 0; i--) {
        if (strcmp(fn.owned[i], mangled_name) == 0) {
            outer = i;
            break;
        }
    }
    if (outer < 0) return;   // not a str this function owns (a global, or nothing)

    char alias[600];
    snprintf(alias, sizeof(alias), "%s_outer%d", mangled_name, ++fn.alias_counter);
    emit_indent(output, indent_level);
    fprintf(output, "%s %s" C_ASSIGN "%s" C_SEMICOLON_NL, get_c_type_from_enum(fn.owned_types[outer]), alias, mangled_name);
    emit_indent(output, indent_level);
    fprintf(output, "(void)%s" C_SEMICOLON_NL, alias);   // only used if a ret / stop / skip leaves early

    if (fn.rename_count == fn.rename_capacity) {
        fn.renames = grow(fn.renames, &fn.rename_capacity, sizeof(Rename));
    }
    fn.renames[fn.rename_count++] = (Rename){ outer, fn.owned[outer], fn.scope_count - 1 };
    fn.owned[outer] = strdup(alias);
    if (!fn.owned[outer]) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
}

void strings_own(const char* mangled_name, DataType type) {
    if (fn.owned_count == fn.owned_capacity) {
        int capacity = fn.owned_capacity;
        fn.owned = grow(fn.owned, &fn.owned_capacity, sizeof(char*));
        fn.owned_types = grow(fn.owned_types, &capacity, sizeof(DataType));
    }
    fn.owned_types[fn.owned_count] = type;
    char* copy = strdup(mangled_name);
    if (!copy) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    fn.owned[fn.owned_count++] = copy;
}

void strings_begin_loop_body(void) {
    if (fn.loop_count == fn.loop_capacity) {
        fn.loop_scopes = grow(fn.loop_scopes, &fn.loop_capacity, sizeof(int));
    }
    fn.loop_scopes[fn.loop_count++] = fn.scope_count;   // the body's scope opens next
}

void strings_end_loop_body(void) {
    fn.loop_count--;
}

bool strings_function_has_mark(void) {
    return fn.has_mark;
}

void strings_free_temps(FILE* output, int indent_level) {
    if (!fn.has_mark) return;
    emit_indent(output, indent_level);
    fprintf(output, C_TEMPS_FREE "(" C_FUNCTION_MARK ")" C_SEMICOLON_NL);
}

void strings_free_for_return(FILE* output, int indent_level) {
    strings_free_temps(output, indent_level);
    emit_frees_down_to(output, indent_level, 0);
}

void strings_free_for_loop_jump(FILE* output, int indent_level) {
    strings_free_temps(output, indent_level);   // the jump skips the statement-end free
    if (fn.loop_count == 0) return;
    int body_scope = fn.loop_scopes[fn.loop_count - 1];
    emit_frees_down_to(output, indent_level, fn.scope_starts[body_scope]);
}

// ==================== globals ====================

// file scope: str globals (and pods with text, vecs) start empty; main() gives them their first
// value, inside a mark of its own: a vec value makes temporaries
void strings_emit_global_inits(FILE* output, ASTNode* globals, int indent_level) {
    bool any = false;
    for (ASTNode* g = globals; g; g = g->next) any |= type_owns_memory(g->data.var_declaration.type);
    if (!any) return;
    emit_indent(output, indent_level);
    fprintf(output, C_BLOCK_OPEN);
    emit_indent(output, indent_level + 1);
    fprintf(output, C_SIZE_T " " C_GLOBALS_MARK C_ASSIGN C_TEMPS_MARK_CALL C_SEMICOLON_NL);
    for (ASTNode* g = globals; g; g = g->next) {
        DataType type = g->data.var_declaration.type;
        if (!type_owns_memory(type)) continue;
        indent_level++;
        emit_indent(output, indent_level);
        fprintf(output, "%s" C_ASSIGN, mangle_identifier(g->data.var_declaration.name, false));
        emit_copy_open(output, type);
        generate_owned_value(output, g->data.var_declaration.init_expr, type);
        fprintf(output, C_RPAREN C_SEMICOLON_NL);
        indent_level--;
    }
    emit_indent(output, indent_level + 1);
    fprintf(output, C_TEMPS_FREE "(" C_GLOBALS_MARK ")" C_SEMICOLON_NL);
    emit_indent(output, indent_level);
    fprintf(output, C_RBRACE);
}

void generate_owned_value(FILE* output, ASTNode* value, DataType type) {
    if (value) {
        generate(output, value, 0);
    } else if (type == TYPE_STR) {
        fputs(C_EMPTY_STRING, output);
    } else if (is_vec_type(type)) {
        fprintf(output, C_LPAREN C_LPAREN "%s" C_RPAREN C_NULL C_RPAREN, user_type_c_name(type));   // the empty vec
    } else {
        generate_pod_default(output, type, false);
    }
}
