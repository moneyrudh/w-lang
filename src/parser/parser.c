#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "lexer.h"
#include "parser.h"
#include "names.h"
#include "parser/internal.h"
#include "diagnostics.h"
#include "language/token_registry.h"

TokenType token;

// the token consumed before `token`, to tell whether we're at the start of a statement
static TokenType prev_token = NEWLINE;

// ==================== errors & recovery ====================
//
// Panic mode: the first syntax error in a statement is reported, later ones in the same
// statement are not (they're almost always caused by the first). After the statement,
// recover() skips to the next line and parsing goes on, so each broken statement gives
// one error and the rest of the file is still checked.

// set by the current statement's first syntax error. Only the parser's own errors count:
// when the layout pass returns a NEWLINE it has already scanned the next line, so lexer
// errors seen meanwhile belong to that line, not to this statement
static bool panicking = false;

// tokens consumed so far, and when the current statement started: recovery must always
// move forward, or a statement that consumed nothing would be retried forever
static long tokens_consumed = 0;
static long statement_start = 0;

// the token the current statement started with: only statements that take an indented
// body (fun, conditionals, loops) let recover() treat the next indented lines as theirs
static TokenType statement_token = 0;

static bool takes_body(TokenType tok) {
    switch (tok) {
        case FUN: case SAY: case WHEN: case LEST: case ELF: case NOR: case ELSE: case LOOP:
            return true;
        default:
            return false;
    }
}

bool in_panic(void) {
    return panicking;
}

void start_statement(void) {
    panicking = false;
    statement_start = tokens_consumed;
    statement_token = token;
}


void parser_error(const char* message) {
    if (in_panic()) return;
    report_error(token_line, "%s", message);
    panicking = true;
}

static void advance(void) {
    prev_token = token;
    token = yylex();
    tokens_consumed++;

    // reported here rather than by the lexer, so it counts as this statement's one error
    char symbol;
    int line;
    if (lexer_unclosed_bracket(&symbol, &line) && !in_panic()) {
        report_error(line, "'%c' was never closed", symbol);
        panicking = true;
    }
}

SourceLocation current_location(void) {
    SourceLocation loc = {token_line, token_column, NULL};
    return loc;
}

// ==================== statements & blocks ====================

void skip_rest_of_line(void) {
    // a bracket the broken statement left open must not swallow the lines after it. Only
    // mid-line: at a NEWLINE the brackets are balanced, except ones the lexer already
    // scanned on the next line, which belong to the next statement
    if (token != NEWLINE && token != DEDENT && token != 0) {
        lexer_close_brackets();
    }
    while (token != NEWLINE && token != DEDENT && token != 0) {
        advance();
    }
    if (token == NEWLINE) advance();
}

void skip_indented_block(void) {
    if (token != INDENT) return;
    int level = 0;
    while (token != 0) {
        if (token == INDENT) {
            level++;
        } else if (token == DEDENT) {
            level--;
            if (level == 0) {
                advance();
                return;
            }
        }
        advance();
    }
}

// after a statement with an error: move to the start of the next statement
static void recover(void) {
    bool moved = tokens_consumed > statement_start;
    bool at_statement_start = moved && (prev_token == NEWLINE || prev_token == DEDENT || prev_token == INDENT);
    if (!at_statement_start && token != DEDENT && token != 0) {
        skip_rest_of_line();
    }
    // the broken statement's indented body is still parsed for its own errors. After a
    // statement without a body, an indented line is left to parse_statement() to report
    if (token == INDENT && takes_body(statement_token)) {
        free_ast(parse_block());
    }
}

void expect_end_of_statement(void) {
    if (token == NEWLINE) {
        eat(NEWLINE);
        return;
    }
    if (token == SEMICOLON) {
        parser_error("W doesn't use ';' - end the statement with a new line");
    } else {
        parser_error("Expected end of line after statement");
    }
    skip_rest_of_line();
}

ASTNode* parse_block(void) {
    if (token == NEWLINE) advance();
    if (token != INDENT) {
        parser_error("Expected an indented block");
        return NULL;
    }
    advance();   // INDENT

    // errors inside the block belong to its statements, not to the statement that owns it
    bool outer_panicking = in_panic();

    ASTNode* head = NULL;
    ASTNode* tail = NULL;
    while (token != DEDENT && token != 0) {
        start_statement();
        ASTNode* statement = parse_statement();
        if (in_panic()) recover();
        if (!statement) continue;
        if (head == NULL) {
            head = statement;
        } else {
            tail->next = statement;
        }
        tail = statement;
    }

    if (token == DEDENT) advance();
    panicking = outer_panicking;
    return head;
}

