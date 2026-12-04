#include "compiler.hpp"
#include "bytecode.hpp"
#include "sema.hpp"

constexpr usize STACK_SIZE = 1024*2;

using I = Bytecode_Instruction;

Bytecode_Memory::Bytecode_Memory(uint8 *data_section, usize data_section_size, usize data_section_capacity,
                                 uint8 *stack,        usize stack_size)
    : data_section(data_section), data_section_size(data_section_size), data_section_capacity(data_section_capacity),
      stack(stack), stack_size(stack_size)
{
}

void Bytecode_Memory::sync(uint8 *data_section, usize data_section_size, usize data_section_capacity,
                           uint8 *stack,        usize stack_size)
{
    this->data_section = data_section;
    this->data_section_size = data_section_size;
    this->data_section_capacity = data_section_capacity;
    this->stack = stack;
    this->stack_size = stack_size;
}

Bytecode_Machine::Bytecode_Machine(Compiler_Context *compiler)
    : allocator(compiler->allocator), compiler(compiler), store(&compiler->store),
      memory(nullptr, 0, 0, nullptr, 0), procedures(allocator),
      globals(allocator), type_declarations(allocator), data_section()
{
    data_section = Arr<uint8>::init_cap(allocator, STACK_SIZE);
    this->stack = MINI_ALLOC_MANY(allocator, uint8, STACK_SIZE);
    this->memory.sync(data_section.data(), data_section.count(), data_section.capacity(), this->stack, STACK_SIZE);
}

bool Bytecode_Machine::contains_proc(Ast_Declaration *decl)
{
    for (auto &idecl : procedures.iter()) {
        if (idecl.decl == decl) {
            return true;
        }
    }
    return false;
}

Bytecode_Procedure *Bytecode_Machine::alloc_proc(Bytecode_Procedure proc)
{
    procedures.append(proc);
    return &procedures.last();
}

Bytecode_Compiler::Bytecode_Compiler(Compiler_Context *compiler, Bytecode_Machine *machine)
    : allocator(compiler->allocator), compiler(compiler), machine(machine), store(&compiler->store),
      string_scratch_pad(compiler->allocator)
{
}

void Bytecode_Compiler::compile_node(Ast_Node *node)
{
    switch (node->kind) {
    case AST_Block:       return compile_block(static_cast<Ast_Block*>(node));
    case AST_Declaration: return compile_declaration(static_cast<Ast_Declaration*>(node));
    case AST_If:          return compile_if(static_cast<Ast_If*>(node));
    case AST_For:         return compile_for_loop(static_cast<Ast_For_Loop*>(node));
    case AST_While:       return compile_while_loop(static_cast<Ast_While_Loop*>(node));

    case AST_Break: {
        auto break_ = static_cast<Ast_Break*>(node);
        assert(current_proc);
        assert(break_->target);
        current_proc->add_instruction(I::jmp(break_->target->break_out));
    } break;

    case AST_Continue: {
        auto continue_ = static_cast<Ast_Continue*>(node);
        assert(current_proc);
        assert(continue_->target);
        current_proc->add_instruction(I::jmp(continue_->target->break_in));
    } break;

    case AST_Return: {
        auto ret = static_cast<Ast_Return*>(node);

        Bytecode_Instruction inst = {
            .opcode = BC_RETURN,
            .type_info = node->resolved_type,
        };

        if (ret->value) {
            auto value = compile_expression(ret->value);
            inst.arg0 = value;
        }
        current_proc->add_instruction(inst);
    } break;

    default: {
        compile_expression(node);
        return;
    }
    }
}

void Bytecode_Compiler::compile_declaration(Ast_Declaration *decl)
{
    bool is_constant = decl->flags & DECL_IS_CONSTANT;

    if (is_constant and decl->expression) {
        if (decl->expression->kind == AST_Lambda) return compile_procedure(decl);
        else if (decl->expression->kind == AST_Struct_Definition) todo();
    }

    assert(decl->src_scope != decl->sema->global_scope);
    decl->bcinfo.stack_alloc = current_proc->stack_alloc(decl->resolved_type);
    current_proc->add_instruction(I::alloc_stack(decl->bcinfo.stack_alloc));
    if (decl->expression) {
        auto result = compile_expression(decl->expression);
        current_proc->add_instruction({
            .opcode = BC_STORE_STACK,
            .type_info = decl->resolved_type,
            .arg0 = decl->bcinfo.stack_alloc.offset,
            .arg1 = decl->bcinfo.stack_alloc.index,
            .arg2 = result,
        });
        current_proc->free_register(result);
    }
}

