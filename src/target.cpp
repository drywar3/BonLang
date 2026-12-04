#include "target.hpp"

Target Target::native()
{
    return {
        .os            = Os::LINUX,
        .pointer_size  = 8,
        .pointer_align = 8,
        .size_type_size = 64,
    };
}
