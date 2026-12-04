#include "parser/parser.hpp"
#include <string.h>

constexpr int PARSE_OUT_ARG_DECL      = 0;
constexpr int PARSE_LAMBDA_PARAM_DECL = 1;

bool can_begin_type_expression(Token_Kind kind);
bool can_begin_expression(Token_Kind kind, bool include_types);

Ast_Node *annotate_node(Ast_Node *node, Locus locus, Ast_Kind kind)
{
    node->locus = locus;
    node->kind  = kind;
    return node;
}

Parser::Parser(Compiler_Context *compiler, Lexer lexer)
    : tokens(compiler->allocator, lexer, &compiler->diagnostics)
{
    this->allocator   = compiler->allocator;
    this->compiler    = compiler;
    this->diagnostics = &compiler->diagnostics;
    this->content     = lexer.content;
    tokens.prepare(10);
    current = tokens.peek(0);
}

void Parser::parse()
{
    unreachablex();
}

bool Parser::is_done() const
{
    return (current.kind == End_Of_File or previous.kind == End_Of_File) or
           tokens.is_truly_done();
}

Token Parser::cur()
{
    return current;
}
Token Parser::prev()
{
    return previous;
}
Token Parser::next()
{
    previous = current;
    current  = tokens.advance();
    return prev();
}

Opt<Token> Parser::expect(Token_Kind kind)
{
    if (!equals(kind)) {
        compiler->report_error(
            current.locus,
            String::build(allocator, "Expected `%s` but got `%s` instead",
                          token_to_string(kind), token_to_string(current.kind))
                .data(),
            INVALID_TOKEN);
        return None;
    }
    next();
    return previous;
}

bool Parser::equals_one_of(TList kinds)
{
    for (Token_Kind kind : kinds) {
        if (equals(kind)) {
            return true;
        }
    }
    return false;
}

Opt<Token> Parser::expect_one_of(TList kinds)
{
    for (Token_Kind kind : kinds) {
        if (equals(kind)) {
            next();
            return previous;
        }
    }

    auto err = String::build(allocator, "Expected one of [");
    usize n  = 0;
    for (Token_Kind kind : kinds) {
        if (n != 0)
            err.append_fmt(", ");
        err.append_fmt("`%s`", token_to_string(kind));
        n += 1;
    }
    err.append_fmt("] but got `%s` instead", token_to_string(current.kind));
    compiler->report_error(current.locus, err.data(), INVALID_TOKEN);
    return None;
}

bool Parser::try_expect_sequence(TList kinds)
{
    if (!equals_sequence(kinds))
        return false;
    for (Token_Kind _ : kinds) {
        next();
    }
    return true;
}

bool Parser::expect_sequence(TList kinds)
{
    if (!equals_sequence(kinds)) todo();
    for (Token_Kind _ : kinds) {
        next();
    }
    return true;
}

Opt<Token> Parser::try_expect(Token_Kind kind)
{
    if (!equals(kind)) {
        return None;
    }
    next();
    return previous;
}

Opt<Token> Parser::try_expect_one_of(TList kinds)
{
    for (Token_Kind kind : kinds) {
        if (equals(kind)) {
            next();
            return previous;
        }
    }
    return None;
}

bool Parser::equals(Token_Kind kind)
{
    return current.kind == kind;
}

bool Parser::equals_sequence(TList kinds)
{
    usize count = kinds.end() - kinds.begin();
    for (usize n = 0; n < count; n++) {
        Token current       = tokens.peek(n);
        Token_Kind expected = kinds.begin()[n];
        if (current.kind != expected)
            return false;
    }
    return true;
}

// Returns true if End_Of_File is reached before any of the specified tokens is
// encountered.
bool Parser::skip_to_one_of(bool skip_after, TList kinds)
{
    while (!is_done()) {
        for (auto tok : kinds) {
            if (equals(tok)) {
                if (skip_after)
                    next();
                return true;
            }
        }
        next();
    }
    return false;
}

Sv Parser::slice_out(Locus locus)
{
    return content.substr(locus.first_byte, locus.length());
}

bool Parser::parse_name(Ast_Name *name)
{
    if (auto tok = try_expect(Identifier)) {
        name->value = slice_out(tok->locus);
        name->locus = tok->locus;
        return true;
    }
    return false;
}

