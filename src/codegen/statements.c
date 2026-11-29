#include <stdio.h>
#include <string.h>

#include "codegen/internal.h"
#include "codegen/c_syntax.h"
#include "language/type_registry.h"
#include "user_types.h"

// a str variable (or a pod with text) owns a copy of its value:
//   char* W__s_v = W__str_copy(value);   W__Ball_p W__b_v = W__Ball_p_copy(value);
static void generate_owned_declaration(FILE* output, ASTNode* node, int indent_level) {
    DataType type = node->data.var_declaration.type;
    const char* c_type = get_c_type_from_enum(type);
    const char* name = node->data.var_declaration.name;
    ASTNode* init = node->data.var_declaration.init_expr;
    bool via_temp = node->data.var_declaration.shadows_outer && init;

    emit_indent(output, indent_level);
    fprintf(output, "%s %s" C_ASSIGN, c_type, via_temp ? mangle_init_temp(name) : mangle_identifier(name, false));
    emit_copy_open(output, type);
    generate_owned_value(output, init, type);
    fprintf(output, C_RPAREN C_SEMICOLON_NL);

    if (via_temp) {
        emit_indent(output, indent_level);
        fprintf(output, "%s %s" C_ASSIGN, c_type, mangle_identifier(name, false));
        fprintf(output, "%s" C_SEMICOLON_NL, mangle_init_temp(name));
    }
    strings_own(mangle_identifier(name, false), type);
}

void generate_var_declaration(FILE* output, ASTNode* node, int indent_level) {
    const char* c_type = get_c_type_from_enum(node->data.var_declaration.type);
    const char* name = node->data.var_declaration.name;

    // shadowing a str this function owns (with a variable of any type): the outer str is kept
    // under an alias, so a ret / stop / skip from the inner scope still frees the right thing
    if (node->data.var_declaration.shadows_outer) {
        strings_shadow(output, indent_level, mangle_identifier(name, false));
    }

    if (type_owns_memory(node->data.var_declaration.type)) {
        generate_owned_declaration(output, node, indent_level);
        return;
    }

    // shadowing `dec n := n + 1`: the value is computed while the outer n is still in scope
    //   int W__n_init = W__n_v + 1;
    //   int W__n_v = W__n_init;
    if (node->data.var_declaration.shadows_outer && node->data.var_declaration.init_expr) {
        emit_indent(output, indent_level);
        fprintf(output, "%s %s" C_ASSIGN, c_type, mangle_init_temp(name));
        generate_expression_with_cast(output, node->data.var_declaration.init_expr, node->data.var_declaration.type);
        fprintf(output, C_SEMICOLON_NL);
        emit_indent(output, indent_level);
        fprintf(output, "%s %s" C_ASSIGN, c_type, mangle_identifier(name, false));
        fprintf(output, "%s" C_SEMICOLON_NL, mangle_init_temp(name));
        return;
    }

    emit_indent(output, indent_level);
    fprintf(
        output, "%s %s",
        get_c_type_from_enum(node->data.var_declaration.type),
        mangle_identifier(node->data.var_declaration.name, false)
    );

    if (node->data.var_declaration.init_expr) {
        fprintf(output, C_ASSIGN);
        generate_expression_with_cast(
            output,
            node->data.var_declaration.init_expr,
            node->data.var_declaration.type
        );
    } else {
        const char* default_val = get_default_value_from_enum(node->data.var_declaration.type);
        if (default_val && strlen(default_val) > 0) {
            fprintf(output, C_ASSIGN "%s", default_val);
        }
    }
    fprintf(output, C_SEMICOLON_NL);
}

// the place assigned: a.b.c, or the variable ((*W__a_v) for a ref)
static void emit_assignment_target(FILE* output, ASTNode* node) {
    if (node->data.assignment.target_field) {
        generate_place(output, node->data.assignment.target_field);
    } else {
        fputs(variable_c_name(node->data.assignment.target, node->data.assignment.target_is_ref), output);
    }
}

