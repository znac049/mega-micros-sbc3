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

#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <extras.h>
#include <machine.h>
#include <setjmp.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <limits.h>
#include <stdio.h>

#include "micromon.h"
#include "mmu.h"
#include "expr.h"
#include "env.h"
#include "ikbd.h"
#include "coproc.h"

// Where 'go' starts a program: _PROGRAM_BASE (memory.ld), until one is loaded
extern char _PROGRAM_BASE[];
uint32_t go_address = (uint32_t)_PROGRAM_BASE;

jmp_buf go_env;

// The status the program passed to exit() (see bios_exit())
int program_exit_code;

// The heap owner of the program running now (see bios_exec())
pid_t current_program_pid = PROGRAM_PID;

// How many programs deep we are: 0 for the one run from the prompt
static int exec_depth;

/*
 * The running program's environment: the one it was given, or its own
 * (from setenv()), once it says so with BIOS_ENVIRON. The programs and
 * commands it runs get this one.
 */
static char **program_env;

/*
 * Programs all say they're PROGRAM_PID (getpid()): which one is that
 * really, now?
 */
pid_t program_pid(pid_t pid) {
    return (pid == PROGRAM_PID) ? current_program_pid : pid;
}

/*
 * Each program gets a stack of its own from the heap, rather than running
 * on the monitor's. Its BIOS calls and the interrupts that happen while it
 * runs use it too: they need up to about 5K. A program can ask for a
 * different size by linking with -z stack-size=<bytes>.
 */
#define DEFAULT_STACK_SIZE  (64 * 1024)
#define MIN_STACK_SIZE      (8 * 1024)

/*
 * The bottom of the stack is filled with this when the program starts. If
 * any of it has changed when the program ends, the stack (very probably)
 * overflowed.
 */
#define STACK_GUARD_LONGS   256
#define STACK_GUARD_FILL    0x5354414bU             // "STAK"

static int do_the_business(uint32_t entry, int argc, char *argv[]) {
    uint32_t stack_size = (program_stack_size != 0)?program_stack_size:DEFAULT_STACK_SIZE;
    uint32_t *volatile stack;
    volatile int return_code;
    int go_res;
    uint32_t fpu_context[(FPU_CONTEXT_BYTES + 3) / 4];

    stack_size = (stack_size + 3) & ~3U;
    if (stack_size < MIN_STACK_SIZE) {
        stack_size = MIN_STACK_SIZE;
    }

    // The monitor owns it, so it's still there to check after the program's exit()
    stack = (uint32_t *)bios_malloc(stack_size, MONITOR_PID);
    if (stack == NULL) {
        printk("Not enough memory for the program's stack (%u bytes)\n", (unsigned)stack_size);
        return -1;
    }

    for (int i=0; i<STACK_GUARD_LONGS; i++) {
        stack[i] = STACK_GUARD_FILL;
    }

    /*
     * The program gets the FPU as at reset; whatever had it (a program
     * that ran this one) gets it back as it was, after
     */
    if (fpu_type) {
        fpu_save(fpu_context);
        fpu_reset();
    }

    go_res = setjmp(go_env);
    if (go_res == 0) {
        // First call - invoke the user program
        // printk("Launching code at 0x%08x\n", go_address);
        program_traps = 0;
        program_running = YES;
        return_code = call_on_stack(entry, argc, argv, (uint8_t *)stack + stack_size);
        program_running = NO;
        if (return_code) {
            printk("\n---\nSHOULDN'T HAPPEN: User code exited with %d\n", return_code);
        }
        else {
            printk("\n---\nSHOULDN'T HAPPEN: Exited.\n");
        }
    }
    else {
        // If we arrive here, it's because either:
        //   1. something has gone wrong
        //   2. the user code has called exit() (most likely)
        // printk("\n---\nUser code exited with code %d\n", program_exit_code);

        return_code = program_exit_code;
    }

    // exit() (or a break) leaves by longjmp, maybe from inside a BIOS call
    program_running = NO;
    program_traps = 0;

    if (fpu_type) {
        fpu_restore(fpu_context);
    }

    // If it took the screen (ESC [ ? 1049 h) and didn't give it back, give it back
    if (acrtc3_present) {
        acrtc_term_program_ended(current_program_pid);
    }

    // Or the keys (BIOS_KEYS)
    ikbd_program_ended(current_program_pid);

    for (int i=0; i<STACK_GUARD_LONGS; i++) {
        if (stack[i] != STACK_GUARD_FILL) {
            printk("\n*** The program used all, or nearly all, of its %u byte stack (link it with -z stack-size=<bytes> for more)\n",
                (unsigned)stack_size);
            break;
        }
    }

    bios_free(stack, MONITOR_PID);

    return return_code;
}