Ast_Node *Parser::parse_statement()
{
    if (equals_sequence({Identifier, SEP_Colon})) {
        return parse_declaration(-1); // CHECK THIS.
    }

    if (equals(KW_If))         return parse_if_statement();
    if (equals(KW_For))        return parse_for_loop_statement();
    if (equals(KW_While))      return parse_while_loop_statement();
    if (equals(SEP_Lbrace))    return parse_block();
    if (equals(KW_Break))      return parse_break();
    if (equals(KW_Continue))   return parse_continue();
    if (equals(KW_Return))     return parse_return();

    if (can_begin_expression(current.kind, false)) {
        auto expr = parse_expression(false);
        expect(SEP_Semi_Colon);
        return expr;
    }

    compiler->report_error(current.locus, "Invalid grammar (expected a statement)", INVALID_TOKEN);
    skip_to_one_of(false, {KW_If, KW_For, KW_While, KW_Break, KW_Continue, SEP_Lbrace});
    return nullptr;
}

Ast_Node *Parser::parse_expression(bool is_strictly_typehint)
{
    // Check for lambda expression.
    if (!is_strictly_typehint and
        (equals_sequence({SEP_Lparen, SEP_Rparen}) or // ()...
         equals_sequence({SEP_Lparen, KW_Using}) or   // (using...
         equals_sequence(
             {SEP_Lparen, KW_Move, Identifier, SEP_Colon}) or // (move name:...
         equals_sequence({SEP_Lparen, KW_Move, KW_Using}) or  // (move using...
         equals_sequence({SEP_Lparen, Identifier, SEP_Colon}) // (name:...
         )) {
        return parse_lambda();
    }

    if (equals(KW_Struct)) return parse_struct_definition();

    // Todo : check for both struct and enum definitions.

    return parse_relational(is_strictly_typehint);
}

Ast_Node *Parser::parse_type_expression()
{
    return parse_expression(true);
}

Ast_Node *Parser::parse_type()
{
    if (auto tok = try_expect(OP_Star)) {
        bool is_const = false;
        if (try_expect(KW_Const)) is_const = true;
        auto inner = parse_type_expression();
        if (!inner) return nullptr;
        auto pointer = allocate<Ast_Pointer_Type>(allocator, Ast_Type{.tag = Ast_Type::Pointer});
        pointer->is_constant = is_const;
        pointer->inner = static_cast<Ast_Type*>(inner);
        return annotate_node(pointer, tok->locus.merge(inner->locus), AST_Type);
    }

    bool is_primitive = equals_one_of(
        {TK_Int, TK_Int8, TK_Int16, TK_Int32, TK_Int64, TK_Uint, TK_Uint8,
         TK_Uint16, TK_Uint32, TK_Uint64, TK_Void, TK_Bool, TK_String, TK_Float32, TK_Float64,
         TK_Usize, TK_Isize});

    if (is_primitive) {
        auto type = allocate<Ast_Primitive_Type>(allocator);
        auto tok  = next();

        Ast_Primitive_Type::Kind kind;

        switch (tok.kind) {
        case TK_Usize:
            kind = Ast_Primitive_Type::Usize;
            break;
        case TK_Isize:
            kind = Ast_Primitive_Type::Isize;
            break;
        case TK_Int:
            kind = Ast_Primitive_Type::Int32;
            break;
        case TK_Int8:
            kind = Ast_Primitive_Type::Int8;
            break;
        case TK_Int16:
            kind = Ast_Primitive_Type::Int16;
            break;
        case TK_Int32:
            kind = Ast_Primitive_Type::Int32;
            break;
        case TK_Int64:
            kind = Ast_Primitive_Type::Int64;
            break;
        case TK_Uint:
        case TK_Uint32:
            kind = Ast_Primitive_Type::Uint32;
            break;
        case TK_Uint8:
            kind = Ast_Primitive_Type::Uint8;
            break;
        case TK_Uint16:
            kind = Ast_Primitive_Type::Uint16;
            break;
        case TK_Uint64:
            kind = Ast_Primitive_Type::Uint64;
            break;
        case TK_Void:
            kind = Ast_Primitive_Type::Void;
            break;
        case TK_String:
            kind = Ast_Primitive_Type::String;
            break;
        case TK_Bool:
            kind = Ast_Primitive_Type::Bool;
            break;
        case TK_Float32:
            kind = Ast_Primitive_Type::Float32;
            break;
        default:
            todo();
        }

        type->kind = kind;
        type->tag  = Ast_Type::Primitive;
        return annotate_node(type, tok.locus, AST_Type);
    }

    todo();
}

