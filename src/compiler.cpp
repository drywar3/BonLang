#include "compiler.hpp"
#include "parser/parser.hpp"
#include "sema.hpp"

#include <mini.c/fs.h>

Compiler_Context::Compiler_Context(Allocator allocator, Target target)
    : allocator(allocator), target(target), sources(allocator),
      diagnostics(allocator, 20, 20), programs(allocator),
      store(allocator, target), machine(this), bcc(this, &machine),
      need_to_link_libraries(allocator)
{
}

void Compiler_Context::report_info(Locus locus, Sv message)
{
    diagnostics.report(Diagnostic::Note(locus, message).with_code(0));
}

void Compiler_Context::report_error(Locus locus, Sv message, Diag_Code code)
{
    diagnostics.report(Diagnostic::Error(locus, message).with_code(code));
}

const Ast_Program *Compiler_Context::compile(String input_path)
{
    MINI_ASSERT(mini_fs_exists(input_path.data()), "path `%s` does not exist",
                input_path.data());
    Source_Id source_id = sources.open_source_file(input_path, allocator);

    if (programs.contains(source_id))
        return programs.find(source_id);

    Sv content = sources.get_content_of(source_id);

    auto parser  = Parser(this, Lexer(source_id, content, allocator));
    auto program = Ast_Program(allocator, source_id);

    auto *sema = allocate<Semantic_Analyzer>(allocator, this);

    while (!parser.is_done()) {
        if (auto *stmt = parser.parse_statement())
            program.nodes.body.append(stmt);
        else
            continue;
    }

    if (diagnostics.has_errors()) {
        return nullptr;
    }

    if (!sema->analyze_program(&program)) {
        return nullptr;
    }

    if (!diagnostics.is_empty())
        return nullptr;

    programs.insert(source_id, program);
    return programs.find(source_id);
}