void generate_assignment(FILE* output, ASTNode* node, int indent_level) {
    if (!node || node->type != NODE_ASSIGNMENT) return;

    DataType target_type = node->data.assignment.target_type;
    ASTNode* value = node->data.assignment.value;

    // v[i] = value: the value first (it may grow the vec, moving its items), then the item
    //   { T W__value = value; W__str_set(&(*W__vec0_t_at_mut(&W__v_v, i, line)), W__value); }
    ASTNode* target = node->data.assignment.target_field;
    bool value_first = target && place_has_item(target);
    if (value_first) {
        emit_indent(output, indent_level);
        fprintf(output, C_BLOCK_OPEN);
        indent_level++;
        emit_indent(output, indent_level);
        fprintf(output, "%s " C_VALUE_FIRST C_ASSIGN, get_c_type_from_enum(target_type));
        generate_expression_with_cast(output, value, target_type);
        fprintf(output, C_SEMICOLON_NL);
    }

    emit_indent(output, indent_level);
    // a str (or a pod with text, a vec) frees its old value: W__str_set(&W__s_v, value);
    bool owned = type_owns_memory(target_type);
    if (owned) {
        emit_set_open(output, target_type);
        emit_assignment_target(output, node);
        fprintf(output, C_COMMA);
    } else {
        emit_assignment_target(output, node);
        fprintf(output, C_ASSIGN);
    }
    if (value_first) {
        fputs(C_VALUE_FIRST, output);
    } else if (owned) {
        generate(output, value, 0);
    } else {
        generate_expression_with_cast(output, value, target_type);
    }
    fprintf(output, owned ? C_RPAREN C_SEMICOLON_NL : C_SEMICOLON_NL);

    if (value_first) {
        indent_level--;
        emit_indent(output, indent_level);
        fprintf(output, C_RBRACE);
    }
}

// a str + str inside log is printed as its pieces side by side ("%s%s"), so it needs no
// string memory (joining strings elsewhere is roadmap task 2.6)
static bool is_string_join(ASTNode* node) {
    return node->type == NODE_BINARY_EXPR && node->expr_type == TYPE_STR &&
           node->data.binary_expr.operator == OP_ADD;
}

static void generate_log_format(FILE* output, ASTNode* value) {
    if (is_string_join(value)) {
        generate_log_format(output, value->data.binary_expr.left);
        generate_log_format(output, value->data.binary_expr.right);
        return;
    }
    fputs(get_format_spec_from_enum(value->expr_type), output);
}

static void generate_log_values(FILE* output, ASTNode* value) {
    if (is_string_join(value)) {
        generate_log_values(output, value->data.binary_expr.left);
        generate_log_values(output, value->data.binary_expr.right);
        return;
    }
    fputs(C_COMMA, output);
    if (value->expr_type == TYPE_BOOL) {
        fputs(C_BOOL_TO_TEXT_OPEN, output);
        generate(output, value, 0);
        fputs(C_BOOL_TO_TEXT_CLOSE, output);
    } else {
        generate(output, value, 0);
    }
}

// log(a, b, ...) -> printf("<spec a> <spec b> ...\n", a, b, ...). Every value, strings included,
// is a printf argument, so a '%' in W text can't be read as a format directive
// log with a pod among its values. Each value is worked out first, in order, into a local
// (W__log0, W__log1, ...): a call in a later value can't print in the middle of the line. Then
// plain values go through printf in runs, each pod through its print function (W__Ball_p_print),
// with the same single spaces between values.
//   { W__Ball_p W__log0 = W__make_f(4); int W__log1 = 7;
//     W__Ball_p_print(W__log0); printf(" %d", W__log1); printf("\n"); }
static void generate_log_with_pods(FILE* output, ASTNode** args, int arg_count, int indent_level) {
    emit_indent(output, indent_level);
    fprintf(output, C_BLOCK_OPEN);
    for (int i = 0; i < arg_count; i++) {
        emit_indent(output, indent_level + 1);
        fprintf(output, "%s " C_LOG_VALUE C_ASSIGN, get_c_type_from_enum(args[i]->expr_type), i);
        generate(output, args[i], 0);
        fprintf(output, C_SEMICOLON_NL);
    }

    int i = 0;
    while (i < arg_count) {
        emit_indent(output, indent_level + 1);
        if (is_user_type(args[i]->expr_type)) {
            if (i > 0) fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE C_SPACE C_STRING_QUOTE C_RPAREN C_SEMICOLON " ");
            fprintf(output, C_POD_PRINT_FORMAT C_LPAREN C_LOG_VALUE C_RPAREN C_SEMICOLON_NL,
                    user_type_c_name(args[i]->expr_type), i);
            i++;
            continue;
        }
        int run_end = i;
        while (run_end < arg_count && !is_user_type(args[run_end]->expr_type)) run_end++;
        fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE);
        for (int j = i; j < run_end; j++) {
            if (j > 0) fputs(C_SPACE, output);
            fputs(get_format_spec_from_enum(args[j]->expr_type), output);
        }
        fprintf(output, C_STRING_QUOTE);
        for (int j = i; j < run_end; j++) {
            fputs(C_COMMA, output);
            if (args[j]->expr_type == TYPE_BOOL) {
                fprintf(output, C_BOOL_TO_TEXT_OPEN C_LOG_VALUE C_BOOL_TO_TEXT_CLOSE, j);
            } else {
                fprintf(output, C_LOG_VALUE, j);
            }
        }
        fprintf(output, C_RPAREN C_SEMICOLON_NL);
        i = run_end;
    }
    emit_indent(output, indent_level + 1);
    fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE C_ESC_NEWLINE C_STRING_QUOTE C_RPAREN C_SEMICOLON_NL);
    emit_indent(output, indent_level);
    fprintf(output, C_RBRACE);
}

