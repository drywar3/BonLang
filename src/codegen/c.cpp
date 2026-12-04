#include "bytecode.hpp"
#include "compiler.hpp"

#include <ctype.h>

#define TAB "    "

struct Call_Context
{
    Bytecode_RegId callee;
    Type_Info *callee_type;
    Type_Info *result_type;
    Bytecode_RegId dst;
    Arr<std::pair<Type_Info*, Bytecode_RegId>> args;
};

struct CCode_Context
{
    Compiler_Context *cc = nullptr;
    Bytecode_Machine *m = nullptr;
    Allocator allocator;

    String headers;
    String declarations;
    String code;

    String *current = nullptr;

    Opt<Call_Context> call_ctx = None;

    CCode_Context(Bytecode_Machine *m) : cc(m->compiler), m(m), allocator(cc->allocator)
    {
        headers = String(allocator);
        declarations = String(allocator);
        code = String(allocator);
        current = &headers;
    }

    void write(const char *fmt, ...)
    {
        assert(current);

        va_list args;
        va_start(args, fmt);
        usize n = vsnprintf(nullptr, 0, fmt, args);
        va_start(args, fmt);
        char *buffer = MINI_ALLOC_MANY(allocator, char, n + 1);
        defer { MINI_FREE(allocator, buffer); };
        vsnprintf(buffer, n + 1, fmt, args);
        current->append_fmt("%s", buffer);
    }

    void writeln(const char *fmt, ...)
    {
        assert(current);
        va_list args;
        va_start(args, fmt);
        usize n = vsnprintf(nullptr, 0, fmt, args);
        va_start(args, fmt);
        char *buffer = MINI_ALLOC_MANY(allocator, char, n + 1);
        defer { MINI_FREE(allocator, buffer); };
        vsnprintf(buffer, n + 1, fmt, args);
        current->append_fmt("%s\n", buffer);
    }

    void write_type(Type_Info *type_info)
    {
        assert(type_info);
        switch (type_info->kind) {
        case Type_Info_Kind::Integer: {
            auto int_type = static_cast<Integer_Type_Info*>(type_info);
            if (!int_type->is_signed) write("u");
            write("int%zu_t", int_type->bits);
        } break;
        case Type_Info_Kind::Float: {
            auto float_type = static_cast<Float_Type_Info*>(type_info);
            if (float_type->bits == 32) {
                write("float");
            } else {
                write("double");
            }
        } break;
        case Type_Info_Kind::Pointer: {
            auto pointer_type = static_cast<Pointer_Type_Info*>(type_info);
            write_type(pointer_type->inner);
            write("*");
        } break;
        case Type_Info_Kind::Void:    write("void"); break;
        case Type_Info_Kind::Boolean: write("int32_t"); break;
        case Type_Info_Kind::String:  write("__bon_string"); break;
        case Type_Info_Kind::Procedure: {
            write("typeof(");
            auto proc_type = static_cast<Procedure_Type_Info*>(type_info);
            write_type(proc_type->return_type);
            write("(*)(");
            usize n = 0;
            for (auto type : proc_type->parameter_types.iter()) {
                if (n != 0) write(", ");
                write_type(type);
                n += 1;
            }
            if (proc_type->is_variadic) write(", ...");
            write("))");
        } break;
        case Type_Info_Kind::Struct: {
            auto struct_type = static_cast<Struct_Type_Info*>(type_info);
            write("%.*s", SV(struct_type->name));
        } break;
        default: todo("%d", (int)type_info->kind);
        }
    }

    void writet(const char *fmt, ...)
    {
        assert(current);
        va_list args;
        va_start(args, fmt);
        usize n = vsnprintf(nullptr, 0, fmt, args);
        va_start(args, fmt);
        char *buffer = MINI_ALLOC_MANY(allocator, char, n + 1);
        defer { MINI_FREE(allocator, buffer); };
        vsnprintf(buffer, n + 1, fmt, args);
        current->append_fmt(TAB "%s", buffer);
    }

    void writetln(const char *fmt, ...)
    {
        assert(current);
        va_list args;
        va_start(args, fmt);
        usize n = vsnprintf(nullptr, 0, fmt, args);
        va_start(args, fmt);
        char *buffer = MINI_ALLOC_MANY(allocator, char, n + 1);
        defer { MINI_FREE(allocator, buffer); };
        vsnprintf(buffer, n + 1, fmt, args);
        current->append_fmt(TAB "%s\n", buffer);
    }

