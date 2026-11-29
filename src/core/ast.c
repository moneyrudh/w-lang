#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ast.h"

// Constructors only build nodes: names are resolved and types filled in by the checker.

ASTNode* ast = NULL;

// a node with every common field set; the caller fills in node->data
// every field starts zeroed (NULL, false, 0): constructors set what they take
static ASTNode* new_node(NodeType type, SourceLocation loc) {
    ASTNode* node = calloc(1, sizeof(ASTNode));
    if (!node) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    node->type = type;
    node->location = loc;
    node->expr_type = TYPE_ERROR;
    node->next = NULL;
    return node;
}

ASTNode* create_program_node(SourceLocation loc) {
    ASTNode* node = new_node(NODE_PROGRAM, loc);
    node->data.program.functions = NULL;
    node->data.program.globals = NULL;
    node->data.program.pods = NULL;
    node->data.program.uses = NULL;
    node->data.program.libraries = NULL;
    return node;
}

// takes ownership of name and parameters
ASTNode* create_function_node(DataType return_type, char* name, Parameter* parameters, int param_count, ASTNode* body, SourceLocation loc) {
    ASTNode* node = new_node(NODE_FUNCTION, loc);
    node->data.function.return_type = return_type;
    node->data.function.name = name;
    node->data.function.parameters = parameters;
    node->data.function.param_count = param_count;
    node->data.function.body = body;
    node->data.function.c_name = NULL;
    return node;
}

// copies name and the args array (the argument nodes themselves are owned by the call)
ASTNode* create_function_call_node(char* name, ASTNode** args, int arg_count, SourceLocation loc) {
    ASTNode* node = new_node(NODE_FUNCTION_CALL, loc);
    node->data.function_call.name = strdup(name);
    node->data.function_call.args = NULL;
    if (arg_count > 0) {
        node->data.function_call.args = malloc(sizeof(ASTNode*) * arg_count);
        memcpy(node->data.function_call.args, args, sizeof(ASTNode*) * arg_count);
    }
    node->data.function_call.arg_count = arg_count;
    node->data.function_call.arg_names = NULL;
    node->data.function_call.arg_is_ref = NULL;
    node->data.function_call.ext_name = NULL;
    node->data.function_call.is_pod_literal = false;
    return node;
}

// takes ownership of the args array and its nodes
ASTNode* create_log_node(ASTNode** args, int arg_count, SourceLocation loc) {
    ASTNode* node = new_node(NODE_LOG, loc);
    node->data.log.args = args;
    node->data.log.arg_count = arg_count;
    return node;
}

ASTNode* create_return_node(ASTNode* expression, SourceLocation loc) {
    ASTNode* node = new_node(NODE_RETURN, loc);
    node->data.return_statement.expression = expression;
    return node;
}

ASTNode* create_assignment_node(char* target, ASTNode* value, SourceLocation loc) {
    ASTNode* node = new_node(NODE_ASSIGNMENT, loc);
    node->data.assignment.target = strdup(target);
    node->data.assignment.target_type = TYPE_ERROR;
    node->data.assignment.target_field = NULL;
    node->data.assignment.target_is_ref = false;
    node->data.assignment.value = value;
    return node;
}

ASTNode* create_binary_expr_node(ASTNode* left, ASTNode* right, OperatorType operator, SourceLocation loc) {
    ASTNode* node = new_node(NODE_BINARY_EXPR, loc);
    node->data.binary_expr.left = left;
    node->data.binary_expr.right = right;
    node->data.binary_expr.operator = operator;
    return node;
}

ASTNode* create_unary_expr_node(OperatorType operator, ASTNode* operand, SourceLocation loc) {
    ASTNode* node = new_node(NODE_UNARY_EXPR, loc);
    node->data.unary_expr.operator = operator;
    node->data.unary_expr.operand = operand;
    return node;
}

ASTNode* create_if_node(ASTNode* condition, bool negated, ASTNode* body, SourceLocation loc) {
    ASTNode* node = new_node(NODE_IF, loc);
    node->data.if_statement.condition = condition;
    node->data.if_statement.negated = negated;
    node->data.if_statement.body = body;
    node->data.if_statement.else_branch = NULL;
    return node;
}