bool expression_requires_terminator(Ast_Node *node)
{
    switch (node->kind) {
    case AST_Lambda:
    case AST_Struct_Definition:
    case AST_Enum_Definition:
        return false;
    default:
        return true;
    }
}

Ast_Node *Parser::parse_declaration(int option)
{
    assert(equals_sequence({Identifier, SEP_Colon}));
    auto decl = allocate<Ast_Declaration>(allocator);

    if (!parse_name(&decl->name))
        unreachablex(); // It is asserted that the current token is an
                       // identifier.
    next();            // skip `:`

    if (!equals_one_of({SEP_Colon, OP_Assign})) {
        decl->type = parse_type_expression();
        if (!decl->type) {
            if (skip_to_one_of(false, {SEP_Colon, OP_Assign, SEP_Semi_Colon}))
                return nullptr;
        }
    }

    if (equals_one_of({SEP_Colon, OP_Assign})) {
        auto tok = next();
        if (tok.kind == SEP_Colon) {
            decl->flags |= DECL_IS_CONSTANT;
        }
        decl->expression = parse_expression(false);
        if (option == PARSE_OUT_ARG_DECL) {
            compiler->report_error(decl->expression->locus, "An out argument may not recieve an initializer (it doesn't make sense)");
        }
    } else if (decl->type == NULL) {
        // If the declaration was not explicitly typed and we also don't get an
        // initializer, This is a malformed declaration.
        //
        // Except it is an out argument, to which we need no type annotation or initializer;
        if (option != PARSE_OUT_ARG_DECL) {
            compiler->report_error(
                decl->name.locus,
                "No type annotation was provided and is missing an initializer",
                MALFORMED_DECL);
            if (skip_to_one_of(true, {SEP_Semi_Colon})) return nullptr;
        }
    }

    bool must_expect_semi_colon = true;

    if (decl->expression) {
        must_expect_semi_colon =
            expression_requires_terminator(decl->expression);
    }

    if (must_expect_semi_colon and (option != PARSE_LAMBDA_PARAM_DECL and option != PARSE_OUT_ARG_DECL)) {
        if (!try_expect(SEP_Semi_Colon)) {
            compiler->report_error(current.locus,
                                   "Expected a `;` to end this declaration",
                                   MALFORMED_DECL);
            return nullptr;
        }
    }

    return annotate_node(decl, decl->name.locus.merge(previous.locus),
                         AST_Declaration);
}

Ast_Operator get_operator_from_token(Token_Kind kind)
{
    switch (kind) {
    case OP_Add:      return Ast_Operator::Add;
    case OP_Sub:      return Ast_Operator::Sub;
    case OP_Star:     return Ast_Operator::Star;
    case OP_Slash:    return Ast_Operator::Div;
    case OP_Equals:   return Ast_Operator::Equals;
    case OP_Assign:   return Ast_Operator::Assign;
    case OP_Less:     return Ast_Operator::Less;
    case OP_Greater:  return Ast_Operator::Greater;
    default:
        todo();
    }
}

bool can_begin_expression(Token_Kind kind, bool include_types)
{
    switch (kind) {
    case Identifier:
    case LIT_Integer:
    case LIT_Float:
    case LIT_String:
    case LIT_Cstring:
    case OP_Bang:
        return true;
    default: if (include_types) return can_begin_type_expression(kind); else return false;
    }
}

bool can_begin_type_expression(Token_Kind kind)
{
    switch (kind) {
    case SEP_Lbracket:
        return true;
    case TK_Int:
    case TK_Int8:
    case TK_Int16:
    case TK_Int32:
    case TK_Int64:
    case TK_Uint8:
    case TK_Uint16:
    case TK_Uint32:
    case TK_Uint64:
    case TK_Void:
    case TK_Bool:
    case TK_String:
    case TK_Float32:
    case TK_Float64:
    case TK_Usize:
    case TK_Isize:
    case OP_Star:       return true;
    default:
        return false;
    }
}

