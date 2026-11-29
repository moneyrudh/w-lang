// vecs (D4, D14, D15): [a, b] values, v[i], v.len, and add / add_front / pop / pop_front.
// A value's item type comes from what it's for when that's known (dec v: vec[real] = [1, 2],
// v = []), otherwise from its items.

#include <string.h>

#include "checker.h"
#include "checker/internal.h"
#include "diagnostics.h"
#include "user_types.h"
#include "language/type_registry.h"

bool is_place(ASTNode* node) {
    while (node && (node->type == NODE_FIELD_ACCESS || node->type == NODE_INDEX)) {
        node = node->type == NODE_FIELD_ACCESS ? node->data.field_access.object : node->data.index.object;
    }
    return node && node->type == NODE_VARIABLE;
}

static DataType vec_of(DataType element) {
    return user_type_vec(element, get_wlang_type_from_enum(element));
}

DataType check_vec_literal(ASTNode* node, DataType expected) {
    int line = node->location.line;
    int count = node->data.vec_literal.count;
    ASTNode** items = node->data.vec_literal.items;

    // for a vec of a known type: every item is checked against its item type
    if (is_vec_type(expected)) {
        DataType element = vec_element_type(expected);
        bool ok = true;
        for (int i = 0; i < count; i++) {
            DataType type = check_expression_expecting(items[i], element);
            if (type != TYPE_ERROR && element != TYPE_ERROR && !compare_types(element, type)) {
                report_error(line, "Item %d of the vec: cannot use %s as %s", i + 1,
                             get_wlang_type_from_enum(type), get_wlang_type_from_enum(element));
                ok = false;
            }
            if (type == TYPE_ERROR) ok = false;
        }
        return ok ? expected : TYPE_ERROR;
    }

    if (count == 0) {
        report_error(line, "An empty [] has no item type: give it one where it goes (dec v: vec[num] = [])");
        return TYPE_ERROR;
    }

    // otherwise from the items: all one type, where num items may join real ones
    DataType types[count];
    DataType element = TYPE_INFER;
    bool ok = true;
    // an empty [] item takes its type from the others ([[1], []]): checked after them
    bool empty_items = false;
    for (int i = 0; i < count; i++) {
        bool empty = items[i] && items[i]->type == NODE_VEC_LITERAL && items[i]->data.vec_literal.count == 0;
        if (empty) {
            types[i] = TYPE_INFER;
            empty_items = true;
            continue;
        }
        types[i] = check_expression_expecting(items[i], TYPE_INFER);
        if (types[i] == TYPE_ERROR) ok = false;
        if (types[i] == TYPE_ZIL) {
            report_error(line, "Item %d of the vec is zil: the call returns nothing", i + 1);
            ok = false;
        }
        if (element == TYPE_INFER || (!compare_types(element, types[i]) && compare_types(types[i], element))) {
            element = types[i];
        }
    }
    if (ok && empty_items) {
        if (element == TYPE_INFER) {   // only empty items: nothing gives a type
            report_error(line, "An empty [] has no item type: give it one where it goes (dec v: vec[num] = [])");
            return TYPE_ERROR;
        }
        for (int i = 0; i < count; i++) {
            if (types[i] == TYPE_INFER) types[i] = check_expression_expecting(items[i], element);
            if (types[i] == TYPE_ERROR) ok = false;
        }
    }
    if (!ok) return TYPE_ERROR;
    for (int i = 0; i < count; i++) {
        if (!compare_types(element, types[i])) {
            report_error(line, "The items of a vec must have one type: item 1 is %s, item %d is %s",
                         get_wlang_type_from_enum(types[0]), i + 1, get_wlang_type_from_enum(types[i]));
            return TYPE_ERROR;
        }
    }
    return vec_of(element);
}

DataType check_index(ASTNode* node) {
    int line = node->location.line;
    DataType object = check_expression(node->data.index.object);
    DataType index = check_expression(node->data.index.index);
    if (object == TYPE_ERROR) return TYPE_ERROR;
    if (!is_vec_type(object)) {
        report_error(line, "%s can't be indexed: only a vec has items", get_wlang_type_from_enum(object));
        return TYPE_ERROR;
    }
    if (index != TYPE_ERROR && index != TYPE_NUM) {
        report_error(line, "A vec's index must be a num, got %s", get_wlang_type_from_enum(index));
    }
    return vec_element_type(object);
}

bool is_vec_length(ASTNode* node) {
    return node && node->type == NODE_FIELD_ACCESS && is_vec_type(node->data.field_access.object->expr_type) &&
           strcmp(node->data.field_access.field, "len") == 0;
}

DataType check_vec_field(ASTNode* node) {
    if (strcmp(node->data.field_access.field, "len") == 0) return TYPE_NUM;
    report_error(node->location.line, "A vec has no field '%s' (it has len)", node->data.field_access.field);
    return TYPE_ERROR;
}

DataType check_method_call(ASTNode* node) {
    int line = node->location.line;
    const char* name = node->data.method_call.name;
    int arg_count = node->data.method_call.arg_count;
    ASTNode** args = node->data.method_call.args;
    DataType object = check_expression(node->data.method_call.object);

    bool adds = strcmp(name, "add") == 0 || strcmp(name, "add_front") == 0;
    bool pops = strcmp(name, "pop") == 0 || strcmp(name, "pop_front") == 0;
    DataType element = is_vec_type(object) ? vec_element_type(object) : TYPE_INFER;

    // the values are checked even when the call is wrong, so their own errors still show
    DataType arg_types[arg_count > 0 ? arg_count : 1];
    for (int i = 0; i < arg_count; i++) {
        arg_types[i] = check_expression_expecting(args[i], adds ? element : TYPE_INFER);
    }

    if (object == TYPE_ERROR) return TYPE_ERROR;
    if (!is_vec_type(object)) {
        report_error(line, "%s has no '%s': only a vec has add, add_front, pop and pop_front",
                     get_wlang_type_from_enum(object), name);
        return TYPE_ERROR;
    }
    if (!adds && !pops) {
        report_error(line, "A vec has no '%s' (it has add, add_front, pop, pop_front and len)", name);
        return TYPE_ERROR;
    }
    if (!is_place(node->data.method_call.object)) {
        report_error(line, "'%s' changes the vec, so it needs a variable (or a field or item of one)", name);
        return TYPE_ERROR;
    }

    if (adds) {
        if (arg_count != 1) {
            report_error(line, "'%s' takes 1 value, got %d", name, arg_count);
            return TYPE_ERROR;
        }
        if (arg_types[0] != TYPE_ERROR && element != TYPE_ERROR && !compare_types(element, arg_types[0])) {
            report_error(line, "'%s' on a %s: cannot add %s", name, get_wlang_type_from_enum(object),
                         get_wlang_type_from_enum(arg_types[0]));
        }
        return TYPE_ZIL;
    }
    if (arg_count != 0) {
        report_error(line, "'%s' takes no values, got %d", name, arg_count);
        return TYPE_ERROR;
    }
    return element;
}