void Bytecode_Compiler::compile_procedure(Ast_Declaration *decl)
{
    assert(decl);
    assert(decl->expression);
    assert(decl->expression->kind == AST_Lambda);
    assert(decl->flags & DECL_IS_CONSTANT);

    if (machine->contains_proc(decl)) return;

    if (decl->src_scope == decl->sema->global_scope) {
        decl->bcinfo.is_global = true;
        decl->bcinfo.global_index = machine->add_global({
            .name = decl->name.value,
            .is_procedure = true,
        });
    }

    auto lambda = static_cast<Ast_Lambda*>(decl->expression);
    auto save = current_proc;
    defer { current_proc = save; };
    current_proc = machine->alloc_proc(Bytecode_Procedure(allocator, decl, lambda->prototype));

    if (lambda->prototype.flags & LAMBDA_IS_EXTERNAL || decl->name.value == "main") { // TODO: !EntryPoint
        current_proc->options |= BCPROC_IS_EXTERNAL;
    }

    if (lambda->body) {
        compile_node(lambda->body);
    } else {
        // TODO:
        current_proc->options |= BCPROC_IS_NOT_DEFINED;
    }
}

void Bytecode_Compiler::compile_block(Ast_Block *block)
{
    current_proc->add_instruction({.opcode = BC_BSTART});   // TODO: There has to be a better way to do this.
    for (auto stmt : block->body.iter()) {
        compile_node(stmt);
    }
    current_proc->add_instruction({.opcode = BC_BEND});
}

void Bytecode_Compiler::compile_if(Ast_If *if_)
{
    auto else_label = current_proc->label_alloc();
    auto merge_label = current_proc->label_alloc();

    auto condition = compile_expression(if_->then.condition);
    current_proc->instructions.append(I::jmp_if_not(condition, else_label, if_->then.condition->resolved_type));

    current_proc->add_instruction(I::block_start());
    compile_node(if_->then.statement);
    current_proc->add_instruction(I::block_end());

    assert(if_->branches.empty());
    current_proc->instructions.append(I::jmp(merge_label));
    current_proc->instructions.append(I::put_label(else_label));
    if (if_->else_) {
        compile_node(if_->else_);
    }
    current_proc->add_instruction(I::put_label(merge_label));

    current_proc->free_register(condition);
}