Ast_Node *Parser::parse_block()
{
    assert(current.kind == SEP_Lbrace);
    auto block = allocate<Ast_Block>(allocator, allocator);
    auto begin = next().locus;

    block->body = {allocator};
    while (!is_done() and !equals(SEP_Rbrace)) {
        auto stmt = parse_statement();
        if (!stmt) {
            if (skip_to_one_of(true, {SEP_Semi_Colon, SEP_Lbrace}))
                return nullptr;
            continue;
        }
        block->body.append(stmt);
    }
    expect(SEP_Rbrace);
    return annotate_node(block, begin.merge(previous.locus), AST_Block);
}

// Grammar:
//
// if_statement =
//           'if', expression, statement, { 'else', 'if', expression, statement }, ['else', statement ]
//            ;
Ast_Node *Parser::parse_if_statement()
{
    const auto parse_header = [&] (Ast_If_Header &header) {
        header.condition = parse_expression(false);
        if (!header.condition) return false;
        header.statement = parse_statement();
        if (!header.statement) return false;
        return true;
    };

    assert(current.kind == KW_If);
    auto begin = next().locus;

    auto if_stmt = allocate<Ast_If>(allocator, allocator);
    if (!parse_header(if_stmt->then)) {
        return nullptr;
    }

    while (try_expect_sequence({KW_Else, KW_If})) {
        Ast_If_Header header{};
        if (!parse_header(header)) return nullptr;
        if_stmt->branches.append(header);
    }

    if (try_expect(KW_Else)) {
        if_stmt->else_ = parse_statement();
        if (!if_stmt->else_) return nullptr;
    }
    return annotate_node(if_stmt, begin.merge(previous.locus), AST_If);
}

Opt<String> unescape_string_literal(Parser *p, Sv string, Locus locus)
{
    String new_string = String::build(p->allocator, "");
    for (usize n = 0; n < string.length(); n++) {
        if (string[n] == '\\') {
            if (n > string.length()) {
                p->compiler->report_error(locus, "Invalid escape sequence in string literal", INVALID_TOKEN);
                return None;
            }
            char chr = string[++n];
            switch (chr) {
            case 'n': new_string.append_fmt("\n"); break;
            case 'b': new_string.append_fmt("\b"); break;
            case 'r': new_string.append_fmt("\r"); break;
            case 't': new_string.append_fmt("\t"); break;
            case '0': new_string.append_bytes(reinterpret_cast<const uint8*>("\0"), 1); break;
            case '\\': new_string.append_fmt("\\"); break;
            case '"': new_string.append_fmt("\""); break;
            default:
                p->compiler->report_error(
                    locus,
                    String::build(p->allocator, "Invalid escape sequence in string literal `\\%c`", chr).data(),
                    INVALID_TOKEN);
                return None;
            }
            continue;
        } else {
            new_string.append_fmt("%c", string[n]);
        }
    }
    return new_string;
}

