#ifndef W_DIAGNOSTICS_H
#define W_DIAGNOSTICS_H

// error reporting shared by every stage

// prints "Error on line N: message" ("Error: message" when line is 0) and counts it; in a
// module's file "Error in lib/util.w on line N: message". Takes printf-style arguments. Exits
// after too many errors.
void report_error(int line, const char* format, ...);

// the file the next errors are in: a module ("lib.util"), or NULL for the main file
void diagnostics_set_module(const char* module);

// errors reported so far
int error_count(void);

#endif