// ==================== nesting limit ====================

static int statement_depth = 0;

// skips everything nested too deeply, without recursing into it. A statement at the start of
// a line is a whole block too deep: skip to the end of that block (its DEDENT is left for
// parse_block). One in the middle of a line is a one-line body: skip the line and the block
// that belongs to it (up to and including its DEDENT), and nothing after that
static void skip_too_deep(void) {
    bool line_start = prev_token == NEWLINE || prev_token == INDENT || prev_token == DEDENT;
    if (!line_start) {
        skip_rest_of_line();
        if (token != INDENT) return;
    }
    int level = 0;
    while (token != 0) {
        if (token == INDENT) {
            level++;
        } else if (token == DEDENT) {
            if (level == 0) break;
            level--;
            if (level == 0 && !line_start) {
                advance();
                break;
            }
        }
        advance();
    }
}

static ASTNode* parse_one_statement(void);

ASTNode* parse_statement(void) {
    if (statement_depth >= MAX_STATEMENT_DEPTH) {
        char error_msg[100];
        snprintf(error_msg, sizeof(error_msg), "Statements nested too deeply (more than %d levels)",
                 MAX_STATEMENT_DEPTH);
        parser_error(error_msg);
        skip_too_deep();
        return NULL;
    }
    statement_depth++;
    ASTNode* node = parse_one_statement();
    statement_depth--;
    return node;
}

static ASTNode* parse_one_statement(void) {
    SourceLocation loc = current_location();
    switch (token) {
        case NEWLINE:
            // left over after an error that stopped at the end of a line
            eat(NEWLINE);
            return NULL;
        case INDENT: {
            parser_error("Unexpected indentation");
            // parse the stray block anyway so its contents get checked
            ASTNode* stray = parse_block();
            free_ast(stray);
            return NULL;
        }
        case POD:
            // reported once; the pod's lines are skipped (they belong at the top level)
            parser_error("Pods are declared at the top level, not inside a function");
            skip_rest_of_line();
            skip_indented_block();
            return NULL;
        case LOG:
            return parse_log();
        case INT_LITERAL:
        case LPAREN:
            {
                ASTNode* expr = parse_expression();
                expect_end_of_statement();
                return expr;
            }
        case DEC:
            return parse_variable_declaration();
        case RETURN:
            return parse_return_statement();
        case SAY:
        case WHEN:
        case LEST:
            return parse_conditional();
        case ELF:
        case NOR:
        case ELSE:
            return parse_stray_branch();
        case LOOP:
            return parse_loop();
        case SKIP:
        case STOP:
            return parse_loop_jump();
        case IDENTIFIER: {
            char* name = strdup(yylval.string);
            eat(IDENTIFIER);
            name = take_qualified(name, loc);   // util.speed = 3, util.reset()
            int length = written_length;

            ASTNode* node = NULL;
            if (token == DOT || token == LBRACKET) {
                // a.b[i].c = value, or v.add(x) (a method call is a statement of its own)
                ASTNode* root = create_variable_node(name, loc);
                root->data.variable.length = length;
                ASTNode* target = parse_postfix_chain(root);
                if (token == ASSIGNMENT) {
                    node = parse_assignment(name, loc);
                    if (node) {
                        node->data.assignment.target_field = target;
                    } else {
                        free_ast(target);
                    }
                } else if (target && target->type == NODE_METHOD_CALL) {
                    node = target;
                    expect_end_of_statement();
                } else {
                    parser_error(target && target->type == NODE_INDEX
                        ? "Expected '=' after an item (an item on its own does nothing)"
                        : "Expected '=' after a field (a field on its own does nothing)");
                    free_ast(target);
                }
            } else if (token == ASSIGNMENT) {
                node = parse_assignment(name, loc);
                if (node) node->data.assignment.target_length = length;
            } else if (token == LPAREN) {
                name = in_this_module(name);
                node = parse_function_call(name, loc);
                if (node) node->data.function_call.name_length = length;
                if (node && (token == DOT || token == LBRACKET)) {
                    // make().add(x): the checker reports that it changes nothing that lasts
                    node = parse_postfix_chain(node);
                    if (token == ASSIGNMENT) {
                        parser_error("Only a variable, or a field or item of one, can be assigned");
                    } else if (node->type != NODE_METHOD_CALL) {
                        parser_error("Expected a call: a value on its own does nothing");
                    }
                }
                expect_end_of_statement();
            } else {
                parser_error("Expected '=' or '(' after identifier");
            }
            free(name);
            return node;
        }
        default: {
            parser_error("Unexpected token in statement.");
            skip_rest_of_line();
            return NULL;
        }
    }
}

