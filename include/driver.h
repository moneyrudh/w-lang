#ifndef W_DRIVER_H
#define W_DRIVER_H

#include <stdio.h>
#include <stdbool.h>

// ==================== pipeline.c ====================

// the C libraries a program links with (its files' `ext lib` lines)
typedef struct {
    char** names;
    int count;
    bool has_ext_functions;   // an `ext fun`: C must agree with how it's declared
    char** c_sources;         // C files compiled with the program (a standard module's NAME.c)
    int c_source_count;
} Libraries;

void libraries_free(Libraries* libraries);

// lex, parse and check input_path, then generate C into output (skipped when output
// is NULL). Errors go to stderr. Returns true if none were reported. When libraries isn't
// NULL, it's filled with the libraries to link (free them with libraries_free).
// Call at most once per process: the lexer and diagnostics keep global state.
bool transpile(const char* input_path, FILE* output, Libraries* libraries);

// ==================== toolchain.c ====================

// the folder `use` looks in when a module isn't next to the file using it: $WLANG_STDLIB, else
// next to wlang (share/wlang/lib when installed, stdlib/ when built in the repo). malloc'd, or NULL
char* standard_library_dir(void);

// $CC, else "cc"
const char* default_c_compiler(void);

// runs `cc -O2 c_path -o exe_path`, linked with the libraries (their flags from pkg-config when
// it knows them, else -lname). libraries may be NULL. Returns false after explaining why on stderr
bool compile_c(const char* cc, const char* c_path, const char* exe_path, const Libraries* libraries);

// runs path with args (argv[0] is set to path), waits, and returns its exit code:
// 128 + N if signal N killed it, -1 if it couldn't be started
int run_program(const char* path, char* const args[], int arg_count);

// a new private directory under $TMPDIR (NULL after reporting on failure)
char* make_temp_dir(void);

// removes dir and the files in it
void remove_temp_dir(const char* dir);

// dir + "/" + name, malloc'd
char* path_join(const char* dir, const char* name);

#endif
