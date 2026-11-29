#ifndef W_PARSER_H
#define W_PARSER_H

#include "ast.h"

// parses all of yyin into an untyped NODE_PROGRAM (NULL if parsing gave up).
// syntax only: names and types are resolved by the checker
ASTNode* parse(void);

// the module the next parse() reads (its id, "lib.util"), or NULL for the program's main file.
// In a module, what the file defines gets the module's name ("lib.util.speed", names.h). Copies it
void parser_set_module(const char* module);

#endif