// ==================== modules ====================

static char* parser_module = NULL;     // the file's module, or NULL for the main file
static UseLine* file_uses = NULL;      // its `use` lines, for qualified names

static ModuleResolver resolver = NULL;

void parser_set_resolver(ModuleResolver r) {
    resolver = r;
}

void parser_set_module(const char* module) {
    free(parser_module);
    parser_module = module ? name_qualified(NULL, module) : NULL;
}

static bool w_calls_allowed = false;

void parser_allow_w_calls(bool allowed) {
    w_calls_allowed = allowed;
}

bool in_a_module(void) {
    return parser_module != NULL || w_calls_allowed;
}

bool is_module_name(const char* name) {
    for (UseLine* u = file_uses; u; u = u->next) {
        if (strcmp(u->qualifier, name) == 0) return true;
    }
    return false;
}

int written_length = 0;

char* take_qualified(char* name, SourceLocation start) {
    written_length = (int)strlen(name);
    if (token != DOT) return name;
    UseLine* use = NULL;
    for (UseLine* u = file_uses; u; u = u->next) {
        if (strcmp(u->qualifier, name) == 0) use = u;
    }
    if (!use) return name;
    eat(DOT);
    if (token != IDENTIFIER && token != MAIN) {   // MAIN: a module's w(), an ordinary function there
        char error_msg[160];
        snprintf(error_msg, sizeof(error_msg), "Expected a name after '%s.' (what the module defines)", name);
        parser_error(error_msg);
        return name;
    }
    const char* last = token == MAIN ? token_registry_get_lexeme(MAIN) : yylval.string;
    if (token_line == start.line && token_column > start.column) {   // util.speed, util . speed
        written_length = token_column + (int)strlen(last) - start.column;
    }
    char* qualified = name_qualified(use->module, last);
    eat(token);
    free(name);
    return qualified;
}

char* in_this_module(char* name) {
    if (!parser_module || strchr(name, '.')) return name;
    char* qualified = name_qualified(parser_module, name);
    free(name);
    return qualified;
}

static char* copy_text(const char* text) {
    char* copy = name_qualified(NULL, text);
    return copy;
}

// use name / use folder.name: the module's file is name.w / folder/name.w, next to this file
static UseLine* parse_use(void) {
    int line = token_line;
    eat(USE);
    if (token != IDENTIFIER) {
        parser_error("Expected a module's name after 'use' (use math, use lib.shapes)");
        skip_rest_of_line();
        return NULL;
    }
    char* written = copy_text(yylval.string);
    char* last = copy_text(yylval.string);
    eat(IDENTIFIER);
    while (token == DOT) {
        eat(DOT);
        if (token != IDENTIFIER) {
            parser_error("Expected a name after '.' in 'use'");
            free(written);
            free(last);
            skip_rest_of_line();
            return NULL;
        }
        char* longer = name_qualified(written, yylval.string);
        free(written);
        written = longer;
        free(last);
        last = copy_text(yylval.string);
        eat(IDENTIFIER);
    }
    expect_end_of_statement();

    UseLine* use = malloc(sizeof(UseLine));
    if (!use) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    // the module's id: its path from the main file's folder (this file's folder, then written)
    char* folder = parser_module ? name_module(parser_module) : NULL;
    use->module = resolver ? resolver(folder, written) : name_qualified(folder, written);
    free(folder);
    use->written = written;
    use->qualifier = last;
    use->from = parser_module ? copy_text(parser_module) : NULL;
    use->line = line;
    use->next = NULL;
    return use;
}

// lib "name", after 'ext'. The name goes to the C linker (and pkg-config), so it's only
// letters, digits and _ . + -
static ExtLibrary* parse_ext_library(void) {
    eat(IDENTIFIER);   // lib
    if (token != STRING_LITERAL) {
        parser_error("Expected the library's name after 'ext lib' (ext lib \"raylib\")");
        skip_rest_of_line();
        return NULL;
    }
    const char* name = yylval.string;
    bool ok = name[0] != '\0' && name[0] != '-';
    for (const char* c = name; *c && ok; c++) {
        ok = isalnum((unsigned char)*c) || *c == '_' || *c == '.' || *c == '+' || *c == '-';
    }
    if (!ok) {
        parser_error("A library's name is letters, digits and _ . + - (ext lib \"raylib\")");
        skip_rest_of_line();
        return NULL;
    }
    ExtLibrary* library = malloc(sizeof(ExtLibrary));
    if (!library) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    library->name = copy_text(name);
    library->next = NULL;
    eat(STRING_LITERAL);
    expect_end_of_statement();
    return library;
}

