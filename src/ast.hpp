#pragma once

#include "parser/locus.hpp"
// #include "store.hpp"
#include "misc/misc.hpp"
#include "bytecode_decl_info.hpp"

struct Ast_Node;
struct Semantic_Analyzer;
struct Semantic_Store;
struct Ast_Type;
struct Type_Info;

struct Ast_Name {
    Sv value;
    Locus locus;
};

struct Ast_Number;
struct Ast_String;
struct Ast_Boolean;
struct Ast_Cast;
struct Ast_Binary;
struct Ast_Unary;
struct Ast_Function_Call;
struct Ast_Lambda;
struct Ast_Struct_Definition;
struct Ast_Enum_Definition;
struct Ast_Eval;
struct Ast_Struct_Literal;
struct Ast_Array_Literal;
struct Ast_Directive_Link_Library;
struct Ast_Address_Of;
struct Ast_Dereference;

struct Ast_If;
struct Ast_Switch;
struct Ast_For_Loop;
struct Ast_While_Loop;
struct Ast_Defer;
struct Ast_Declaration;
struct Ast_Block;
struct Ast_For_Loop;
struct Ast_Return;

struct Ast_Primitive_Type;
struct Ast_Pointer_Type;
struct Ast_Array_Type;
struct Ast_Slice_Type;

struct Struct_Field_Info;

enum Ast_Kind
{
    AST_Number,
    AST_String,
    AST_Boolean,
    AST_Identifier,
    AST_Cast,
    AST_Binary,
    AST_Unary,
    AST_Function_Call,
    AST_Lambda,
    AST_Struct_Definition,
    AST_Enum_Definition,
    AST_Eval,
    AST_If,
    AST_Switch,
    AST_While,
    AST_For,
    AST_Defer,
    AST_Declaration,
    AST_Block,
    AST_Type,
    AST_Break,
    AST_Continue,
    AST_Struct_Literal,
    AST_Array_Literal,
    AST_Directive_Link_Library,
    AST_Address_Of,
    AST_Dereference,
    AST_Return,
};

constexpr int NODE_IS_LVALUE =  1 << 0;
constexpr int NODE_IS_COMPTIME = 1 << 1;
constexpr int NODE_IS_POINTER_ARI = 1 << 2;

struct Ast_Node
{
    Ast_Kind kind;
    Locus locus;
    Semantic_Analyzer *sema = nullptr;
    int flags = 0;

    Arr<Ast_Declaration*> waiting_for;

    Type_Info *resolved_type = nullptr;
    Type_Info *actual_type   = nullptr;
    Ast_Declaration *src_decl = nullptr;
    Ast_Block *defined_in_scope = nullptr;
};

struct Ast_Type : Ast_Node
{
    enum Tag {
        Primitive,
        Pointer,
        Array,
        Slice,
    };
    Tag tag;
    Type_Info *type_info = nullptr;
};

struct Ast_Pointer_Type : Ast_Type
{
    bool is_constant = false;
    Ast_Type *inner  = nullptr;
};

struct Ast_Primitive_Type : Ast_Type
{
    enum Kind {
        Int8,
        Int16,
        Int32,
        Int64,
        Uint8,
        Uint16,
        Uint32,
        Uint64,
        Usize,
        Isize,
        Float32,
        Float64,
        String,
        Void,
        Bool,
    };

    Kind kind;
};

struct Ast_Array_Type : Ast_Type
{
    Ast_Node *count = nullptr;
    Ast_Type *inner = nullptr;
};

struct Ast_Slice_Type : Ast_Type
{
    Ast_Type *inner = nullptr;
};

struct Ast_Number : Ast_Node
{
    bool is_floating_point = false;
    int64 int_value        = 0;
    double floating_value  = 0;
};

struct Ast_String : Ast_Node
{
    bool is_specifically_c_string = false;
    String value;
};

struct Ast_Identifier : Ast_Node
{
    Sv value;
};

struct Ast_Boolean : Ast_Node
{
    bool value = false;
};

struct Ast_Cast : Ast_Node
{
    bool is_auto_cast     = false;
    Ast_Node *target_type = nullptr;
    Ast_Node *value       = nullptr;
};

struct Ast_Address_Of : Ast_Node
{
    bool is_constant = false;
    Ast_Node *value = nullptr;
};

struct Ast_Dereference : Ast_Node
{
    Ast_Node *value = nullptr;
};

