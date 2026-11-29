#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "names.h"

static char* copy_of(const char* text, size_t length) {
    char* copy = malloc(length + 1);
    if (!copy) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

char* name_module(const char* name) {
    const char* dot = strrchr(name, '.');
    return dot ? copy_of(name, (size_t)(dot - name)) : NULL;
}

char* name_qualified(const char* module, const char* name) {
    if (!module) return copy_of(name, strlen(name));
    size_t size = strlen(module) + strlen(name) + 2;
    char* qualified = malloc(size);
    if (!qualified) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    snprintf(qualified, size, "%s.%s", module, name);
    return qualified;
}

void name_for_c(const char* name, char* out, size_t size) {
    const char* last = strrchr(name, '.');
    if (!last) {
        snprintf(out, size, "%s", name);
        return;
    }
    size_t used = 0;
    const char* part = name;
    while (part <= last && used < size) {
        const char* end = strchr(part, '.');
        int length = (int)(end - part);
        used += (size_t)snprintf(out + used, size - used, "%d%.*s", length, length, part);
        part = end + 1;
    }
    if (used < size) snprintf(out + used, size - used, "_%s", last + 1);
}

char* module_file(const char* module) {
    size_t length = strlen(module);
    char* file = malloc(length + sizeof(".w"));
    if (!file) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    for (size_t i = 0; i < length; i++) file[i] = module[i] == '.' ? '/' : module[i];
    memcpy(file + length, ".w", sizeof(".w"));
    return file;
}
