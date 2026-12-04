#include "sema.hpp"

using Sema = Semantic_Analyzer;

Worker::Status Worker::restart()
{
    auto scope = sema->current_scope;
    sema->current_scope = working_scope;
    auto status = function(sema, node);
    sema->current_scope = scope;
    return status;
}

Worker::Status Worker::Status::merge(Worker::Status other)
{
    unused(other);
    todo();
}

enum struct Type_Match_Result {
    Identity,
    Canon_Inferred, // from a compile time type to an inferred concrete type.
    Ok,
    Int_To_Float,
    Float_To_Int,
    Signed_To_Unsigned,
    Unsigned_To_Signed,
    Number_Truncating,
    Invalid,
};

Type_Match_Result type_match(Semantic_Store *store, Type_Info *target, Type_Info *source);
void report_type_mismatch(Sema *sema, Type_Match_Result result,
                          Locus offending_locus, Type_Info *wanted,
                          Type_Info *got);

Worker::Status::operator bool() const
{
    return kind == Kind::Done;
}

Semantic_Analyzer::Semantic_Analyzer(Compiler_Context *compiler)
    : allocator(compiler->allocator), compiler(compiler), store(&compiler->store),
      workers(compiler->allocator)
{
}

Type_Info *Sema::swap_type_context(Type_Info *type_info)
{
    auto save = type_context;
    type_context = type_info;
    return save;
}

Worker::Status check_statement_worker(Semantic_Analyzer *sema, Ast_Node *node);

bool Sema::analyze_program(Ast_Program *program)
{
    global_scope  = &program->nodes;
    current_scope = global_scope;

    if (!run_reconnaissance(program)) return false;

    gather_procedure_overload_info(program);

    for (auto stmt : program->nodes.body.iter()) {
        Worker::Status status = check_statement(stmt);
        if (!status) {
            if (status == Worker::Status::Pending) {
                for (auto decl : status.waiting_on_declarations.iter()) {
                    add_worker(decl,
                        Worker(this, decl, stmt,
                               status.working_scope,
                               check_statement_worker));
                }
            }
        }
    }

    if (!workers.empty()) {
        for (auto &[decl, _, _] : workers) {
            restart_workers(decl);
        }
    }

    return true;
}

void Sema::add_worker(Ast_Declaration *waiting_for, Worker worker)
{
    if (workers.contains(waiting_for)) {
        workers[waiting_for].append(worker);
        return;
    }

    Arr<Worker> new_workers{allocator};
    new_workers.append(worker);
    workers.insert(waiting_for, new_workers);
}

void Sema::enter_scope(Ast_Block *block, Ast_Scope_Kind kind)
{
    block->parent = current_scope;
    block->kind   = kind;
    current_scope = block;
}

void Sema::leave_scope()
{
    Ast_Block *block = current_scope;
    if (block->parent) {
        current_scope = block->parent;
    } else {
        current_scope = global_scope;
    }
}

Ast_Declaration *Sema::find_declaration_within_scope(Ast_Block *scope, Sv name)
{
    if (!scope)
        return nullptr;
    for (auto decl : scope->declarations.iter()) {
        if (decl->name.value == name)
            return decl;
    }
    return nullptr;
}

Ast_Declaration *Sema::eagerly_find_declaration_within_scope(Ast_Block *scope,
                                                             Sv name)
{
    Ast_Block *current = scope;
    while (current) {
        if (auto decl = find_declaration_within_scope(current, name))
            return decl;
        current = current->parent;
    }
    return nullptr;
}

bool Sema::run_reconnaissance(Ast_Program *program)
{
    bool collective = true;
    for (auto stmt : program->nodes.body.iter()) {
        stmt->sema = this;
        if (!shallow_analyze_node(stmt) and collective)
            collective = false;
    }
    return collective;
}

bool Sema::shallow_analyze_node(Ast_Node *node)
{
    switch (node->kind) {
    case AST_Declaration:  return shallow_analyze_declaration(node);
    case AST_Directive_Link_Library: return true;
    default: unreachablex();
    }
}

bool Sema::shallow_analyze_declaration(Ast_Node *node)
{
    auto decl = static_cast<Ast_Declaration *>(node);
    assert(decl);

    auto initializer      = decl->expression;
    auto is_constant_decl = decl->flags & DECL_IS_CONSTANT;
    decl->src_scope       = current_scope;
    decl->sema            = this;
    decl->bcinfo.is_global = current_scope == global_scope;
    decl->bcinfo.global_index = compiler->machine.add_global({
        .name = decl->name.value,
        .is_procedure = is_constant_decl and initializer->kind == AST_Lambda,
    });

    if (is_constant_decl and initializer->kind == AST_Lambda) return shallow_analyze_procedure(node);

    auto existing_decl =
        find_declaration_within_scope(current_scope, decl->name.value);
    if (existing_decl) {
        if (existing_decl == decl) return true;
        compiler->report_error(
            decl->name.locus,
            String::build(allocator, "Redefinition of the symbol `%.*s`",
                          SV(decl->name.value))
                .data(),
            SYMBOL_REDECL);
        compiler->report_info(existing_decl->name.locus,
                              "... First defined here");
        return false;
    }

    current_scope->declarations.append(decl);
    return true;
}

bool Sema::shallow_analyze_procedure(Ast_Node *node)
{
    auto decl = static_cast<Ast_Declaration *>(node);
    assert(decl);
    assert(decl->expression);
    auto lambda = static_cast<Ast_Lambda *>(decl->expression);

    //if (decl->state == Ast_Decl_State::Resolved) return true;

    decl->kind   = Ast_Decl_Kind::Procedure;
    decl->flags |= DECL_IS_OVERLOADABLE;

    if (auto existing_decl =
            find_declaration_within_scope(current_scope, decl->name.value)) {
        if (existing_decl->name.locus == decl->name.locus) {
            return true;
        }

        if (!(existing_decl->flags & DECL_IS_OVERLOADABLE)) {
            if (existing_decl->kind == Ast_Decl_Kind::Procedure) {
                compiler->report_error(decl->name.locus,
                    "Attempt to overload !external procedure", SYMBOL_REDECL);
            } else {
                compiler->report_error(
                    decl->name.locus,
                    String::build(
                        allocator,
                        "Redefinition of `%.*s` as another kind of symbol",
                        SV(decl->name.value))
                        .data(),
                    SYMBOL_REDECL);
            }
            compiler->report_info(existing_decl->name.locus,
                                  "... First definition is here");
            return false;
        }

        decl->prime_decl = existing_decl;
        existing_decl->overloads.append(decl);
        return true;
    }

    if (lambda->prototype.flags & LAMBDA_IS_EXTERNAL) {
        decl->flags &= ~DECL_IS_OVERLOADABLE;
    }

    decl->overloads = {allocator};
    decl->overloads.append(decl);
    decl->prime_decl = decl;

    assert(decl->type == nullptr);
    assert(decl->resolved_type == nullptr);
    assert(decl->actual_type == nullptr);
    current_scope->declarations.append(decl);
    return true;
}

