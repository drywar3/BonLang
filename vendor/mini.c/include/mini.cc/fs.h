#pragma once

#include "mini.c/string.h"
#include "mini.c/default_allocator.h"

#include "mini.cc/string_view.h"

namespace mini::fs
{
    Mini_String canonicalize(mini::StringView path, Mini_Allocator allocator = mini_default_allocator());
    namespace path {
        Mini_String parent(mini::StringView path, Mini_Allocator allocator = mini_default_allocator());
    }
} // namespace mini::fs
