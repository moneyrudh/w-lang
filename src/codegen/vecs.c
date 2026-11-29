// vecs in the generated C (D4, D14, D15). Each vec[T] in the program gets its own C type and
// functions, named after its number (W__vec3_t, W__vec3_t_add, ...).
//
// A vec value is a pointer to a block shared by every copy (NULL is the empty vec):
//   struct W__vec3_t_b { int refs, len, cap, head; T* items; };
// Copying a vec only counts one more reference, so passing or assigning one is cheap. Changing a
// vec (add, pop, v[i] = x) first gives it a block of its own if it shares one (copy-on-write),
// so a copy never sees the change. The items are a ring buffer from `head`: both ends and v[i]
// are constant time. A vec owns its items: a str item is a copy, a vec item a reference.
//
// As a value it's an owned type, like a str (strings.c): _copy / _free / _set / _temp.

#include <stdio.h>
#include <string.h>

#include "codegen/internal.h"
#include "codegen/c_syntax.h"
#include "language/type_registry.h"
#include "user_types.h"

// ==================== per-item operations ====================

// copies of owned items (W__str_copy(x)), or the item itself
static void emit_item_copy(FILE* output, DataType item, const char* value) {
    if (type_owns_memory(item)) {
        emit_copy_open(output, item);
        fprintf(output, "%s" C_RPAREN, value);
    } else {
        fputs(value, output);
    }
}

static void emit_item_free(FILE* output, DataType item, const char* value, int indent_level) {
    if (!type_owns_memory(item)) return;
    emit_indent(output, indent_level);
    emit_owned_free(output, item, value);
}

// printf one item: a pod / vec through its print function, bool as true / false
static void emit_item_print(FILE* output, DataType item, const char* value) {
    if (is_user_type(item)) {
        fprintf(output, C_POD_PRINT_FORMAT C_LPAREN "%s" C_RPAREN C_SEMICOLON_NL, user_type_c_name(item), value);
    } else if (item == TYPE_BOOL) {
        fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE "%%s" C_STRING_QUOTE C_COMMA C_BOOL_TO_TEXT_OPEN "%s"
                C_BOOL_TO_TEXT_CLOSE C_RPAREN C_SEMICOLON_NL, value);
    } else {
        fprintf(output, C_PRINTF C_LPAREN C_STRING_QUOTE "%s" C_STRING_QUOTE C_COMMA "%s" C_RPAREN C_SEMICOLON_NL,
                get_format_spec_from_enum(item), value);
    }
}

// ==================== the C for one vec type ====================

static void emit_prototypes(FILE* output, const char* v, const char* item) {
    fprintf(output, "%s %s_copy(%s v);\n", v, v, v);
    fprintf(output, "void %s_free(%s v);\n", v, v);
    fprintf(output, "void %s_release(void* v);\n", v);
    fprintf(output, "void %s_set(%s* variable, %s value);\n", v, v, v);
    fprintf(output, "%s %s_temp(%s v);\n", v, v, v);
    fprintf(output, "%s %s_new(int cap);\n", v, v);
    fprintf(output, "%s %s_from(int count, %s* items);\n", v, v, item);
    fprintf(output, "int %s_len(%s v);\n", v, v);
    fprintf(output, "void %s_unshare(%s* vec, int room);\n", v, v);
    fprintf(output, "void %s_check(%s v, int i, int line);\n", v, v);
    fprintf(output, "%s %s_at(%s v, int i, int line);\n", item, v, v);
    fprintf(output, "%s* %s_at_mut(%s* vec, int i, int line);\n", item, v, v);
    fprintf(output, "void %s_add(%s* vec, %s x);\n", v, v, item);
    fprintf(output, "void %s_add_front(%s* vec, %s x);\n", v, v, item);
    fprintf(output, "%s %s_pop(%s* vec, int line);\n", item, v, v);
    fprintf(output, "%s %s_pop_front(%s* vec, int line);\n", item, v, v);
    fprintf(output, "void %s_print(%s v);\n", v, v);
}

// the item at position i (from the front): v->items[(v->head + i) % v->cap]. ITEM_AT is a value
// passed to %s; ITEM_AT_FORMAT goes inside a format string, so its % is written %%
#define ITEM_AT(vec, i) "(" vec ")->items[((" vec ")->head + (" i ")) % (" vec ")->cap]"
#define ITEM_AT_FORMAT(vec, i) "(" vec ")->items[((" vec ")->head + (" i ")) %% (" vec ")->cap]"