Worker::Status Sema::check_statement(Ast_Node *node)
{
    switch (node->kind) {
    case AST_Declaration:     return check_declaration(node);
    case AST_Block:           return check_block(node);
    case AST_If:              return check_if(node);
    case AST_For:             return check_for_loop(node);
    case AST_While:           return check_while_loop(node);
    case AST_Break:           return check_break(node);
    case AST_Continue:        return check_continue(node);
    case AST_Return:          return check_return(node);
    default:
        return check_expression(node);
    }
}

Worker::Status Sema::check_expression(Ast_Node *node)
{
    node->sema = this;
    switch (node->kind) {
    case AST_Number: {
        auto number = static_cast<Ast_Number *>(node);
        if (!number->is_floating_point) {
            if (type_context and type_context->kind == Type_Info_Kind::Integer) {
                // TODO: check that the bit-width of the expected type is sufficient for the integer
                // literal provided.
                node->resolved_type = type_context;
            } else {
                node->resolved_type = compiler->store.int32_type;
            }
        } else {
            node->resolved_type = compiler->store.float32_type;
        }
        node->flags |= NODE_IS_COMPTIME;
        return Worker::Status::Done;
    } break;

    case AST_String: {
        auto string = static_cast<Ast_String *>(node);
        (void)string;
        if (type_context and (type_context == store->const_uint8_pointer_type or type_context == store->string_type)) {
            node->resolved_type = type_context;
        } else {
            node->resolved_type = store->comptime_string_type;
        }
        node->flags |= NODE_IS_COMPTIME;
        return Worker::Status::Done;
    } break;

    case AST_Boolean: {
        node->resolved_type = compiler->store.bool_type;
        node->flags |= NODE_IS_COMPTIME;
        return Worker::Status::Done;
    } break;

    case AST_Identifier: {
        auto ident = static_cast<Ast_Identifier *>(node);
        if (auto decl = eagerly_find_declaration_within_scope(current_scope,
                                                              ident->value)) {
            // TODO: if the type is a procedure set, it's probably best the user
            // disambiguiates the reference.
            if (decl->kind == Ast_Decl_Kind::Procedure and proc_overload_context.has_value()) {
                //printf("(%.*s) overload count = %zu\n", SV(ident->value), decl->prime_decl->overloads.count());
                for (auto overload : decl->prime_decl->overloads.list()) {
                    assert(overload->resolved_type);
                    auto proc_type = static_cast<Procedure_Type_Info*>(overload->resolved_type);
                    if (proc_type->can_accomodate_call_from(store, *proc_overload_context)) {
                        ident->resolved_type = proc_type;
                        ident->src_decl = overload;
                        ident->defined_in_scope = current_scope;
                        return Worker::Status::Done;
                    }
                }
            }

            if (decl->state == Ast_Decl_State::Resolving) {
                compiler->report_error(
                    ident->locus,
                    "Cyclic dependency of some sort detected here");
                return Worker::Status::Failed;
            } else if (decl->state == Ast_Decl_State::Failed) {
                return Worker::Status::Failed;
            } else if (decl->state == Ast_Decl_State::Unresolved) {
                Worker::Status status =
                    Worker::Status(allocator, Worker::Status::Pending);
                status.working_scope = current_scope;
                status.waiting_on_declarations.append(decl);
                return status;
            }

            ident->resolved_type = decl->resolved_type;
            ident->src_decl = decl;
            ident->defined_in_scope = current_scope; // TODO: this looks like it doesn't make sense.
            return Worker::Status::Done;
        }
        compiler->report_error(
            ident->locus,
            String::build(allocator, "Reference to undefined symbol `%.*s`",
                          SV(ident->value))
                .data(),
            UNDEFINED_SYMBOL);
        return Worker::Status::Failed;
    } break;

    case AST_Unary: {
        auto unary = static_cast<Ast_Unary*>(node);
        auto status = check_expression(unary->expr);
        if (!status) return status;

        Type_Info *expected_type = NULL;

        switch (unary->op) {
        case Ast_Operator::Not:
            expected_type = store->bool_type;
            break;
        default: unreachablex();
        }

        assert(expected_type);

        if (auto result = type_match(store, expected_type, unary->expr->resolved_type);
            result != Type_Match_Result::Identity) {
            compiler->report_error(unary->expr->locus, "Invalid operand to unary operator");
            return Worker::Status::Failed;
        }

        node->resolved_type = expected_type;
        return Worker::Status::Done;
    } break;

    case AST_Function_Call: return check_function_call(node);
    case AST_Binary: return check_binary_expression(node);
    case AST_Struct_Literal: return check_struct_literal(node);

    case AST_Directive_Link_Library: {
        auto dir = static_cast<Ast_Directive_Link_Library*>(node);
        auto status = check_expression(dir->name);
        if (!status) return status;

        if (dir->name->flags & NODE_IS_COMPTIME) {
            if (dir->name->kind == AST_String) {
                auto string = static_cast<Ast_String*>(dir->name);
                compiler->need_to_link_libraries.append(string->value.data());
                return Worker::Status::Done;
            } else {
                todo();
            }
        } else {
            compiler->report_error(dir->name->locus,
                "Expected a compile-time known value");
            return Worker::Status::Failed;
        }
        unreachablex();
    } break;

    case AST_Address_Of: {
        auto addrof = static_cast<Ast_Address_Of*>(node);
        auto status = check_expression(addrof->value);
        if (!status) return status;
        bool is_addressible =
            (addrof->value->kind == AST_Identifier) or (addrof->value->kind == AST_Binary);
        if (addrof->value->kind == AST_Binary) {
            auto binop = static_cast<Ast_Binary*>(addrof->value);
            if (binop->op != Ast_Operator::Member_Access) is_addressible = false;
        }

        if (addrof->value->src_decl and
           (addrof->value->src_decl->kind != Ast_Decl_Kind::Variable and
            addrof->value->src_decl->kind != Ast_Decl_Kind::Procedure)) {
            is_addressible = false;
        }

        if (!is_addressible) {
            compiler->report_error(addrof->value->locus,
                "Cannot take the address of this expression (expected an lvalue)");
            return Worker::Status::Failed;
        }

        addrof->value->flags |= NODE_IS_LVALUE;

        if (auto decl = addrof->value->src_decl) {
            if ((decl->flags & DECL_IS_CONSTANT) and !addrof->is_constant) {
                addrof->is_constant = true;
            }
        }

        auto type_info = Pointer_Type_Info{.is_constant=addrof->is_constant, .inner=addrof->value->resolved_type};
        type_info.kind = Type_Info_Kind::Pointer;
        node->resolved_type = store->type_resolve.get_or_insert_resolved_type(&type_info);
        return Worker::Status::Done;
    } break;

    case AST_Dereference: {
        auto deref = static_cast<Ast_Dereference*>(node);
        auto status = check_expression(deref->value);
        if (!status) return status;
        auto source_type = deref->value->resolved_type;
        if (source_type->kind == Type_Info_Kind::Pointer) {
            auto pointer_type = static_cast<Pointer_Type_Info*>(source_type);
            if (pointer_type->inner->kind == Type_Info_Kind::Void) {
                compiler->report_error(deref->value->locus, "Cannot dereference a pointer-to-void value");
                return Worker::Status::Failed;
            }
            node->resolved_type = pointer_type->inner;
            return Worker::Status::Done;
        }

        compiler->report_error(deref->value->locus, "Expected a pointer");
        return Worker::Status::Failed;
    } break;

    default: todo("%d", node->kind);
    }
    unreachablex();
}