Ast_Node *Parser::parse_primary(bool is_strictly_typehint)
{
    if (equals(LIT_Integer) and !is_strictly_typehint) {
        auto tok  = next();
        auto view = slice_out(tok.locus);
        if (tok.base == 8)
            MINI_TODO("handle base 8 integers");

        char *str = view.to_string(allocator);
        defer
        {
            MINI_FREE(allocator, str);
        };
        int64 value = std::strtoll(str, nullptr, tok.base);
        auto number = allocate<Ast_Number>(
            allocator, Ast_Node{.kind = AST_Number, .locus = tok.locus});
        number->is_floating_point = false;
        number->int_value         = value;
        return number;
    }

    if (equals(LIT_String) and !is_strictly_typehint) {
        auto tok = next();
        auto view = slice_out(tok.locus);
        view = view.substr(1, view.length() - 2); // strip the "..."
        auto string = allocate<Ast_String>(
            allocator, Ast_Node{.kind = AST_String, .locus = tok.locus});
        if (auto s = unescape_string_literal(this, view, tok.locus)) {
            string->value = *s;
        } else {
            return nullptr;
        }
        return string;
    }

    if (equals(Identifier)) {
        auto tok = next();
        auto view = slice_out(tok.locus);
        auto ident = allocate<Ast_Identifier>(
            allocator, Ast_Node{.kind = AST_Identifier, .locus = tok.locus});
        ident->value = view;
        return ident;
    }

    if (equals_one_of({LIT_True, LIT_False})) {
        auto tok = next();
        bool value = tok.kind == LIT_True;
        auto boolean = allocate<Ast_Boolean>(
            allocator, Ast_Node{.kind = AST_Boolean, .locus = tok.locus});
        boolean->value = value;
        return boolean;
    }

    if (equals_sequence({SEP_Dot, SEP_Lbrace})) return parse_compound_literal();

    if (equals(OP_Bang)) {
        if (auto opt = parse_possible_directive()) {
            auto dir = *opt;
            if (dir.value == "link_library") {
                auto library_name = parse_expression(false);
                if (!library_name) {
                    skip_to_one_of(false, {SEP_Semi_Colon});
                    return nullptr;
                }
                auto dir = allocate<Ast_Directive_Link_Library>(allocator);
                dir->name = library_name;
                return annotate_node(dir, dir->locus.merge(library_name->locus), AST_Directive_Link_Library);
            } else {
                compiler->report_error(dir.locus, "Unknown directive");
                return nullptr;
            }
            todo();
        }
        compiler->report_error(current.locus, "Expected a top-level directive");
        return nullptr;
    }

    if (auto tok = try_expect(SEP_Lparen)) {
        auto inner = parse_expression(is_strictly_typehint);
        expect(SEP_Rparen);
        inner->locus = tok->locus.merge(inner->locus);
        return inner;
    }

    if (can_begin_type_expression(current.kind)) {
        return parse_type();
    }

    compiler->report_error(current.locus, "Invalid grammar (expected a primary expression)", INVALID_TOKEN);
    return nullptr;
}

Ast_Node *Parser::parse_dereference(bool is_strictly_typehint)
{
    auto base = parse_primary(is_strictly_typehint);
    if (is_strictly_typehint or !base) return base;
    while(auto tok = try_expect(OP_Caret)) {
        base = annotate_node(
            allocate<Ast_Dereference>(allocator, Ast_Dereference{.value=base}),
            base->locus.merge(tok->locus),
            AST_Dereference);
    }
    return base;
}

Ast_Node *Parser::parse_postfix(bool is_strictly_typehint)
{
    auto base = parse_dereference(is_strictly_typehint);
    while (true) {
        if (auto tok = try_expect(SEP_Lparen)) {
            auto fcall = allocate<Ast_Function_Call>(allocator, Ast_Function_Call{.callee=base, .args={allocator}});
            fcall->kind = AST_Function_Call;
            while (!is_done() and !equals(SEP_Rparen)) {
                Ast_Function_Call_Arg arg{};
                if (auto tok = try_expect(KW_Out)) {
                    arg.kind = CALL_ARG_OUT;
                    arg.value = parse_declaration(PARSE_OUT_ARG_DECL);
                    if (!arg.value) return nullptr;
                } else {
                    arg.kind = CALL_ARG_POSITIONAL;
                    if (equals_sequence({Identifier, OP_Assign})) {
                        arg.kind = CALL_ARG_NAMED;
                        assert(parse_name(&arg.name));
                        next();
                    }
                    arg.value = parse_expression(false);
                    if (!arg.value) return nullptr;
                }
                fcall->args.append(arg);
                if (try_expect(SEP_Comma)) continue;
                break;
            }
            expect(SEP_Rparen);
            fcall->locus = base->locus.merge(previous.locus);
            base = fcall;
            continue;
        } else if (equals_sequence({SEP_Dot, SEP_Lbrace})) {
            auto struct_lit_node = parse_compound_literal();
            if (!struct_lit_node) return nullptr;
            auto struct_lit = static_cast<Ast_Struct_Literal*>(struct_lit_node);
            struct_lit->struct_type = base;
            struct_lit->locus = base->locus.merge(struct_lit->locus);
            return struct_lit;
        } else if (auto tok = try_expect(SEP_Dot)) {
            auto binary = allocate<Ast_Binary>(allocator, Ast_Binary{.op = Ast_Operator::Member_Access});
            auto member = parse_primary(false);
            if (!member) return nullptr;
            binary->kind = AST_Binary;
            binary->left = base;
            binary->right = member;
            binary->locus = base->locus.merge(member->locus);
            base = binary;
            continue;
        }
        break;
    }

    return base;
}

