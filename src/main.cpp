#include <mini.c/bulk_allocator.h>
#include <mini.c/default_allocator.h>
#include <stdio.h>
#include <unistd.h>

#include "compiler.hpp"
#include "misc/misc.hpp"

struct Compile_Command {
    Sv input_path  = "";
    Sv output_path = "a.out";

    bool check_only = false;
    bool emit_c_file = false;
    bool run_executable = false;

    static Compile_Command parse(int argc, char **argv)
    {
        Compile_Command cmd = {};

        int counter = 1;

        while (counter < argc) {
            Sv arg = argv[counter++];
            if (arg.begins_with("-")) {
                auto flag = arg.substr(1, arg.length() - 1);
                if (flag == "-check") {
                    cmd.check_only = true;
                    continue;
                } else if (flag == "emit-c") {
                    cmd.emit_c_file = true;
                    continue;
                } else if (flag == "o" or flag == "-out") {
                    if (counter >= argc) {
                        fprintf(stderr, "ERROR: expected argument for `%.*s`", SV(arg));
                        exit(1);
                    }
                    cmd.output_path = argv[counter++];
                    continue;
                } else if (flag == "run") {
                    cmd.run_executable = true;
                    continue;
                }
                unreachablex();
            } else {
                if (cmd.input_path == "") {
                    cmd.input_path = arg;
                } else {
                    fprintf(stderr, "ERROR: unknown argument `%.*s`\n",
                            SV(arg));
                    exit(1);
                }
            }
        }

        if (cmd.input_path == "") {
            fprintf(stderr, "ERROR: no input file was provided!\n");
            exit(1);
        }

        return cmd;
    }
};

void append_libraries(Compiler_Context *compiler, String *command)
{
    for (auto name : compiler->need_to_link_libraries.iter()) {
        command->append_fmt(" -l%.*s", SV(name));
    }
}

int main(int argc, char **argv)
{
    auto bulk_allocator = mini_bka_create(mini_default_allocator());
    defer
    {
        mini_bka_destroy(&bulk_allocator);
    };

    auto allocator = mini_bka_allocator(&bulk_allocator);
    auto cmd       = Compile_Command::parse(argc, argv);

    auto compiler = Compiler_Context(allocator, Target::native());
    if (auto program = compiler.compile(
            String::build(allocator, "%.*s", SV(cmd.input_path)))) {
        unused(program);
        if (cmd.check_only) return 0;
        auto output = compiler.machine.serialize_to_c();
        //printf("OUTPUT:\n%s", output.data());
        if (cmd.emit_c_file) {
            FILE *file = fopen(cmd.output_path.data(), "wb");
            fwrite(output.data(), output.count(), sizeof(char), file);
            printf("INFO: wrote c-file to `%.*s`\n", SV(cmd.output_path));
        } else {
            char buffer[] = "/tmp/bonc-XXXXXX";
            int fd = mkstemp(buffer);
            write(fd, output.data(), sizeof(char) * output.count());
            close(fd);
            printf("INFO: wrote output to tmpfile `%s`\n", buffer);
            auto command = String::build(allocator, "cc -xc++ %s -o %.*s -w -g", buffer, SV(cmd.output_path));
            append_libraries(&compiler, &command);
            if (system(command.data())) {
                fprintf(stderr, "ERROR: %s\n", command.data());
                return 1;
            }
            printf("INFO: generated binary at `%.*s`\n", SV(cmd.output_path));
            if (cmd.run_executable) {
                command.clear();
                command.append_fmt("./%.*s", SV(cmd.output_path));
                printf("INFO: running executable `%s`\n", command.data());
                if (system(command.data())) {
                    fprintf(stderr, "ERROR: %s\n", command.data());
                    return 1;
                }
            }
        }
    }

    if (!compiler.diagnostics.is_empty()) {
        for (auto diag : compiler.diagnostics.buffer.iter()) {
            diag.report(&compiler.sources, stderr);
        }
        return 1;
    }
    return 0;
}