void generate_log_statement(FILE* output, ASTNode* node, int indent_level) {
    ASTNode** args = node->data.log.args;
    int arg_count = node->data.log.arg_count;

    for (int i = 0; i < arg_count; i++) {
        if (is_user_type(args[i]->expr_type)) {
            generate_log_with_pods(output, args, arg_count, indent_level);
            return;
        }
    }

    emit_indent(output, indent_level);
    fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE);
    for (int i = 0; i < arg_count; i++) {
        if (i > 0) fputs(C_SPACE, output);
        generate_log_format(output, args[i]);
    }
    fprintf(output, C_ESC_NEWLINE C_STRING_QUOTE);

    for (int i = 0; i < arg_count; i++) {
        generate_log_values(output, args[i]);
    }

    fprintf(output, C_RPAREN C_SEMICOLON_NL);
}

// ret with strings to clean up: the value is computed first (it may use them), then the
// function's temporaries and str variables are freed. A str result is a copy, handed to the
// caller as one of its temporaries:
//   { char* W__ret = W__str_copy(value); W__temps_free(W__fmark); free(W__s_v); return W__temp(W__ret); }
//
// Every return also pops the function's frame (for traces), after the value is computed: an
// error while computing it belongs to this function.
void generate_return(FILE* output, ASTNode* node, int indent_level) {
    ASTNode* value = node->data.return_statement.expression;

    DataType return_type = current_return_type();
    emit_indent(output, indent_level);
    fprintf(output, C_BLOCK_OPEN);
    if (value) {
        emit_indent(output, indent_level + 1);
        fprintf(output, "%s " C_RETURN_VALUE C_ASSIGN, get_c_type_from_enum(return_type));
        if (type_owns_memory(return_type)) {
            emit_copy_open(output, return_type);
            generate(output, value, 0);
            fprintf(output, C_RPAREN);
        } else {
            generate_expression_with_cast(output, value, return_type);
        }
        fprintf(output, C_SEMICOLON_NL);
    }
    strings_free_for_return(output, indent_level + 1);
    emit_indent(output, indent_level + 1);
    fprintf(output, C_POP_FRAME_NL);
    emit_indent(output, indent_level + 1);
    if (!value && current_is_zil_entry_point()) {
        fprintf(output, C_RETURN_ZERO_NL);
    } else if (!value) {
        fprintf(output, C_RETURN C_SEMICOLON_NL);
    } else if (type_owns_memory(return_type)) {
        fprintf(output, C_RETURN C_SPACE);
        emit_temp_open(output, return_type);
        fprintf(output, C_RETURN_VALUE C_RPAREN C_SEMICOLON_NL);
    } else {
        fprintf(output, C_RETURN C_SPACE C_RETURN_VALUE C_SEMICOLON_NL);
    }
    emit_indent(output, indent_level);
    fprintf(output, C_RBRACE);
}
