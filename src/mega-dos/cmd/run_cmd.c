/* 
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/


#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <machine.h>

#include "micromon.h"
#include "env.h"

/*
 * Load a big-endian m68k ELF executable from a file and run it. The
 * program gets argv[0] = <file>, followed by any further arguments.
 *
 *     run [-a <address>|-a any] <file> [<args> ...]
 *
 * -a loads it at an address (the lowest of its segments), or anywhere
 * there's room: it must have been linked with its relocations kept (-q).
 * Without -a it goes where it was linked, or anywhere if that isn't free.
 */
void handle_run_command(int argc, char *argv[]) {
    uint32_t entry;
    uint32_t where = LOAD_DEFAULT;
    int fd;
    int res;
    int first = 1;

    if ((argc >= 3) && (strcmp(argv[1], "-a") == 0)) {
        if (strcmp(argv[2], "any") == 0) {
            where = LOAD_ANYWHERE;
        }
        else {
            long val;
            int error_pos;

            if (expr_evaluate(argv[2], &val, &error_pos) != EXPR_OK) {
                command_failed();
                printk("run: '%s' isn't an address\n", argv[2]);
                return;
            }
            where = (uint32_t)val;
        }
        first = 3;
    }

    if (argc <= first) {
        command_failed();
        printk("usage: run [-a <address>|-a any] <file> [<args> ...]\n");
        return;
    }

    // From a program's system(): run it as spawnv() would, and come back
    if (program_running == YES) {
        char *pargv[MAX_ARGS + 1];
        int n = 0;
        int status;

        for (int i = first; i < argc; i++) {
            pargv[n++] = argv[i];
        }
        pargv[n] = NULL;

        if (exec_program(argv[first], pargv, &status, env_vars()) == NOT_OK) {
            command_failed();
            printk("%s: not run (errno %d)\n", argv[first], errno);
            return;
        }
        command_status = status;
        return;
    }

    fd = open(argv[first], O_RDONLY);
    if (fd == NOT_OK) {
        command_failed();
        printk("%s: can't open file. errno=%d\n", argv[first], errno);
        return;
    }

    res = load_elf_at(fd, &entry, where, LOADED_PROGRAM_OWNER);
    close(fd);

    if (res == NOT_OK) {
        command_failed();
        printk("%s: not loaded\n", argv[first]);
        return;
    }

    // 'go' on its own will now re-run this program
    snprintf(program_name, sizeof(program_name), "%s", argv[first]);
    go_address = entry;

    // Tweak argv so it contains program name plus all args after the filename
    argv[0] = program_name;
    for (int i=1; i<argc-first; i++) {
        argv[i] = argv[i+first];
    }
    argc -= first;

    go_run(argc, argv);
}
