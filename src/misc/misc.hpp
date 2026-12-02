#pragma once

#include <mini.c/mini_def.h>
#include <expected>
#include <mini.cc/array.h>
#include <mini.cc/scope_guard.h>
#include <mini.cc/string.h>
#include <mini.cc/string_view.h>
#include <optional>

// An indicator to show that a value was moved into a function.
// and freeing the value is no longer responsibility of the caller.
#define MOVE
#define defer MINI_DEFER
#define assert(cond) MINI_ASSERT(cond, "")
#define todo MINI_TODO
#define unreachablex MINI_UNREACHABLE
#define unused(x) (void)x
#define dbg(fmt, expr) printf(#expr " = " fmt "\n", expr);

using String    = mini::String;
using Allocator = Mini_Allocator;
using Sv        = mini::StringView;

template <typename T> using Arr = mini::Array<T>;

template <typename T> using Opt = std::optional<T>;

template <typename T, typename E> using Expect = std::expected<T, E>;

template <typename E> using Unexpect = std::unexpected<E>;

constexpr auto None = std::nullopt;

template <typename T, typename... Args>
static inline T *allocate(Allocator alloc, Args... args)
{
    T *mem = MINI_ALLOC(alloc, T);
    new (mem) T(args...);
    return mem;
}

template <typename T>
static inline T *dupe(Allocator allocator, T *mem)
{
    T *new_mem = MINI_ALLOC(allocator, T);
    new (new_mem) T(*mem);
    return new_mem;
}
