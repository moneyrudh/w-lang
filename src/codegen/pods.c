// pods in the generated C: a struct per pod, compound literals for pod values, and a print
// function per pod for log. A pod is a plain value (D13), exactly like a C struct.
//
//   pod Ball               typedef struct W__Ball_p {
//       x: real                float W__x_m;
//       hp: num                int W__hp_m;
//                          } W__Ball_p;
//   Ball(x: 1, hp: 3)      ((W__Ball_p){ .W__x_m = (float)1, .W__hp_m = 3 })

#include <stdio.h>
#include <string.h>

#include "codegen/internal.h"
#include "codegen/c_syntax.h"
#include "language/type_registry.h"
#include "user_types.h"

// ==================== types ====================

// a pod's struct after the structs of the pods it contains (the checker ruled out cycles)
static void emit_pod_type(FILE* output, ASTNode* pod, ASTNode** done, int* done_count) {
    for (int i = 0; i < *done_count; i++) {
        if (done[i] == pod) return;
    }
    done[(*done_count)++] = pod;
    for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
        ASTNode* inner = is_user_type(f->type) ? user_type_pod(f->type) : NULL;
        if (inner) emit_pod_type(output, inner, done, done_count);
    }

    const char* c_name = get_c_type_from_enum(pod->data.pod.type);
    fprintf(output, C_TYPEDEF_STRUCT "%s" C_LBRACE, c_name);
    for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
        emit_indent(output, 1);
        fprintf(output, "%s %s" C_SEMICOLON_NL, get_c_type_from_enum(f->type), mangle_field(f->name));
    }
    fprintf(output, C_RBRACE_INLINE C_SPACE "%s" C_SEMICOLON_NL C_NEWLINE, c_name);
}

void emit_pod_types(FILE* output, ASTNode* pods) {
    int count = 0;
    for (ASTNode* p = pods; p; p = p->next) count++;
    if (count == 0) return;

    ASTNode* done[count];
    int done_count = 0;
    for (ASTNode* p = pods; p; p = p->next) {
        emit_pod_type(output, p, done, &done_count);
    }
}

// ==================== printing (log) ====================

// void W__Ball_p_print(W__Ball_p v) { printf("Ball(x: %f, hp: %d)", v.W__x_m, v.W__hp_m); }
// (nested pods call their own print function, so they're declared first)
void emit_pod_printers(FILE* output, ASTNode* pods) {
    for (ASTNode* pod = pods; pod; pod = pod->next) {
        fprintf(output, C_VOID C_SPACE C_POD_PRINT_FORMAT C_PRINT_PARAM C_SEMICOLON_NL, user_type_c_name(pod->data.pod.type),
                get_c_type_from_enum(pod->data.pod.type));
    }
    for (ASTNode* pod = pods; pod; pod = pod->next) {
        fprintf(output, C_VOID C_SPACE C_POD_PRINT_FORMAT C_PRINT_PARAM C_LBRACE, user_type_c_name(pod->data.pod.type),
                get_c_type_from_enum(pod->data.pod.type));
        emit_indent(output, 1);
        fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE "%s(" C_STRING_QUOTE C_RPAREN C_SEMICOLON_NL, pod->data.pod.name);
        for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
            const char* field = mangle_field(f->name);
            emit_indent(output, 1);
            fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE "%s%s: " C_STRING_QUOTE C_RPAREN C_SEMICOLON_NL,
                    f == pod->data.pod.fields ? "" : C_LIST_SEPARATOR, f->name);
            emit_indent(output, 1);
            if (is_user_type(f->type)) {
                fprintf(output, C_POD_PRINT_FORMAT C_LPAREN C_PRINT_FIELD_OF_V C_RPAREN C_SEMICOLON_NL, user_type_c_name(f->type), field);
            } else if (f->type == TYPE_BOOL) {
                fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE "%%s" C_STRING_QUOTE C_COMMA
                        C_BOOL_TO_TEXT_OPEN C_PRINT_FIELD_OF_V C_BOOL_TO_TEXT_CLOSE C_RPAREN C_SEMICOLON_NL, field);
            } else {
                fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE "%s" C_STRING_QUOTE C_COMMA C_PRINT_FIELD_OF_V C_RPAREN C_SEMICOLON_NL,
                        get_format_spec_from_enum(f->type), field);
            }
        }
        emit_indent(output, 1);
        fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE ")" C_STRING_QUOTE C_RPAREN C_SEMICOLON_NL);
        fprintf(output, C_RBRACE C_NEWLINE);
    }
}

