#pragma once

#include "misc/misc.hpp"
#include "ast.hpp"
#include "bytecode_decl_info.hpp"

struct Compiler_Context;
struct Semantic_Store;

struct Bytecode_Compiler;
struct Bytecode_Machine;
struct Bytecode_Instruction;
struct Bytecode_Call_Frame;
struct Bytecode_Memory;
struct Bytecode_Register;
struct Bytecode_Value;
struct Bytecode_Stack_Alloc;
struct Bytecode_Procedure;

using Bytecode_RegId   = uint64;
using Bytecode_Address = uint64;

enum Bytecode_Opcode
{
    BC_ADD,
    BC_SUB,
    BC_MUL,
    BC_DIV,
    BC_CMP_LESS,
    BC_CMP_GREATER,
    BC_TEST, // test for equality.
    BC_SHR,
    BC_SHL,
    BC_OR,
    BC_AND,
    BC_OFFSET_PTR,
    BC_PREP_CALL,
    BC_LOAD_ARG,
    BC_DO_CALL,
    BC_LOAD_PARAM,
    BC_RETURN,
    BC_ALLOC_STACK,
    BC_STORE_STACK,
    BC_LOAD_STACK,
    BC_LOAD_STACK_PTR,
    BC_STORE_REG,
    BC_STORE_PTR,
    BC_JMP_IF_NOT,
    BC_JMP_IF,
    BC_JMP,
    BC_LOAD_GLOB,
    BC_LOAD_DATA,
    BC_PTR_OFFSET,
    BC_PTR_OFFSET_PTR,
    BC_PTR_OFFSET_STORE,
    BC_PUT_LABEL,

    BC_BSTART,
    BC_BEND,
};

constexpr int BC_IMM_FLOAT_ARG = 1 << 0;
constexpr int BC_ARI_RHS_IMM = 1 << 1;
constexpr int BC_ARI_IS_ON_POINTER = 1 << 2;

struct Bytecode_Instruction
{
    Bytecode_Opcode opcode;
    Type_Info *type_info = NULL;
    Bytecode_RegId dst = 0;
    Bytecode_RegId arg0 = 0;
    Bytecode_RegId arg1 = 0;
    Bytecode_RegId arg2 = 0;
    int64 immi = 0;
    double immf = 0;
    Sv imms = "";
    int options = 0;

    static Bytecode_Instruction store_stack(Type_Info *type, uint64 offset, uint64 index, Bytecode_RegId expr);
    static Bytecode_Instruction alloc_stack(Bytecode_Stack_Alloc alloc);
    static Bytecode_Instruction load_stack(Type_Info *type, uint64 offset, uint64 index, Bytecode_RegId dst);
    static Bytecode_Instruction jmp_if_not(Bytecode_RegId expr, Label lbl, Type_Info *type);
    static Bytecode_Instruction jmp_if(Bytecode_RegId expr, Label lbl, Type_Info *type);
    static Bytecode_Instruction jmp(Label lbl);
    static Bytecode_Instruction test(Bytecode_RegId a1, Bytecode_RegId a2, Bytecode_RegId dst, Type_Info *type, int options = 0);
    static Bytecode_Instruction put_label(Label label);
    static Bytecode_Instruction block_start();
    static Bytecode_Instruction block_end();
};

struct Bytecode_Memory
{
    uint8 *data_section = nullptr;
    usize data_section_size = 0;
    usize data_section_capacity = 0;

    uint8 *stack = nullptr;
    usize stack_size = 0;

    Bytecode_Memory(uint8 *data_section, usize data_section_size, usize data_section_capacity,
                    uint8 *stack,        usize stack_size);
    void sync(uint8 *data_section, usize data_section_size, usize data_section_capacity,
              uint8 *stack,        usize stack_size);

    bool is_data_address(Bytecode_Address addr);
    bool is_stack_address(Bytecode_Address addr);

    uint8 *get_memory(Bytecode_Address addr);
};

struct Bytecode_Global
{
    Sv name;
    bool is_procedure = false;
};

struct Bytecode_Machine
{
    Allocator allocator;
    Compiler_Context *compiler;
    Semantic_Store *store;
    Bytecode_Memory memory;
    Arr<Bytecode_Procedure> procedures;
    Arr<Bytecode_Global> globals;
    Arr<Ast_Declaration*> type_declarations;

    Arr<uint8> data_section;
    uint8 *stack;

    Bytecode_Machine(Compiler_Context *compiler);
    bool contains_proc(Ast_Declaration *decl);
    Bytecode_Procedure *alloc_proc(Bytecode_Procedure proc);
    usize add_global(Bytecode_Global glob);
    std::pair<Bytecode_Address, bool> find_or_insert_byte_sequence(const uint8 *bytes, usize count);
    Bytecode_Address insert_byte_sequence(uint8 *bytes, usize count);
    String serialize_to_c();
};

struct Bytecode_Compiler
{
    Allocator allocator;
    Compiler_Context *compiler;
    Bytecode_Machine *machine;
    Bytecode_Procedure *current_proc;
    Semantic_Store *store;
    Arr<uint8> string_scratch_pad;

    Bytecode_Compiler(Compiler_Context *compiler, Bytecode_Machine *machine);
    void compile_node(Ast_Node *node);
    void compile_declaration(Ast_Declaration *node);
    void compile_if(Ast_If *node);
    void compile_for_loop(Ast_For_Loop *for_loop);
    void compile_while_loop(Ast_While_Loop *while_loop);
    void compile_procedure(Ast_Declaration *node);
    void compile_block(Ast_Block *block);
    Bytecode_RegId compile_expression(Ast_Node *node);
    Bytecode_RegId compile_member_access(Bytecode_RegId dst, Ast_Node *node);
    Bytecode_RegId compile_assign(Bytecode_RegId dst, Ast_Node *node);

    void add_type_declaration(Ast_Declaration *decl);
};

constexpr int BCPROC_IS_NOT_DEFINED = 1 << 0;
constexpr int BCPROC_IS_EXTERNAL    = 1 << 1;

struct Bytecode_Procedure
{
    Allocator allocator;
    Ast_Declaration *decl = nullptr;
    Ast_Lambda_Prototype prototype;

    Arr<bool> registers;
    Arr<Bytecode_Instruction> instructions;
    Arr<Bytecode_Stack_Alloc> stack_allocations;
    usize current_stack_offset = 0;
    usize label_index = 0;
    int options = 0;

    Bytecode_Procedure(Allocator allocator, Ast_Declaration *decl, Ast_Lambda_Prototype prototype);
    usize add_instruction(Bytecode_Instruction instruction);
    Bytecode_RegId get_register();
    void free_register(Bytecode_RegId reg);
    Bytecode_Stack_Alloc stack_alloc(Type_Info *type_info);
    Label label_alloc();
};