static void emit_definitions(FILE* output, DataType type) {
    const char* v = user_type_c_name(type);
    DataType item = vec_element_type(type);
    const char* item_c = get_c_type_from_enum(item);

    // copy: one more reference
    fprintf(output, "%s %s_copy(%s v) {\n    if (v) v->refs++;\n    return v;\n}\n\n", v, v, v);

    // free: one reference fewer; the last one frees the items and the block
    fprintf(output, "void %s_free(%s v) {\n    if (!v || --v->refs > 0) return;\n", v, v);
    if (type_owns_memory(item)) {
        fprintf(output, "    for (int i = 0; i < v->len; i++) {\n");
        emit_item_free(output, item, ITEM_AT("v", "i"), 2);
        fprintf(output, "    }\n");
    }
    fprintf(output, "    free(v->items);\n    free(v);\n}\n\n");

    fprintf(output, "void %s_release(void* v) {\n    %s_free(v);\n}\n\n", v, v);
    fprintf(output, "void %s_set(%s* variable, %s value) {\n    %s copy = %s_copy(value);\n"
                    "    %s_free(*variable);\n    *variable = copy;\n}\n\n", v, v, v, v, v, v);
    fprintf(output, "%s %s_temp(%s v) {\n    if (v) W__temp_any(v, %s_release);\n    return v;\n}\n\n", v, v, v, v);

    // a new block, with room for `cap` items
    fprintf(output, "%s %s_new(int cap) {\n    %s v = malloc(sizeof *v);\n    if (!v) W__out_of_memory();\n"
                    "    v->refs = 1;\n    v->len = 0;\n    v->head = 0;\n    v->cap = cap > 4 ? cap : 4;\n"
                    "    v->items = malloc(sizeof(%s) * (size_t)v->cap);\n    if (!v->items) W__out_of_memory();\n"
                    "    return v;\n}\n\n", v, v, v, item_c);

    // a vec value [a, b, c]: its own copies of the items
    fprintf(output, "%s %s_from(int count, %s* items) {\n    %s v = %s_new(count);\n"
                    "    for (int i = 0; i < count; i++) v->items[i] = ", v, v, item_c, v, v);
    emit_item_copy(output, item, "items[i]");
    fprintf(output, ";\n    v->len = count;\n    return v;\n}\n\n");

    fprintf(output, "int %s_len(%s v) {\n    return v ? v->len : 0;\n}\n\n", v, v);

    // before a change: a block of its own (copy-on-write), with room for `room` more items
    fprintf(output, "void %s_unshare(%s* vec, int room) {\n    %s v = *vec;\n"
                    "    if (v && v->refs == 1 && v->len + room <= v->cap) return;\n"
                    "    if (v && v->cap > 1073741823) W__out_of_memory();\n"
                    "    %s fresh = %s_new(v ? (v->len + room <= v->cap ? v->cap : v->cap * 2) : 4);\n"
                    "    if (v) {\n        bool shared = v->refs > 1;\n        for (int i = 0; i < v->len; i++) {\n"
                    "            fresh->items[i] = shared ? ", v, v, v, v, v);
    emit_item_copy(output, item, ITEM_AT("v", "i"));
    fprintf(output, " : " ITEM_AT_FORMAT("v", "i") ";\n        }\n        fresh->len = v->len;\n"
                    "        if (shared) {\n            v->refs--;\n        } else {\n"
                    "            free(v->items);   // its items moved to the new block\n            free(v);\n        }\n"
                    "    }\n    *vec = fresh;\n}\n\n");

    fprintf(output, "void %s_check(%s v, int i, int line) {\n    if (i >= 0 && i < %s_len(v)) return;\n"
                    "    char message[96];\n    snprintf(message, sizeof message, \"index %%d is outside the vec (length %%d)\", i, %s_len(v));\n"
                    "    W__runtime_error(line, message);\n}\n\n", v, v, v, v);

    fprintf(output, "%s %s_at(%s v, int i, int line) {\n    %s_check(v, i, line);\n    return " ITEM_AT_FORMAT("v", "i") ";\n}\n\n",
            item_c, v, v, v);
    fprintf(output, "%s* %s_at_mut(%s* vec, int i, int line) {\n    %s_check(*vec, i, line);\n    %s_unshare(vec, 0);\n"
                    "    return &" ITEM_AT_FORMAT("*vec", "i") ";\n}\n\n", item_c, v, v, v, v);

    // add copies the item first: it may be one of the vec's own (v.add(w[0]) with w sharing v)
    fprintf(output, "void %s_add(%s* vec, %s x) {\n    %s item = ", v, v, item_c, item_c);
    emit_item_copy(output, item, "x");
    fprintf(output, ";\n    %s_unshare(vec, 1);\n    " ITEM_AT_FORMAT("*vec", "(*vec)->len") " = item;\n    (*vec)->len++;\n}\n\n", v);
    fprintf(output, "void %s_add_front(%s* vec, %s x) {\n    %s item = ", v, v, item_c, item_c);
    emit_item_copy(output, item, "x");
    fprintf(output, ";\n    %s_unshare(vec, 1);\n    (*vec)->head = ((*vec)->head + (*vec)->cap - 1) %% (*vec)->cap;\n"
                    "    (*vec)->items[(*vec)->head] = item;\n    (*vec)->len++;\n}\n\n", v);

    // pop hands its item over as a temporary of the statement
    for (int front = 0; front <= 1; front++) {
        fprintf(output, "%s %s_pop%s(%s* vec, int line) {\n    if (%s_len(*vec) == 0) W__runtime_error(line, \"%s from an empty vec\");\n"
                        "    %s_unshare(vec, 0);\n    (*vec)->len--;\n", item_c, v, front ? "_front" : "", v, v,
                front ? "pop_front" : "pop", v);
        if (front) {
            fprintf(output, "    %s item = (*vec)->items[(*vec)->head];\n    (*vec)->head = ((*vec)->head + 1) %% (*vec)->cap;\n", item_c);
        } else {
            fprintf(output, "    %s item = " ITEM_AT_FORMAT("*vec", "(*vec)->len") ";\n", item_c);
        }
        fprintf(output, "    return ");
        if (type_owns_memory(item)) {
            emit_temp_open(output, item);
            fprintf(output, "item" C_RPAREN);
        } else {
            fprintf(output, "item");
        }
        fprintf(output, ";\n}\n\n");
    }

    // log: [1, 2, 3]
    fprintf(output, "void %s_print(%s v) {\n    printf(\"[\");\n    for (int i = 0; i < %s_len(v); i++) {\n"
                    "        if (i > 0) printf(\", \");\n        ", v, v, v);
    emit_item_print(output, item, ITEM_AT("v", "i"));
    fprintf(output, "    }\n    printf(\"]\");\n}\n\n");
}