Worker::Status Sema::check_declaration(Ast_Node *node)
{
    assert(node);
    auto decl = static_cast<Ast_Declaration *>(node);

    if (current_scope != global_scope) {
        if (!shallow_analyze_declaration(decl)) return Worker::Status::Failed;
    }

    if (decl->expression and decl->expression->kind == AST_Lambda)                  return check_procedure(node);
    else if (decl->expression and decl->expression->kind == AST_Struct_Definition)  return check_struct_definition(node);

    auto expression = decl->expression;
    auto type       = decl->type;


    if (type) {
        auto status = resolve_type(type);
        if (!status)
            return status;
        decl->resolved_type = type->resolved_type;
    }


    if (expression) {
        decl->state = Ast_Decl_State::Resolving;
        Type_Info *save = nullptr;
        if (type) save = swap_type_context(decl->resolved_type);

        auto status = check_expression(expression);
        if (!status)
            return status;
        auto received_type = expression->resolved_type;
        if (type) {
            swap_type_context(save);
            auto wanted_type = decl->resolved_type;
            if (!types_are_strictly_compatible(store, wanted_type, received_type)) {
                report_type_mismatch(this, {}, expression->locus,
                                     wanted_type, received_type);
                return Worker::Status::Failed;
            }
            if (expression->resolved_type == store->comptime_string_type)
                expression->resolved_type = decl->resolved_type;
        } else {
            if (expression->resolved_type == store->comptime_string_type) {
                compiler->report_error(
                    node->locus, "Cannot infer which string type to pick here. please cast or explicitly specify the type", TYPE_MISMATCH);
                return Worker::Status::Failed;
            }

            // Since no type was explicitly given to this declaration.
            // Just assign it the type of it's expression.
            decl->resolved_type = received_type;
        }
    }

    decl->kind = Ast_Decl_Kind::Variable;
    decl->state = Ast_Decl_State::Resolved;
    restart_workers(decl);
    return Worker::Status::Done;
}

Worker::Status check_lambda_prototype(Sema &sema, Ast_Declaration *decl,
                                      Ast_Lambda_Prototype *prototype)
{
    auto &parameters = prototype->parameters;

    for (auto param_decl : parameters.iter()) {
        auto status = sema.check_declaration(param_decl);
        if (status != Worker::Status::Done)
            return status;
        param_decl->state = Ast_Decl_State::Resolved;
    }

    Type_Info *return_type = nullptr;

    if (prototype->return_type) {
        auto status = sema.resolve_type(prototype->return_type);
        if (!status)
            return status;
        return_type = prototype->return_type->resolved_type;
    } else {
        return_type = sema.compiler->store.void_type;
        if (decl->name.value == "main") // TODO: !EntryPoint
            return_type = sema.store->int32_type;
    }

    assert(return_type);

    auto type_info =  Procedure_Type_Info{.return_type = return_type};
    type_info.parameter_types = Arr<Type_Info*>(sema.allocator);
    type_info.kind = Type_Info_Kind::Procedure;
    type_info.alignment = 8;

    for (auto param_decl : parameters.iter()) {
        if (param_decl->expression) todo("Handle default expression for parameter");
        assert(param_decl->resolved_type);
        assert(param_decl->resolved_type->runtime_size != -1);
        type_info.parameter_types.append(param_decl->resolved_type);
        type_info.arity.min += 1;
    }
    type_info.arity.max = parameters.count();
    type_info.is_variadic = prototype->flags & LAMBDA_IS_VARIADIC;

    for (auto overload : decl->prime_decl->overloads.list()) {
        if (overload == decl) continue;
        if (!overload->resolved_type) continue;
        if (overload->resolved_type->match(&type_info)) {
            sema.compiler->report_error(decl->name.locus, "Another procedure has similar prototype with this declaration.", UNDEFINED_SYMBOL);
            sema.compiler->report_info(overload->name.locus, "... Defined here");
            return Worker::Status::Failed;
        }
    }

    auto *actual_type_info = sema.store->type_resolve.get_or_insert_resolved_type(&type_info);
    decl->resolved_type = actual_type_info;

    return Worker::Status::Done;
}

