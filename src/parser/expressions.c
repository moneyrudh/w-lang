#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lexer.h"
#include "parser.h"
#include "parser/internal.h"
#include "language/operators.h"
#include "language/token_registry.h"

// ==================== nesting limit ====================

static int expression_depth = 0;

// true, after reporting it, when `levels` more would pass MAX_EXPRESSION_DEPTH
static bool too_deep_by(int levels) {
    if (expression_depth + levels <= MAX_EXPRESSION_DEPTH) return false;
    char error_msg[100];
    snprintf(error_msg, sizeof(error_msg),
             "Expression too deeply nested or too long (more than %d levels)", MAX_EXPRESSION_DEPTH);
    parser_error(error_msg);
    return true;
}

static bool too_deep(void) {
    return too_deep_by(1);
}

// one level deeper (false, after reporting, when that would pass the limit)
bool expression_enter(void) {
    if (too_deep()) return false;
    expression_depth++;
    return true;
}

void expression_leave(void) {
    expression_depth--;
}

// several levels at once: a construct whose C nests more brackets than one level (false, after
// reporting, if that would pass the limit; nothing is entered then)
static bool expression_enter_levels(int levels) {
    if (too_deep_by(levels)) return false;
    expression_depth += levels;
    return true;
}

// object.field, object.method(args), object[index], in any chain. Each costs the levels its C
// nests: a field none (.W__x_m), an index two ((*W__vec0_t_at_mut(&(...), i, line))), a method
// call two (W__vec0_t_add(&(...), x))
ASTNode* parse_postfix_chain(ASTNode* object) {
    int levels = 0;
    while ((token == DOT || token == LBRACKET) && object) {
        int cost = token == LBRACKET ? 2 : 1;
        if (!expression_enter_levels(cost)) break;
        levels += cost;
        SourceLocation loc = current_location();

        if (token == LBRACKET) {
            eat(LBRACKET);
            ASTNode* index = parse_expression();
            eat(RBRACKET);
            object = create_index_node(object, index, loc);
            continue;
        }

        eat(DOT);
        if (token != IDENTIFIER) {
            parser_error("Expected a field name after '.'");
            break;
        }
        loc = current_location();   // a field's (or method's) name, for the editor
        char* name = strdup(yylval.string);
        if (!name) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        eat(IDENTIFIER);
        if (token == LPAREN) {
            if (!expression_enter_levels(1)) {
                free(name);
                break;
            }
            levels++;
            int arg_count;
            ASTNode** args = parse_argument_list("a method call", &arg_count, NULL, NULL);
            object = create_method_call_node(object, name, args, arg_count, loc);
        } else {
            object = create_field_access_node(object, name, loc);
        }
        free(name);
    }
    expression_depth -= levels;
    return object;
}

// [item, ...]: a vec value. Its C nests three brackets: W__vec0_t_temp(W__vec0_t_from(n, (E[]){ ... }))
static ASTNode* parse_vec_literal(void) {
    SourceLocation loc = current_location();
    eat(LBRACKET);
    if (!expression_enter_levels(3)) {
        skip_rest_of_line();
        return NULL;
    }

    ASTNode** items = NULL;
    int count = 0, capacity = 0;
    if (token != RBRACKET) {
        while (1) {
            if (count == capacity) {
                capacity = capacity ? capacity * 2 : 4;
                items = realloc(items, sizeof(ASTNode*) * (size_t)capacity);
                if (!items) {
                    fprintf(stderr, "Out of memory\n");
                    exit(1);
                }
            }
            items[count++] = parse_expression();
            if (token == COMMA) {
                eat(COMMA);
            } else if (token == RBRACKET) {
                break;
            } else {
                parser_error("Expected ',' or ']' in a vec");
                break;
            }
        }
    }
    eat(RBRACKET);
    expression_depth -= 3;
    return parse_postfix_chain(create_vec_literal_node(items, count, loc));
}