// ==================== the program's vec types ====================

void emit_vec_types(FILE* output) {
    for (int i = 0; i < user_types_count(); i++) {
        DataType type = (DataType)(TYPE_USER_BASE + i);
        if (!is_vec_type(type)) continue;
        const char* v = user_type_c_name(type);
        fprintf(output, "typedef struct %s_b* %s;\n", v, v);
    }
}

void emit_vec_blocks(FILE* output) {
    for (int i = 0; i < user_types_count(); i++) {
        DataType type = (DataType)(TYPE_USER_BASE + i);
        if (!is_vec_type(type)) continue;
        fprintf(output, "struct %s_b {\n    int refs, len, cap, head;\n    %s* items;\n};\n\n",
                user_type_c_name(type), get_c_type_from_enum(vec_element_type(type)));
    }
}

void emit_vec_prototypes(FILE* output) {
    for (int i = 0; i < user_types_count(); i++) {
        DataType type = (DataType)(TYPE_USER_BASE + i);
        if (!is_vec_type(type)) continue;
        emit_prototypes(output, user_type_c_name(type), get_c_type_from_enum(vec_element_type(type)));
    }
    fprintf(output, C_NEWLINE);
}

void emit_vec_functions(FILE* output) {
    for (int i = 0; i < user_types_count(); i++) {
        DataType type = (DataType)(TYPE_USER_BASE + i);
        if (is_vec_type(type)) emit_definitions(output, type);
    }
}

// ==================== expressions ====================