ASTNode* create_loop_node(ASTNode* condition, bool negated, ASTNode* body, SourceLocation loc) {
    ASTNode* node = new_node(NODE_LOOP, loc);
    node->data.loop_statement.condition = condition;
    node->data.loop_statement.negated = negated;
    node->data.loop_statement.body = body;
    node->data.loop_statement.iterable = NULL;
    node->data.loop_statement.item = NULL;
    node->data.loop_statement.index = NULL;
    node->data.loop_statement.item_type = TYPE_ERROR;
    return node;
}

ASTNode* create_loop_each_node(char* index, char* item, ASTNode* iterable, ASTNode* body, SourceLocation loc) {
    ASTNode* node = create_loop_node(NULL, false, body, loc);
    node->data.loop_statement.iterable = iterable;
    node->data.loop_statement.item = item;
    node->data.loop_statement.index = index;
    return node;
}

ASTNode* create_jump_node(NodeType type, SourceLocation loc) {
    return new_node(type, loc);
}

ASTNode* create_number_node(long long value, SourceLocation loc) {
    ASTNode* node = new_node(NODE_NUMBER, loc);
    node->data.number.value = value;
    return node;
}

ASTNode* create_string_node(char* value, SourceLocation loc) {
    ASTNode* node = new_node(NODE_STRING, loc);
    node->data.string.value = strdup(value);
    return node;
}

ASTNode* create_float_node(double value, SourceLocation loc) {
    ASTNode* node = new_node(NODE_FLOAT, loc);
    node->data.float_val.value = value;
    return node;
}

ASTNode* create_char_node(char value, SourceLocation loc) {
    ASTNode* node = new_node(NODE_CHAR, loc);
    node->data.char_val.value = value;
    return node;
}

ASTNode* create_bool_node(bool value, SourceLocation loc) {
    ASTNode* node = new_node(NODE_BOOL, loc);
    node->data.bool_val.value = value;
    return node;
}

ASTNode* create_variable_node(char* name, SourceLocation loc) {
    ASTNode* node = new_node(NODE_VARIABLE, loc);
    node->data.variable.name = strdup(name);
    node->data.variable.is_global = false;
    node->data.variable.is_ref = false;
    return node;
}

ASTNode* create_var_declaration_node(char* name, DataType type, ASTNode* init_expr, SourceLocation loc) {
    ASTNode* node = new_node(NODE_VAR_DECLARATION, loc);
    node->data.var_declaration.name = strdup(name);
    node->data.var_declaration.type = type;
    node->data.var_declaration.init_expr = init_expr;
    node->data.var_declaration.shadows_outer = false;
    return node;
}

ASTNode* create_pod_node(char* name, DataType type, Parameter* fields, int field_count, SourceLocation loc) {
    ASTNode* node = new_node(NODE_POD_DECL, loc);
    node->data.pod.name = name;
    node->data.pod.type = type;
    node->data.pod.fields = fields;
    node->data.pod.field_count = field_count;
    node->data.pod.owns_memory = false;
    return node;
}

ASTNode* create_index_node(ASTNode* object, ASTNode* index, SourceLocation loc) {
    ASTNode* node = new_node(NODE_INDEX, loc);
    node->data.index.object = object;
    node->data.index.index = index;
    return node;
}

ASTNode* create_method_call_node(ASTNode* object, const char* name, ASTNode** args, int arg_count, SourceLocation loc) {
    ASTNode* node = new_node(NODE_METHOD_CALL, loc);
    node->data.method_call.object = object;
    node->data.method_call.name = strdup(name);
    if (!node->data.method_call.name) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    node->data.method_call.args = args;
    node->data.method_call.arg_count = arg_count;
    return node;
}

ASTNode* create_vec_literal_node(ASTNode** items, int count, SourceLocation loc) {
    ASTNode* node = new_node(NODE_VEC_LITERAL, loc);
    node->data.vec_literal.items = items;
    node->data.vec_literal.count = count;
    return node;
}

ASTNode* create_field_access_node(ASTNode* object, const char* field, SourceLocation loc) {
    ASTNode* node = new_node(NODE_FIELD_ACCESS, loc);
    node->data.field_access.object = object;
    node->data.field_access.field = strdup(field);
    return node;
}

void free_libraries(ExtLibrary* libraries) {
    while (libraries) {
        ExtLibrary* next = libraries->next;
        free(libraries->name);
        free(libraries);
        libraries = next;
    }
}

void free_uses(UseLine* uses) {
    while (uses) {
        UseLine* next = uses->next;
        free(uses->module);
        free(uses->written);
        free(uses->qualifier);
        free(uses->from);
        free(uses);
        uses = next;
    }
}