Bytecode_RegId Bytecode_Compiler::compile_expression(Ast_Node *node)
{
    auto dst = current_proc->get_register();
    switch (node->kind) {

    case AST_Number: {
        auto number = static_cast<Ast_Number*>(node);
        if (number->is_floating_point) {
            current_proc->add_instruction({
                .opcode = BC_STORE_REG,
                .type_info = node->resolved_type,
                .dst = dst,
                .immf = number->floating_value,
                .options = BC_IMM_FLOAT_ARG,
            });
        } else {
            current_proc->add_instruction({
                .opcode = BC_STORE_REG,
                .type_info = node->resolved_type,
                .dst = dst,
                .immi = number->int_value,
            });
        }
    } break;

    case AST_Identifier: {
        auto ident = static_cast<Ast_Identifier*>(node);
        auto decl  = ident->src_decl;
        assert(decl);
        auto bcinfo = decl->bcinfo;

        if (bcinfo.is_global) {
            current_proc->add_instruction({
                .opcode = BC_LOAD_GLOB,
                .type_info = decl->resolved_type,
                .dst = dst,
                .arg0 = bcinfo.global_index,
            });
            break;
        }

        Bytecode_Instruction inst = {
            .opcode = BC_LOAD_STACK,
            .type_info = decl->resolved_type,
            .dst = dst,
            .arg0 = bcinfo.stack_alloc.offset,
            .arg1 = bcinfo.stack_alloc.index,
        };

        if (node->flags & NODE_IS_LVALUE) {
            inst.opcode = BC_LOAD_STACK_PTR;
        }

        current_proc->add_instruction(inst);
    } break;

    case AST_Boolean: {
        auto boolean = static_cast<Ast_Boolean*>(node);
        current_proc->add_instruction({
            .opcode = BC_STORE_REG,
            .type_info = node->resolved_type,
            .dst = dst,
            .immi = (int64)boolean->value,
        });
    } break;

    case AST_Function_Call: {
        auto fcall  = static_cast<Ast_Function_Call*>(node);

        Bytecode_Stack_Alloc temp = {};

        if (fcall->resolved_type != store->void_type) {
            temp = current_proc->stack_alloc(fcall->resolved_type);
            current_proc->add_instruction(I::alloc_stack(temp));
        }

        auto callee = compile_expression(fcall->callee);
        Arr<std::pair<Type_Info*, Bytecode_RegId>> args{allocator};
        for (auto arg : fcall->args.iter()) {
            assert(arg.kind == CALL_ARG_POSITIONAL); // TODO:
            args.append({arg.value->resolved_type, compile_expression(arg.value)});
        }

        current_proc->add_instruction({
            .opcode = BC_PREP_CALL, .type_info = fcall->callee->resolved_type, .dst = dst, .arg0 = callee});
        for (auto [type, reg] : args.iter()) {
            current_proc->add_instruction({.opcode = BC_LOAD_ARG, .type_info = type, .arg0 = reg});
        }
        current_proc->add_instruction({
            .opcode = BC_DO_CALL,
            .type_info = node->resolved_type,
            .arg0 = temp.offset,
            .arg1 = temp.index,
        });
        for (auto [_, reg] : args.iter()) {
            current_proc->free_register(reg);
        }
        current_proc->free_register(callee);
    } break;

    // TODO(string-literals): find_or_insert_byte_sequence() can match a prefix
    // of a longer sequence, so a literal "Bon" may resolve to "Bonus" and skip
    // the null terminator. Look up the null-terminated bytes instead.
    // Avoid per-literal heap allocation: reuse a scratch buffer (e.g. a
    // Array member on the compiler, cleared each time) rather than
    // allocating a new vector for every string.
    case AST_String: {
        auto string = static_cast<Ast_String*>(node);
        auto type = node->resolved_type;
        assert(type != store->comptime_string_type);
        if (type == store->const_uint8_pointer_type) {
            auto str_bytes = reinterpret_cast<uint8*>(string->value.data());
            auto count = string->value.count();
            string_scratch_pad.append_range(str_bytes, count);
            string_scratch_pad.append(0);
            auto [address, _] = machine->find_or_insert_byte_sequence(string_scratch_pad.data(), string_scratch_pad.count());
            current_proc->add_instruction({.opcode = BC_LOAD_DATA, .type_info = type, .dst = dst, .arg0 = address});
            string_scratch_pad.clear();
        } else {
            //todo(); // unhandled case
            auto str_bytes = reinterpret_cast<uint8*>(string->value.data());
            auto count = string->value.count();

            string_scratch_pad.append_range(str_bytes, count);
            string_scratch_pad.append_range(reinterpret_cast<uint8*>(&count), sizeof(count));
            auto [address, _] = machine->find_or_insert_byte_sequence(string_scratch_pad.data(), string_scratch_pad.count());
            current_proc->add_instruction({.opcode = BC_LOAD_DATA, .type_info = type, .dst = dst, .arg0 = address});
            string_scratch_pad.clear();
        }
    } break;

    case AST_Binary: {
        auto binop = static_cast<Ast_Binary*>(node);
        auto type  = node->resolved_type;
        Bytecode_Opcode opcode;
        switch (binop->op) {
        case Ast_Operator::Add:      opcode = BC_ADD; break;
        case Ast_Operator::Star:     opcode = BC_MUL; break;
        case Ast_Operator::Div:      opcode = BC_DIV; break;
        case Ast_Operator::Sub:      opcode = BC_SUB; break;
        case Ast_Operator::Equals:   opcode = BC_TEST; break;
        case Ast_Operator::Assign:   opcode = BC_STORE_PTR; break;
        case Ast_Operator::Less:     opcode = BC_CMP_LESS; break;
        case Ast_Operator::Greater:  opcode = BC_CMP_GREATER; break;
        case Ast_Operator::Member_Access:   return compile_member_access(dst, node);
        default: todo();
        }

        auto left = compile_expression(binop->left);
        auto right = compile_expression(binop->right);
        I inst = {.opcode = opcode, .type_info = type, .dst = dst, .arg0 = left, .arg1 = right};
        if (node->flags & NODE_IS_POINTER_ARI) {
            inst.options |= BC_ARI_IS_ON_POINTER;
        }
        current_proc->add_instruction(inst);
    } break;

    case AST_Unary: {
        auto unop = static_cast<Ast_Unary*>(node);
        auto type = node->resolved_type;
        switch (unop->op) {
        case Ast_Operator::Not: {
            assert(type->kind == Type_Info_Kind::Boolean);
            auto value = compile_expression(unop->expr);
            auto inst = I::test(value, 0, dst, type, BC_ARI_RHS_IMM);
            inst.immi = 0;
            current_proc->add_instruction(inst);
        } break;
        default: unreachablex();
        }
    } break;

    case AST_Struct_Literal: {
        auto struct_lit = static_cast<Ast_Struct_Literal*>(node);
        auto temp = current_proc->stack_alloc(struct_lit->resolved_type);
        current_proc->add_instruction(I::alloc_stack(temp));
        current_proc->add_instruction({
            .opcode = BC_LOAD_STACK,
            .type_info = struct_lit->resolved_type,
            .dst = dst,
            .arg0 = temp.offset,
            .arg1 = temp.index,
        });

        for (auto [name, expr, finfo] : struct_lit->fields.iter()) {
            auto result = compile_expression(expr);
            current_proc->add_instruction({
                .opcode = BC_PTR_OFFSET_STORE,
                .type_info = finfo->type_info,
                .arg0 = dst, // base
                .arg1 = result,
                .immi = (int64)finfo->offset_in_bytes,
            });
            current_proc->free_register(result);
        }
    } break;

    case AST_Address_Of: {
        auto addrof = static_cast<Ast_Address_Of*>(node);
        dst = compile_expression(addrof->value);
    } break;

    case AST_Dereference: {
        auto deref = static_cast<Ast_Dereference*>(node);
        auto value = compile_expression(deref->value);
        Bytecode_Instruction inst = {
            .opcode = BC_PTR_OFFSET,
            .type_info = node->resolved_type,
            .dst = dst,
            .arg0 = value,
            .immi = 0,
        };

        if (node->flags & NODE_IS_LVALUE) {
            inst.opcode = BC_PTR_OFFSET_PTR;
        }
        current_proc->add_instruction(inst);
    } break;

    default: todo();
    }

    return dst;
}

