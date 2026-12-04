#pragma once

#include "compiler.hpp"
#include "store.hpp"

struct Worker
{
    struct Status
    {
        enum Kind
        {
            Pending,
            Done,
            Failed,
        };

        Kind kind;
        Arr<Ast_Declaration *> waiting_on_declarations;
        Ast_Block *working_scope;

        Status(Kind kind) : kind(kind)
        {
        }

        Status(Allocator allocator, Kind kind) : kind(kind), waiting_on_declarations(allocator)
        {
        }

        operator bool() const;
        operator Kind() const
        {
            return kind;
        }

        Status merge(Status other);
    };

    using Function = Status (*)(Semantic_Analyzer *sema, Ast_Node *node);

    Ast_Declaration *decl =
        NULL; // The declaration this worker is waiting for to be completed.
    Semantic_Analyzer *sema  = NULL;
    Ast_Node *node           = NULL;
    Ast_Block *working_scope = NULL;
    Function function = NULL;

    Worker(
        Semantic_Analyzer *sema, Ast_Declaration *decl,
        Ast_Node *node, Ast_Block *working_scope,
        Function function)
        : decl(decl), sema(sema), node(node), working_scope(working_scope), function(function)
    {
    }

    Status restart();
};

using Worker_Map = HashMap<Ast_Declaration *, Arr<Worker>>;

struct Semantic_Analyzer
{
    Allocator allocator;
    Compiler_Context *compiler;
    Semantic_Store *store;

    Ast_Block *global_scope;
    Ast_Block *current_scope;

    Worker_Map workers;

    Type_Info *type_context = nullptr;
    Opt<Arr<Ast_Node*>> proc_overload_context = None;

    Semantic_Analyzer(Compiler_Context *compiler);

    bool analyze_program(Ast_Program *program);
    bool run_reconnaissance(Ast_Program *program);
    bool shallow_analyze_node(Ast_Node *node);
    bool shallow_analyze_declaration(Ast_Node *node);
    bool shallow_analyze_procedure(Ast_Node *node);

    void add_worker(Ast_Declaration *waiting_for, Worker worker);
    void restart_workers(Ast_Declaration *decl);

    void gather_procedure_overload_info(Ast_Program *program);

    Worker::Status check_statement(Ast_Node *node);
    Worker::Status check_block(Ast_Node *node);
    Worker::Status check_expression(Ast_Node *node);
    Worker::Status check_declaration(Ast_Node *node);
    Worker::Status check_procedure(Ast_Node *node);
    Worker::Status check_struct_definition(Ast_Node *node);
    Worker::Status check_if(Ast_Node *node);
    Worker::Status check_for_loop(Ast_Node *node);
    Worker::Status check_while_loop(Ast_Node *node);
    Worker::Status check_break(Ast_Node *node);
    Worker::Status check_continue(Ast_Node *node);
    Worker::Status check_return(Ast_Node *node);
    Worker::Status check_function_call(Ast_Node *node);
    Worker::Status check_binary_expression(Ast_Node *node);
    Worker::Status resolve_type(Ast_Node *type_node);
    Worker::Status check_member_access(Ast_Node *node);
    Worker::Status check_struct_literal(Ast_Node *node);
    Worker::Status check_single_overload_decl_call(Ast_Function_Call *node);

    void enter_scope(Ast_Block *block, Ast_Scope_Kind kind);
    void leave_scope();
    Ast_Block *find_first_scope(Ast_Block *start, Ast_Scope_Kind target);

    Type_Info *swap_type_context(Type_Info *type_info);

    Ast_Declaration *find_declaration_within_scope(Ast_Block *scope, Sv name);
    Ast_Declaration *eagerly_find_declaration_within_scope(Ast_Block *scope,
                                                           Sv name);
};

bool types_are_strictly_compatible(Semantic_Store *store, Type_Info *target, Type_Info *source);
bool types_are_loosely_compatible (Semantic_Store *store, Type_Info *target, Type_Info *source);
