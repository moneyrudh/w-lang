#ifndef W_PARSER_INTERNAL_H
#define W_PARSER_INTERNAL_H

// shared between the parser's files only; the public API is include/parser.h

#include <stdbool.h>

#include "types.h"
#include "ast.h"

// current lookahead token
extern TokenType token;

// Nesting limits. The parser, checker, code generator and free_ast() recurse over the
// tree, so input nested beyond these is an error rather than a stack overflow.
// Expression levels: each '(', 'not' / '!', call argument list, and each operator in a
// chain (a + b + c is two levels deep). Statement levels: blocks and one-line bodies.
// Each level becomes at most one bracket level in the generated C, and clang rejects C
// nested more than 256 brackets deep, so together they stay under that (with room for the
// function's own braces and a printf call).
#define MAX_EXPRESSION_DEPTH 150
#define MAX_STATEMENT_DEPTH 100

// elf / nor / else branches in one conditional. The C is an `else if` chain, which C
// compilers parse recursively (Apple clang crashes at about 5,000)
#define MAX_CONDITIONAL_BRANCHES 1000

// ==================== parser.c: tokens, statements, blocks ====================

// reports a syntax error on the current token's line, unless this statement already has
// an error (panic mode: one error per broken statement, see parser.c)
void parser_error(const char* message);

// true once the current statement has a syntax error (later ones in it are not reported)
bool in_panic(void);

// the current token's line, for the node being built
SourceLocation current_location(void);

// consumes the current token if it is _token. Otherwise reports "Expected X, got Y",
// consumes nothing and returns false; callers carry on and recovery happens per statement
bool eat(TokenType _token);

// error recovery: drop the rest of the current line (closing any brackets left open)
void skip_rest_of_line(void);

// error recovery: drop an indented block (from its INDENT to the matching DEDENT), if one is next
void skip_indented_block(void);

// a new statement-like unit (e.g. each field line of a pod) gets its own one error
void start_statement(void);

// a statement ends at the end of its line
void expect_end_of_statement(void);

ASTNode* parse_statement(void);

// an indented block: statements up to the DEDENT that closes it
ASTNode* parse_block(void);

// ==================== modules (parser.c) ====================

// after an IDENTIFIER (already eaten, its text in `name`, which this takes ownership of): when
// it's a module this file uses and a '.' follows, the module's name joined with the next one
// ("util.speed" -> "lib.util.speed"); otherwise name itself
char* take_qualified(char* name, SourceLocation start);
// how long the name take_qualified just took is as written (util.speed: 10), for the editor
extern int written_length;
// in a module's file, the module's own name for something it defines or calls (takes ownership)
char* in_this_module(char* name);
// is `name` what this file calls a module it uses? (a variable can't be called that)
bool is_module_name(const char* name);
// is the file being parsed a module (not the program's main file)?
bool in_a_module(void);

// ==================== expressions.c ====================

ASTNode* parse_expression(void);

// .field / .method(args) / [index] after an operand, chained (each counts toward the nesting limit)
ASTNode* parse_postfix_chain(ASTNode* object);

// the nesting limit for constructs parsed outside expressions.c: enter returns false (after
// reporting) when one more level would pass MAX_EXPRESSION_DEPTH; leave undoes an enter
bool expression_enter(void);
void expression_leave(void);

// ==================== statements.c ====================

// num, real, chr, str, bool, zil (TYPE_ERROR after reporting if it isn't a type)
DataType parse_type_specifier(void);

ASTNode* parse_variable_declaration(void);

// called after the target name, at '='
ASTNode* parse_assignment(char* name, SourceLocation loc);

ASTNode* parse_log(void);

// pod Name with an indented list of `field: type` (top level only)
ASTNode* parse_pod(void);

// ==================== functions.c ====================

ASTNode* parse_function(void);
// after 'ext': `fun ...` (a C function), or NULL after reporting anything else
ASTNode* parse_ext_function(void);

// '(' argument, ... ')': a malloc'd array (NULL when empty) the caller owns, with its count in
// arg_count. An argument is `value` or `name: value` (for pod values); the names come back in
// *arg_names (NULL when there are none; NULL entries for unnamed ones), or are reported as an
// error when arg_names is NULL. `ref value` arguments come back as true entries in *arg_refs (NULL
// when there are none), or are an error when arg_refs is NULL. `context` names the construct in
// errors ("function call", "log")
ASTNode** parse_argument_list(const char* context, int* arg_count, char*** arg_names, bool** arg_refs);

// called after the function name, at '('
ASTNode* parse_function_call(char* name, SourceLocation loc);

ASTNode* parse_return_statement(void);

// ==================== control_flow.c ====================

// say / when / lest  cond  body  { elf [lest] cond body | nor cond body }  [ else body ]
ASTNode* parse_conditional(void);

// 'elf', 'nor' or 'else' with no conditional before it: reports, parses, discards
ASTNode* parse_stray_branch(void);

// loop while cond body | loop until cond body | loop forever body
ASTNode* parse_loop(void);

// skip / stop
ASTNode* parse_loop_jump(void);

#endif