Worker::Status check_procedure_worker(Semantic_Analyzer *sema, Ast_Node *node)
{
    assert(node);
    assert(node->kind == AST_Declaration);
    auto decl = static_cast<Ast_Declaration *>(node);
    assert(decl->expression);

    decl->state = Ast_Decl_State::Resolved;
    decl->kind = Ast_Decl_Kind::Procedure;

    auto lambda = static_cast<Ast_Lambda *>(decl->expression);
    if (lambda->body) {
        auto status = sema->check_statement(lambda->body);
        if (!status) {
            if (status.kind == Worker::Status::Pending) {
                for (auto decl : status.waiting_on_declarations.iter()) {
                    sema->add_worker(decl, Worker(sema, decl, node,
                        status.working_scope,
                        check_procedure_worker));
                }
                decl->state = Ast_Decl_State::Unresolved;
                status.waiting_on_declarations.clear();
                return status;
            }
            decl->state = Ast_Decl_State::Failed;
            return status;
        }
    }

    sema->compiler->bcc.compile_declaration(decl);
    sema->restart_workers(decl);
    return Worker::Status::Done;
}

Worker::Status Sema::check_procedure(Ast_Node *node)
{
    assert(node and node->kind == AST_Declaration);
    auto decl = static_cast<Ast_Declaration *>(node);
    assert(decl->expression and decl->expression->kind == AST_Lambda);
    auto lambda = static_cast<Ast_Lambda *>(decl->expression);

    enter_scope(&lambda->scope, Ast_Scope_Kind::Procedure);
    defer
    {
        leave_scope();
    };

    //if (!decl->resolved_type) {
        auto status = check_lambda_prototype(*this, decl, &lambda->prototype);
        if (status != Worker::Status::Done) {
            if (status == Worker::Status::Failed) decl->state = Ast_Decl_State::Failed;
            return status;
        }
    //}

    lambda->scope.expected_return_type = static_cast<Ast_Type*>(lambda->prototype.return_type);

    decl->state = Ast_Decl_State::Resolved;
    decl->kind  = Ast_Decl_Kind::Procedure;
    return check_procedure_worker(this, node);
}

usize align_up(usize value, usize alignment)
{
    assert(alignment != 0);
    return ((value + alignment - 1) / alignment) * alignment;
}

Worker::Status Sema::check_struct_definition(Ast_Node *node)
{
    assert(node);
    auto decl = static_cast<Ast_Declaration *>(node);
    if (decl->state == Ast_Decl_State::Resolved) return Worker::Status::Done;
    assert(decl->expression);
    auto struct_def = static_cast<Ast_Struct_Definition *>(decl->expression);
    enter_scope(&struct_def->scope, Ast_Scope_Kind::Struct);
    struct_def->scope.this_type = decl;
    decl->state = Ast_Decl_State::Resolved;
    decl->kind = Ast_Decl_Kind::Type;
    decl->flags |= DECL_IS_UNSIZED;
    defer {
        decl->flags &= ~DECL_IS_UNSIZED;
        leave_scope();
    };

    for (const auto field_decl : struct_def->fields.iter()) {
        auto status = check_declaration(field_decl);
        if (!status) {
            if (status == Worker::Status::Pending) {
                decl->state = Ast_Decl_State::Unresolved;
            } else {
                decl->state = Ast_Decl_State::Failed;
            }
            return status; // !QuickBail
        }
    }

    auto type_info = Struct_Type_Info{.name=decl->name.value, .fields={allocator}};
    type_info.kind = Type_Info_Kind::Struct;
    usize current_offset = 0;
    for (const auto field_decl : struct_def->fields.iter()) {
        auto field_type_info = field_decl->resolved_type;
        assert(field_type_info->runtime_size != -1);
        auto field_name = field_decl->name.value;
        auto field_offset = current_offset;
        current_offset = align_up(field_offset, field_type_info->alignment);
        current_offset += field_type_info->runtime_size;
        type_info.fields.append({
            .name = field_name,
            .type_info = field_type_info,
            .offset_in_bytes = field_offset,
            .decl = field_decl,
        });
    }
    type_info.runtime_size = align_up(current_offset, 8);
    type_info.alignment = 8;
    type_info.decl = decl;
    node->resolved_type = store->type_resolve.get_or_insert_resolved_type(&type_info);
    compiler->bcc.add_type_declaration(decl);
    restart_workers(decl);
    return Worker::Status::Done;
}

Worker::Status Sema::check_struct_literal(Ast_Node *node)
{
    assert(node and node->kind == AST_Struct_Literal);
    auto struct_lit = static_cast<Ast_Struct_Literal*>(node);
    Type_Info *struct_type = nullptr;
    if (struct_lit->struct_type) {
        auto type = struct_lit->struct_type;
        auto status = resolve_type(type);
        if (!status) return status;
        struct_type = type->resolved_type;
    } else if (type_context)
        struct_type = type_context;
    else {
        compiler->report_error(node->locus,
            "Cannot infer type of struct literal", TYPE_MISMATCH);
        return Worker::Status::Failed;
    }
    assert(struct_type);

    if (struct_type->kind != Type_Info_Kind::Struct) {
        compiler->report_error(node->locus, "Type is not a struct", TYPE_MISMATCH);
        return Worker::Status::Failed;
    }

    auto struct_type_info = static_cast<Struct_Type_Info*>(struct_type);
    for (auto &field : struct_lit->fields.iter()) {
        auto [name, expression, _] = field;
        if (auto field_info = struct_type_info->fields.find_first([name](auto field) {
            return field.name == name.value;
        })) {
            field.field_info = field_info;
            auto save = swap_type_context(field_info->type_info);
            auto status = check_expression(expression);
            swap_type_context(save);
            if (!status) return status;
            auto received_type = expression->resolved_type;
            auto wanted_type = field_info->type_info;
            if (!types_are_strictly_compatible(store, wanted_type, received_type)) {
                compiler->report_error(expression->locus,
                    "TODO(Type Mismatch)");
                return Worker::Status::Failed;
            }
        } else {
            compiler->report_error(name.locus,
                String::build(allocator, "Cannot find struct field `%.*s`", SV(name.value)).data());
            return Worker::Status::Failed;
        }
    }
    // TODO: check for repeating field initializers.
    node->resolved_type = struct_type;
    return Worker::Status::Done;
}

Worker::Status Sema::check_block(Ast_Node *node)
{
    assert(node);
    auto block = static_cast<Ast_Block *>(node);

    bool should_leave_scope = false;
    if (block->restart_point == -1) {
        enter_scope(block, Ast_Scope_Kind::Block);
        should_leave_scope = true;
    }

    defer
    {
        if (should_leave_scope) leave_scope();
    };

    usize start = 0;
    if (block->restart_point != -1) start = block->restart_point;

    for (usize n = start; n < block->body.count(); n++) {
        auto node = block->body[n];
        auto status = check_statement(node);
        block->restart_point = n;
        if (!status) {
            if (status == Worker::Status::Failed) {
                block->restart_point = n + 1;
            }
            return status;
        }
    }

    return Worker::Status::Done;
}

