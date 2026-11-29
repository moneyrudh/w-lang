#ifndef W_CODEGEN_INTERNAL_H
#define W_CODEGEN_INTERNAL_H

// shared between the code generator's files only; the public API is include/codegen.h

#include <stdio.h>
#include <stdbool.h>

#include "types.h"
#include "ast.h"

// ==================== codegen.c ====================

// emits any node: statements at indent_level, expressions inline (indent_level 0)
void generate(FILE* output, ASTNode* node, int indent_level);

// generates each statement in a linked list at the given indent
void generate_block(FILE* output, ASTNode* statements, int indent_level);

// ==================== expressions.c ====================

// NODE_NUMBER / STRING / FLOAT / CHAR / BOOL
void generate_literal(FILE* output, ASTNode* node);

void generate_variable(FILE* output, ASTNode* node);
void generate_binary_expr(FILE* output, ASTNode* node, int indent_level);
void generate_unary_expr(FILE* output, ASTNode* node, int indent_level);

// as a statement when indent_level > 0, otherwise inline in an expression
void generate_function_call(FILE* output, ASTNode* node, int indent_level);
// an ext fun's C prototype
void generate_ext_declaration(FILE* output, ASTNode* node);

// a variable or a field chain of one, as a place to assign or take the address of: the
// variable itself (a global str too, not the copy a read makes), then its fields
void generate_place(FILE* output, ASTNode* node);

// does a place go through a vec's item (v[i], b.items[i].x)? Finding the item takes its address,
// so a value going into it is worked out first: the value may change the vec
bool place_has_item(ASTNode* node);

// A read of a global's or ref's field or item (g.x, g.items[i]): read where it is, not through a
// copy of the whole global (only text or a vec read out is copied, by the caller). read_in_place
// says whether the chain starts at a global or ref; generate_read_place emits it, never changing
// anything (an item is read with _at, not _at_mut)
bool read_in_place(ASTNode* node);
void generate_read_place(FILE* output, ASTNode* node);

// expr, cast to target_type when the types differ
void generate_expression_with_cast(FILE* output, ASTNode* expr, DataType target_type);

// "(type)" when converting from -> to needs a cast
void generate_cast_if_needed(FILE* output, DataType from, DataType to);

// ==================== statements.c ====================

void generate_var_declaration(FILE* output, ASTNode* node, int indent_level);
void generate_assignment(FILE* output, ASTNode* node, int indent_level);
void generate_log_statement(FILE* output, ASTNode* node, int indent_level);
void generate_return(FILE* output, ASTNode* node, int indent_level);

// ==================== functions.c ====================

// full definition: signature + body
void generate_function(FILE* output, ASTNode* node, int indent_level);

// forward declaration: signature + ';'
void generate_function_declaration(FILE* output, ASTNode* node);

// the globals list, so w() (main) can initialize str globals; and the current function's return type
void set_program_globals(ASTNode* globals);
DataType current_return_type(void);
// a `fun w()` without a return type: its main() returns 0
bool current_is_zil_entry_point(void);

// ==================== control_flow.c ====================

// NODE_IF chain -> if (...) { } else if (...) { } else { }
void generate_if(FILE* output, ASTNode* node, int indent_level);

// NODE_LOOP -> while (...) { }
void generate_loop(FILE* output, ASTNode* node, int indent_level);

// NODE_SKIP / NODE_STOP -> continue; / break;
void generate_loop_jump(FILE* output, ASTNode* node, int indent_level);

// ==================== arithmetic.c ====================
// num arithmetic: + - * -x wrap around (D11), / % stop on a zero divisor with the W line

void emit_arithmetic_runtime(FILE* output);

// emits a num + - * / % and returns true; false (nothing emitted) for anything else. Inside a
// global's value (a C constant) / and % don't call W__div
bool generate_num_arithmetic(FILE* output, ASTNode* binary_expr, bool in_global);
void generate_num_negation(FILE* output, ASTNode* operand);

// set while emitting globals' values (file-scope C constants)
void set_in_global_value(bool in_global);

// ==================== pods.c ====================
// pods: structs, compound literals, field access, print functions for log

void emit_pod_types(FILE* output, ASTNode* pods);
void emit_pod_printers(FILE* output, ASTNode* pods);
void generate_pod_literal(FILE* output, ASTNode* call, bool in_global);
// a pod's empty value: zero, with "" for every str in it (also for a dec without a value)
void generate_pod_default(FILE* output, DataType pod_type, bool in_global);
// copy / free / set / temp for each pod with text (after emit_pod_types and the string runtime)
void emit_pod_ownership(FILE* output, ASTNode* pods);

// ==================== vecs.c ====================
// vecs: a C type and functions per vec[T] (copy-on-write ring buffers), and their expressions