void free_parameters(Parameter* parameters) {
    while (parameters != NULL) {
        Parameter* next = parameters->next;
        free(parameters->name);
        free(parameters);
        parameters = next;
    }
}

// walks statement lists (`next`) with a loop: recursing on them would overflow the stack
// for a long function. Children (expressions, bodies) are freed recursively; their depth
// is bounded by the parser's nesting limits
void free_ast(ASTNode* node) {
    while (node) {
        ASTNode* next = node->next;
        switch (node->type) {
            case NODE_PROGRAM:
                free_ast(node->data.program.functions);
                free_ast(node->data.program.globals);
                free_ast(node->data.program.pods);
                free_uses(node->data.program.uses);
                free_libraries(node->data.program.libraries);
                break;
            case NODE_FUNCTION:
                free(node->data.function.c_name);
                free(node->data.function.name);
                free_parameters(node->data.function.parameters);
                free_ast(node->data.function.body);
                break;
            case NODE_FUNCTION_CALL:
                free(node->data.function_call.name);
                if (node->data.function_call.args) {
                    for (int i = 0; i < node->data.function_call.arg_count; i++) {
                        free_ast(node->data.function_call.args[i]);
                        if (node->data.function_call.arg_names) free(node->data.function_call.arg_names[i]);
                    }
                    free(node->data.function_call.args);
                    free(node->data.function_call.arg_names);
                    free(node->data.function_call.arg_is_ref);
                }
                break;
            case NODE_LOG:
                for (int i = 0; i < node->data.log.arg_count; i++) {
                    free_ast(node->data.log.args[i]);
                }
                free(node->data.log.args);
                break;
            case NODE_BINARY_EXPR:
                free_ast(node->data.binary_expr.left);
                free_ast(node->data.binary_expr.right);
                break;
            case NODE_UNARY_EXPR:
                free_ast(node->data.unary_expr.operand);
                break;
            case NODE_STRING:
                free(node->data.string.value);
                break;
            case NODE_VARIABLE:
                free(node->data.variable.name);
                break;
            case NODE_VAR_DECLARATION:
                free(node->data.var_declaration.name);
                free_ast(node->data.var_declaration.init_expr);
                break;
            case NODE_ASSIGNMENT:
                free(node->data.assignment.target);
                free_ast(node->data.assignment.target_field);
                free_ast(node->data.assignment.value);
                break;
            case NODE_RETURN:
                free_ast(node->data.return_statement.expression);
                break;
            case NODE_IF: {
                free_ast(node->data.if_statement.condition);
                free_ast(node->data.if_statement.body);
                // an elf / nor / else chain can be long: walk it with a loop too
                ASTNode* branch = node->data.if_statement.else_branch;
                while (branch) {
                    ASTNode* following = branch->data.if_statement.else_branch;
                    free_ast(branch->data.if_statement.condition);
                    free_ast(branch->data.if_statement.body);
                    free(branch);
                    branch = following;
                }
                break;
            }
            case NODE_LOOP:
                free_ast(node->data.loop_statement.condition);
                free_ast(node->data.loop_statement.body);
                free_ast(node->data.loop_statement.iterable);
                free(node->data.loop_statement.item);
                free(node->data.loop_statement.index);
                break;
            case NODE_SKIP:
            case NODE_STOP:
                break;
            case NODE_POD_DECL:
                free(node->data.pod.name);
                free_parameters(node->data.pod.fields);
                break;
            case NODE_FIELD_ACCESS:
                free_ast(node->data.field_access.object);
                free(node->data.field_access.field);
                break;
            case NODE_INDEX:
                free_ast(node->data.index.object);
                free_ast(node->data.index.index);
                break;
            case NODE_METHOD_CALL:
                free_ast(node->data.method_call.object);
                free(node->data.method_call.name);
                for (int i = 0; i < node->data.method_call.arg_count; i++) {
                    free_ast(node->data.method_call.args[i]);
                }
                free(node->data.method_call.args);
                break;
            case NODE_VEC_LITERAL:
                for (int i = 0; i < node->data.vec_literal.count; i++) {
                    free_ast(node->data.vec_literal.items[i]);
                }
                free(node->data.vec_literal.items);
                break;
            case NODE_NUMBER:
            case NODE_FLOAT:
            case NODE_CHAR:
            case NODE_BOOL:
                break;
        }
        free(node);
        node = next;
    }
}
