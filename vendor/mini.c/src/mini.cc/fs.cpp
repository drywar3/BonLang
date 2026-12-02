#include "mini.cc/fs.h"

#include <filesystem>

Mini_String mini::fs::canonicalize(mini::StringView path, Mini_Allocator a)
{
    Mini_String apath  = mini_sv_to_string(path, a);
    std::string canon = std::filesystem::canonical(apath);
    auto result = mini_string_build(a, "%s", canon.c_str());
    mini_string_destroy(&apath);
    return result;
}


Mini_String mini::fs::path::parent(mini::StringView path, Mini_Allocator a)
{
    Mini_String apath = mini_sv_to_string(path, a);
    std::string parent = std::filesystem::path(apath).parent_path();
    auto result = mini_string_build(a, "%s", parent.c_str());
    mini_string_destroy(&apath);
    return result;
}
