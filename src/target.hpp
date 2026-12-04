#pragma once

#include "misc/misc.hpp"

enum Os {
    LINUX,
    WINDOWS,
    MACOS,
};

struct Target {
    Os os;
    usize pointer_size;
    usize pointer_align;

    uint8 size_type_size; // size of a size type (usize|isize) in bits

    static Target native();
};