// ==================== pods that own text ====================

// For a pod with a str field (here or deeper), the four operations a str has, field by field:
//   W__Ball_p W__Ball_p_copy(W__Ball_p v) { v.W__name_m = W__str_copy(v.W__name_m); ...; return v; }
//   void W__Ball_p_free(W__Ball_p v) { free(v.W__name_m); ... }
//   void W__Ball_p_set(W__Ball_p* variable, W__Ball_p value) {   // copy first, as W__str_set
//       W__Ball_p copy = W__Ball_p_copy(value); W__Ball_p_free(*variable); *variable = copy; }
//   W__Ball_p W__Ball_p_temp(W__Ball_p v) { W__temp(v.W__name_m); ...; return v; }
// Fields that own nothing are copied along with the struct.
static void emit_function_head(FILE* output, ASTNode* pod, const char* result, const char* format,
                               const char* params, bool prototype) {
    const char* c_name = get_c_type_from_enum(pod->data.pod.type);
    fprintf(output, "%s ", result);
    fprintf(output, format, user_type_c_name(pod->data.pod.type));
    fprintf(output, params, c_name, c_name);
    fputs(prototype ? C_SEMICOLON_NL : C_LBRACE, output);
}

static void emit_pod_operations(FILE* output, ASTNode* pod, bool prototype) {
    const char* c_name = get_c_type_from_enum(pod->data.pod.type);

    emit_function_head(output, pod, c_name, C_POD_COPY_FORMAT, C_PRINT_PARAM, prototype);
    if (!prototype) {
        for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
            if (!type_owns_memory(f->type)) continue;
            char field[600];
            snprintf(field, sizeof(field), C_PRINT_FIELD_OF_V, mangle_field(f->name));
            emit_indent(output, 1);
            fprintf(output, "%s" C_ASSIGN, field);
            emit_copy_open(output, f->type);
            fprintf(output, "%s" C_RPAREN C_SEMICOLON_NL, field);
        }
        emit_indent(output, 1);
        fputs(C_RETURN_V C_RBRACE C_NEWLINE, output);
    }

    emit_function_head(output, pod, C_VOID, C_POD_FREE_FORMAT, C_PRINT_PARAM, prototype);
    if (!prototype) {
        for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
            if (!type_owns_memory(f->type)) continue;
            char field[600];
            snprintf(field, sizeof(field), C_PRINT_FIELD_OF_V, mangle_field(f->name));
            emit_indent(output, 1);
            emit_owned_free(output, f->type, field);
        }
        fputs(C_RBRACE C_NEWLINE, output);
    }

    emit_function_head(output, pod, C_VOID, C_POD_SET_FORMAT, C_SET_PARAMS, prototype);
    if (!prototype) {
        emit_indent(output, 1);
        fprintf(output, C_SET_COPY, c_name);
        emit_copy_open(output, pod->data.pod.type);
        fputs(C_SET_VALUE C_RPAREN C_SEMICOLON_NL, output);
        emit_indent(output, 1);
        emit_owned_free(output, pod->data.pod.type, C_SET_OLD_VALUE);
        emit_indent(output, 1);
        fputs(C_SET_STORE C_RBRACE C_NEWLINE, output);
    }

    emit_function_head(output, pod, c_name, C_POD_TEMP_FORMAT, C_PRINT_PARAM, prototype);
    if (!prototype) {
        for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
            if (!type_owns_memory(f->type)) continue;
            emit_indent(output, 1);
            emit_temp_open(output, f->type);
            fprintf(output, C_PRINT_FIELD_OF_V C_RPAREN C_SEMICOLON_NL, mangle_field(f->name));
        }
        emit_indent(output, 1);
        fputs(C_RETURN_V C_RBRACE C_NEWLINE, output);
    }
}

void emit_pod_ownership(FILE* output, ASTNode* pods) {
    // prototypes first: a pod's functions call those of the pods inside it
    for (ASTNode* pod = pods; pod; pod = pod->next) {
        if (pod->data.pod.owns_memory) emit_pod_operations(output, pod, true);
    }
    for (ASTNode* pod = pods; pod; pod = pod->next) {
        if (pod->data.pod.owns_memory) emit_pod_operations(output, pod, false);
    }
}

