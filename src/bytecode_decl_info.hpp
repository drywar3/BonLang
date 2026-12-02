#pragma once

#include "misc/misc.hpp"

struct Type_Info;

struct Bytecode_Stack_Alloc
{
    Type_Info *type_info = nullptr;
    usize offset = 0;
    usize index  = 0;
};

struct Bytecode_Decl_Info {
    bool is_global = false;
    usize global_index = 0;
    Bytecode_Stack_Alloc stack_alloc;
};
