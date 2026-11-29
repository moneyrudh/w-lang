#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

#include "diagnostics.h"
#include "names.h"

#define MAX_ERRORS 5

static int errors = 0;

// the module file being worked on ("lib/util.w"), or NULL for the main file
static char* current_file = NULL;

// the modules loaded so far, longest id first: their ids are shown as files write them
static char** modules = NULL;
static int module_count = 0;

void diagnostics_add_module(const char* module) {
    if (!strchr(module, '.')) return;   // "util": already as written
    char** grown = realloc(modules, sizeof(char*) * (size_t)(module_count + 1));
    if (!grown) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    modules = grown;
    int at = module_count++;
    while (at > 0 && strlen(modules[at - 1]) < strlen(module)) {
        modules[at] = modules[at - 1];
        at--;
    }
    modules[at] = name_qualified(NULL, module);
}

// a message with every "lib.util.name" written "util.name" (what the file that uses it says)
static void print_message_to(FILE* out, const char* message) {
    const char* p = message;
    while (*p) {
        bool replaced = false;
        for (int i = 0; i < module_count && !replaced; i++) {
            size_t length = strlen(modules[i]);
            bool starts_name = p == message || !(isalnum((unsigned char)p[-1]) || p[-1] == '_' || p[-1] == '.');
            if (starts_name && strncmp(p, modules[i], length) == 0 && p[length] == '.') {
                const char* last = strrchr(modules[i], '.') + 1;
                fputs(last, out);
                p += length;
                replaced = true;
            }
        }
        if (!replaced) fputc(*p++, out);
    }
}

// modules whose errors name a file other than module_file()'s: standard ones, by their path
static struct { char* module; char* file; } * module_files = NULL;
static int module_file_count = 0;

void diagnostics_set_module_file(const char* module, const char* file) {
    void* grown = realloc(module_files, sizeof(*module_files) * (size_t)(module_file_count + 1));
    if (!grown) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    module_files = grown;
    module_files[module_file_count].module = name_qualified(NULL, module);
    module_files[module_file_count].file = name_qualified(NULL, file);
    module_file_count++;
}

void diagnostics_set_module(const char* module) {
    free(current_file);
    current_file = NULL;
    if (!module) return;
    for (int i = 0; i < module_file_count; i++) {
        if (strcmp(module_files[i].module, module) == 0) {
            current_file = name_qualified(NULL, module_files[i].file);
            return;
        }
    }
    current_file = module_file(module);
}

char* diagnostics_display(const char* text) {
    char* shown = NULL;
    size_t size = 0;
    FILE* out = open_memstream(&shown, &size);
    if (!out) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    print_message_to(out, text);
    fclose(out);
    return shown;
}

// ---- collecting instead of printing (for the editor: wlang ide-info) ----

static bool collecting = false;
static Diagnostic* collected = NULL;
static int collected_count = 0;
static void (*exit_hook)(void) = NULL;

void diagnostics_collect(void (*before_exit)(void)) {
    collecting = true;
    exit_hook = before_exit;
}

int diagnostics_collected(const Diagnostic** list) {
    *list = collected;
    return collected_count;
}

static void collect(int line, const char* message) {
    Diagnostic* grown = realloc(collected, sizeof(Diagnostic) * (size_t)(collected_count + 1));
    if (!grown) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    collected = grown;
    collected[collected_count].file = current_file ? name_qualified(NULL, current_file) : NULL;
    collected[collected_count].line = line;
    collected[collected_count].message = diagnostics_display(message);
    collected_count++;
}

void report_error(int line, const char* format, ...) {
    if (collecting) {
        va_list args;
        va_start(args, format);
        int size = vsnprintf(NULL, 0, format, args);
        va_end(args);
        char* message = malloc((size_t)(size > 0 ? size : 0) + 1);
        if (!message) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        va_start(args, format);
        vsnprintf(message, (size_t)size + 1, format, args);
        va_end(args);
        collect(line, message);
        free(message);
        if (++errors >= MAX_ERRORS) {   // what's been found so far still goes out
            if (exit_hook) exit_hook();
            exit(0);
        }
        return;
    }
    if (current_file && line > 0) {
        fprintf(stderr, "Error in %s on line %d: ", current_file, line);
    } else if (current_file) {
        fprintf(stderr, "Error in %s: ", current_file);
    } else if (line > 0) {
        fprintf(stderr, "Error on line %d: ", line);
    } else {
        fprintf(stderr, "Error: ");
    }

    va_list args;
    va_start(args, format);
    int size = vsnprintf(NULL, 0, format, args);
    va_end(args);
    char* message = malloc((size_t)(size > 0 ? size : 0) + 1);
    if (!message) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    va_start(args, format);
    vsnprintf(message, (size_t)size + 1, format, args);
    va_end(args);
    print_message_to(stderr, message);
    free(message);
    fputc('\n', stderr);

    if (++errors >= MAX_ERRORS) {
        fprintf(stderr, "Too many errors, exiting.\n");
        exit(1);
    }
}

void diagnostics_cleanup(void) {
    for (int i = 0; i < module_file_count; i++) {
        free(module_files[i].module);
        free(module_files[i].file);
    }
    free(module_files);
    module_files = NULL;
    module_file_count = 0;
    for (int i = 0; i < module_count; i++) free(modules[i]);
    free(modules);
    modules = NULL;
    module_count = 0;
    diagnostics_set_module(NULL);
}

int error_count(void) {
    return errors;
}