static ASTNode* parse_factor(void) {
    SourceLocation loc = current_location();
    switch (token) {
        case INT_LITERAL:
            {
                ASTNode* node = create_number_node(yylval.number, loc);
                eat(INT_LITERAL);
                return node;
            }
        case FLOAT_LITERAL:
            {
                ASTNode* node = create_float_node(yylval.float_val, loc);
                eat(FLOAT_LITERAL);
                return node;
            }
        case CHAR_LITERAL:
            {
                ASTNode* node = create_char_node(yylval.char_val, loc);
                eat(CHAR_LITERAL);
                return node;
            }
        case BOOL_LITERAL:
            {
                ASTNode* node = create_bool_node(yylval.bool_val, loc);
                eat(BOOL_LITERAL);
                return node;
            }
        case STRING_LITERAL:
            {
                ASTNode* node = create_string_node(yylval.string, loc);
                eat(STRING_LITERAL);
                return node;
            }
        case MAIN:
            // a module's w() is an ordinary function there (only the main file's starts the program)
            if (!in_a_module()) {
                char error_msg[100];
                snprintf(error_msg, sizeof(error_msg), "Expected a value, got %s", token_registry_describe(token));
                parser_error(error_msg);
                return NULL;
            }
            /* fall through */
        case IDENTIFIER:
            {
                char* name = strdup(token == MAIN ? token_registry_get_lexeme(MAIN) : yylval.string);
                eat(token);   // IDENTIFIER, or a module's MAIN
                name = take_qualified(name, loc);   // util.speed, util.f(), shapes.Circle(r: 1)

                // a name followed by '(' is a call (or a pod value), otherwise a variable
                if (token == LPAREN) name = in_this_module(name);
                int length = written_length;
                ASTNode* node = (token == LPAREN)
                    ? parse_function_call(name, loc)
                    : create_variable_node(name, loc);
                if (node && node->type == NODE_VARIABLE) node->data.variable.length = length;
                if (node && node->type == NODE_FUNCTION_CALL) node->data.function_call.name_length = length;
                free(name);
                return parse_postfix_chain(node);
            }
        case LBRACKET:
            return parse_vec_literal();
        case LPAREN:
            {
                eat(LPAREN);
                ASTNode* node = parse_expression();
                eat(RPAREN);
                return parse_postfix_chain(node);
            }
        case NOT:
        case BANG:
            {
                // 'not' and '!' are both unary negation
                if (too_deep()) return NULL;
                eat(token);
                expression_depth++;
                ASTNode* operand = parse_factor();
                expression_depth--;
                return create_unary_expr_node(OP_NOT, operand, loc);
            }
        case MINUS:
            {
                // unary minus: -x, -3, -(a + b). (Two minus signs need a space, `- -x`:
                // `--` starts a comment.)
                if (too_deep()) return NULL;
                eat(MINUS);

                // a minus written right before a number is part of it: one negative literal.
                // That's how the smallest num, -2147483648, can be written at all (the checker
                // checks the range)
                if (token == INT_LITERAL) {
                    long long value = -yylval.number;
                    eat(INT_LITERAL);
                    return create_number_node(value, loc);
                }

                expression_depth++;
                ASTNode* operand = parse_factor();
                expression_depth--;
                return create_unary_expr_node(OP_NEG, operand, loc);
            }
        default: {
            char error_msg[100];
            snprintf(error_msg, sizeof(error_msg), "Expected a value, got %s", token_registry_describe(token));
            parser_error(error_msg);
            return NULL;
        }
    }
}

// ==================== binary operators ====================

// operator tokens accepted at each precedence level (lowest to highest)
static const TokenType OR_TOKENS[]         = {OR};
static const TokenType AND_TOKENS[]        = {AND};
static const TokenType EQUALITY_TOKENS[]   = {EQUAL, EQ, IS, NOT_EQUAL, NE};
static const TokenType COMPARISON_TOKENS[] = {LESS, LT, GREATER, GT, LESS_EQUAL, LE, GREATER_EQUAL, GE};
static const TokenType ADDITIVE_TOKENS[]   = {PLUS, MINUS};
static const TokenType TERM_TOKENS[]       = {MULTIPLY, DIVIDE, MODULO, MOD};

#define TOKEN_COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))

static bool token_in(TokenType tok, const TokenType* set, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (set[i] == tok) return true;
    }
    return false;
}

// parses a left-associative chain: operand (op operand)*
static ASTNode* parse_binary_level(ASTNode* (*parse_operand)(void), const TokenType* ops, size_t op_count) {
    SourceLocation loc = current_location();
    ASTNode* node = parse_operand();

    // each operator in the chain makes the tree one level deeper on the left
    int levels = 0;
    while (token_in(token, ops, op_count)) {
        if (too_deep()) break;
        expression_depth++;
        levels++;

        TokenType op_token = token;
        OperatorType op;
        token_to_operator(op_token, &op);
        eat(op_token);

        // 'is not' -> !=  ('is !x' stays ==, the '!' is parsed as unary in parse_factor)
        if (op_token == IS && token == NOT) {
            eat(NOT);
            op = OP_NE;
        }

        node = create_binary_expr_node(node, parse_operand(), op, loc);
    }
    expression_depth -= levels;
    return node;
}

static ASTNode* parse_term(void) {
    return parse_binary_level(parse_factor, TERM_TOKENS, TOKEN_COUNT(TERM_TOKENS));
}

static ASTNode* parse_additive(void) {
    return parse_binary_level(parse_term, ADDITIVE_TOKENS, TOKEN_COUNT(ADDITIVE_TOKENS));
}

static ASTNode* parse_comparison(void) {
    return parse_binary_level(parse_additive, COMPARISON_TOKENS, TOKEN_COUNT(COMPARISON_TOKENS));
}

static ASTNode* parse_equality(void) {
    return parse_binary_level(parse_comparison, EQUALITY_TOKENS, TOKEN_COUNT(EQUALITY_TOKENS));
}

static ASTNode* parse_and(void) {
    return parse_binary_level(parse_equality, AND_TOKENS, TOKEN_COUNT(AND_TOKENS));
}

static ASTNode* parse_or(void) {
    return parse_binary_level(parse_and, OR_TOKENS, TOKEN_COUNT(OR_TOKENS));
}

ASTNode* parse_expression(void) {
    if (too_deep()) return NULL;
    expression_depth++;
    ASTNode* node = parse_or();
    expression_depth--;
    return node;
}
