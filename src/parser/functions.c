#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lexer.h"
#include "parser.h"
#include "parser/internal.h"
#include "language/token_registry.h"

// ==================== definitions ====================

static Parameter* parse_parameter_list(int* param_count) {
    Parameter* head = NULL;
    Parameter* tail = NULL;
    *param_count = 0;

    // if next token is RPAREN, no parameters
    if (token == RPAREN) {
        return NULL;
    }

    while (1) {
        // expect parameter name
        if (token != IDENTIFIER) {
            parser_error("Expected parameter name");
            return head;
        }

        char* param_name = strdup(yylval.string);
        int param_line = token_line;
        int param_column = token_column;
        eat(IDENTIFIER);
        if (is_module_name(param_name)) {
            char error_msg[160];
            snprintf(error_msg, sizeof(error_msg), "'%s' is the name of a module this file uses: pick another name", param_name);
            parser_error(error_msg);
        }

        // expect colon
        if (token != COLON) {
            parser_error("Expected ':' after parameter name");
            free(param_name);
            return head;
        }
        eat(COLON);

        Parameter* param = calloc(1, sizeof(Parameter));
        if (!param) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        param->name = param_name;
        param->line = param_line;
        param->column = param_column;
        // `b: ref Ball`: the function can change the caller's variable
        param->is_ref = token == REF;
        if (param->is_ref) eat(REF);
        param->type = parse_type_specifier();
        param->next = NULL;

        // add to linked list
        if (head == NULL) {
            head = param;
        } else {
            tail->next = param;
        }
        tail = param;
        (*param_count)++;

        // check for comma (more parameters) or closing paren
        if (token == COMMA) {
            eat(COMMA);
            continue;
        } else if (token == RPAREN) {
            break;
        } else {
            parser_error("Expected ',' or ')' after parameter");
            break;
        }
    }

    return head;
}

// fun name(params) [: type] block
// fun name(params) [: type] block, or (is_ext) `ext fun Name(params) [: type]`: a C function
// by its C name, with no body
static ASTNode* parse_function_or_ext(bool is_ext);

ASTNode* parse_function(void) {
    return parse_function_or_ext(false);
}

ASTNode* parse_ext_function(void) {
    if (token == FUN) return parse_function_or_ext(true);
    parser_error("Expected 'fun' or 'lib' after 'ext' (ext fun DrawFPS(x: num, y: num), ext lib \"raylib\")");
    skip_rest_of_line();
    return NULL;
}

static ASTNode* parse_function_or_ext(bool is_ext) {
    SourceLocation loc = current_location();
    eat(FUN);

    if (token != MAIN && token != IDENTIFIER) {
        parser_error("Expected function name after 'fun'");
        return NULL;
    }

    SourceLocation name_loc = current_location();
    char* name = strdup(yylval.string);
    eat(token);   // w or identifier
    eat(LPAREN);

    int param_count = 0;
    Parameter* parameters = parse_parameter_list(&param_count);

    eat(RPAREN);

    // omitted return type means zil
    DataType return_type = TYPE_ZIL;
    if (token_registry_is_type(token) || token == IDENTIFIER || token == VEC) {   // a pod's name or a vec too
        parser_error("Expected ':' before the return type");
    } else if (token == COLON) {
        eat(COLON);
        if (!token_registry_is_type(token) && token != IDENTIFIER && token != REF && token != VEC) {   // ref: its own error
            parser_error("Expected return type after ':'");
        } else {
            return_type = parse_type_specifier();
        }
    }

    // a broken header: the caller's recovery still parses the body for its own errors
    if (in_panic()) {
        free(name);
        free_parameters(parameters);
        return NULL;
    }

    if (is_ext) {
        expect_end_of_statement();
        ASTNode* function = create_function_node(return_type, name, parameters, param_count, NULL, loc);
        function->data.function.name_loc = name_loc;
        function->data.function.c_name = strdup(name);
        if (!function->data.function.c_name) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        return function;
    }
    ASTNode* body = parse_block();
    ASTNode* function = create_function_node(return_type, name, parameters, param_count, body, loc);
    function->data.function.name_loc = name_loc;
    return function;
}

// ==================== calls ====================

