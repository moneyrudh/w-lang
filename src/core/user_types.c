#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "user_types.h"
#include "names.h"
#include "util/map.h"

typedef struct {
    char* name;
    char* c_name;
    struct ASTNode* pod;
    bool is_vec;
    DataType element;    // a vec's items
} UserType;

static UserType* user_types = NULL;
static int user_type_count = 0, user_type_capacity = 0;

// name -> index + 1 (so index 0 isn't NULL). Keys point at the names in user_types
static Map* by_name = NULL;

static int index_of(const char* name) {
    void* found = by_name ? map_get(by_name, name) : NULL;
    return found ? (int)(intptr_t)found - 1 : -1;
}

static void out_of_memory(void) {
    fprintf(stderr, "Out of memory\n");
    exit(1);
}

DataType user_type_named(const char* name) {
    int existing = index_of(name);
    if (existing >= 0) return (DataType)(TYPE_USER_BASE + existing);
    if (!by_name) {
        MapConfig config = { .hash = hash_string, .key_equal = key_equal_string };
        by_name = map_create(64, config);
        if (!by_name) out_of_memory();
    }
    if (user_type_count == user_type_capacity) {
        user_type_capacity = user_type_capacity ? user_type_capacity * 2 : 16;
        user_types = realloc(user_types, sizeof(UserType) * (size_t)user_type_capacity);
        if (!user_types) out_of_memory();
    }

    // a pod from a module ("lib.shapes.Circle") gets a C name without dots (names.h)
    size_t c_size = 2 * strlen(name) + sizeof("W___p") + 8;
    char c_part[c_size];
    name_for_c(name, c_part, c_size);
    UserType* t = &user_types[user_type_count];
    t->name = strdup(name);
    t->c_name = malloc(c_size);
    if (!t->name || !t->c_name) out_of_memory();
    snprintf(t->c_name, c_size, "W__%s_p", c_part);
    t->pod = NULL;
    t->is_vec = false;
    t->element = TYPE_ERROR;
    map_put(by_name, t->name, (void*)(intptr_t)(user_type_count + 1));
    return (DataType)(TYPE_USER_BASE + user_type_count++);
}

DataType user_type_vec(DataType element, const char* element_name) {
    size_t size = strlen(element_name) + sizeof("vec[]");
    char* name = malloc(size);
    if (!name) out_of_memory();
    snprintf(name, size, "vec[%s]", element_name);

    bool is_new = index_of(name) < 0;
    DataType type = user_type_named(name);
    free(name);
    if (is_new) {
        UserType* t = &user_types[(int)type - TYPE_USER_BASE];
        t->is_vec = true;
        t->element = element;
        // numbered: element names can't go into a C name (vec[vec[num]])
        size_t c_size = sizeof("W__vec_t") + 12;
        free(t->c_name);
        t->c_name = malloc(c_size);
        if (!t->c_name) out_of_memory();
        snprintf(t->c_name, c_size, "W__vec%d_t", (int)type - TYPE_USER_BASE);
    }
    return type;
}

bool is_vec_type(DataType type) {
    return is_user_type(type) && user_types[(int)type - TYPE_USER_BASE].is_vec;
}

DataType vec_element_type(DataType type) {
    return is_vec_type(type) ? user_types[(int)type - TYPE_USER_BASE].element : TYPE_ERROR;
}

int user_types_count(void) {
    return user_type_count;
}

DataType user_type_find(const char* name) {
    int existing = index_of(name);
    return existing >= 0 ? (DataType)(TYPE_USER_BASE + existing) : TYPE_ERROR;
}

bool is_user_type(DataType type) {
    return (int)type >= TYPE_USER_BASE && (int)type < TYPE_USER_BASE + user_type_count;
}

static UserType* get(DataType type) {
    return is_user_type(type) ? &user_types[(int)type - TYPE_USER_BASE] : NULL;
}

const char* user_type_name(DataType type) {
    UserType* t = get(type);
    return t ? t->name : "unknown";
}

const char* user_type_c_name(DataType type) {
    UserType* t = get(type);
    return t ? t->c_name : "void";
}

void user_type_set_pod(DataType type, struct ASTNode* pod) {
    UserType* t = get(type);
    if (t) t->pod = pod;
}

struct ASTNode* user_type_pod(DataType type) {
    UserType* t = get(type);
    return t ? t->pod : NULL;
}

void user_types_cleanup(void) {
    for (int i = 0; i < user_type_count; i++) {
        free(user_types[i].name);
        free(user_types[i].c_name);
    }
    free(user_types);
    user_types = NULL;
    if (by_name) map_destroy(by_name);
    by_name = NULL;
    user_type_count = user_type_capacity = 0;
}
