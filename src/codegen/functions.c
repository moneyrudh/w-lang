#include <stdio.h>
#include <string.h>

#include "names.h"
#include <stdlib.h>
#include "codegen/internal.h"
#include "codegen/c_syntax.h"
#include "language/type_registry.h"

static bool is_entry_point(ASTNode* function) {
    return strcmp(function->data.function.name, "w") == 0;
}

// the program's globals, for main() to give str globals their first value
static ASTNode* program_globals = NULL;

void set_program_globals(ASTNode* globals) {
    program_globals = globals;
}

// the function being generated, for ret (its return type)
static ASTNode* current_function = NULL;

DataType current_return_type(void) {
    return current_function ? current_function->data.function.return_type : TYPE_ZIL;
}

bool current_is_zil_entry_point(void) {
    return current_function && is_entry_point(current_function) &&
           current_function->data.function.return_type == TYPE_ZIL;
}

// main() always returns int: w()'s num result, or 0 when w() returns nothing
static const char* c_return_type(ASTNode* function) {
    if (is_entry_point(function)) {
        return get_c_type_from_enum(TYPE_NUM);
    }
    return get_c_type_from_enum(function->data.function.return_type);
}

// ext fun DrawFPS(x: num, y: num) -> void DrawFPS(int x, int y); (a str is const char*)
void generate_ext_declaration(FILE* output, ASTNode* node) {
    fprintf(output, "%s %s" C_LPAREN, get_c_type_from_enum(node->data.function.return_type), node->data.function.c_name);
    if (!node->data.function.parameters) fputs(C_VOID, output);
    for (Parameter* p = node->data.function.parameters; p; p = p->next) {
        if (p != node->data.function.parameters) fputs(C_COMMA, output);
        fputs(p->type == TYPE_STR ? C_CONST_STR_TYPE : get_c_type_from_enum(p->type), output);
    }
    fprintf(output, C_RPAREN C_SEMICOLON_NL);
}

void generate_function_declaration(FILE* output, ASTNode* node) {
    emit_function_declaration(output, c_return_type(node),
                              mangle_identifier(node->data.function.name, true),
                              node->data.function.parameters,
                              node->data.function.param_count);
}

void generate_function(FILE* output, ASTNode* node, int indent_level) {
    emit_function_signature(output, c_return_type(node),
                            mangle_identifier(node->data.function.name, true),
                            node->data.function.parameters,
                            node->data.function.param_count);

    current_function = node;
    bool entry = is_entry_point(node);

    // this call's frame, for traces: W__push("name", W__line); main() has no caller
    emit_indent(output, indent_level + 1);
    // (a module's function by the name its users write, with its file: "util.f (lib/util.w)")
    const char* name = node->data.function.name;
    char* module = name_module(name);
    if (module) {
        const char* shown = strrchr(module, '.') ? name + (strrchr(module, '.') - module) + 1 : name;
        char* file = module_file(module);
        fprintf(output, C_PUSH_FRAME C_LPAREN C_STRING_QUOTE "%s (%s)" C_STRING_QUOTE C_COMMA "%s" C_RPAREN C_SEMICOLON_NL,
                shown, file, entry ? C_ZERO : C_CALL_LINE);
        free(file);
        free(module);
    } else {
        fprintf(output, C_PUSH_FRAME C_LPAREN C_STRING_QUOTE "%s" C_STRING_QUOTE C_COMMA "%s" C_RPAREN C_SEMICOLON_NL,
                name, entry ? C_ZERO : C_CALL_LINE);
    }

    // a parameter the body never reads mustn't make the C compiler warn
    for (Parameter* p = node->data.function.parameters; p; p = p->next) {
        emit_indent(output, indent_level + 1);
        fprintf(output, C_VOID_CAST "%s" C_SEMICOLON_NL, mangle_identifier(p->name, false));
    }

    strings_begin_function(output, node, indent_level + 1);
    if (entry) {
        strings_emit_global_inits(output, program_globals, indent_level + 1);
    }
    generate_block(output, node->data.function.body, indent_level + 1);
    if (node->data.function.return_type == TYPE_ZIL) {
        strings_close_scope(output, indent_level + 1);   // falling off the end of the body
        emit_indent(output, indent_level + 1);
        fprintf(output, C_POP_FRAME_NL);
        if (entry) {
            emit_indent(output, indent_level + 1);
            fprintf(output, C_RETURN_ZERO_NL);
        }
    } else {
        // the checker made sure every path returns, so this is never reached. Saying so keeps
        // C compilers that can't follow every path (gcc with sanitizers) from warning
        emit_indent(output, indent_level + 1);
        fprintf(output, C_UNREACHABLE "\n");
        strings_discard_scope();
    }
    strings_end_function();
    current_function = NULL;
    fprintf(output, C_RBRACE);
}
