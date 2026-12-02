#pragma once

#include "diagnostics.hpp"
#include "parser/lexer.hpp"

struct Token_Buffer {
    Lexer lexer;
    Arr<Token> tokens;
    Diagnostic_Pool *diagnostics;
    usize cursor;

    Token_Buffer(Allocator allocator, Lexer lexer,
                 Diagnostic_Pool *diagnostics);

    void prepare(usize window);
    Token peek(int ahead);
    Token advance();

    bool is_truly_done() const;
};