Bytecode_RegId Bytecode_Compiler::compile_member_access(Bytecode_RegId dst, Ast_Node *node)
{
    auto binary = static_cast<Ast_Binary*>(node);
    auto receiver_type = binary->left->resolved_type;
    auto base   = compile_expression(binary->left);

    if (receiver_type->kind == Type_Info_Kind::Pointer) {
        auto pointer_type = static_cast<Pointer_Type_Info*>(receiver_type);
        receiver_type = pointer_type->inner;
    }

    if (receiver_type->kind == Type_Info_Kind::Struct) {
        auto field_info = binary->field_info;
        assert(field_info);
        Bytecode_Instruction inst = {
            .opcode = BC_PTR_OFFSET,
            .type_info = field_info->type_info,
            .dst = dst,
            .arg0 = base,
            .immi = (int64)field_info->offset_in_bytes,
        };

        if (node->flags & NODE_IS_LVALUE) {
            inst.opcode = BC_PTR_OFFSET_PTR;
        }

        current_proc->add_instruction(inst);
        current_proc->free_register(base);
        return dst;
    }

    todo();
}

void Bytecode_Compiler::compile_while_loop(Ast_While_Loop *while_loop)
{
    while_loop->scope.break_in  = current_proc->label_alloc();
    while_loop->scope.break_out = current_proc->label_alloc();

    current_proc->add_instruction({.opcode = BC_BSTART});
    current_proc->add_instruction(I::put_label(while_loop->scope.break_in));
    auto begin = compile_expression(while_loop->condition);
    auto test_result = current_proc->get_register();
    auto inst = I::test(begin, 0, test_result, compiler->store.bool_type, BC_ARI_RHS_IMM);
    inst.immi = 1;
    current_proc->add_instruction(inst);
    current_proc->add_instruction(I::jmp_if_not(test_result, while_loop->scope.break_out, compiler->store.bool_type));
    compile_node(while_loop->statement);
    current_proc->add_instruction(I::jmp(while_loop->scope.break_in));
    current_proc->add_instruction({.opcode = BC_BEND});
    current_proc->add_instruction(I::put_label(while_loop->scope.break_out));
}