enum struct Ast_Operator
{
    Add,
    Sub,
    Star,
    Div,
    Shl,
    Shr,
    Shl_Assign,
    Shr_Assign,
    Assign,
    Equals,
    Not_Equals,
    Not,
    Address_Of,
    Member_Access,
    Less,
    Greater,
};

struct Ast_Binary : Ast_Node
{
    Ast_Operator op;
    Ast_Node *left  = nullptr;
    Ast_Node *right = nullptr;
    Struct_Field_Info *field_info = nullptr; // for the case where this node is a member access.
};

struct Ast_Unary : Ast_Node
{
    Ast_Operator op;
    Ast_Node *expr = nullptr;
};

enum Ast_Function_Call_Arg_Kind
{
    CALL_ARG_OUT,
    CALL_ARG_NAMED,
    CALL_ARG_POSITIONAL, // but an out argument can be considered positional too.
};

struct Ast_Function_Call_Arg
{
    Ast_Name name;
    Ast_Node *value = nullptr;
    Ast_Function_Call_Arg_Kind kind;
};

struct Ast_Function_Call : Ast_Node
{
    Ast_Node *callee;
    Arr<Ast_Function_Call_Arg> args;
};

enum struct Ast_Scope_Kind
{
    Global,
    Procedure,
    Parameters,
    Block,
    Struct,
    Loop,
};

struct Label
{
    int64 id = -1;
};

struct Ast_Block : Ast_Node
{
    Arr<Ast_Node *> body;
    Ast_Block *parent = nullptr;
    Arr<Ast_Declaration *> declarations;

    Ast_Scope_Kind kind = Ast_Scope_Kind::Global;
    Ast_Type *expected_return_type = nullptr;
    Ast_Declaration *this_type = nullptr; // refers to the innermost struct type.

    int restart_point = -1;

    Label break_in;
    Label break_out;

    Ast_Block(Allocator allocator) : body(allocator), declarations(allocator)
    {
    }
};

constexpr int LAMBDA_IS_EXTERNAL = 1 << 0;
constexpr int LAMBDA_IS_INLINE   = 1 << 1;
constexpr int LAMBDA_IS_NO_INLINE = 1 << 2;
constexpr int LAMBDA_IS_MACRO = 1 << 3;
constexpr int LAMBDA_USES_CUSTOM_NAME = 1 << 4;
constexpr int LAMBDA_HAS_LINKER_ARGS = 1 << 5;
constexpr int LAMBDA_COMPTIME_FORBIDDEN = 1 << 6;
constexpr int LAMBDA_IS_VARIADIC = 1 << 7;

struct Ast_Lambda_Linker_Args
{
    Sv link_name;  // TODO: make this an expression.
    Sv lib_name;   // TODO: make this an expression.
};

struct Ast_Lambda_Prototype
{
    Ast_Node *return_type = nullptr;
    Arr<Ast_Declaration *> parameters;
    int flags = 0;
    Ast_Lambda_Linker_Args args;
};

struct Ast_Lambda : Ast_Node
{
    Ast_Lambda_Prototype prototype;
    Ast_Node *body = nullptr;
    Ast_Block scope;
    Ast_Lambda(Allocator allocator) : scope(allocator)
    {
    }
};

struct Ast_Struct_Definition : Ast_Node
{
    Ast_Lambda_Prototype prototype;
    Arr<Ast_Declaration *> fields;

    Ast_Block scope;

    Ast_Struct_Definition(Allocator allocator) : fields(allocator), scope(allocator)
    {
    }
};

struct Ast_Enum_Definition : Ast_Node {};

struct Ast_Eval : Ast_Node
{
    Ast_Node *expr = nullptr;
};

struct Ast_If_Header
{
    Ast_Node *condition = nullptr;
    Ast_Node *statement = nullptr;
};

struct Ast_If : Ast_Node
{
    Ast_If_Header then;
    Arr<Ast_If_Header> branches;
    Ast_Node *else_ = nullptr;

    Ast_If(Allocator allocator) : branches(allocator)
    {
    }
};

constexpr int FOR_RANGE_IS_INCLUSIVE = 1 << 0;

struct Ast_Break : Ast_Node
{
    Ast_Block *target = nullptr;
};

struct Ast_Continue : Ast_Node
{
    Ast_Block *target = nullptr;
};

struct Ast_Return : Ast_Node
{
    Ast_Node *value = nullptr;
};

struct Ast_For_Loop : Ast_Node
{
    Ast_Node *begin = nullptr;
    Ast_Node *end = nullptr;
    Ast_Declaration *decl = nullptr;
    Ast_Node *statement = nullptr;
    Ast_Block scope;
    int flags = 0;