    void write_register(Bytecode_RegId id, Type_Info *type_info, bool as_lvalue)
    {
        if (!as_lvalue and type_info) {
            if (type_info->kind == Type_Info_Kind::Struct) {
                write("*("); write_type(type_info); write("*)");
            } else {
                write("("); write_type(type_info); write(")");
            }
        }
        const char *field = "pointer_value";
        if (type_info) {
            assert(type_info->kind != Type_Info_Kind::Comptime_String);
            switch (type_info->kind) {
            case Type_Info_Kind::Boolean:
            case Type_Info_Kind::Integer: field = "int_value"; break;
            case Type_Info_Kind::Float:   {
                auto float_type = static_cast<Float_Type_Info*>(type_info);
                if (float_type->bits == 32) field = "float_value";
                else field = "double_value";
            } break;
            case Type_Info_Kind::String:  field = "string_value"; break;
//            case Type_Info_Kind::String:
            case Type_Info_Kind::Struct:
            case Type_Info_Kind::Pointer:
            case Type_Info_Kind::Procedure: field = "pointer_value"; break;
            default: todo("%d", (int)type_info->kind);
            }
        }
        assert(field);
        write("r%zu.%s", id, field);
    }
};

void generate_forward_declarations(CCode_Context &cc);
void generate_type_declarations(CCode_Context &cc);
void forward_declare_procedure(CCode_Context &cc, Bytecode_Procedure &proc);
void generate_procedures(CCode_Context &c);
void generate_procedure(CCode_Context &c, Bytecode_Procedure &proc);
void write_instruction(CCode_Context &c, Bytecode_Procedure &proc, Bytecode_Instruction &inst);

String Bytecode_Machine::serialize_to_c()
{
    CCode_Context c{this};
    c.writeln("#include <stddef.h>");
    c.writeln("#include <stdint.h>");
    c.writeln("");
    c.writeln("struct __bon_string {");
    c.writeln("    const uint8_t *ptr;");
    c.writeln("    size_t         length;");
    c.writeln("};");
    c.writeln("");
    c.writeln("struct Register {");
    c.writeln("    int64_t  int_value;");
    c.writeln("    double   double_value;");
    c.writeln("    double   float_value;");
    c.writeln("    uint8_t *pointer_value;");
    c.writeln("    __bon_string string_value;");
    c.writeln("};");
    c.writeln("");
    c.writeln("extern uint8_t __data_section[];");
    c.writeln("extern \"C\" void *memset(void *a, int c, size_t n);");
    generate_forward_declarations(c);
    generate_type_declarations(c);
    generate_procedures(c);
    c.headers.append_fmt("%s\n%s", c.declarations.data(), c.code.data());
    c.current = &c.headers;
    c.write("uint8_t __data_section[] = {");
    usize n = 0;
    for (uint8 byte : data_section.iter()) {
        c.writeln("");
        if (n != 0) c.write(", ");
        c.write("0x%x", byte);
        if (isprint(byte)) {
            c.write("/* char: '%c' */", byte);
        }
        n += 1;
    }
    c.writeln("};");
    return c.headers;
}

void generate_forward_declarations(CCode_Context &c)
{
    c.current = &c.declarations;
    for (auto &procedure : c.m->procedures.iter()) {
        forward_declare_procedure(c, procedure);
    }
    c.current = &c.headers;
}

void write_proc_prototype(CCode_Context &c, Bytecode_Procedure &proc)
{
    auto decl = proc.decl;
    assert(decl->resolved_type);
    assert(decl->resolved_type->kind == Type_Info_Kind::Procedure);
    auto proc_type = static_cast<Procedure_Type_Info*>(decl->resolved_type);

    if (proc.options & BCPROC_IS_EXTERNAL) c.write("extern \"C\" ");
    if (proc.prototype.flags & LAMBDA_IS_INLINE) c.write("inline ");

    c.write_type(proc_type->return_type);
    c.write(" %.*s(", SV(decl->name.value));
    for (usize n = 0; n < proc_type->parameter_types.count(); n++) {
        auto &param_type = proc_type->parameter_types[n];
        assert(param_type);
        if (n != 0) c.write(", ");
        c.write_type(param_type);
        c.write(" p%zu", n);
    }
    if (proc_type->is_variadic) c.write(", ...");
    c.write(")");
}

void forward_declare_procedure(CCode_Context &c, Bytecode_Procedure &proc)
{
    write_proc_prototype(c, proc);
    c.writeln(";");
}

void generate_procedures(CCode_Context &c)
{
    c.current = &c.code;
    for (auto &procedure : c.m->procedures.iter()) {
        if (procedure.options & BCPROC_IS_NOT_DEFINED) continue;
        generate_procedure(c, procedure);
    }
    c.current = &c.headers;
}