void Bytecode_Compiler::compile_for_loop(Ast_For_Loop *for_loop)
{
    compile_declaration(for_loop->decl);
    current_proc->add_instruction({.opcode = BC_BSTART});
    auto decl = for_loop->decl;
    auto s = decl->bcinfo.stack_alloc;

    auto begin = compile_expression(for_loop->begin);
    auto end = compile_expression(for_loop->end);
    if (for_loop->flags & FOR_RANGE_IS_INCLUSIVE) {
        current_proc->add_instruction({
            .opcode = BC_ADD,
            .type_info = for_loop->begin->resolved_type,
            .dst = end,
            .arg0 = end,
            .immi = 1,
            .options = BC_ARI_RHS_IMM,
        });
    }

    current_proc->add_instruction(I::store_stack(
        decl->resolved_type,
        s.offset,
        s.index,
        begin
    ));

    auto decl_var = current_proc->get_register();
    auto test_result = current_proc->get_register();
    auto inc_result = current_proc->get_register();

    for_loop->scope.break_in = current_proc->label_alloc();
    for_loop->scope.break_out = current_proc->label_alloc();
    auto start = current_proc->label_alloc();

    current_proc->add_instruction(I::put_label(start));
    current_proc->add_instruction(I::load_stack(decl->resolved_type, s.offset, s.index, decl_var));
    current_proc->add_instruction(I::test(decl_var, end, test_result, for_loop->begin->resolved_type));
    current_proc->add_instruction(I::jmp_if(test_result, for_loop->scope.break_out, compiler->store.bool_type));
    compile_node(for_loop->statement);
    current_proc->add_instruction(I::put_label(for_loop->scope.break_in));
    current_proc->add_instruction({
        .opcode = BC_ADD,
        .type_info = decl->resolved_type,
        .dst = inc_result,
        .arg0 = decl_var,
        .immi = 1,
        .options = BC_ARI_RHS_IMM,
    });
    current_proc->add_instruction(
        I::store_stack(
            decl->resolved_type,
            s.offset,
            s.index,
            inc_result));
    current_proc->add_instruction(I::jmp(start));
    current_proc->add_instruction({.opcode = BC_BEND});
    current_proc->add_instruction(I::put_label(for_loop->scope.break_out));

    current_proc->free_register(begin);
    current_proc->free_register(end);
    current_proc->free_register(decl_var);
    current_proc->free_register(test_result);
    current_proc->free_register(inc_result);
}

Bytecode_Procedure::Bytecode_Procedure(Allocator allocator, Ast_Declaration *decl, Ast_Lambda_Prototype prototype)
    : allocator(allocator), decl(decl), prototype(prototype), registers(allocator), instructions(allocator),
      stack_allocations(allocator)
{
    for (auto param_decl : prototype.parameters.iter()) {
        param_decl->bcinfo.stack_alloc = stack_alloc(param_decl->resolved_type);
        add_instruction({
            .opcode = BC_LOAD_PARAM,
            .type_info = param_decl->resolved_type,
            .arg0 = param_decl->bcinfo.stack_alloc.offset,
            .arg1 = param_decl->bcinfo.stack_alloc.index,
        });
    }
}

Bytecode_Stack_Alloc Bytecode_Procedure::stack_alloc(Type_Info *type_info)
{
    usize current_offset = current_stack_offset;
    usize current_index  = stack_allocations.count();
    assert(type_info->runtime_size != -1);
    assert(type_info->runtime_size != -1);
    current_stack_offset += type_info->runtime_size;
    auto alloc = Bytecode_Stack_Alloc{.type_info = type_info, .offset = current_offset, .index = current_index};
    stack_allocations.append(alloc);
    return alloc;
}

usize Bytecode_Procedure::add_instruction(Bytecode_Instruction instruction)
{
    return instructions.append(instruction);
}