// [a, b]: W__vec3_t_temp(W__vec3_t_from(2, (T[]){ a, b })); [] is the empty vec, NULL
void generate_vec_literal(FILE* output, ASTNode* node) {
    const char* v = user_type_c_name(node->expr_type);
    DataType item = vec_element_type(node->expr_type);
    int count = node->data.vec_literal.count;
    if (count == 0) {
        fprintf(output, C_LPAREN C_LPAREN "%s" C_RPAREN C_NULL C_RPAREN, v);
        return;
    }
    fprintf(output, "%s_temp(%s_from(%d, (%s[]){ ", v, v, count, get_c_type_from_enum(item));
    for (int i = 0; i < count; i++) {
        if (i > 0) fputs(C_COMMA, output);
        generate_expression_with_cast(output, node->data.vec_literal.items[i], item);
    }
    fputs(" }))", output);
}

// v[i]: W__vec3_t_at(v, i, line). An item of a global or ref vec is read where it is (copied
// if it owns memory: a call in the expression may change the vec)
void generate_index(FILE* output, ASTNode* node) {
    ASTNode* object = node->data.index.object;
    if (read_in_place(node)) {
        DataType type = node->expr_type;
        bool copy = type_owns_memory(type);
        if (copy) {
            emit_temp_open(output, type);
            emit_copy_open(output, type);
        }
        generate_read_place(output, node);
        if (copy) fputs(C_RPAREN C_RPAREN, output);
        return;
    }
    fprintf(output, C_VEC_AT_OPEN, user_type_c_name(object->expr_type));
    generate(output, object, 0);
    fputs(C_COMMA, output);
    generate(output, node->data.index.index, 0);
    fprintf(output, C_COMMA "%d" C_RPAREN, node->location.line);
}

// v[i] as a place to change: (*W__vec3_t_at_mut(&(v), i, line))
void generate_index_place(FILE* output, ASTNode* node) {
    ASTNode* object = node->data.index.object;
    fprintf(output, "(*%s_at_mut(" C_ADDRESS_OF C_LPAREN, user_type_c_name(object->expr_type));
    generate_place(output, object);
    fputs(C_RPAREN C_COMMA, output);
    generate(output, node->data.index.index, 0);
    fprintf(output, C_COMMA "%d))", node->location.line);
}

// v.len: W__vec3_t_len(v)
void generate_vec_length(FILE* output, ASTNode* object, bool in_place) {
    fprintf(output, C_VEC_LEN_OPEN, user_type_c_name(object->expr_type));
    if (in_place) {
        generate_read_place(output, object);
    } else {
        generate(output, object, 0);
    }
    fputs(C_RPAREN, output);
}

// v.add(x): W__vec3_t_add(&(v), x); v.pop(): W__vec3_t_pop(&(v), line)
void generate_method_call(FILE* output, ASTNode* node, int indent_level) {
    ASTNode* object = node->data.method_call.object;
    const char* name = node->data.method_call.name;
    DataType item = vec_element_type(object->expr_type);
    bool adds = node->data.method_call.arg_count == 1;

    // adding to an item (g[0].add(f())): the value first, as for v[i] = value (it may grow g).
    // add returns nothing, so it's always a statement
    bool value_first = adds && place_has_item(object);
    if (indent_level > 0) emit_indent(output, indent_level);
    if (value_first) {
        fprintf(output, C_BLOCK_OPEN);
        emit_indent(output, indent_level + 1);
        fprintf(output, "%s " C_VALUE_FIRST C_ASSIGN, get_c_type_from_enum(item));
        generate_expression_with_cast(output, node->data.method_call.args[0], item);
        fprintf(output, C_SEMICOLON_NL);
        emit_indent(output, indent_level + 1);
    }
    fprintf(output, "%s_%s(" C_ADDRESS_OF C_LPAREN, user_type_c_name(object->expr_type), name);
    generate_place(output, object);
    fputs(C_RPAREN C_COMMA, output);
    if (value_first) {
        fputs(C_VALUE_FIRST, output);
    } else if (adds) {
        generate_expression_with_cast(output, node->data.method_call.args[0], item);
    } else {
        fprintf(output, "%d", node->location.line);
    }
    fputs(C_RPAREN, output);
    if (indent_level > 0) fputs(C_SEMICOLON_NL, output);
    if (value_first) {
        emit_indent(output, indent_level);
        fprintf(output, C_RBRACE);
    }
}