    Ast_For_Loop(Allocator allocator) : scope(allocator) {}
};

struct Ast_While_Loop : Ast_Node
{
    Ast_Node *condition = nullptr;
    Ast_Node *statement = nullptr;
    Ast_Block scope;
    Ast_While_Loop(Allocator allocator) : scope(allocator) {}
};

constexpr int DECL_IS_CONSTANT = 1 << 0;
constexpr int DECL_IS_PARAMETER = 1 << 1;
constexpr int DECL_CONTAINS_USING = 1 << 2;
constexpr int DECL_CONTAINS_MOVE = 1 << 3;
constexpr int DECL_IS_OVERLOADABLE = 1 << 4;
constexpr int DECL_IS_UNSIZED = 1 << 5;
constexpr int DECL_PROC_BODY_IS_UNRESOLVED = 1 << 6;

enum struct Ast_Decl_State
{
    Resolved,
    Unresolved,
    Resolving,
    Failed,
};

struct Procedure_Overloads
{
    Arr<Ast_Declaration *> overloads;

    Procedure_Overloads(Allocator allocator) : overloads(allocator) {}
    Procedure_Overloads() = default;

    void append(Ast_Declaration *decl)
    {
        overloads.append(decl);
    }

    mini::array_iter<Ast_Declaration*> list() { return overloads.iter(); }
    usize count() const
    {
        return overloads.count();
    }
};

enum struct Ast_Decl_Kind
{
    Variable,
    Type,
    Procedure,
};

struct Ast_Declaration : Ast_Node
{
    Ast_Name name;
    Ast_Node *expression = nullptr;
    Ast_Node *type       = nullptr;
    Ast_Block *src_scope = nullptr;
    Ast_Decl_State state = Ast_Decl_State::Unresolved;
    Ast_Decl_Kind  kind = Ast_Decl_Kind::Variable;
    Procedure_Overloads overloads;
    Ast_Declaration *prime_decl = nullptr;

    int flags            = 0;
    Bytecode_Decl_Info bcinfo;
};

struct Ast_Struct_Literal_Field
{
    Ast_Name field_name;
    Ast_Node *expression = nullptr;
    Struct_Field_Info *field_info = nullptr;
};

struct Ast_Struct_Literal : Ast_Node
{
    Ast_Node *struct_type = nullptr;
    Arr<Ast_Struct_Literal_Field> fields;
};

struct Ast_Directive_Link_Library : Ast_Node
{
    Ast_Node *name = nullptr;
};

struct Ast_Program
{
    Source_Id id;
    Ast_Block nodes;
    Ast_Program(Allocator allocator, Source_Id id) : id(id), nodes(allocator)
    {
    }
};

enum struct Type_Info_Kind
{
    Error = 0,
    Integer,
    Void,
    Float,
    String,
    Comptime_String,
    Struct,
    Enum,
    Pointer,
    Array,
    Slice,
    Procedure,
    Boolean,
};

struct Type_Info
{
    Type_Info_Kind kind = Type_Info_Kind::Error;
    int64 runtime_size = -1;
    usize alignment = 0;

    bool match(const Type_Info *other) const;
    bool is_string_like(Semantic_Store *store) const;
    bool is_typed_pointer() const;
    bool is_integer_like() const;
};

struct Void_Type_Info : Type_Info {};

struct Integer_Type_Info : Type_Info
{
    uint8 bits     = 32;
    bool is_signed = true;
};

struct Float_Type_Info : Type_Info
{
    uint8 bits = 32;
};

struct Struct_Field_Info
{
    Sv name;
    Type_Info *type_info = nullptr;
    usize offset_in_bytes = 0;
    usize alignment = 0;
    Ast_Declaration *decl = nullptr;
};

struct Struct_Type_Info : Type_Info
{
    Sv name;
    Arr<Struct_Field_Info> fields;
    Ast_Declaration *decl = nullptr;
};

struct String_Type_Info : Type_Info {};
struct Boolean_Type_Info : Type_Info {};

struct Procedure_Arity {
    usize min = 0;
    usize max = 0;
};

struct Procedure_Type_Info : Type_Info
{
    Procedure_Arity arity;
    Arr<Type_Info *> parameter_types;
    Type_Info *return_type = nullptr;
    bool is_variadic = false;

    bool can_accomodate_call_from(Semantic_Store *store, Arr<Ast_Node*> type_info) const;
};

struct Pointer_Type_Info : Type_Info
{
    bool is_constant = false;
    Type_Info *inner = nullptr;
};