void Bytecode_Procedure::free_register(Bytecode_RegId id)
{
    registers[id] = true;
}

Bytecode_RegId Bytecode_Procedure::get_register()
{
   Bytecode_RegId id = 0;
   for (auto free : registers.iter()) {
       if (free) {
           registers[id] = false;
           return id;
       }
       id += 1;
   }

   registers.append(false);
   return registers.count() - 1;
}

usize Bytecode_Machine::add_global(Bytecode_Global glob)
{
    return globals.append(glob);
}

std::pair<Bytecode_Address, bool> Bytecode_Machine::find_or_insert_byte_sequence(const uint8 *bytes, usize count)
{
    const auto start = data_section.data();
    auto head = start;
    const auto tail = head + memory.data_section_size;

    while (head != tail) {
        if (usize(tail - head) < count) break;
        if (memcmp(head, bytes, count) == 0) {
            return {head - start, true};
        }
        head += 1;
    }

    usize n = data_section.count();
    data_section.append_range(bytes, count);
    memory.sync(data_section.data(), data_section.count(), data_section.capacity(), stack, STACK_SIZE);
    return {n, false};
}

Bytecode_Address Bytecode_Machine::insert_byte_sequence(uint8 *bytes, usize count)
{
    usize n = data_section.count();
    data_section.append_range(bytes, count);
    memory.sync(data_section.data(), data_section.count(), data_section.capacity(), stack, STACK_SIZE);
    return n;
}

void Bytecode_Compiler::add_type_declaration(Ast_Declaration *decl)
{
    machine->type_declarations.append(decl);
}

Bytecode_Instruction Bytecode_Instruction::jmp_if_not(Bytecode_RegId expr, Label lbl, Type_Info *type)
{
    return {
        .opcode = BC_JMP_IF_NOT,
        .type_info = type,
        .dst = (Bytecode_RegId)lbl.id,
        .arg0 = expr,
    };
}

Bytecode_Instruction Bytecode_Instruction::jmp_if(Bytecode_RegId expr, Label lbl, Type_Info *type)
{
    return {
        .opcode = BC_JMP_IF,
        .type_info = type,
        .dst = (Bytecode_RegId)lbl.id,
        .arg0 = expr,
    };
}

Bytecode_Instruction Bytecode_Instruction::jmp(Label lbl)
{
    return {
        .opcode = BC_JMP,
        .dst = (Bytecode_RegId)lbl.id,
    };
}

Bytecode_Instruction
Bytecode_Instruction::test(Bytecode_RegId a1, Bytecode_RegId a2, Bytecode_RegId dst, Type_Info *type, int options)
{
    return {
        .opcode = BC_TEST,
        .type_info = type,
        .dst = dst,
        .arg0 = a1,
        .arg1 = a2,
        .options = options,
    };
}

Bytecode_Instruction
Bytecode_Instruction::store_stack(Type_Info *type, uint64 offset, uint64 index, Bytecode_RegId expr)
{
    return {
        .opcode = BC_STORE_STACK,
        .type_info = type,
        .arg0 = offset,
        .arg1 = index,
        .arg2 = expr,
    };
}

Bytecode_Instruction
Bytecode_Instruction::load_stack(Type_Info *type, uint64 offset, uint64 index, Bytecode_RegId dst)
{
    return {
        .opcode = BC_LOAD_STACK,
        .type_info = type,
        .dst = dst,
        .arg0 = offset,
        .arg1 = index,
    };
}

Bytecode_Instruction Bytecode_Instruction::put_label(Label label)
{
    return {
        .opcode = BC_PUT_LABEL,
        .dst = (Bytecode_RegId)label.id,
    };
}

Label Bytecode_Procedure::label_alloc()
{
    return {.id = (int64)label_index++};
}

Bytecode_Instruction Bytecode_Instruction::alloc_stack(Bytecode_Stack_Alloc alloc)
{
    return {
            .opcode = BC_ALLOC_STACK,
            .type_info = alloc.type_info,
            .arg0 = alloc.offset,
            .arg1 = alloc.index,
    };
}

Bytecode_Instruction I::block_start() { return {.opcode = BC_BSTART}; }
Bytecode_Instruction I::block_end()   { return {.opcode = BC_BEND}; }
