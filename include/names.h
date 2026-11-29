#ifndef W_NAMES_H
#define W_NAMES_H

#include <stddef.h>
#include <stdbool.h>

// Names from modules (DECISIONS.md, D6). What a module defines is known by its qualified name:
// the module's id (its path from the main file's folder, dots for slashes: "lib.util") then the
// name: "lib.util.speed". The main file's own names have no module part.

// the module part of a qualified name ("lib.util" for "lib.util.speed"), as a malloc'd string;
// NULL for a name without one
char* name_module(const char* name);

// "module.name" as a malloc'd string (module NULL: a copy of name)
char* name_qualified(const char* module, const char* name);

// the name as a C identifier, written into out: a plain name stays as it is; a qualified one
// writes each module part with its length first, then '_' and the name ("lib.util.speed" ->
// "3lib4util_speed"). W names can't start with a digit, so the two kinds never collide
void name_for_c(const char* name, char* out, size_t size);

// one lasting copy of text (the same text, the same pointer); freed by names_cleanup()
const char* name_intern(const char* text);
void names_cleanup(void);

// "lib/util.w" for module "lib.util", as a malloc'd string ("stdlib/raylib.w" for a standard one)
char* module_file(const char* module);

// Standard library modules have ids of their own: "0std.raylib". A folder or name in `use` can't
// start with a digit, so no file of the program's can have such an id
#define STD_MODULE_PREFIX "0std"
// is this module (or a module's folder part) in the standard library?
bool is_std_module(const char* module);

#endif