bool can_refer_to_declaration(Ast_Node *node)
{
    switch (node->kind) {
    case AST_Identifier:
        return true;
    default: return false;
    }
}

Worker::Status Sema::check_single_overload_decl_call(Ast_Function_Call *fcall)
{
    auto callee = fcall->callee;
    auto args = fcall->args;
    auto decl = callee->src_decl;
    assert(decl->kind == Ast_Decl_Kind::Procedure and decl->overloads.count() == 1);

    auto proc_type = static_cast<Procedure_Type_Info*>(decl->resolved_type);

    usize argument_count = args.count();
    if (argument_count < proc_type->arity.min) {
        compiler->report_error(fcall->locus,
            String::build(allocator,
                "Insufficient arguments to procedure call. (expected at least %zu args; got %zu)",
                proc_type->arity.min,
                argument_count).data(), TYPE_MISMATCH);
        return Worker::Status::Failed;
    } else if (argument_count > proc_type->arity.max and !proc_type->is_variadic) {
        compiler->report_error(fcall->locus,
            String::build(allocator,
                "Too many arguments to procedure call. (expected at most %zu args; got %zu)",
                proc_type->arity.max,
                argument_count).data(), TYPE_MISMATCH);
        return Worker::Status::Failed;
    }

    fcall->resolved_type = proc_type->return_type;
    callee->resolved_type = proc_type;
    Procedure_Arity arity = proc_type->arity;

    for (usize n = 0; n < argument_count; n++) { // !TODO: this does not account for reentrance
        auto arg = args[n];
        auto arg_expr = arg.value;
        if (n < arity.max) {
            auto wanted_type = proc_type->parameter_types[n];
            auto save = swap_type_context(wanted_type);
            auto status = check_expression(arg_expr);
            swap_type_context(save);
            if (!status) return status;
            auto received_type = arg_expr->resolved_type;
            assert(wanted_type);
            assert(received_type);
            if (!types_are_strictly_compatible(store, wanted_type, received_type)) {
                report_type_mismatch(this, {}, arg_expr->locus, wanted_type, received_type);
                return Worker::Status::Failed;
            }

            if (received_type == store->comptime_string_type) todo();
        } else {
            auto status = check_expression(arg_expr);
            if (!status) return status;
            auto received_type = arg_expr->resolved_type;
            if (received_type == store->comptime_string_type) {
                compiler->report_error(fcall->locus,
                    String::build(allocator,
                        "Failed to determine the type of the literal (*const uint8 or string)").data(), TYPE_MISMATCH);
                return Worker::Status::Failed;
            }
        }
    }

    return Worker::Status::Done;
}

Worker::Status Sema::check_function_call(Ast_Node *node)
{
    assert(node and node->kind == AST_Function_Call);
    auto fcall = static_cast<Ast_Function_Call*>(node);
    auto callee = fcall->callee;
    auto args = fcall->args;

    //auto save = sema->proc_overload_context;
    //sema->proc_overload_context = arg_types;
    auto status = check_expression(callee);
    //sema->proc_overload_context = save;
    if (!status) {
        return status;
    }

    if (auto decl = callee->src_decl) {
        if (decl->kind == Ast_Decl_Kind::Procedure and decl->prime_decl->overloads.count() == 1) {
            return check_single_overload_decl_call(fcall);
        }

        for (auto arg : args.iter()) {
            switch (arg.kind) {
            case CALL_ARG_POSITIONAL: {
                auto value = arg.value;
                auto status = check_expression(value);
                if (!status) return status;
            } break;
            default: todo();
            }
        }

        Arr<Ast_Node*> arg_types{allocator};
        defer { arg_types.destroy(); };
        for (auto arg : args.iter()) {
            switch (arg.kind) {
            case CALL_ARG_POSITIONAL: {
                auto value = arg.value;
                arg_types.append(value);
            } break;
            default: todo();
            }
        }

        assert(decl->kind == Ast_Decl_Kind::Procedure); // !Check
        for (auto overload : decl->prime_decl->overloads.list()) {
            auto proc_type = static_cast<Procedure_Type_Info*>(overload->resolved_type);
            if (proc_type->can_accomodate_call_from(store, arg_types)) {
                node->resolved_type = proc_type->return_type;
                callee->src_decl = overload;
                callee->resolved_type = proc_type;
                usize n = 0;
                for (auto arg : arg_types.iter()) {
                    if (n >= proc_type->arity.max) {
                        if (proc_type->is_variadic and arg->resolved_type == store->comptime_string_type) {
                            compiler->report_error(
                                arg->locus, "Cannot infer which string type to pick here. please cast it to a specific string type", TYPE_MISMATCH);
                            return Worker::Status::Failed;
                        }
                        n += 1;
                        continue;
                    }

                    if (arg->resolved_type == store->comptime_string_type) {
                        if (proc_type->parameter_types[n] == store->const_uint8_pointer_type) {
                            arg->resolved_type = store->const_uint8_pointer_type;
                        } else if (proc_type->parameter_types[n] == store->string_type) {
                            arg->resolved_type = store->string_type;
                        } else unreachablex();
                    }
                    n += 1;
                }
                return Worker::Status::Done;
            }
        }
        compiler->report_error(callee->locus,
            String::build(allocator, "No matching call to `%.*s`", SV(decl->name.value)).data(), UNDEFINED_SYMBOL);
        return Worker::Status::Failed;
    } else todo();
    todo();
}

/*
Worker::Status Sema::check_function_call(Ast_Node *node)
{
    assert(node and node->kind == AST_Function_Call);
    auto fcall = static_cast<Ast_Function_Call*>(node);
    //auto callee = fcall->callee;
    auto &args = fcall->args;

    for (auto arg : args.iter()) {
        switch (arg.kind) {
        case CALL_ARG_POSITIONAL: {
            auto value = arg.value;
            auto status = check_expression(value);
            if (!status) return status;
        } break;
        default: todo();
        }
    }

    return check_function_call_worker(this, node);
}
*/