int go_run(int argc, char *argv[]) {
    // What the monitor has open itself, such as a script running this
    uint32_t monitor_files = vfs_open_files();
    char *args[MAX_ARGS + 1];
    int res;

    /*
     * C says argv[argc] is NULL, and programs (make, for one) count on it,
     * but the monitor's own lists don't end with one
     */
    if (argc > MAX_ARGS) {
        argc = MAX_ARGS;
    }
    for (int i = 0; i < argc; i++) {
        args[i] = argv[i];
    }
    args[argc] = NULL;

    program_env = env_vars();
    res = do_the_business(go_address, argc, args);

    // Close anything the program left open, so its writes are flushed
    vfs_close_all_except(monitor_files);

    // A program that exits with anything but 0 has failed (for scripts)
    command_status = res;

    return res;
}

/*
 * BIOS_EXEC: load a program and run it, from inside the running one, which
 * carries on when it ends. path is a file, or (with no '/' in it) a name
 * looked for on PATH, as the prompt does. argv is its arguments, ending in
 * NULL (NULL gives it just its path). *status is set to its exit status.
 * Returns OK, or NOT_OK (errno set) if it couldn't be run. It gets the
 * caller's environment (see BIOS_ENVIRON).
 *
 * The program goes wherever there's room (the caller is probably where it
 * was linked), so it has to be relocatable. It has its own heap owner and
 * image owner, freed when it ends, and any files it leaves open are
 * closed; the caller's are left alone. A break stops it, and then the
 * caller too, as the BIOS call returns.
 */
int bios_exec(const char *path, char *const argv[], int *status) {
    int res;
    env_t tmp;
    env_t *was;

    // PATH, for finding it, is the caller's too
    was = env_enter(&tmp, program_env);
    res = exec_program(path, argv, status, program_env);
    env_leave(&tmp, was);

    return res;
}

/*
 * Run a program, as BIOS_EXEC does, with the environment envp: for the
 * monitor's own commands, run for a program's system()
 */
int exec_program(const char *path, char *const argv[], int *status, char **envp) {
    char name[PATH_MAX];
    char found[PATH_MAX];
    char *default_argv[2];
    jmp_buf saved_env;
    bool_t saved_running = program_running;
    uint32_t saved_traps = program_traps;
    uint32_t saved_stack_size = program_stack_size;
    int saved_exit_code = program_exit_code;
    pid_t saved_pid = current_program_pid;
    char **saved_program_env = program_env;
    uint32_t files;
    uint32_t entry;
    int depth = exec_depth + 1;
    int argc = 0;
    int fd, res, code;

    if ((path == NULL) || (status == NULL) || (path[0] == EOS)) {
        errno = EINVAL;
        return NOT_OK;
    }

    if (depth > MAX_EXEC_DEPTH) {
        errno = EAGAIN;
        return NOT_OK;
    }

    if (strchr(path, '/') != NULL) {
        snprintf(found, sizeof(found), "%s", path);
        fd = open(found, O_RDONLY);
    }
    else {
        snprintf(name, sizeof(name), "%s", path);
        fd = find_command_on_disk(name, found);
    }
    if (fd < 0) {
        errno = ENOENT;
        return NOT_OK;
    }

    if (find_exe_format(fd) != EX_ELF) {
        close(fd);
        errno = ENOEXEC;
        return NOT_OK;
    }

    res = load_elf_at(fd, &entry, LOAD_DEFAULT, EXEC_IMAGE_OWNER(depth));
    close(fd);
    if (res == NOT_OK) {
        int err = errno;

        clean_heap(EXEC_IMAGE_OWNER(depth));
        program_stack_size = saved_stack_size;
        errno = (err != 0) ? err : ENOEXEC;
        return NOT_OK;
    }

    if ((argv == NULL) || (argv[0] == NULL)) {
        default_argv[0] = found;
        default_argv[1] = NULL;
        argv = default_argv;
    }
    while (argv[argc] != NULL) {
        argc++;
    }

    // Run it, as 'go' does, but coming back here
    files = vfs_open_files();
    memcpy(saved_env, go_env, sizeof(jmp_buf));
    exec_depth = depth;
    current_program_pid = EXEC_PID(depth);
    program_env = envp;

    code = do_the_business(entry, argc, (char **)argv);

    // Tidy up after it, and carry on with the caller
    vfs_close_all_except(files);
    clean_heap(EXEC_PID(depth));
    clean_heap(EXEC_IMAGE_OWNER(depth));

    memcpy(go_env, saved_env, sizeof(jmp_buf));
    exec_depth = depth - 1;
    current_program_pid = saved_pid;
    program_env = saved_program_env;
    program_stack_size = saved_stack_size;
    program_exit_code = saved_exit_code;
    program_traps = saved_traps;
    program_running = saved_running;

    *status = code;
    errno = 0;
    return OK;
}