Ast_Node *Parser::parse_unary(bool is_strictly_typehint)
{
    if (equals(OP_Star)) {
        if (is_strictly_typehint) return parse_type();
        auto begin = next().locus; // *
        bool is_constant = try_expect(KW_Const).has_value();
        auto value = parse_unary(false);
        if (!value) return nullptr;
        return annotate_node(
            allocate<Ast_Address_Of>(allocator, Ast_Address_Of{.is_constant=is_constant,.value=value}),
            begin.merge(previous.locus),
            AST_Address_Of);
    }

    if (auto tok = try_expect(OP_Not)) {
        auto expression = parse_relational(false);
        if (!expression) return expression;
        auto unary = allocate<Ast_Unary>(allocator, Ast_Node{.kind = AST_Unary, .locus = tok->locus.merge(expression->locus)});
        unary->expr = expression;
        unary->op   = Ast_Operator::Not;
        return unary;
    }

    return parse_postfix(is_strictly_typehint);
}

Ast_Node *Parser::parse_assignement(bool is_strictly_typehint)
{
    auto left = parse_term(is_strictly_typehint);
    if (is_strictly_typehint)
        return left;

    while (equals_one_of({OP_Assign})) {
        auto op     = get_operator_from_token(next().kind);
        auto right  = parse_relational(false);
        auto binary = allocate<Ast_Binary>(
            allocator, Ast_Node{.kind = AST_Binary, .locus = left->locus.merge(right->locus)});
        binary->left  = left;
        binary->right = right;
        binary->op    = op;
        left          = binary;
    }

    return left;
}

Ast_Node *Parser::parse_factor(bool is_strictly_typehint)
{
    auto left = parse_unary(is_strictly_typehint);
    if (is_strictly_typehint)
        return left;
    while (equals_one_of({OP_Star, OP_Slash})) {
        auto op     = get_operator_from_token(next().kind);
        auto right  = parse_unary(false);
        auto binary = allocate<Ast_Binary>(
            allocator, Ast_Node{.kind = AST_Binary, .locus = left->locus.merge(right->locus)});
        binary->left  = left;
        binary->right = right;
        binary->op    = op;
        left          = binary;
    }

    return left;
}

Ast_Node *Parser::parse_term(bool is_strictly_typehint)
{
    auto left = parse_factor(is_strictly_typehint);
    if (is_strictly_typehint)
        return left;

    while (equals_one_of({OP_Add, OP_Sub})) {
        auto op     = get_operator_from_token(next().kind);
        auto right  = parse_factor(false);
        auto binary = allocate<Ast_Binary>(
            allocator, Ast_Node{.kind = AST_Binary, .locus = left->locus.merge(right->locus)});
        binary->left  = left;
        binary->right = right;
        binary->op    = op;
        left          = binary;
    }
    return left;
}

Ast_Node *Parser::parse_comparison(bool is_strictly_typehint)
{
    auto left = parse_assignement(is_strictly_typehint);
    if (is_strictly_typehint)
        return left;

    while (equals_one_of(
        {OP_Greater, OP_Greater_Equals, OP_Less, OP_Less_Equals})) {
        auto op     = get_operator_from_token(next().kind);
        auto right  = parse_assignement(false);
        auto binary = allocate<Ast_Binary>(
            allocator, Ast_Node{.kind=AST_Binary, .locus = left->locus.merge(right->locus)});
        binary->left  = left;
        binary->right = right;
        binary->op    = op;
        left          = binary;
    }

    return left;
}

Ast_Node *Parser::parse_relational(bool is_strictly_typehint)
{
    auto left = parse_comparison(is_strictly_typehint);
    if (is_strictly_typehint)
        return left;

    while (equals_one_of({OP_Equals, OP_Not_Equals})) {
        auto op     = get_operator_from_token(next().kind);
        auto right  = parse_comparison(false);
        auto binary = allocate<Ast_Binary>(
            allocator, Ast_Node{.kind = AST_Binary, .locus = left->locus.merge(right->locus)});
        binary->left  = left;
        binary->right = right;
        binary->op    = op;
        left          = binary;
    }

    return left;
}

