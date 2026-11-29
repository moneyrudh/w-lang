#ifndef W_CODEGEN_H
#define W_CODEGEN_H

#include <stdio.h>

#include "ast.h"

// writes the C translation of a NODE_PROGRAM to output
void generate_code(FILE* output, ASTNode* program);

// C files to #include at the end of the generated C (a standard module's helper, stdlib/raylib.c):
// in one file with the ext funs' prototypes, C checks they agree. Borrows the paths
void codegen_set_c_includes(char** paths, int count);

#endif