void write_procedure_prologue(CCode_Context &c, Bytecode_Procedure &proc)
{
    if (proc.registers.count() > 0) {
        c.writet("Register ");
        for (usize n = 0; n < proc.registers.count(); n++) {
            if (n != 0) c.write(", ");
            c.write("r%zu", n);
        }
        c.writeln(";");
    }

    if (proc.stack_allocations.count() > 0) {
        for (usize n = 0; n < proc.stack_allocations.count(); n++) {
            auto &alloc = proc.stack_allocations[n];
            c.write(TAB);
            c.write_type(alloc.type_info);
            c.writeln(" sp%zu_slot = {0};", alloc.index);
            c.write(TAB);
            c.write("memset(&sp%zu_slot, 0, sizeof(", alloc.index);
            c.write_type(alloc.type_info);
            c.writeln("));");
        }
    }
}

void generate_procedure(CCode_Context &c, Bytecode_Procedure &proc)
{
    c.writeln("");
    write_proc_prototype(c, proc);
    auto decl = proc.decl;
    unused(decl);
    c.writeln("\n{");
    write_procedure_prologue(c, proc);
    for (usize n = 0; n < proc.instructions.count(); n++) {
        auto inst = proc.instructions[n];
        write_instruction(c, proc, inst);
    }
    c.writeln("}");
}

