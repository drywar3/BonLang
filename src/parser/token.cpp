#include "parser/token.hpp"

const char *token_to_string(Token_Kind kind)
{
    switch (kind) {
    case KW_Const:  return "const";
    case KW_If:     return "if";
    case KW_Else:   return "else";
    case KW_Return: return "return";
    case KW_Struct: return "struct";
    case KW_For:    return "for";
    case KW_Break:  return "break";

    case TK_Int:      return "int";
    case TK_Float32:  return "float";

    case SEP_Lbrace:       return "{";
    case SEP_Rbrace:       return "}";
    case SEP_Lparen:       return "(";
    case SEP_Rparen:       return ")";
    case SEP_Lbracket:     return "[";
    case SEP_Rbracket:     return "]";
    case SEP_Semi_Colon:   return ";";
    case SEP_Colon:        return ":";
    case SEP_Comma:        return ",";
    case SEP_Vararg:       return "...";
    case SEP_Bar:          return "|";
    case SEP_Slice:        return "..";
    case SEP_Arrow:        return "->";
    case SEP_Dot:          return ".";

    case OP_Star:    return "*";
    case OP_Assign:  return "=";
    case OP_Bang:    return "not";
    case OP_Caret:   return "^";

    case LIT_True:    return "true";
    case LIT_False:   return "false";
    case LIT_Integer: return "integer";
    case LIT_String:  return "string literal";
    case LIT_Cstring: return "cstring literal";

    case End_Of_File: return "**eof**";
    case Identifier:  return "identifier";
    default:          MINI_UNREACHABLE("%d", kind);
    }
}
