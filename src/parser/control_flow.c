#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>

#include "lexer.h"
#include "parser.h"
#include "parser/internal.h"
#include "language/token_registry.h"

// ==================== shared helpers ====================

// the body after a condition: an indented block, or ", statement" on the same line.
// a comma before an indented block is allowed. after 'else' / 'loop forever' there's
// no condition to end, so the comma is optional there too.
// `what` is what comes before the body, for the error: "the condition", "the vec"
static ASTNode* parse_body(bool comma_required, const char* what) {
    bool has_comma = false;
    if (token == COMMA) {
        eat(COMMA);
        has_comma = true;
    }

    if (token == NEWLINE) {
        return parse_block();
    }

    if (comma_required && !has_comma) {
        char error_msg[100];
        snprintf(error_msg, sizeof(error_msg), "Expected ',' or a new line after %s", what);
        parser_error(error_msg);
    }

    // one-line body (a scope of its own, like a block)
    return parse_statement();
}

// ==================== conditionals ====================

static ASTNode* parse_conditional_branch(bool negated, SourceLocation loc) {
    ASTNode* condition = parse_expression();
    ASTNode* body = parse_body(true, "the condition");
    return create_if_node(condition, negated, body, loc);
}

// elf / elf lest / nor / else
static ASTNode* parse_else_branch(void) {
    SourceLocation loc = current_location();

    switch (token) {
        case ELSE:
            eat(ELSE);
            return create_if_node(NULL, false, parse_body(false, "else"), loc);
        case NOR:
            eat(NOR);
            return parse_conditional_branch(true, loc);
        case ELF:
            eat(ELF);
            switch (token) {
                case LEST:
                    eat(LEST);
                    return parse_conditional_branch(true, loc);
                case NOR:
                    parser_error("'elf nor' isn't valid - use 'nor' or 'elf lest'");
                    eat(NOR);
                    return parse_conditional_branch(true, loc);
                case SAY:
                case WHEN: {
                    char error_msg[100];
                    snprintf(error_msg, sizeof(error_msg), "'elf %s' isn't valid - just use 'elf'",
                             token_registry_get_lexeme(token));
                    parser_error(error_msg);
                    eat(token);
                    return parse_conditional_branch(false, loc);
                }
                default:
                    return parse_conditional_branch(false, loc);
            }
        default:
            return NULL;
    }
}

ASTNode* parse_conditional(void) {
    SourceLocation loc = current_location();
    bool negated = (token == LEST);
    eat(token);   // SAY, WHEN or LEST

    ASTNode* head = parse_conditional_branch(negated, loc);
    ASTNode* tail = head;

    // the chain continues while the next line (same indentation) starts with elf / nor / else
    int branches = 1;
    while (tail && (token == ELF || token == NOR || token == ELSE)) {
        if (++branches > MAX_CONDITIONAL_BRANCHES) {
            char error_msg[100];
            snprintf(error_msg, sizeof(error_msg), "Too many branches in one conditional (more than %d)",
                     MAX_CONDITIONAL_BRANCHES);
            parser_error(error_msg);
            // the rest of the chain is still parsed (for its own errors), then dropped
            while (token == ELF || token == NOR || token == ELSE) {
                free_ast(parse_else_branch());
            }
            break;
        }

        ASTNode* branch = parse_else_branch();
        tail->data.if_statement.else_branch = branch;
        tail = branch;

        // 'else' ends the chain; anything after it is a stray branch
        if (branch && branch->data.if_statement.condition == NULL) break;
    }

    return head;
}

ASTNode* parse_stray_branch(void) {
    char error_msg[100];
    snprintf(error_msg, sizeof(error_msg), "'%s' needs a 'say', 'when' or 'lest' before it",
             token_registry_get_lexeme(token));
    parser_error(error_msg);

    // parse it anyway so its body is checked and the rest of the file lines up
    free_ast(parse_else_branch());
    return NULL;
}

// ==================== loops ====================

// loop x in v / loop i, x in v, after 'loop'
static ASTNode* parse_loop_each(SourceLocation loc) {
    SourceLocation first_loc = current_location();
    SourceLocation second_loc = first_loc;
    char* first = strdup(yylval.string);
    char* second = NULL;
    if (!first) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    eat(IDENTIFIER);
    if (token == COMMA) {
        eat(COMMA);
        if (token != IDENTIFIER) {
            parser_error("Expected the item's name after the index: loop i, x in v");
            free(first);
            return NULL;
        }
        second_loc = current_location();
        second = strdup(yylval.string);
        if (!second) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        eat(IDENTIFIER);
    }
    // like a dec: a loop's name can't be a module's (util.x would mean the module)
    const char* names[2] = { first, second };
    for (int i = 0; i < 2; i++) {
        if (names[i] && is_module_name(names[i])) {
            char error_msg[160];
            snprintf(error_msg, sizeof(error_msg), "'%s' is the name of a module this file uses: pick another name", names[i]);
            parser_error(error_msg);
        }
    }
    if (token != IN) {
        // `loop x < 5` (a condition without its while) or `loop x v`: both kinds of loop
        parser_error("Expected 'while', 'until', 'forever' or a name (loop x in v) after 'loop'");
        free(first);
        free(second);
        return NULL;
    }
    eat(IN);
    ASTNode* iterable = parse_expression();
    ASTNode* body = parse_body(true, "the vec");
    // loop i, x in v: the first name is the index
    ASTNode* loop = second ? create_loop_each_node(first, second, iterable, body, loc)
                           : create_loop_each_node(NULL, first, iterable, body, loc);
    loop->data.loop_statement.item_loc = second ? second_loc : first_loc;
    loop->data.loop_statement.index_loc = first_loc;
    return loop;
}

ASTNode* parse_loop(void) {
    SourceLocation loc = current_location();
    eat(LOOP);

    ASTNode* condition = NULL;
    bool negated = false;
    bool comma_required = true;

    switch (token) {
        case WHILE:
            eat(WHILE);
            condition = parse_expression();
            break;
        case UNTIL:
            eat(UNTIL);
            negated = true;
            condition = parse_expression();
            break;
        case FOREVER:
            eat(FOREVER);
            comma_required = false;
            break;
        case IDENTIFIER:
            return parse_loop_each(loc);
        default:
            parser_error("Expected 'while', 'until', 'forever' or a name (loop x in v) after 'loop'");
            if (token != NEWLINE && token != COMMA) {
                condition = parse_expression();
            }
            break;
    }

    ASTNode* body = parse_body(comma_required, "the condition");

    return create_loop_node(condition, negated, body, loc);
}

ASTNode* parse_loop_jump(void) {
    SourceLocation loc = current_location();
    NodeType type = (token == SKIP) ? NODE_SKIP : NODE_STOP;

    eat(token);   // SKIP or STOP
    expect_end_of_statement();
    return create_jump_node(type, loc);
}