void write_instruction(CCode_Context &c, Bytecode_Procedure &proc, Bytecode_Instruction &inst)
{
    unused(c);
    unused(proc);
    auto dst = inst.dst;
    c.writet("");
    switch (inst.opcode) {
    case BC_STORE_REG: {
        c.write_register(dst, inst.type_info, true);
        c.write(" = ");
        if (inst.options & BC_IMM_FLOAT_ARG) {
            c.write("%f", inst.immf);
        } else {
            c.write("%lld", inst.immi);
        }

        c.writeln(";");
    } break;

    case BC_STORE_PTR: {
        c.write("(*("); c.write_type(inst.type_info); c.write("*)");
        c.write_register(inst.arg0, nullptr, false);
        c.write(" = ");
        c.write_register(inst.arg1, inst.type_info, false);
        c.writeln(");");

        c.write(TAB);
        c.write_register(dst, inst.type_info, true);
        c.write(" = ");
        if (inst.type_info->kind == Type_Info_Kind::Struct) {
            c.write_register(inst.arg0, nullptr, false);
        } else {
            c.write_register(inst.arg0, inst.type_info, false);
        }
        c.writeln(";");
    } break;

    case BC_ALLOC_STACK: {
        auto index = inst.arg1;
        c.writeln("auto sp%zu = &sp%zu_slot;", index, index);
    } break;

    case BC_STORE_STACK: {
        auto index = inst.arg1;
        auto result = inst.arg2;
        c.write("(*sp%zu) = ", index);
        if (inst.type_info->kind == Type_Info_Kind::Struct) {
            c.write("*("); c.write_type(inst.type_info); c.write("*)");
            c.write_register(result, nullptr, false);
        } else {
            c.write_register(result, inst.type_info, false);
        }
        c.writeln(";");
    } break;


    case BC_PREP_CALL: {
        assert(!c.call_ctx.has_value());
        c.call_ctx = {.callee = inst.arg0, .callee_type = inst.type_info, .dst = inst.dst, .args={c.allocator}};
    } break;

    case BC_LOAD_ARG: {
        assert(c.call_ctx.has_value());
        c.call_ctx->args.append({inst.type_info, inst.arg0});
    } break;

    case BC_DO_CALL: {
        assert(c.call_ctx.has_value());
        if (inst.type_info->kind != Type_Info_Kind::Void) {
            c.write("(*sp%zu) = ", inst.arg1);
        }
        c.write("("); c.write_type(inst.type_info);
        c.write(")(");
        c.write_register(c.call_ctx->callee, c.call_ctx->callee_type, false);
        c.write(")(");

        usize n = 0;
        for (auto [type, arg] : c.call_ctx->args.iter()) {
            if (n != 0) c.write(", ");
            c.write_register(arg, type, false);
            n += 1;
        }

        c.writeln(");");
        inst.dst = c.call_ctx->dst;
        c.call_ctx = None;
        if (inst.type_info->kind == Type_Info_Kind::Void) break;
    } // break;

    case BC_LOAD_STACK: {
        auto index = inst.arg1;
        c.write_register(inst.dst, inst.type_info, true);
        if (inst.type_info->kind == Type_Info_Kind::Struct) {
            c.writeln(" = (uint8_t*)sp%zu;", index);
        } else {
            c.write(" = ");
            if (inst.type_info->kind == Type_Info_Kind::Pointer) {
                c.write("(uint8_t*)", index);
            }
            c.writeln("(*sp%zu);", index);
        }
    } break;

    case BC_LOAD_STACK_PTR: {
        auto index = inst.arg1;
        c.write_register(dst, nullptr, true);
        c.writeln(" = (uint8_t*)sp%zu;", index);
    } break;

    case BC_LOAD_PARAM: {
        auto index = inst.arg1;
        c.writeln("auto sp%zu = &p%zu;", index, index);
    } break;

    case BC_JMP_IF_NOT: {
        auto dst = inst.dst;
        auto condition = inst.arg0;
        c.write("if (!("); c.write_register(condition, inst.type_info, false); c.writeln(")) goto %.*s_L%zu;", SV(proc.decl->name.value), dst);
    } break;

    case BC_JMP_IF: {
        auto dst = inst.dst;
        auto condition = inst.arg0;
        c.write("if (("); c.write_register(condition, inst.type_info, false); c.writeln(")) goto %.*s_L%zu;", SV(proc.decl->name.value), dst);
    } break;

    case BC_JMP: {
        auto dst = inst.dst;
        c.writeln("goto %.*s_L%zu;", SV(proc.decl->name.value), dst);
    } break;

    case BC_LOAD_GLOB: {
        auto glob_index = inst.arg0;
        auto glob = c.m->globals[glob_index];
        c.write_register(inst.dst, nullptr, true);
        c.write(" = (uint8_t*)(");
        c.write_type(inst.type_info);
        c.writeln(")%.*s;", SV(glob.name));
    } break;

    case BC_LOAD_DATA: {
        c.write_register(inst.dst, inst.type_info, true);
        if (inst.type_info->kind == Type_Info_Kind::String) {
            c.write(" = *(__bon_string*)");
        } else {
            c.write(" = (uint8_t*)(");
            c.write_type(inst.type_info);
            if (inst.type_info->kind != Type_Info_Kind::Pointer) {
                c.write("*");
            }
            c.write(")");
        }
        c.writeln("&__data_section[%zu];", inst.arg0);
    } break;

    case BC_ADD: {
        c.write_register(inst.dst, inst.type_info, true);
        c.write(" = (");
        if (inst.options & BC_ARI_IS_ON_POINTER) {
            c.write("uint8_t*)(");
            c.write_type(inst.type_info);
            c.write(")(");
            c.write_register(inst.arg0, inst.type_info, true);
            c.write("+");
            c.write_register(inst.arg1, c.cc->store.int64_type, false);
            c.writeln(");");
        } else {
            c.write_type(inst.type_info);
            c.write(")(");
            c.write_register(inst.arg0, inst.type_info, true);
            c.write("+");
            if (inst.options & BC_ARI_RHS_IMM) {
                c.write("%d", inst.immi);
            } else {
                c.write_register(inst.arg1, inst.type_info, true);
            }
            c.writeln(");");
        }
    } break;

    case BC_SUB: {
        c.write_register(inst.dst, inst.type_info, true);
        c.write(" = (");
        c.write_type(inst.type_info);
        c.write(")(");
        c.write_register(inst.arg0, inst.type_info, true);
        c.write("-");
        if (inst.options & BC_ARI_RHS_IMM) {
            c.write("%d", inst.immi);
        } else {
            c.write_register(inst.arg1, inst.type_info, true);
        }
        c.writeln(");");
    } break;

    case BC_MUL: {
        c.write_register(inst.dst, inst.type_info, true);
        c.write(" = (");
        c.write_type(inst.type_info);
        c.write(")(");
        c.write_register(inst.arg0, inst.type_info, true);
        c.write("*");
        if (inst.options & BC_ARI_RHS_IMM) {
            c.write("%d", inst.immi);
        } else {
            c.write_register(inst.arg1, inst.type_info, true);
        }
        c.writeln(");");
    } break;

    case BC_DIV: {
        c.write_register(inst.dst, inst.type_info, true);
        c.write(" = (");
        c.write_type(inst.type_info);
        c.write(")(");
        c.write_register(inst.arg0, inst.type_info, true);
        c.write("/");
        if (inst.options & BC_ARI_RHS_IMM) {
            c.write("%d", inst.immi);
        } else {
            c.write_register(inst.arg1, inst.type_info, true);
        }
        c.writeln(");");
    } break;

    case BC_TEST: {
        c.write_register(inst.dst, inst.type_info, true);
        c.write(" = (");
        c.write_type(inst.type_info);
        c.write(")(");
        c.write_register(inst.arg0, inst.type_info, true);
        c.write("==");
        if (inst.options & BC_ARI_RHS_IMM) {
            c.write("%d", inst.immi);
        } else {
            c.write_register(inst.arg1, inst.type_info, true);
        }
        c.writeln(");");
    } break;

    case BC_CMP_LESS: {
        c.write_register(inst.dst, inst.type_info, true);
        c.write(" = (");
        c.write_type(inst.type_info);
        c.write(")(");
        c.write_register(inst.arg0, inst.type_info, true);
        c.write("<");
        if (inst.options & BC_ARI_RHS_IMM) {
            c.write("%d", inst.immi);
        } else {
            c.write_register(inst.arg1, inst.type_info, true);
        }
        c.writeln(");");
    } break;

    case BC_CMP_GREATER: {
        c.write_register(inst.dst, inst.type_info, true);
        c.write(" = (");
        c.write_type(inst.type_info);
        c.write(")(");
        c.write_register(inst.arg0, inst.type_info, true);
        c.write(">");
        if (inst.options & BC_ARI_RHS_IMM) {
            c.write("%d", inst.immi);
        } else {
            c.write_register(inst.arg1, inst.type_info, true);
        }
        c.writeln(");");
    } break;

    case BC_PTR_OFFSET: {
        //auto type = inst.type_info;
        auto base = inst.arg0;
        auto offset = inst.immi;
        auto dst = inst.dst;
        c.write_register(dst, inst.type_info, true);
        c.write(" = ");
        if (inst.type_info->kind == Type_Info_Kind::Pointer or
            inst.type_info->kind == Type_Info_Kind::Procedure or
            inst.type_info->kind == Type_Info_Kind::Struct) {
            c.write("(uint8_t*)");
        }

        if (inst.type_info->kind == Type_Info_Kind::Struct) c.write("(");
        else                                                c.write("*(");
        c.write_type(inst.type_info); c.write("*)");
        c.write("(");
        c.write_register(base, nullptr, false);
        c.writeln("+%d);", offset);
    } break;

    case BC_PTR_OFFSET_PTR: {
        //auto type = inst.type_info;
        auto base = inst.arg0;
        auto offset = inst.immi;
        auto dst = inst.dst;
        c.write_register(dst, nullptr, true);
        c.write(" = (");
        c.write_register(base, nullptr, false);
        c.writeln("+%d);", offset);
    } break;

    case BC_PTR_OFFSET_STORE: {
        auto type = inst.type_info;
        auto base = inst.arg0;
        auto value = inst.arg1;
        auto offset = inst.immi;
        c.write("*("); c.write_type(type); c.write("*)(");
        c.write_register(base, nullptr, false);
        c.write("+%d) = ", offset);
        if (type->kind == Type_Info_Kind::Struct) {
            c.write("*("); c.write_type(type); c.write("*)");
        }
        c.write_register(value, type, true);
        c.writeln(";");
    } break;

    case BC_PUT_LABEL: {
        c.writeln("%.*s_L%zu:%-10c:", SV(proc.decl->name.value), inst.dst, 0);
    } break;

    case BC_RETURN: {
        if (inst.type_info->kind == Type_Info_Kind::Void) {
            c.writeln("return;");
        } else {
            c.write("return ");
            c.write_register(inst.arg0, inst.type_info, false);
            c.writeln(";");
        }
    } break;

    case BC_BSTART: c.writeln("{"); break;
    case BC_BEND:   c.writeln("}"); break;

    default: todo("%d", (int)inst.opcode);
    }
}

void generate_struct_declaration(CCode_Context &c, Ast_Declaration *decl)
{
    auto struct_type = static_cast<Struct_Type_Info*>(decl->resolved_type);
    c.writeln("struct %.*s {", SV(decl->name.value));
    for (auto field_info : struct_type->fields.iter()) {
        c.write("    ");
        c.write_type(field_info.type_info);
        c.writeln(" %.*s;", SV(field_info.name));
    }
    c.writeln("};");
}

void generate_type_declarations(CCode_Context &c)
{
    for (auto decl : c.m->type_declarations.iter()) {
        assert(decl->expression);
        if (decl->expression->kind == AST_Struct_Definition) generate_struct_declaration(c, decl);
        else todo();
    }
}
