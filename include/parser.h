#ifndef W_PARSER_H
#define W_PARSER_H

#include <stdbool.h>

#include "ast.h"

// parses all of yyin into an untyped NODE_PROGRAM (NULL if parsing gave up).
// syntax only: names and types are resolved by the checker
ASTNode* parse(void);

// the module the next parse() reads (its id, "lib.util"), or NULL for the program's main file.
// In a module, what the file defines gets the module's name ("lib.util.speed", names.h). Copies it
void parser_set_module(const char* module);

// true: the main file may call w() as a function (the editor checks a module's file on its own,
// and a module may call its w())
void parser_allow_w_calls(bool allowed);

// what `use written` in a file of `folder` (a module id's folder part, NULL for the main file's
// folder) names: the module's id, malloc'd. The driver knows where files are: next to the file,
// else in the standard library. Without one, the id is folder.written
typedef char* (*ModuleResolver)(const char* folder, const char* written);
void parser_set_resolver(ModuleResolver resolver);

#endif
