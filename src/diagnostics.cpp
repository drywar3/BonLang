#include "diagnostics.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#include <io.h>
#define MINI_ISATTY(f) _isatty(_fileno(f))
#else
#include <unistd.h>
#define MINI_ISATTY(f) isatty(fileno(f))
#endif

constexpr auto CONTEXT_LINES = 4;

Diagnostic::Diagnostic(Severity severity, Locus locus, Sv message)
    : locus(locus), message(message), severity(severity)
{
}

Diagnostic Diagnostic::Error(Locus locus, Sv message)
{
    return Diagnostic(Severity::Error, locus, message);
}

Diagnostic Diagnostic::Warning(Locus locus, Sv message)
{
    return Diagnostic(Severity::Warning, locus, message);
}

Diagnostic Diagnostic::Note(Locus locus, Sv message)
{
    return Diagnostic(Severity::Note, locus, message);
}

Diagnostic Diagnostic::with_code(int code)
{
    this->code = Diag_Code(code);
    return *this;
}

static Sv source_file_get_line(const Source_File *file, usize line_idx)
{
    const usize line_count = file->line_starts.count();
    if (line_idx >= line_count) {
        return "";
    }

    const usize total = file->content.count();
    const usize start = file->line_starts[line_idx];
    if (start >= total) {
        return "";
    }

    usize end =
        (line_idx + 1 < line_count) ? file->line_starts[line_idx + 1] : total;
    if (end > total) {
        end = total;
    }
    if (end > start && file->content[end - 1] == '\n') {
        --end;
    }
    if (end > start && file->content[end - 1] == '\r') {
        --end;
    }
    return Sv(&file->content[start], end - start);
}

void print_line(Sv line, Locus locus, FILE *out)
{
    for (usize n = 0; n < line.length(); n++) {
        if (n >= locus.begin - 1) {
            fprintf(out, "\033[0;31m");
        }

        if (n >= locus.end - 1) {
            fprintf(out, "\033[0m");
        }

        fprintf(out, "%c", line[n]);
    }
    fprintf(out, "\033[0m");
}

void Diagnostic::report(const Source_Manager *sm, FILE *out)
{
    usize context_lines     = CONTEXT_LINES;
    const Source_File *file = sm->get_source(locus.source_id);
    fprintf(out, "%s:%zu:%zu: %s[%.3d]: %s\n", file->path.data(), locus.line,
            locus.begin, sevstr(severity), code, get_code_message(code));
    if (severity == Severity::Note)
        context_lines = 1;

    if (severity != Severity::Note)
        fprintf(out, "\033[1mWhat happened\033[0m:\n");
    fprintf(out, "   \033[0;33m%.*s.\n\033[0m", SVARG(message.base()));
    if (severity != Severity::Note)
        fprintf(out, "\n\033[1mCode Snippet\033[0m:\n");

    usize gutter = 1;
    // Cleanup: Copied from old code that uses labels. no longer need to do this
    // since diagnostic can only point to one location.
    for (usize temp = locus.line; temp >= 10; temp /= 10) {
        gutter++;
    }

    fprintf(out, " %*c |\n", (int)gutter, ' ');

    // print context lines
    for (usize n = context_lines; n > 0; n--) {
        int line_no = locus.line - n;
        if (line_no > 0) {
            Sv line = source_file_get_line(file, line_no - 1);
            fprintf(out, " %*d | %.*s\n", (int)gutter, line_no,
                    SVARG(line.base()));
        }
    }

    Sv line = source_file_get_line(file, locus.line - 1);
    fprintf(out, " %.*zu | ", (int)gutter, locus.line);
    print_line(line, locus, out);
    fprintf(out, "\n");
    if (severity == Severity::Note)
        fprintf(out, " %*c |\n", (int)gutter, ' ');

    fprintf(out, "\n");
}

Diagnostic_Pool::Diagnostic_Pool(Allocator allocator, usize w_max, usize e_max)
    : buffer(allocator), w_max(w_max), e_max(e_max)
{
}

void Diagnostic_Pool::report(Severity severity, Locus locus,
                             const char *message)
{
    report(Diagnostic(severity, locus, message));
}

void Diagnostic_Pool::report(Diagnostic diagnostic)
{
    switch (diagnostic.severity) {
    case Severity::Error:
        if (e_count >= e_max) {
            return;
        }
        ++e_count;
        break;
    case Severity::Warning:
        if (w_count >= w_max) {
            return;
        }
        ++w_count;
        break;
    case Severity::Note:
        break;
    }
    buffer.append(std::move(diagnostic));
}

bool Diagnostic_Pool::has_errors() const
{
    return e_count > 0;
}

bool Diagnostic_Pool::is_empty() const
{
    return buffer.count() == 0;
}

bool Diagnostic_Pool::has_reached_max_errors() const
{
    return e_count >= e_max;
}