bool Parser::parse_lambda_prototype(Ast_Lambda_Prototype *prototype,
                                    bool is_struct_prot)
{
    assert(prototype);
    if (!expect(SEP_Lparen))
        return false;

    prototype->parameters = {allocator};

    while (!is_done() and !equals(SEP_Rparen)) {
        bool is_move = try_expect(KW_Move).has_value();

        if (equals_sequence({Identifier, SEP_Vararg})) {
            next();
            next();
            prototype->flags |= LAMBDA_IS_VARIADIC;
            break;
        }

        auto parameter =
            static_cast<Ast_Declaration *>(parse_declaration(PARSE_LAMBDA_PARAM_DECL));
        if (!parameter)
            return false;
        if (!is_move)
            parameter->flags |= DECL_CONTAINS_MOVE;

        prototype->parameters.append(parameter);
        if (try_expect(SEP_Comma))
            continue;
        break;
    }

    if (!expect(SEP_Rparen)) {
        return false;
    }

    if (!is_struct_prot and try_expect(SEP_Arrow)) {
        prototype->return_type = parse_type_expression();
        if (!prototype->return_type)
            return false;
    }

    return true;
}

Opt<Ast_Name> Parser::parse_possible_directive()
{
    if (auto tok = try_expect(OP_Bang)) {
        Ast_Name name;
        if (parse_name(&name)) {
            name.locus = tok->locus.merge(name.locus);
            return name;
        }
        compiler->report_error(current.locus, "Expected a name after `!` directive sigil. (In Bon, `!` does not mean 'not', it begins a directive)");
        return None;
    }
    return None;
}

bool Parser::parse_lambda_attributes(Ast_Lambda *lambda)
{
    while (!is_done()) {
        if (auto directive = parse_possible_directive()) {
            if (directive->value == "external") {
                lambda->prototype.flags |= LAMBDA_IS_EXTERNAL;
            } else if (directive->value == "inline") {
                if (lambda->prototype.flags & LAMBDA_IS_NO_INLINE) {
                    compiler->report_error(directive->locus, "Lambda cannot have `!inline` and `!no_inline` simultaneously");
                    return false;
                }
                lambda->prototype.flags |= LAMBDA_IS_INLINE;
            } else if (directive->value == "no_inline") {
                if (lambda->prototype.flags & LAMBDA_IS_INLINE) {
                    compiler->report_error(directive->locus, "Lambda cannot have `!inline` and `!no_inline` simultaneously");
                    return false;
                }
                lambda->prototype.flags |= LAMBDA_IS_NO_INLINE;
            } else {
                compiler->report_error(directive->locus, "Invalid lambda directive");
                return false;
            }
        }
        break;
    }
    return true;
}

Ast_Node *Parser::parse_lambda()
{
    auto lambda = allocate<Ast_Lambda>(allocator, allocator);
    auto begin  = current.locus;

    if (!parse_lambda_prototype(&lambda->prototype, false)) {
        if (skip_to_one_of(false, {SEP_Lbrace}))
            return nullptr;
    }

    if (!parse_lambda_attributes(lambda)) return nullptr;

    if (equals(SEP_Lbrace)) {
        lambda->body = parse_block();
        if (!lambda->body)
            return nullptr;
    } else if (try_expect(SEP_Semi_Colon)) {
        lambda->body = nullptr;
    }

    return annotate_node(lambda, begin.merge(previous.locus), AST_Lambda);
}


Ast_Node *Parser::parse_struct_definition()
{
    auto struct_def = allocate<Ast_Struct_Definition>(allocator, allocator);
    auto begin = next().locus; // skip `struct`.

    if (equals(SEP_Lparen) and !parse_lambda_prototype(&struct_def->prototype, true)) {
        if (skip_to_one_of(false, {SEP_Lbrace})) return nullptr;
    }

    if (expect(SEP_Lbrace)) {
        while (!is_done() and !equals(SEP_Rbrace)) {
            auto stmt = parse_statement();
            if (!stmt) {
                if (skip_to_one_of(true, {SEP_Rbrace})) return nullptr;
            }

            if (stmt->kind != AST_Declaration) {
                compiler->report_error(stmt->locus, "Expected a declaration here");
            }

            auto decl = static_cast<Ast_Declaration*>(stmt);
            struct_def->fields.append(decl);
        }
        expect(SEP_Rbrace);
        return annotate_node(struct_def, begin.merge(previous.locus), AST_Struct_Definition);
    }
    return nullptr;
}

