#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#include "diagnostics.h"
#include "names.h"

#define MAX_ERRORS 5

static int errors = 0;

// the module file being worked on ("lib/util.w"), or NULL for the main file
static char* current_file = NULL;

void diagnostics_set_module(const char* module) {
    free(current_file);
    current_file = module ? module_file(module) : NULL;
}

void report_error(int line, const char* format, ...) {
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
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);

    if (++errors >= MAX_ERRORS) {
        fprintf(stderr, "Too many errors, exiting.\n");
        exit(1);
    }
}

int error_count(void) {
    return errors;
}