bool is_compatible_with_equal_operator(Type_Info *type)
{
    return type->kind == Type_Info_Kind::Integer or
           type->kind == Type_Info_Kind::Pointer or
           type->kind == Type_Info_Kind::Boolean;
}

Worker::Status Sema::check_binary_expression(Ast_Node *node)
{
    auto binop = static_cast<Ast_Binary*>(node);
    if (binop->op == Ast_Operator::Member_Access) return check_member_access(node);

    auto status = check_expression(binop->left);
    if (!status) return status;

    auto save = swap_type_context(binop->left->resolved_type);
    status = check_expression(binop->right);
    if (!status) return status;
    swap_type_context(save);

    auto left_type = binop->left->resolved_type;
    auto right_type = binop->right->resolved_type;

    switch (binop->op) {
    case Ast_Operator::Add:
    case Ast_Operator::Sub:
    case Ast_Operator::Star:
    case Ast_Operator::Div: {
/*
        bool is_add_or_sub = binop->op == Ast_Operator::Add or binop->op == Ast_Operator::Sub;
        if (is_add_or_sub and
            ((left_type->is_typed_pointer() and right_type->is_integer_like()) or
             (right_type->is_typed_pointer() and left_type->is_integer_like())))
        {
            if (right_type->is_typed_pointer()) {
                auto x = binop->left;
                binop->left = binop->right;
                binop->right = x;
                node->resolved_type = right_type;
            } else {
                node->resolved_type = left_type;
            }
            node->flags |= NODE_IS_POINTER_ARI;
            return Worker::Status::Done;
        }
*/
        if (!types_are_strictly_compatible(store, left_type, right_type)) {
            compiler->report_error(node->locus, "Invalid operands to binary operation (TODO: Show types of operands)");
            return Worker::Status::Failed;
        }
        node->resolved_type = left_type;
        return Worker::Status::Done;
    } break;

    case Ast_Operator::Less:
    case Ast_Operator::Greater: {
        if (!types_are_strictly_compatible(store, left_type, right_type)) {
            compiler->report_error(node->locus, "Invalid operands to binary operation (TODO: Show types of operands)");
            return Worker::Status::Failed;
        }
        node->resolved_type = store->bool_type;
        return Worker::Status::Done;
    } break;

    case Ast_Operator::Equals: {
        assert(is_compatible_with_equal_operator(left_type) and is_compatible_with_equal_operator(right_type));
        assert(left_type == right_type);
        node->resolved_type = store->bool_type;
        return Worker::Status::Done;
    } break;
    case Ast_Operator::Assign: {
        // TODO: check that the left hand side is assignable to.
        if (!types_are_strictly_compatible(store, left_type, right_type)) {
            compiler->report_error(binop->right->locus, "Invalid right operand");
            return Worker::Status::Failed;
        }
        binop->left->flags |= NODE_IS_LVALUE;
        node->resolved_type = left_type;
        return Worker::Status::Done;
    } break;
    default: todo();
    }
    todo();
}

Worker::Status Sema::check_member_access(Ast_Node *node)
{
    assert(node and node->kind == AST_Binary);
    auto binary = static_cast<Ast_Binary*>(node);
    assert(binary->op == Ast_Operator::Member_Access);

    auto receiver = binary->left;
    auto member = binary->right;
    member->sema = this;
    auto status = check_expression(receiver);
    if (!status) return status;

    auto receiver_type = receiver->resolved_type;
    usize pointer_indirection_count = 0;

    const auto check_on_type = [&](this auto &check_on_type, Type_Info *type) -> bool {
        switch (type->kind) {
        case Type_Info_Kind::Pointer: {
            auto pointer_type = static_cast<Pointer_Type_Info*>(receiver_type);
            if (pointer_indirection_count >= 1) {
                compiler->report_error(node->locus,
                    "Cannot perform `.` member access on pointer-to-pointer value", TYPE_MISMATCH);
                return false;
            }
            pointer_indirection_count += 1;
            return check_on_type(pointer_type->inner);
        } break;
        case Type_Info_Kind::Struct: {
            assert(member->kind == AST_Identifier);
            auto member_ident = static_cast<Ast_Identifier*>(member);
            auto member_name = member_ident->value;
            auto struct_type = static_cast<Struct_Type_Info*>(type);
            auto found = false;
            for (auto &field_info : struct_type->fields.iter()) {
                if (field_info.name == member_name) {
                    if (receiver->src_decl and receiver->src_decl->kind != Ast_Decl_Kind::Variable) {
                        if (!(field_info.decl->flags & DECL_IS_CONSTANT)) {
                            compiler->report_error(member_ident->locus,
                                String::build(allocator,
                                    "Cannot access non-constant declaration `%.*s` through `%.*s`",
                                    SV(member_name),
                                    SV(struct_type->name)).data());
                            return false;
                        } else {
                            compiler->report_error(node->locus,
                                String::build(allocator,
                                    "Accessing declarations in Types is not yet supported").data());
                            compiler->report_info(field_info.decl->locus, "... Declared here");
                            return false;
                        }
                    }
                    node->resolved_type = field_info.type_info;
                    node->src_decl = field_info.decl;
                    binary->field_info = &field_info;
                    found = true;
                    break;
                }
            }
            if (!found) {
                compiler->report_error(member_ident->locus,
                    String::build(allocator, "Could not find struct field `%.*s`", SV(member_name)).data(),
                    UNDEFINED_SYMBOL);
                return false;
            }
            return true;
        } break;
        default: todo();
        }
    };
    if (!check_on_type(receiver_type)) return Worker::Status::Failed;
    return Worker::Status::Done;
}

bool check_that_condition_is_of_boolean_type(Sema *sema, Ast_Node *condition) {
    auto bool_type = sema->store->bool_type;
    if (!types_are_strictly_compatible(sema->store, bool_type, condition->resolved_type)) {
        sema->compiler->report_error(condition->locus, "The type of the condition is expected to be of a boolean", TYPE_MISMATCH);
        return false;
    }
    return true;
}

Worker::Status Sema::check_while_loop(Ast_Node *node)
{
    assert(node and node->kind == AST_While);
    auto while_loop = static_cast<Ast_While_Loop*>(node);

    auto status = check_expression(while_loop->condition);
    if (!status) return status;

    if (!check_that_condition_is_of_boolean_type(this, while_loop->condition)) {
        return Worker::Status::Failed;
    }

    enter_scope(&while_loop->scope, Ast_Scope_Kind::Loop);
    defer
    {
        leave_scope();
    };

    status = check_statement(while_loop->statement);
    if (!status) return status;
    return Worker::Status::Done;
}

