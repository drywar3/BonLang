#pragma once

#include "compiler.hpp"
#include "parser/lexer.hpp"
#include "parser/token.hpp"
#include "parser/token_buffer.hpp"

#include <initializer_list>

using TList = std::initializer_list<Token_Kind>;

struct Parser {
    Compiler_Context *compiler   = NULL;
    Diagnostic_Pool *diagnostics = NULL;
    Allocator allocator;
    Token_Buffer tokens;
    Token current;
    Token previous;
    Sv content;

    Parser(Compiler_Context *compiler, Lexer lexer);
    void parse();

    bool is_done() const;

    Token cur();
    Token prev();
    Token next();

    Opt<Token> expect(Token_Kind kind);
    Opt<Token> expect_one_of(TList kinds);
    bool expect_sequence(TList kinds);

    Opt<Token> try_expect(Token_Kind kind);
    Opt<Token> try_expect_one_of(TList kinds);
    bool try_expect_sequence(TList kinds);

    bool equals(Token_Kind kind);
    bool equals_sequence(TList kinds);
    bool equals_one_of(TList kinds);

    // Returns true if End_Of_File is reached before any of the specified tokens
    // is encountered.
    bool skip_to_one_of(bool skip_after, TList kinds);

    Sv slice_out(Locus locus);

    Ast_Node *parse_statement();
    Ast_Node *parse_expression(bool is_strictly_typehint = false);
    Ast_Node *parse_type_expression();
    Ast_Node *parse_type();
    Ast_Node *parse_declaration(int);
    Ast_Node *parse_block();
    Ast_Node *parse_if_statement();
    Ast_Node *parse_for_loop_statement();
    Ast_Node *parse_while_loop_statement();
    Ast_Node *parse_break();
    Ast_Node *parse_continue();
    Ast_Node *parse_return();
    bool parse_name(Ast_Name *name);

    Ast_Node *parse_primary(bool is_strictly_typehint);
    Ast_Node *parse_dereference(bool is_strictly_typehint);
    Ast_Node *parse_postfix(bool is_strictly_typehint);
    Ast_Node *parse_unary(bool is_strictly_typehint);
    Ast_Node *parse_assignement(bool is_strictly_typehint);
    Ast_Node *parse_factor(bool is_strictly_typehint);
    Ast_Node *parse_term(bool is_strictly_typehint);
    Ast_Node *parse_comparison(bool is_strictly_typehint);
    Ast_Node *parse_relational(bool is_strictly_typehint);
    Ast_Node *parse_lambda();
    bool parse_lambda_attributes(Ast_Lambda *lambda);
    Opt<Ast_Name> parse_possible_directive();
    bool parse_lambda_prototype(Ast_Lambda_Prototype *prototype,
                                bool is_struct_prot);
    Ast_Node *parse_compound_literal();
    Ast_Node *parse_struct_definition();
};
