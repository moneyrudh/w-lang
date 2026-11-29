#include <stdio.h>
#include "language/type_registry.h"
#include "user_types.h"
#include "codegen/internal.h"
#include "codegen/c_syntax.h"

// (cond) or (!(cond))
static void generate_condition(FILE* output, ASTNode* condition, bool negated) {
    fprintf(output, C_LPAREN);
    if (negated) fprintf(output, C_NOT_OPEN);
    generate(output, condition, 0);   // indent 0: an expression, not a statement
    if (negated) fprintf(output, C_RPAREN);
    fprintf(output, C_RPAREN);
}

// " {\n" body "}" (no trailing newline, so 'else' can follow on the same line). A body is a
// scope: the str variables declared in it are freed at its end. A loop's body (loop != NULL)
// starts by checking the loop's condition: `if (!(cond)) break;`
static void generate_body(FILE* output, ASTNode* body, int indent_level, ASTNode* loop) {
    fprintf(output, C_LBRACE);
    ASTNode* condition = loop ? loop->data.loop_statement.condition : NULL;
    if (condition) {
        emit_indent(output, indent_level + 1);
        fprintf(output, C_IF C_SPACE);
        // break when the loop should end: `while` ends when it's false, `until` when it's true
        generate_condition(output, condition, !loop->data.loop_statement.negated);
        fprintf(output, C_SPACE C_BREAK C_SEMICOLON_NL);
        if (expression_makes_temps(condition)) {
            strings_free_temps(output, indent_level + 1);   // the condition's temporaries
        }
    }
    strings_open_scope();
    generate_block(output, body, indent_level + 1);
    strings_close_scope(output, indent_level + 1);
    emit_indent(output, indent_level);
    fprintf(output, C_RBRACE_INLINE);
}

void generate_if(FILE* output, ASTNode* node, int indent_level) {
    emit_indent(output, indent_level);
    fprintf(output, C_IF C_SPACE);
    generate_condition(output, node->data.if_statement.condition, node->data.if_statement.negated);
    generate_body(output, node->data.if_statement.body, indent_level, NULL);

    for (ASTNode* branch = node->data.if_statement.else_branch; branch != NULL;
         branch = branch->data.if_statement.else_branch) {
        fprintf(output, C_SPACE C_ELSE);
        if (branch->data.if_statement.condition) {
            fprintf(output, C_SPACE C_IF C_SPACE);
            generate_condition(output, branch->data.if_statement.condition, branch->data.if_statement.negated);
        }
        generate_body(output, branch->data.if_statement.body, indent_level, NULL);
    }

    fprintf(output, C_NEWLINE);
}

// every loop is `while (true) { if (!(cond)) break; ... }`. C lets an optimizer assume that a
// loop whose condition isn't constant, and whose body has no visible effects, ends; then an
// endless W loop (loop while x > 0 with x never changing) could be deleted at -O2. A constant
// condition is never assumed to end. (skip -> continue re-checks the condition at the top.)
// loop i, x in v: over a copy of v taken at the start (cheap: copy-on-write), so a change to v
// in the body doesn't change what the loop goes over. x is a copy of each item, owned by the body.
//   {
//       W__vec0_t W__each1 = W__vec0_t_copy(v);
//       int W__at1 = 0;
//       while (true) {
//           if (!(W__at1 < W__vec0_t_len(W__each1))) break;
//           int W__i_v = W__at1;
//           char* W__x_v = W__str_copy(W__vec0_t_at(W__each1, W__at1, line));
//           W__at1++;              (before the body: skip continues with the next item)
//           ...body...
//           free(W__x_v);
//       }
//       W__vec0_t_free(W__each1);
//   }
static int each_count = 0;

