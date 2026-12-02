#pragma once

#include "ast.hpp"
#include "diagnostics.hpp"
#include "misc/misc.hpp"
#include "source.hpp"
#include "store.hpp"
#include "target.hpp"
#include "bytecode.hpp"

struct Compiler_Context {
    Allocator allocator;
    Target target;
    Source_Manager sources;
    Diagnostic_Pool diagnostics;
    HashMap<Source_Id, Ast_Program> programs;
    Semantic_Store store;
    Bytecode_Machine machine;
    Bytecode_Compiler bcc;
    Arr<Sv> need_to_link_libraries;

    Compiler_Context(Allocator allocator, Target target);
    void report_error(Locus locus, Sv message, Diag_Code code = NO_CODE);
    void report_info(Locus locus, Sv message);

    const Ast_Program *compile(String input_path);
};