ASTNode* parse(void) {
    prev_token = NEWLINE;
    tokens_consumed = statement_start = 0;
    panicking = false;
    advance();

    ASTNode* program = create_program_node(current_location());

    // use lines come first: what follows may name what they load
    file_uses = NULL;
    UseLine* last_use = NULL;
    while (token == USE) {
        start_statement();
        UseLine* use = parse_use();
        if (in_panic()) recover();
        if (!use) continue;
        bool same_module = false;
        for (UseLine* u = file_uses; u; u = u->next) same_module |= strcmp(u->module, use->module) == 0;
        if (is_module_name(use->qualifier)) {
            if (same_module) {
                report_error(use->line, "'%s' is already used above", use->written);
            } else {
                report_error(use->line, "Two modules here are called '%s'", use->qualifier);
            }
            use->next = NULL;
            free_uses(use);
            continue;
        }
        if (last_use) last_use->next = use; else program->data.program.uses = use;
        last_use = use;
        file_uses = program->data.program.uses;
    }

    // yylex() returns 0 at end of input
    ASTNode* last_function = NULL;
    ASTNode* last_global = NULL;
    ASTNode* last_pod = NULL;
    while (token != 0) {
        start_statement();

        // an indented block where none belongs: one error, and its contents are still checked
        if (token == INDENT) {
            parser_error("Unexpected indentation");
            free_ast(parse_block());
            continue;
        }
        if (token == DEDENT) {
            advance();   // the end of such a block; already reported
            continue;
        }

        if (token == USE) {
            parser_error("'use' goes at the top of the file, before everything else");
            skip_rest_of_line();
            continue;
        }

        // a pod (a type with named fields)
        if (token == POD) {
            ASTNode* pod = parse_pod();
            if (in_panic()) recover();
            if (!pod) continue;
            if (last_pod == NULL) {
                program->data.program.pods = pod;
            } else {
                last_pod->next = pod;
            }
            last_pod = pod;
            continue;
        }

        // a global variable
        if (token == DEC) {
            ASTNode* global = parse_variable_declaration();
            if (in_panic()) recover();
            if (!global) continue;
            global->data.var_declaration.name = in_this_module(global->data.var_declaration.name);
            if (last_global == NULL) {
                program->data.program.globals = global;
            } else {
                last_global->next = global;
            }
            last_global = global;
            continue;
        }

        // ext lib "raylib": a C library to link with
        if (token == EXT) {
            eat(EXT);
            if (token == IDENTIFIER && strcmp(yylval.string, "lib") == 0) {
                ExtLibrary* library = parse_ext_library();
                if (in_panic()) recover();
                if (library) {   // in the order written: static libraries need it
                    ExtLibrary** end = &program->data.program.libraries;
                    while (*end) end = &(*end)->next;
                    *end = library;
                }
                continue;
            }
            // ext fun ...: a C function, listed with the others
            ASTNode* function = parse_ext_function();
            if (in_panic()) recover();
            if (!function) continue;
            function->data.function.name = in_this_module(function->data.function.name);
            if (last_function == NULL) {
                program->data.program.functions = function;
            } else {
                last_function->next = function;
            }
            last_function = function;
            continue;
        }

        if (token != FUN) {
            char error_msg[100];
            snprintf(error_msg, sizeof(error_msg),
                "Unexpected %s at top level. Expected 'fun', 'dec', 'pod' or 'ext'.",
                token_registry_describe(token));
            parser_error(error_msg);
            recover();
            continue;
        }

        ASTNode* function = parse_function();
        if (in_panic()) recover();
        if (!function) continue;
        function->data.function.name = in_this_module(function->data.function.name);

        if (last_function == NULL) {
            program->data.program.functions = function;
        } else {
            last_function->next = function;
        }
        last_function = function;
    }

    lexer_close_brackets();
    file_uses = NULL;
    return program;
}

bool eat(TokenType _token) {
    if (token == _token) {
        advance();
        return true;
    }
    char error_msg[100];
    snprintf(error_msg, sizeof(error_msg), "Expected %s, got %s",
             token_registry_describe(_token), token_registry_describe(token));
    parser_error(error_msg);
    return false;
}