static void generate_loop_each(FILE* output, ASTNode* node, int indent_level) {
    ASTNode* iterable = node->data.loop_statement.iterable;
    DataType vec = iterable->expr_type;
    DataType item = node->data.loop_statement.item_type;
    const char* v = user_type_c_name(vec);
    int n = ++each_count;
    char each[32], at[32];
    snprintf(each, sizeof(each), C_EACH_VEC, n);
    snprintf(at, sizeof(at), C_EACH_AT, n);

    emit_indent(output, indent_level);
    fprintf(output, C_BLOCK_OPEN);
    strings_open_scope();   // the copy: freed after the loop, and by a ret inside it
    emit_indent(output, indent_level + 1);
    fprintf(output, "%s %s" C_ASSIGN, v, each);
    emit_copy_open(output, vec);
    generate(output, iterable, 0);
    fprintf(output, C_RPAREN C_SEMICOLON_NL);
    strings_own(each, vec);
    if (expression_makes_temps(iterable)) strings_free_temps(output, indent_level + 1);
    emit_indent(output, indent_level + 1);
    fprintf(output, "%s %s" C_ASSIGN C_ZERO C_SEMICOLON_NL, get_c_type_from_enum(TYPE_NUM), at);

    emit_indent(output, indent_level + 1);
    fprintf(output, C_WHILE C_SPACE C_LPAREN C_TRUE C_RPAREN C_LBRACE);
    emit_indent(output, indent_level + 2);
    fprintf(output, C_IF C_SPACE C_LPAREN C_NOT_OPEN "%s" C_LESS_THAN, at);
    fprintf(output, C_VEC_LEN_OPEN "%s" C_RPAREN C_RPAREN C_RPAREN C_SPACE C_BREAK C_SEMICOLON_NL, v, each);

    strings_begin_loop_body();
    strings_open_scope();
    const char* index = node->data.loop_statement.index;
    if (index) {
        strings_shadow(output, indent_level + 2, mangle_identifier(index, false));
        emit_indent(output, indent_level + 2);
        fprintf(output, "%s %s" C_ASSIGN "%s" C_SEMICOLON_NL, get_c_type_from_enum(TYPE_NUM), mangle_identifier(index, false), at);
        emit_indent(output, indent_level + 2);
        fprintf(output, C_VOID_CAST "%s" C_SEMICOLON_NL, mangle_identifier(index, false));   // a body may not use it
    }
    const char* name = mangle_identifier(node->data.loop_statement.item, false);
    strings_shadow(output, indent_level + 2, name);
    name = mangle_identifier(node->data.loop_statement.item, false);   // strings_shadow may reuse the buffer
    emit_indent(output, indent_level + 2);
    fprintf(output, "%s %s" C_ASSIGN, get_c_type_from_enum(item), name);
    bool owned = type_owns_memory(item);
    if (owned) emit_copy_open(output, item);
    fprintf(output, C_VEC_AT_OPEN "%s" C_COMMA "%s" C_COMMA "%d" C_RPAREN, v, each, at, node->location.line);
    if (owned) fputs(C_RPAREN, output);
    fprintf(output, C_SEMICOLON_NL);
    emit_indent(output, indent_level + 2);
    fprintf(output, C_VOID_CAST "%s" C_SEMICOLON_NL, name);   // a body may not use it
    if (owned) strings_own(name, item);
    emit_indent(output, indent_level + 2);
    fprintf(output, "%s" C_INCREMENT C_SEMICOLON_NL, at);

    generate_block(output, node->data.loop_statement.body, indent_level + 2);
    strings_close_scope(output, indent_level + 2);
    strings_end_loop_body();
    emit_indent(output, indent_level + 1);
    fprintf(output, C_RBRACE);

    strings_close_scope(output, indent_level + 1);   // the copy
    emit_indent(output, indent_level);
    fprintf(output, C_RBRACE);
}

void generate_loop(FILE* output, ASTNode* node, int indent_level) {
    if (node->data.loop_statement.iterable) {
        generate_loop_each(output, node, indent_level);
        return;
    }
    emit_indent(output, indent_level);
    fprintf(output, C_WHILE C_SPACE C_LPAREN C_TRUE C_RPAREN);

    strings_begin_loop_body();
    generate_body(output, node->data.loop_statement.body, indent_level, node);
    strings_end_loop_body();
    fprintf(output, C_NEWLINE);
}

void generate_loop_jump(FILE* output, ASTNode* node, int indent_level) {
    strings_free_for_loop_jump(output, indent_level);
    emit_indent(output, indent_level);
    fprintf(output, "%s" C_SEMICOLON_NL, node->type == NODE_SKIP ? C_CONTINUE : C_BREAK);
}
