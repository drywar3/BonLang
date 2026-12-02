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

    static Target native();
};