Worker::Status Sema::check_for_loop(Ast_Node *node)
{
    assert(node and node->kind == AST_For);
    auto for_loop = static_cast<Ast_For_Loop*>(node);
    Type_Info *save = nullptr;

    enter_scope(&for_loop->scope, Ast_Scope_Kind::Loop);
    defer
    {
        leave_scope();
    };

    if (for_loop->decl) {
        auto status = check_declaration(for_loop->decl);
        if (!status) return status;
        if (for_loop->decl->expression) {
            compiler->report_error(for_loop->decl->expression->locus,
                "For loop payload has an expression (it doesn't make sense)");
            return Worker::Status::Failed;
        }

        if (!for_loop->decl->type) {
            for_loop->decl->resolved_type = store->int32_type;
        }

        assert(for_loop->decl->resolved_type);
        save = swap_type_context(for_loop->decl->resolved_type);
    }

    defer
    {
        if (save) swap_type_context(save);
    };

    auto status = check_expression(for_loop->begin);
    if (!status) return status;

    status = check_expression(for_loop->end);
    if (!status) return status;

    status = check_statement(for_loop->statement);
    if (!status) return status;

    return Worker::Status::Done;
}

Worker::Status Sema::check_if(Ast_Node *node)
{
    assert(node and node->kind == AST_If);
    auto if_stmt = static_cast<Ast_If*>(node);

    // TODO(long-term): is the condition is compile-time and is constant. prune branches.
    auto status = check_expression(if_stmt->then.condition);
    if (!status) return status;
    if (!check_that_condition_is_of_boolean_type(this, if_stmt->then.condition)) {
        return Worker::Status::Failed;
    }

    status = check_statement(if_stmt->then.statement);
    if (!status) return status;

    // TODO: The way this is arranged, it bails after the first error in the if branches.
    // Fix it so it checks everything before bailing on error[s].
    for (auto branch : if_stmt->branches.iter()) {
        auto status = check_expression(branch.condition);
        if (!status) return status;
        if (!check_that_condition_is_of_boolean_type(this, branch.condition)) return Worker::Status::Failed;
        status = check_statement(branch.statement);
        if (!status) return status;
    }

    if (if_stmt->else_) {
        status = check_statement(if_stmt->else_);
        if (!status) return status;
    }

    return Worker::Status::Done;
}

Worker::Status Sema::check_break(Ast_Node *node)
{
    assert(node and node->kind == AST_Break);
    auto break_ = static_cast<Ast_Break*>(node);

    auto loop_scope = find_first_scope(current_scope, Ast_Scope_Kind::Loop);
    if (!loop_scope) {
        compiler->report_error(node->locus,
            "Break statement cannot appear outside of a loop");
        return Worker::Status::Failed;
    }
    break_->target = loop_scope;
    return Worker::Status::Done;
}

Worker::Status Sema::check_continue(Ast_Node *node)
{
    assert(node and node->kind == AST_Continue);
    auto continue_ = static_cast<Ast_Continue*>(node);

    auto loop_scope = find_first_scope(current_scope, Ast_Scope_Kind::Loop);
    if (!loop_scope) {
        compiler->report_error(node->locus,
            "Continue statement cannot appear outside of a loop");
        return Worker::Status::Failed;
    }
    continue_->target = loop_scope;
    return Worker::Status::Done;
}

Worker::Status Sema::check_return(Ast_Node *node)
{
    assert(node and node->kind == AST_Return);
    auto ret = static_cast<Ast_Return*>(node);

    auto proc_scope = find_first_scope(current_scope, Ast_Scope_Kind::Procedure);
    if (!proc_scope) {
        compiler->report_error(node->locus,
            "Return statement cannot appear outside of a procedure");
        return Worker::Status::Failed;
    }
    Type_Info *wanted_type = nullptr;
    if (proc_scope->expected_return_type) wanted_type = proc_scope->expected_return_type->resolved_type;
    else wanted_type = store->void_type;

    assert(wanted_type);
    node->resolved_type = wanted_type;
    if (ret->value) {
        auto save = swap_type_context(wanted_type);
        auto status = check_expression(ret->value);
        swap_type_context(save);
        if (!status) return status;
        auto received_type = ret->value->resolved_type;
        if (!types_are_strictly_compatible(store, wanted_type, received_type)) {
            report_type_mismatch(this, {}, ret->value->locus,
                                 wanted_type, received_type);
            return Worker::Status::Failed;
        }
        return Worker::Status::Done;
    } else {
        if (wanted_type != store->void_type) {
            compiler->report_error(node->locus,
                "Cannot return a value out of a procedure that returns void");
            return Worker::Status::Failed;
        }
        return Worker::Status::Done;
    }
}

void resolve_primitive_type(Sema &sema, Ast_Primitive_Type *type)
{
    switch (type->kind) {
    case Ast_Primitive_Type::Int8:
        type->resolved_type = sema.store->int8_type;
        break;
    case Ast_Primitive_Type::Int32:
        type->resolved_type = sema.store->int32_type;
        break;
    case Ast_Primitive_Type::Int64:
        type->resolved_type = sema.store->int64_type;
        break;
    case Ast_Primitive_Type::String:
        type->resolved_type = sema.store->string_type;
        break;
    case Ast_Primitive_Type::Uint8:
        type->resolved_type = sema.store->uint8_type;
        break;
    case Ast_Primitive_Type::Bool:
        type->resolved_type = sema.store->bool_type;
        break;
    case Ast_Primitive_Type::Float32:
        type->resolved_type = sema.store->float32_type;
        break;
    case Ast_Primitive_Type::Void:
        type->resolved_type = sema.store->void_type;
        break;
    case Ast_Primitive_Type::Isize:
    case Ast_Primitive_Type::Usize: {
        bool is_signed = type->kind == Ast_Primitive_Type::Isize;
        Type_Info *res = nullptr;
        switch (sema.compiler->target.size_type_size) {
        case 64: res = (is_signed) ? sema.store->int64_type : sema.store->uint64_type; break;
        default: unreachablex();
        }
        assert(res);
        type->resolved_type = res;
    } break;
    default:
        todo();
    }
}

