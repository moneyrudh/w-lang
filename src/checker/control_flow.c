#include <string.h>
#include "checker/internal.h"
#include "diagnostics.h"
#include "user_types.h"
#include "language/type_registry.h"
#include "language/token_registry.h"

static void check_condition(ASTNode* condition) {
    // NULL: a plain 'else' or 'loop forever' (or a condition the parser already reported)
    if (!condition) return;

    int errors_before = error_count();
    DataType type = check_expression(condition);
    if (error_count() == errors_before) check_ref_uses(&condition, 1, condition->location.line);
    if (type == TYPE_STR) {
        report_error(condition->location.line, "A condition can't be a str - compare it instead (e.g. name is \"bob\")");
    } else if (is_vec_type(type)) {
        report_error(condition->location.line, "A condition can't be a vec (%s): check its length instead (v.len > 0)",
                     get_wlang_type_from_enum(type));
    } else if (is_user_type(type)) {
        report_error(condition->location.line, "A condition can't be a pod (%s)", get_wlang_type_from_enum(type));
    } else if (type == TYPE_ZIL && condition->type == NODE_FUNCTION_CALL) {
        report_error(condition->location.line, "A condition can't be a call to a zil function");
    }
}

void check_if(ASTNode* node) {
    for (ASTNode* branch = node; branch != NULL; branch = branch->data.if_statement.else_branch) {
        check_condition(branch->data.if_statement.condition);
        check_block(branch->data.if_statement.body);
    }
}

// loop i, x in v: v is a vec; i (a num) and x (a copy of each item) live in the loop's own
// scope, around the body's
static void check_loop_each(ASTNode* node) {
    ASTNode* iterable = node->data.loop_statement.iterable;
    const char* item = node->data.loop_statement.item;
    const char* index = node->data.loop_statement.index;
    int line = node->location.line;

    int errors_before = error_count();
    DataType type = check_expression(iterable);
    if (error_count() == errors_before) check_ref_uses(&iterable, 1, iterable ? iterable->location.line : line);
    DataType item_type = TYPE_ERROR;
    if (type != TYPE_ERROR && !is_vec_type(type)) {
        report_error(line, "A loop goes over a vec, and this is %s", get_wlang_type_from_enum(type));
    } else if (type != TYPE_ERROR) {
        item_type = vec_element_type(type);
    }
    node->data.loop_statement.item_type = item_type;

    push_scope();
    if (index) declare_variable(index, TYPE_NUM, node->data.loop_statement.index_loc);
    if (index && strcmp(index, item) == 0) {
        report_error(line, "The loop's index and item need different names ('%s')", item);
    } else {
        declare_variable(item, item_type, node->data.loop_statement.item_loc);
    }
    // the body shares the loop names' scope (as a function's body shares its parameters'):
    // a dec in the body can't reuse them
    checker_context.loop_depth++;
    check_statements(node->data.loop_statement.body);
    checker_context.loop_depth--;
    pop_scope();
}

void check_loop(ASTNode* node) {
    if (node->data.loop_statement.iterable) {
        check_loop_each(node);
        return;
    }
    check_condition(node->data.loop_statement.condition);

    checker_context.loop_depth++;
    check_block(node->data.loop_statement.body);
    checker_context.loop_depth--;
}

void check_loop_jump(ASTNode* node) {
    if (checker_context.loop_depth == 0) {
        TokenType keyword = (node->type == NODE_SKIP) ? SKIP : STOP;
        report_error(node->location.line, "'%s' can only be used inside a loop",
                     token_registry_get_lexeme(keyword));
    }
}
