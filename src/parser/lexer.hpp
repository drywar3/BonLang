#pragma once

#include "diagnostics.hpp"
#include "parser/token.hpp"
#include "source.hpp"

struct Lexer {
    Source_Id source_id;
    Sv content;
    usize line;
    usize col, prev_col;
    // offset from the beginning of [content] in bytes.
    usize off, prev_off;

    Allocator allocator;

    Lexer(Source_Id id, Sv content, Allocator allocator);
    bool is_done() const;

    auto next_token() -> Expect<Token, Diagnostic>;
};