Worker::Status Sema::resolve_type(Ast_Node *type_node)
{
    switch (type_node->kind) {
    case AST_Identifier: {
        auto status = check_expression(type_node);
        if (!status) return status;
        auto resolved_type = type_node->resolved_type;
        assert(resolved_type);
        if (resolved_type->kind != Type_Info_Kind::Struct) {
            compiler->report_error(type_node->locus, "Expected a type", TYPE_MISMATCH);
            return Worker::Status::Failed;
        }
        return Worker::Status::Done;
    } break;

    case AST_Type: break;
    default:
        unreachablex();
    }

    auto type = static_cast<Ast_Type *>(type_node);
    switch (type->tag) {
    case Ast_Type::Primitive: {
        auto primitive = static_cast<Ast_Primitive_Type *>(type);
        resolve_primitive_type(*this, primitive);
        return Worker::Status::Done;
    } break;

    case Ast_Type::Pointer: {
        auto pointer = static_cast<Ast_Pointer_Type*>(type);
        auto status = resolve_type(pointer->inner);
        if (!status) return status;

        if (pointer->inner->resolved_type == store->uint8_type and pointer->is_constant) {
            type_node->resolved_type = store->const_uint8_pointer_type;
            return Worker::Status::Done;
        }

        auto type_info = Pointer_Type_Info{};
        type_info.kind = Type_Info_Kind::Pointer;
        type_info.is_constant = pointer->is_constant;
        type_info.inner = pointer->inner->resolved_type;
        type_node->resolved_type = store->type_resolve.get_or_insert_resolved_type(&type_info);
        return Worker::Status::Done;
    } break;

    default:
        unreachablex();
    }

    todo();
}

Type_Match_Result type_match(Semantic_Store *store, Type_Info *target, Type_Info *source)
{
    auto target_info = target;
    auto source_info = source;

    if (target == source)
        return Type_Match_Result::Identity;

    if (target_info->kind == Type_Info_Kind::Integer and
        source_info->kind == Type_Info_Kind::Float) {
        return Type_Match_Result::Identity;
    }

    if (target_info->kind == Type_Info_Kind::Integer and
        source_info->kind == Type_Info_Kind::Integer) {
        auto target_int = static_cast<Integer_Type_Info *>(target_info);
        auto source_int = static_cast<Integer_Type_Info *>(source_info);
        if (target_int->bits < source_int->bits) {
            return Type_Match_Result::Number_Truncating;
        }

        if (target_int->bits == source_int->bits) {
            if (target_int->is_signed and !source_int->is_signed)
                return Type_Match_Result::Unsigned_To_Signed;
            if (!target_int->is_signed and source_int->is_signed)
                return Type_Match_Result::Signed_To_Unsigned;
        }

        return Type_Match_Result::Ok;
    }

    if (source_info == store->comptime_string_type and (target_info == store->string_type or target_info == store->const_uint8_pointer_type)) {
        return Type_Match_Result::Canon_Inferred;
    }

    return Type_Match_Result::Invalid;
}

bool types_are_strictly_compatible(Semantic_Store *store, Type_Info *target, Type_Info *source) {
    auto result = type_match(store, target, source);
    if (result != Type_Match_Result::Identity and result != Type_Match_Result::Canon_Inferred) return false;
    return true;
}

bool types_are_loosely_compatible(Semantic_Store *store, Type_Info *target, Type_Info *source) {
    auto result = type_match(store, target, source);
    if (result != Type_Match_Result::Invalid) return true;
    return false;
}

void report_type_mismatch(Sema *sema, Type_Match_Result result,
                          Locus offending_locus, Type_Info *wanted,
                          Type_Info *got)
{
    unused(result);
    unused(wanted);
    unused(got);
    sema->compiler->report_error(
        offending_locus,
        "Type mismatch (TODO: give a more explanatory reason.)");
}

Ast_Block *Sema::find_first_scope(Ast_Block *start, Ast_Scope_Kind target)
{
    auto current = start;
    while (current) {
        if (current->kind == target) return current;
        current = current->parent;
    }
    return nullptr;
}

void Sema::restart_workers(Ast_Declaration *decl)
{
    if (!workers.contains(decl)) return;
    auto &workers = this->workers[decl];
    if (decl->state == Ast_Decl_State::Resolved) {
        auto workers_to_remove = Arr<usize>{allocator};
        auto workers_to_add = Arr<std::pair<Ast_Declaration*, Worker>>{allocator};
        for (usize n = 0; n < workers.count(); n++) {
            auto worker = workers[n];
            auto status = worker.restart();
            if (status or status == Worker::Status::Failed) {
                workers_to_remove.append(n);
            } else {
                for (auto decl : status.waiting_on_declarations.iter()) {
                    workers_to_add.append({decl, Worker(
                        this, decl, worker.node,
                        status.working_scope,
                        worker.function)});
                }
            }
        }

        for (usize n : workers_to_remove.iter()) {
            workers.remove(n);
        }

        for (auto [decl, worker] : workers_to_add.iter()) {
            add_worker(decl, worker);
        }

        if (workers.empty()) {
            this->workers.erase(decl);
        }
    } else if (decl->state == Ast_Decl_State::Failed) {
        this->workers.erase(decl);
    } else todo();
}

Worker::Status check_statement_worker(Semantic_Analyzer *sema, Ast_Node *node)
{
    return sema->check_statement(node);
}

void Sema::gather_procedure_overload_info(Ast_Program *program)
{
    for (auto node : program->nodes.body.iter()) {
        if (node->kind == AST_Declaration) {
            auto decl = static_cast<Ast_Declaration*>(node);
            if (decl->kind == Ast_Decl_Kind::Procedure) {
                auto lambda = static_cast<Ast_Lambda*>(decl->expression);
                decl->flags |= DECL_PROC_BODY_IS_UNRESOLVED;
                auto block = Ast_Block{allocator};
                block.parent = current_scope;
                current_scope = &block;;
                auto status = check_lambda_prototype(*this, decl, &lambda->prototype);
                current_scope = block.parent;
                usize count = 0;
                while (!status) {
                    if (count >= 130) todo();
                    if (status == Worker::Status::Pending) {
                        for (auto _decl : status.waiting_on_declarations.iter()) {
                            status = check_declaration(_decl);
                            if (!status) continue;
                            status = check_lambda_prototype(*this, decl, &lambda->prototype);
                        }
                    } else todo();
                }
                decl->state = Ast_Decl_State::Resolved;
            }
        }
    }
}