// typedef struct W__vec3_t_b* W__vec3_t; (before the pods, which may contain vecs)
void emit_vec_types(FILE* output);
// the blocks' structs, then every vec function's prototype (after the pods' structs)
void emit_vec_blocks(FILE* output);
void emit_vec_prototypes(FILE* output);
// the functions themselves (after the pods' functions)
void emit_vec_functions(FILE* output);
void generate_vec_literal(FILE* output, ASTNode* node);
void generate_index(FILE* output, ASTNode* node);
// v[i] as a place to assign or change (gives the vec a block of its own first)
void generate_index_place(FILE* output, ASTNode* node);
// v.len; in_place reads a global or ref vec where it is, not through a copy
void generate_vec_length(FILE* output, ASTNode* object, bool in_place);
void generate_method_call(FILE* output, ASTNode* node, int indent_level);
void generate_field_access(FILE* output, ASTNode* node);
// W__Ball_p_print(value)
void generate_pod_print(FILE* output, ASTNode* value);
DataType pod_field_type(ASTNode* pod, const char* name);

// is a global's value being emitted (a C constant)?
bool in_global_value_now(void);

// ==================== strings.c ====================
// Strings own their text; the generated C frees it (see the top of strings.c)

bool program_uses_str(ASTNode* program);

// str, vec, or a pod with one of those (here or deeper): stored values are copies (for a vec, a
// shared reference) the variable owns
bool type_owns_memory(DataType type);
// "W__str_copy(" / "W__Ball_p_copy(", "W__temp(" / "W__Ball_p_temp(", "W__str_set(&" / "W__Ball_p_set(&"
void emit_copy_open(FILE* output, DataType type);
void emit_temp_open(FILE* output, DataType type);
void emit_set_open(FILE* output, DataType type);
// free(name); / W__Ball_p_free(name);
void emit_owned_free(FILE* output, DataType type, const char* name);
// the value, or for NULL the type's empty value ("", the empty vec, or a pod with empty strs)
void generate_owned_value(FILE* output, ASTNode* value, DataType type);
void emit_string_runtime(FILE* output);

// a join (a + b) or a call returning str somewhere in the expression / the statement's own expressions
bool expression_makes_temps(ASTNode* expr);
bool statement_makes_temps(ASTNode* statement);

// a function's start (W__fmark, copies of str parameters) and end
void strings_begin_function(FILE* output, ASTNode* function, int indent_level);
void strings_end_function(void);

// blocks: closing one frees the str variables declared in it
void strings_open_scope(void);
void strings_close_scope(FILE* output, int indent_level);
// closes a scope whose end can't be reached (nothing is emitted)
void strings_discard_scope(void);
// the variable (mangled name) owns a value of this type: freed when its scope ends
void strings_own(const char* mangled_name, DataType type);
// before declaring a str that shadows one this function owns: keep the outer one under an alias
void strings_shadow(FILE* output, int indent_level, const char* mangled_name);

// a loop body, so stop / skip know which variables they leave behind
void strings_begin_loop_body(void);
void strings_end_loop_body(void);

// W__temps_free(W__fmark); when the function makes temporaries
void strings_free_temps(FILE* output, int indent_level);
bool strings_function_has_mark(void);

// before ret: free temporaries and every live str variable
void strings_free_for_return(FILE* output, int indent_level);

// before stop / skip: the str variables declared inside the loop body
void strings_free_for_loop_jump(FILE* output, int indent_level);

// main()'s first lines: give str globals their first value
void strings_emit_global_inits(FILE* output, ASTNode* globals, int indent_level);

// ==================== formatters.c ====================

// W__name_v / W__name_f; w() -> main. Returns a static buffer (copy it to keep it)
const char* mangle_identifier(const char* w_name, bool is_function);
const char* mangle_init_temp(const char* w_name);
const char* mangle_field(const char* w_name);

// a variable as an expression: W__x_v, or (*W__x_v) for a ref parameter
const char* variable_c_name(const char* w_name, bool is_ref);

// emit indentation (level * 4 spaces)
void emit_indent(FILE* out, int level);

// emit standard C includes block
void emit_c_includes(FILE* out);

// emit complete function signature with parameters, then " {\n"
void emit_function_signature(FILE* out, const char* return_type, const char* name,
                             Parameter* params, int param_count);

// emit function forward declaration (signature + semicolon)
void emit_function_declaration(FILE* out, const char* return_type, const char* name,
                                Parameter* params, int param_count);

// emit "(type)" cast to to_type if the types differ
void emit_cast(FILE* out, DataType from_type, DataType to_type);

// get binary operator string with proper spacing (e.g., " + ", " * ")
const char* get_binary_operator_string(OperatorType op);

#endif