/*
 * BIOS_SYSTEM: run a command line, as though it had been typed at the
 * prompt, from inside a program, which carries on afterwards: a built-in
 * command, a script, or a program (run as BIOS_EXEC runs one). Returns
 * the command's status: 0 if it worked, a program's exit status, or
 * non-zero (1 for a built-in command) if it failed. A NULL command returns 0: commands can be run.
 */
int bios_system(const char *command) {
    char line[MAX_LINE];
    char *s;
    size_t len;
    env_t tmp;
    env_t *was;

    if (command == NULL) {
        return 0;
    }

    // Skip leading white space, and treat tabs as spaces (Makefiles)
    while ((*command == ' ') || (*command == '\t')) {
        command++;
    }

    len = strlen(command);
    if (len >= sizeof(line)) {
        errno = E2BIG;
        return NOT_OK;
    }
    memcpy(line, command, len + 1);

    for (s = line; *s != EOS; s++) {
        if (*s == '\t') {
            *s = ' ';
        }
    }
    while ((len > 0) && ((line[len - 1] == '\n') || (line[len - 1] == '\r') ||
                         (line[len - 1] == ' '))) {
        line[--len] = EOS;
    }

    if (len == 0) {
        return 0;
    }

    // The command sees the program's environment, and any change it makes
    // (set) is forgotten after
    was = env_enter(&tmp, program_env);
    handle_command(line);
    env_leave(&tmp, was);
    errno = 0;

    // A failed command is NOT_OK (-1), which system() keeps for "couldn't run"
    return (command_status == NOT_OK) ? 1 : command_status;
}

/*
 * BIOS_ENVIRON: the running program's environment ("NAME=value" strings,
 * ending in NULL): the one it was given when it started. A program that
 * changes its own passes it here (vars not NULL) before it runs another
 * program or a command, which then get that one. Returns the program's
 * environment, as it now is.
 */
uint32_t bios_environ(char **vars) {
    if (vars != NULL) {
        program_env = vars;
    }

    return (uint32_t)program_env;
}

void handle_go_command(int argc, char *argv[]) {
    long val;
    expr_error_t res;
    int error_pos;

    // From a program's system(): it would replace the program that asked
    if (program_running == YES) {
        command_failed();
        printk("go: not from inside a program\n");
        return;
    }

    /*
     * Code run by address (an OS loaded into RAM, say) may set up memory
     * its own way, over the MMU's tables: turn the data cache and the MMU
     * off first (mmu.c)
     */
    if (dcache_on() || mmu_on()) {
        dcache_enable(NO, 0);
        printk("go: data cache and MMU off\n");
    }

    argv[0] = program_name;
    // printk("Args are:\n");
    // for (int i=0; i<argc; i++) {
    //     printk("%d: '%s'\n", i, argv[i]);
    // }

    /* 
     * Possibilities:
     *   go
     *   go <address>
     *   go -- <args>
     *   go <address> <args>
     */
    if (argc >= 1) {
        if (strcmp(argv[1], "--") == 0) {
            for (int i = 2; i<argc; i++) {
                argv[i-1] = argv[i];
            }
            argc--;
        }
        else if (argc == 2) {
            // if it evaluates successfully, assume its a start address
            res = expr_evaluate(argv[1], &val, &error_pos);
            // If it didn't evaluate, assume it's part of the program's arguments
            if (res == EXPR_OK) {
                // We're treating it as the start address, so don't pass it to the user code
                for (int i = 2; i<argc; i++) {
                    argv[i-1] = argv[i];
                }
                argc--;

                go_address = val;
            }
        }
    }

    // printk("Calling with ArgC=%d:\n", argc);
    // for (int i=0; i<argc; i++) {
    //     printk("%d: '%s'\n", i, argv[i]);
    // }

    go_run(argc, argv);
}