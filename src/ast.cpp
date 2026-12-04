#include "ast.hpp"
#include "sema.hpp"

bool Type_Info::match(const Type_Info *other) const
{
    if (this == other) return true;
    if (kind != other->kind) return false;
    switch (kind) {
    case Type_Info_Kind::Integer: {
        auto this_int = static_cast<const Integer_Type_Info*>(this);
        auto other_int = static_cast<const Integer_Type_Info*>(other);
        return this_int->bits == other_int->bits and this_int->is_signed == other_int->is_signed;
    } break;

    case Type_Info_Kind::Procedure: {
        // TODO: Check for variadic differences.
        auto this_proc =  static_cast<const Procedure_Type_Info*>(this);
        auto other_proc =  static_cast<const Procedure_Type_Info*>(other);

        if (other_proc->parameter_types.count() != this_proc->parameter_types.count()) return false;

        usize n = 0;
        for (auto type : this_proc->parameter_types.iter()) {
            if (!type->match(other_proc->parameter_types[n])) return false;
            n += 1;
        }

        return this_proc->return_type->match(other_proc->return_type);
    } break;

    case Type_Info_Kind::Pointer: {
        auto this_ptr = static_cast<const Pointer_Type_Info*>(this);
        auto other_ptr = static_cast<const Pointer_Type_Info*>(other);
        return this_ptr->is_constant == other_ptr->is_constant and
               this_ptr->inner->match(other_ptr->inner);
    } break;

    case Type_Info_Kind::Struct: {
        auto this_ptr = static_cast<const Struct_Type_Info*>(this);
        auto other_ptr = static_cast<const Struct_Type_Info*>(other);
        return this_ptr->decl == other_ptr->decl;
    } break;

    case Type_Info_Kind::Error: unreachablex();
    default: todo("%d", (int)kind);
    }
}

bool Procedure_Type_Info::can_accomodate_call_from(Semantic_Store *store, Arr<Ast_Node*> type_info) const
{
    unused(store);
    auto has_too_little_arguments = type_info.count() < arity.min;
    auto has_too_much_arguments = type_info.count() > arity.max;
    if (has_too_little_arguments or (has_too_much_arguments and !is_variadic)) return false;
    for (usize n = 0; n < type_info.count(); n++) {
        auto received = type_info[n];
        if (n < arity.max) {
            auto wanted_type = parameter_types[n];
            if (!types_are_strictly_compatible(store, wanted_type, received->resolved_type)) {
                // if (wanted_type == store->const_uint8_pointer_type and received->resolved_type == store->string_type) {
                //     received->resolved_type = store->const_uint8_pointer_type;
                //     continue;
                // }
                return false;
            }
        } else assert(is_variadic);
    }
    return true;
}

bool Type_Info::is_string_like(Semantic_Store *store) const
{
    return kind == Type_Info_Kind::String or
           kind == Type_Info_Kind::Comptime_String or
           this == store->const_uint8_pointer_type;
}

bool Type_Info::is_typed_pointer() const
{
    if (kind != Type_Info_Kind::Pointer) return false;
    auto pointer_type = static_cast<const Pointer_Type_Info*>(this);
    return pointer_type->inner->kind != Type_Info_Kind::Void;
}

bool Type_Info::is_integer_like() const
{
    return kind == Type_Info_Kind::Integer;
}