ASTNode** parse_argument_list(const char* context, int* arg_count, char*** arg_names, bool** arg_refs) {
    eat(LPAREN);

    ASTNode** args = NULL;
    char** names = NULL;
    bool* refs = NULL;
    *arg_count = 0;
    int arg_capacity = 4;
    if (arg_names) *arg_names = NULL;
    if (arg_refs) *arg_refs = NULL;

    if (token != RPAREN) {
        args = malloc(sizeof(ASTNode*) * arg_capacity);

        while (1) {
            if (*arg_count >= arg_capacity) {
                arg_capacity *= 2;
                args = realloc(args, sizeof(ASTNode*) * arg_capacity);
                if (names) {
                    names = realloc(names, sizeof(char*) * arg_capacity);
                    if (!names) {
                        fprintf(stderr, "Out of memory\n");
                        exit(1);
                    }
                }
                if (refs) {
                    refs = realloc(refs, sizeof(bool) * arg_capacity);
                    if (!refs) {
                        fprintf(stderr, "Out of memory\n");
                        exit(1);
                    }
                }
            }

            // `ref x`: passed so the function can change it (the checker matches it to a ref parameter)
            bool is_ref = token == REF;
            if (is_ref) {
                eat(REF);
                if (!arg_refs) {
                    char error_msg[100];
                    snprintf(error_msg, sizeof(error_msg), "'ref' isn't allowed in %s", context);
                    parser_error(error_msg);
                    is_ref = false;
                }
            }

            // `name: value`: parsed as a value first (one token of lookahead), then a ':'
            // after a bare name makes it the argument's name
            ASTNode* arg = parse_expression();
            char* name = NULL;
            if (token == COLON && arg && arg->type == NODE_VARIABLE) {
                name = strdup(arg->data.variable.name);
                free_ast(arg);
                eat(COLON);
                if (token == REF) {   // `field: ref x`: reported by the checker, as for any pod value
                    eat(REF);
                    is_ref = arg_refs != NULL;
                }
                // a pod value nests one bracket level more in the C than a call
                if (expression_enter()) {
                    arg = parse_expression();
                    expression_leave();
                } else {
                    arg = NULL;
                }
                if (!arg_names) {
                    char error_msg[100];
                    snprintf(error_msg, sizeof(error_msg), "Named values (name: value) aren't allowed in %s", context);
                    parser_error(error_msg);
                    free(name);
                    name = NULL;
                }
            }
            if (name && !names) {
                names = calloc((size_t)arg_capacity, sizeof(char*));
                if (!names) {
                    fprintf(stderr, "Out of memory\n");
                    exit(1);
                }
            }
            if (is_ref && !refs) {
                refs = calloc((size_t)arg_capacity, sizeof(bool));
                if (!refs) {
                    fprintf(stderr, "Out of memory\n");
                    exit(1);
                }
            }
            if (refs) refs[*arg_count] = is_ref;
            if (names) names[*arg_count] = name;
            args[(*arg_count)++] = arg;

            if (token == COMMA) {
                eat(COMMA);
            } else if (token == RPAREN) {
                break;
            } else {
                char error_msg[100];
                snprintf(error_msg, sizeof(error_msg), "Expected ',' or ')' in %s", context);
                parser_error(error_msg);
                break;
            }
        }
    }

    eat(RPAREN);
    if (arg_names) *arg_names = names;
    if (arg_refs) *arg_refs = refs;
    return args;
}

ASTNode* parse_function_call(char* name, SourceLocation loc) {
    int arg_count;
    char** arg_names;
    bool* arg_refs;
    ASTNode** args = parse_argument_list("function call", &arg_count, &arg_names, &arg_refs);
    ASTNode* node = create_function_call_node(name, args, arg_count, loc);
    node->data.function_call.arg_names = arg_names;   // the call owns them now
    node->data.function_call.arg_is_ref = arg_refs;
    free(args);
    return node;
}

// ==================== return ====================

// ret [expr]
ASTNode* parse_return_statement(void) {
    SourceLocation loc = current_location();
    eat(RETURN);

    ASTNode* expr = NULL;
    if (token != NEWLINE) {
        expr = parse_expression();
    }

    expect_end_of_statement();
    return create_return_node(expr, loc);
}
