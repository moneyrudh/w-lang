#ifndef W_DIAGNOSTICS_H
#define W_DIAGNOSTICS_H

// error reporting shared by every stage

// prints "Error on line N: message" ("Error: message" when line is 0) and counts it; in a
// module's file "Error in lib/util.w on line N: message". Takes printf-style arguments. Exits
// after too many errors.
void report_error(int line, const char* format, ...);

// the file the next errors are in: a module ("lib.util"), or NULL for the main file
void diagnostics_set_module(const char* module);

// a module that's loaded: messages write its names as the files that use it do (lib.util.f is
// util.f). Copies it
void diagnostics_add_module(const char* module);
// the file a module's errors name, when it isn't where module_file() says (a standard module's
// path). Copies both
void diagnostics_set_module_file(const char* module, const char* file);
// forgets the modules (at the end of a run)
void diagnostics_cleanup(void);

// errors reported so far
int error_count(void);

#endif