void generate_pod_print(FILE* output, ASTNode* value) {
    fprintf(output, C_POD_PRINT_FORMAT C_LPAREN, user_type_c_name(value->expr_type));
    generate(output, value, 0);
    fprintf(output, C_RPAREN);
}

// ==================== values ====================

static bool is_given(ASTNode* call, const char* field) {
    if (!call) return false;
    for (int i = 0; i < call->data.function_call.arg_count; i++) {
        if (strcmp(call->data.function_call.arg_names[i], field) == 0) return true;
    }
    return false;
}

// ((W__Ball_p){ .W__x_m = (float)1, ... }); in a global's value a plain { ... } initializer,
// which C requires to be constant there. Fields left out are zero, except text: a str is ""
// (never NULL) and a pod with text is its own empty value. `call` NULL is the empty value.
static void emit_pod_value(FILE* output, DataType pod_type, ASTNode* call, bool in_global) {
    ASTNode* pod = user_type_pod(pod_type);
    int count = call ? call->data.function_call.arg_count : 0;

    if (!in_global) {
        fprintf(output, C_LPAREN C_LPAREN "%s" C_RPAREN, get_c_type_from_enum(pod_type));   // ((W__Ball_p)
    }
    fputs(C_INIT_OPEN, output);
    bool first = true;
    for (int i = 0; i < count; i++) {
        const char* name = call->data.function_call.arg_names[i];
        if (!first) fputs(C_COMMA, output);
        first = false;
        fprintf(output, C_FIELD_SELECT C_ASSIGN, mangle_field(name));
        generate_expression_with_cast(output, call->data.function_call.args[i], pod_field_type(pod, name));
    }
    for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
        // (a vec left out is the empty vec: zero)
        if (!type_owns_memory(f->type) || is_vec_type(f->type) || is_given(call, f->name)) continue;
        if (!first) fputs(C_COMMA, output);
        first = false;
        fprintf(output, C_FIELD_SELECT C_ASSIGN, mangle_field(f->name));
        if (f->type == TYPE_STR) {
            fputs(C_EMPTY_STRING, output);
        } else {
            emit_pod_value(output, f->type, NULL, in_global);
        }
    }
    if (first) {
        fputs(C_ZERO, output);
    }
    fputs(C_INIT_CLOSE, output);
    if (!in_global) {
        fputs(C_RPAREN, output);
    }
}

void generate_pod_literal(FILE* output, ASTNode* call, bool in_global) {
    emit_pod_value(output, call->expr_type, call, in_global);
}

void generate_pod_default(FILE* output, DataType pod_type, bool in_global) {
    emit_pod_value(output, pod_type, NULL, in_global);
}

// the variable a field chain starts from (b of b.pos.x), or NULL when it starts from a call or value
static ASTNode* chain_root(ASTNode* node) {
    while (node->type == NODE_FIELD_ACCESS) node = node->data.field_access.object;
    return node->type == NODE_VARIABLE ? node : NULL;
}

void generate_field_access(FILE* output, ASTNode* node) {
    ASTNode* root = chain_root(node);
    bool in_place = root && (root->data.variable.is_global || root->data.variable.is_ref);

    // v.len (of a global or ref vec, read where it is)
    if (is_vec_type(node->data.field_access.object->expr_type)) {
        generate_vec_length(output, node->data.field_access.object, in_place);
        return;
    }

    // a field of a global or ref pod: read from its place, not from a copy of the whole pod
    // (generate_variable copies those when they own text). Only text needs the copy, for the
    // same reason: a call in the expression may replace it. W__temp(W__str_copy(W__g_v.W__name_m))
    if (in_place) {
        DataType type = node->expr_type;
        bool copy = type_owns_memory(type);
        if (copy) {
            emit_temp_open(output, type);
            emit_copy_open(output, type);
        }
        generate_place(output, node);
        if (copy) fputs(C_RPAREN C_RPAREN, output);
        return;
    }
    generate(output, node->data.field_access.object, 0);
    fprintf(output, C_FIELD_SELECT, mangle_field(node->data.field_access.field));
}

DataType pod_field_type(ASTNode* pod, const char* name) {
    for (Parameter* f = pod->data.pod.fields; f; f = f->next) {
        if (strcmp(f->name, name) == 0) return f->type;
    }
    return TYPE_ERROR;
}