Ast_Node *Parser::parse_compound_literal()
{
    assert(equals_sequence({SEP_Dot, SEP_Lbrace}));
    auto begin = next().locus; // .
    next(); // {

    auto struct_lit = allocate<Ast_Struct_Literal>(allocator, Ast_Struct_Literal{
        .fields = {allocator}
    });
    while (!is_done() and !equals(SEP_Rbrace)) {
        if (!equals_sequence({Identifier, OP_Assign})) {
            compiler->report_error(current.locus,
                "Expected a series of `name =` in the compound literal");
            if (skip_to_one_of(true, {SEP_Rbrace})) return nullptr;
            break;
        }

        auto name = Ast_Name{slice_out(next().locus), previous.locus}; // the identifier
        next();
        auto initializer = parse_expression(false);
        if (!initializer) {
            if (skip_to_one_of(true, {SEP_Rbrace})) return nullptr;
            break;
        }

        struct_lit->fields.append({.field_name = name, .expression = initializer});
        if (!try_expect(SEP_Semi_Colon)) break;
    }
    expect(SEP_Rbrace);
    return annotate_node(struct_lit, begin.merge(previous.locus), AST_Struct_Literal);
}

Ast_Node *Parser::parse_for_loop_statement()
{
    assert(equals(KW_For));
    auto begin = next().locus; // for

    auto for_loop = allocate<Ast_For_Loop>(allocator, allocator);
    assert(for_loop);

    for_loop->begin = parse_expression(false);
    if (!for_loop->begin) todo();

    if (!expect(SEP_Slice)) todo();
    if (try_expect(OP_Assign)) for_loop->flags |= FOR_RANGE_IS_INCLUSIVE;

    for_loop->end = parse_expression(false);
    if (!for_loop->end) todo();

    if (try_expect(SEP_Bar)) {
        for_loop->decl = static_cast<Ast_Declaration*>(parse_declaration(PARSE_LAMBDA_PARAM_DECL));
        if (!for_loop->decl) todo();
        if (!expect(SEP_Bar)) todo();
    } else {
        auto decl = allocate<Ast_Declaration>(allocator, Ast_Node{.kind=AST_Declaration});
        decl->name = {"it", begin};
        decl->expression = nullptr;
        decl->locus = begin;
        for_loop->decl = decl;
    }

    for_loop->statement = parse_statement();
    if (!for_loop->statement) todo();

    return annotate_node(for_loop, begin.merge(previous.locus), AST_For);
}

Ast_Node *Parser::parse_while_loop_statement()
{
    assert(equals(KW_While));
    auto begin = next().locus; // while

    auto while_loop = allocate<Ast_While_Loop>(allocator, allocator);

    while_loop->condition = parse_expression(false);
    if (!while_loop->condition) todo();

    while_loop->statement = parse_statement();
    if (!while_loop->statement) todo();

    return annotate_node(while_loop, begin.merge(previous.locus), AST_While);
}

Ast_Node *Parser::parse_break()
{
    assert(equals(KW_Break));
    auto begin = next().locus; // break;
    expect(SEP_Semi_Colon);
    return annotate_node(
        allocate<Ast_Break>(allocator),
        begin.merge(previous.locus),
        AST_Break);
}

Ast_Node *Parser::parse_continue()
{
    assert(equals(KW_Continue));
    auto begin = next().locus; // continue;
    expect(SEP_Semi_Colon);
    return annotate_node(
        allocate<Ast_Continue>(allocator),
        begin.merge(previous.locus),
        AST_Continue);
}

Ast_Node *Parser::parse_return()
{
    assert(equals(KW_Return));
    auto begin = next().locus; // return;
    auto ret = allocate<Ast_Return>(allocator);
    if (!equals(SEP_Semi_Colon)) {
        ret->value = parse_expression(false);
        if (!ret->value) {
            skip_to_one_of(true, {SEP_Semi_Colon});
            return nullptr;
        }
    }
    expect(SEP_Semi_Colon);
    return annotate_node(
        ret,
        begin.merge(previous.locus),
        AST_Return);
}
