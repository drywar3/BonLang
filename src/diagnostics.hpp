#pragma once

#include "misc/misc.hpp"

#include "diag_code.hpp"
#include "parser/locus.hpp"
#include "source.hpp"

enum Diag_Code : int {
    NO_CODE = 0,
    _FIRST  = 100,

    UNEXPECTED_CHAR,
    INVALID_CHAR_LITERAL,

    UNDEFINED_SYMBOL,
    SYMBOL_REDECL,
    SYMBOL_KIND_MISMATCH,
    TYPE_MISMATCH,
    CYCLIC_DEP,
    NON_CONST_GLOB_EXPR,

    INVALID_TOKEN,
    CONSTANT_DECL_NOT_INIT,
    VARARG_NOT_END_PARAMS,
    DUP_ANNOTATION,
    MALFORMED_DECL,
};

static inline const char *get_code_message(Diag_Code code)
{
    switch (code) {
    case NO_CODE:
        return "_";
    case _FIRST:
        return "...";

    case UNEXPECTED_CHAR:
        return "Unexpected character";
    case INVALID_CHAR_LITERAL:
        return "Invalid character literal";

    case UNDEFINED_SYMBOL:
        return "Undefined symbol";
    case SYMBOL_REDECL:
        return "Redefinition of symbol";
    case SYMBOL_KIND_MISMATCH:
        return "Redefinition of symbol as another kind";
    case TYPE_MISMATCH:
        return "Type mismatch";
    case CYCLIC_DEP:
        return "Cyclic Dependency";
    case NON_CONST_GLOB_EXPR:
        return "Non-constant global expression";

    case INVALID_TOKEN:
        return "Invalid token";
    case CONSTANT_DECL_NOT_INIT:
        return "Missing constant initializer";
    case VARARG_NOT_END_PARAMS:
        return "Variadic indicator did not end parameter list";
    case DUP_ANNOTATION:
        return "Duplicate annotation";

    case MALFORMED_DECL:
        return "Malformed Declaration";
    default:
        todo();
    }
}

enum struct Severity {
    Error,
    Warning,
    Note,
};

static inline const char *sevstr(Severity s)
{
    switch (s) {
    case Severity::Error:
        return "error";
    case Severity::Warning:
        return "warning";
    case Severity::Note:
        return "note";
    default:
        todo();
    }
}

struct Diagnostic {
    Diag_Code code;
    Locus locus;
    Sv message;
    Severity severity;

    Diagnostic(Severity severity, Locus locus, Sv message);

    static Diagnostic Error(Locus locus, Sv message);
    static Diagnostic Warning(Locus locus, Sv message);
    static Diagnostic Note(Locus locus, Sv message);

    Diagnostic with_code(int code);

    void report(const Source_Manager *sm, FILE *out);
};

struct Diagnostic_Pool {
    Arr<Diagnostic> buffer;
    usize w_count = 0, e_count = 0;
    usize w_max, e_max;

    Diagnostic_Pool(Allocator allocator, usize w_max, usize e_max);

    void report(Severity severity, Locus locus, const char *message);
    void report(Diagnostic diagnostic);

    bool has_errors() const;
    bool has_reached_max_errors() const;
    bool is_empty() const;
};
