#ifndef W_CHECKER_INTERNAL_H
#define W_CHECKER_INTERNAL_H

// shared between the checker's files only; the public API is include/checker.h

#include <stdbool.h>

#include "types.h"
#include "ast.h"

// what the checker is inside of right now
typedef struct {
    ASTNode* function;   // function whose body is being checked
    bool has_return;     // a 'ret' was seen in it (every path is checked separately, at the end)
    int loop_depth;      // > 0 inside a loop body: skip / stop are valid
} CheckerContext;

extern CheckerContext checker_context;

// ==================== scopes.c ====================

typedef struct Symbol {
    char* name;
    DataType type;
    bool is_global;      // declared at the top level (outside every function)
    bool is_ref;         // a ref parameter: the caller's variable
    SourceLocation decl; // where it's declared (for the editor) ...
    const char* module;  // ... in which module (interned; NULL: the main file)
    struct Symbol* next;
} Symbol;

typedef struct FunctionSymbol {
    ASTNode* function;   // the NODE_FUNCTION: name, return type, parameters
    struct FunctionSymbol* next;
} FunctionSymbol;

void init_scopes(void);
void free_scopes(void);

void push_scope(void);
void pop_scope(void);

// false if the name is already declared in the innermost scope (outer ones may be shadowed)
bool declare_variable(const char* name, DataType type, SourceLocation where);
Symbol* lookup_variable(const char* name);

// checking what `declared_name` (a function, global or pod) belongs to: the file errors are
// reported in, and the globals a plain name means. NULL: the main file
void enter_module_of(const char* declared_name);

// false if a function with this name already exists
bool declare_function(ASTNode* function);
FunctionSymbol* lookup_function(const char* name);

// ==================== vecs.c ====================

// a variable, or a chain of fields and items of one (b.items[i].x): something that can change
bool is_place(ASTNode* node);
// [a, b]: its type, for `expected` (a vec type, or TYPE_INFER when nothing is known)
DataType check_vec_literal(ASTNode* node, DataType expected);
DataType check_index(ASTNode* node);
DataType check_method_call(ASTNode* node);
// a field of a vec: v.len
DataType check_vec_field(ASTNode* node);
// is this (already checked) node a vec's len? It can be read, not assigned or passed with ref
bool is_vec_length(ASTNode* node);

// ==================== refs.c ====================

// the variable a `ref` argument names (`b`, or the `b` of `b.pos.x`), or NULL if it isn't one
ASTNode* ref_root(ASTNode* arg);

// one statement's expressions: a variable passed with ref is used nowhere else in them
// (reported once, on `line`)
void check_ref_uses(ASTNode** roots, int count, int line);

// ==================== types.c ====================

// result type of `left op right`; on a type error returns TYPE_ERROR and sets *error
DataType operation_type(DataType left, DataType right, OperatorType op, const char** error);

// the result type of a unary `op operand` (only `not` today), or TYPE_ERROR with *error set
DataType unary_operation_type(DataType operand, OperatorType op, const char** error);

// ==================== expressions.c ====================

// checks an expression, stores its type in node->expr_type and returns it.
// TYPE_ERROR means an error was already reported: don't report another for it
DataType check_expression(ASTNode* node);

// check_expression for a value going somewhere of type `expected` (TYPE_INFER: unknown). Only
// a vec value uses it: [] and [1, 2] take their item type from there
DataType check_expression_expecting(ASTNode* node, DataType expected);

// ==================== statements.c ====================

// a block: its own scope
void check_block(ASTNode* statements);

// a list of statements in the current scope
void check_statements(ASTNode* statements);

void check_statement(ASTNode* node);

// a top-level dec: declared for every function; its value must be a constant
void check_global(ASTNode* node);

// ==================== pods.c ====================

// records every pod's type, then checks their fields (before anything that could use them)
void declare_pods(ASTNode* pods);

// the pod named `name` (NULL if there's none)
ASTNode* find_pod(const char* name);
Parameter* pod_field(ASTNode* pod, const char* name);

// reports a type name no pod defines, and turns it into TYPE_ERROR (no cascade)
bool check_type_known(DataType* type, int line);

DataType check_field_access(ASTNode* node);

// Name(field: value, ...)
DataType check_pod_literal(ASTNode* call, ASTNode* pod);

// ==================== functions.c ====================

// declares every function, so calls can come before definitions
void declare_functions(ASTNode* functions);

void check_function(ASTNode* function);
void check_return(ASTNode* node);
DataType check_call(ASTNode* node);

// ==================== control_flow.c ====================

void check_if(ASTNode* node);
void check_loop(ASTNode* node);
void check_loop_jump(ASTNode* node);

#endif
