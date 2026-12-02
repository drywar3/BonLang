#include "store.hpp"

Semantic_Store::Semantic_Store(Allocator allocator, Target target)
    : type_resolve(allocator, target)
{
#define TYPE_INFO(T, _kind, size, align, ...)                                         \
    ({                                                                         \
        auto ptr          = allocate<T>(allocator, T{__VA_ARGS__});            \
        ptr->kind         = _kind;                                             \
        ptr->runtime_size = size;                                              \
        ptr->alignment = align;                                              \
        ptr;                                                                   \
    })

    int8_type   = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 1, 1, .bits = 8, .is_signed = true);
    int16_type  = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 2, 2, .bits = 16, .is_signed = true);
    int32_type  = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 4, 4, .bits = 32, .is_signed = true);
    int64_type  = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 8, 8, .bits = 64, .is_signed = true);
    uint8_type  = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 1, 1, .bits = 8, .is_signed = false);
    uint16_type = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 2, 2, .bits = 16, .is_signed = false);
    uint32_type = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 4, 4, .bits = 32, .is_signed = false);
    uint64_type = TYPE_INFO(Integer_Type_Info, Type_Info_Kind::Integer, 8, 8, .bits = 64, .is_signed = false);
    float32_type = TYPE_INFO(Float_Type_Info, Type_Info_Kind::Float, 4, 4, .bits = 32);
    float64_type = TYPE_INFO(Float_Type_Info, Type_Info_Kind::Float, 8, 8, .bits = 64);
    void_type   = TYPE_INFO(Void_Type_Info, Type_Info_Kind::Void, 0, 0);
    string_type = TYPE_INFO(String_Type_Info, Type_Info_Kind::String, (8 + target.pointer_size), 8); // size of usize + size of pointer
    comptime_string_type = TYPE_INFO(String_Type_Info, Type_Info_Kind::Comptime_String, -1, 0); // size of usize + size of pointer
    bool_type   = TYPE_INFO(Boolean_Type_Info, Type_Info_Kind::Boolean, 4, 4);
    const_uint8_pointer_type = TYPE_INFO(Pointer_Type_Info, Type_Info_Kind::Pointer, 8, 8, .is_constant = true, .inner = uint8_type);
}

Type_Resolve::Type_Resolve(Allocator allocator, Target target)
    : resolved_type_infos(allocator), allocator(allocator), target(target)
{
}

void calculate_runtime_size(Target target, Type_Info *type)
{
    if (type->runtime_size != -1) return; // the size has already been calculated.
    switch (type->kind) {
    case Type_Info_Kind::Procedure: // A Procedure type essentially represents a `function pointer`
    case Type_Info_Kind::Pointer: type->runtime_size = target.pointer_size; break;
    default: todo("%d", (int)type->kind);
    }
}

Type_Info *dupe_type_info(Allocator allocator, Type_Info *other)
{
    switch (other->kind) {
    case Type_Info_Kind::Procedure: return dupe<Procedure_Type_Info>(allocator, static_cast<Procedure_Type_Info*>(other));
    case Type_Info_Kind::Pointer:   return dupe<Pointer_Type_Info>(allocator, static_cast<Pointer_Type_Info*>(other));
    case Type_Info_Kind::Struct:    return dupe<Struct_Type_Info>(allocator, static_cast<Struct_Type_Info*>(other));
    default: todo("%d", (int)other->kind);
    }
}

Type_Info *Type_Resolve::get_or_insert_resolved_type(Type_Info *type)
{
    for (auto type_info : resolved_type_infos.iter()) {
        if (type_info->match(type)) {
            return type_info;
        }
    }
    calculate_runtime_size(target, type);
    resolved_type_infos.append(dupe_type_info(allocator, type));
    return resolved_type_infos.last();
}
