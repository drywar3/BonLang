#pragma once

#include "ast.hpp"
#include "target.hpp"

struct Semantic_Analyzer;
struct Semantic_Store;

struct Type_Resolve {
    Arr<Type_Info*> resolved_type_infos;
    Allocator allocator;
    Target target;

    Type_Resolve(Allocator allocator, Target target);
    Type_Info *get_or_insert_resolved_type(Type_Info *type);
};

struct Semantic_Store {
    Type_Info *int8_type    = NULL;
    Type_Info *int16_type   = NULL;
    Type_Info *int32_type   = NULL;
    Type_Info *int64_type   = NULL;
    Type_Info *uint8_type   = NULL;
    Type_Info *uint16_type  = NULL;
    Type_Info *uint32_type  = NULL;
    Type_Info *uint64_type  = NULL;
    Type_Info *float32_type = NULL;
    Type_Info *float64_type = NULL;
    Type_Info *void_type    = NULL;
    Type_Info *string_type  = NULL;
    Type_Info *comptime_string_type = NULL;
    Type_Info *bool_type    = NULL;
    Type_Info *const_uint8_pointer_type = NULL;
    Type_Resolve type_resolve;
    Semantic_Store(Allocator allocator, Target target);
};
