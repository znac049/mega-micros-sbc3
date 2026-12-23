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
#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <extras.h>
#include <unistd.h>
#include <limits.h>
#include <machine.h>
#include <sys/stat.h>

#include <errno.h>

#include "micromon.h"
#include "acrtc.h"
#include "expr.h"
#include "env.h"
#include "redirect.h"


static void print_help(void);

/*
 * How the last command went: OK, or not (for a program, its exit status).
 * Commands report a failure with command_failed(); scripts use it.
 */
int command_status = OK;

void command_failed(void) {
    command_status = NOT_OK;
}

static void handle_script_keyword(char *cmdline);

static command_t commands[] = {
    {"help",        2, COMMAND, {print_help},               NONE},
    {"history",     4, COMMAND, {handle_history_command},   VEC},
    {"test",        0, COMMAND, {handle_test_command},      VEC},
    {"let",         0, COMMAND, {handle_let_command},       VEC},
    {"not",         0, COMMAND, {handle_not_command},       STR},
    {"true",        0, COMMAND, {handle_true_command},      VEC},
    {"false",       0, COMMAND, {handle_false_command},     VEC},
    {"sleep",       0, COMMAND, {handle_sleep_command},     VEC},
    {"if",          0, COMMAND, {handle_script_keyword},    STR},
    {"elif",        0, COMMAND, {handle_script_keyword},    STR},
    {"else",        0, COMMAND, {handle_script_keyword},    STR},
    {"endif",       0, COMMAND, {handle_script_keyword},    STR},
    {"fi",          0, COMMAND, {handle_script_keyword},    STR},
    {"while",       0, COMMAND, {handle_script_keyword},    STR},
    {"endwhile",    0, COMMAND, {handle_script_keyword},    STR},
    {"for",         0, COMMAND, {handle_script_keyword},    STR},
    {"endfor",      0, COMMAND, {handle_script_keyword},    STR},
    {"done",        0, COMMAND, {handle_script_keyword},    STR},
    {"break",       0, COMMAND, {handle_script_keyword},    STR},
    {"continue",    0, COMMAND, {handle_script_keyword},    STR},
    {"exit",        0, COMMAND, {handle_script_keyword},    STR},
    {"cat",         0, COMMAND, {handle_cat_command},       VEC},
    {"cd",          0, COMMAND, {handle_cd_command},        VEC},
    {"cftest",      0, COMMAND, {handle_cftest_command},    VEC},
    {"chmod",       0, COMMAND, {handle_chmod_command},     VEC},
    {"copy",        0, COMMAND, {handle_copy_command},      VEC},
    {"cls",         0, COMMAND, {handle_cls_cmd},       VEC},
    {"color",       0, COMMAND, {handle_color_command}, VEC},
    {"colour",      0, ALIAS,   {.cmd = "color"},           VEC},
    {"debug",       0, COMMAND, {handle_debug_command},     STR},
    {"dir",         0, COMMAND, {handle_dir_command},       VEC},
    {"disassemble", 3, COMMAND, {handle_disasm_command},    VEC},
    {"e2test",      0, COMMAND, {handle_e2test_command},    VEC},
    {"echo",        0, COMMAND, {handle_echo_command},      VEC},
    {"eject",       0, COMMAND, {handle_eject_command},     VEC},
    {"eval",        2, COMMAND, {handle_eval_command},      STR},
    {"go",          0, COMMAND, {handle_go_command},        VEC},
    {"keyboard",    3, COMMAND, {handle_keyboard_command},  VEC},
    {"load",        2, COMMAND, {handle_load_command},      VEC},
    {"memtest",     4, COMMAND, {handle_memtest_command},   VEC},
    {"mkdir",       0, COMMAND, {handle_mkdir_command},     VEC},
    {"mmu",         0, COMMAND, {handle_mmu_cmd},           VEC},
    {"mount",       0, COMMAND, {handle_mount_command},     VEC},
    {"palette",     0, COMMAND, {handle_palette_command},   VEC},
    {"pallette",    0, ALIAS,   {.cmd = "palette"},         VEC},
    {"pwd",         0, COMMAND, {handle_pwd_command},       VEC},
    {"rename",      3, COMMAND, {handle_rename_command},    VEC},
    {"rm",          0, COMMAND, {handle_rm_command},        VEC},
    {"rmdir",       0, COMMAND, {handle_rmdir_command},     VEC},
    {"rtc",         3, COMMAND, {handle_rtc_command},       VEC},
    {"run",         2, COMMAND, {handle_run_command},       VEC},
    {"source",      0, COMMAND, {handle_source_command},    VEC},
    {"ser1",        0, COMMAND, {handle_ser_command},       VEC},
    {"ser2",        0, COMMAND, {handle_ser_command},       VEC},
    {"set",         0, COMMAND, {handle_set_command},       STR},
    {"unset",       0, COMMAND, {handle_unset_command},     VEC},
    {"byteset",     6, COMMAND, {handle_setbyte_cmd},   STR},
    {"video",       0, COMMAND, {handle_video_command},     VEC},
    {"wordset",     6, COMMAND, {handle_setword_cmd},   STR},
    {"longset",     6, COMMAND, {handle_setlong_cmd},   STR},
    {"bytedump",    6, COMMAND, {handle_bytedump_command},  VEC},
    {"worddump",    6, COMMAND, {handle_worddump_command},  VEC},
    {"longdump",    6, COMMAND, {handle_longdump_command},  VEC},
    {"showmount",   5, COMMAND, {handle_showmount_command}, VEC},
    {"icache",      3, COMMAND, {handle_icache_cmd},    VEC},
    {"dcache",      3, COMMAND, {handle_dcache_cmd},    VEC},

    {"sb",          2, ALIAS,   {.cmd = "byteset"},         STR},
    {"sw",          2, ALIAS,   {.cmd = "wordset"},         STR},
    {"sl",          2, ALIAS,   {.cmd = "longset"},         STR},

    {"dump",        2, ALIAS,   {.cmd = "bytedump"},        VEC},
    {"db",          2, ALIAS,   {.cmd = "bytedump"},        VEC},
    {"dw",          2, ALIAS,   {.cmd = "worddump"},        VEC},
    {"dl",          2, ALIAS,   {.cmd = "longdump"},        VEC},

    {"ls",          2, ALIAS,   {.cmd = "dir"},             VEC},
    {"cp",          2, ALIAS,   {.cmd = "copy"},            VEC},
    {"mv",          2, ALIAS,   {.cmd = "rename"},          VEC},
    {"move",        0, ALIAS,   {.cmd = "rename"},          VEC},
    {".",           0, ALIAS,   {.cmd = "source"},          VEC},

    {"=",           1, PREFIX,  {.cmd = "eval"},            STR},
    {"!",           1, PREFIX,  {.cmd = "byteset"},         STR},
    {"?",           1, PREFIX,  {.cmd = "bytedump"},        VEC},
};

#define NUM_COMMANDS (sizeof(commands)/sizeof(command_t))


static char *aye[] = {"yes", "true", "on", "enable"};
static char *nay[] = {"no", "false", "off", "disable"};

int parse_truth(char *val) {
    for (uint32_t i=0; i<(sizeof(aye)/sizeof(char *)); i++) {
        if (strcasecmp(val, aye[i]) == 0) {
            return YES;
        }
    }

    for (uint32_t i=0; i<(sizeof(nay)/sizeof(char *)); i++) {
        if (strcasecmp(val, nay[i]) == 0) {
            return NO;
        }
    }

    return NOT_OK;
}

bool_t is_command(const char *cmd, const char *target, int min_target_len, cmd_type_t type) {
    int cmd_len = strlen(cmd);
    int target_len = strlen(target);

    if (type == PREFIX) {
        cmd_len = min_target_len;
    }

    if (min_target_len == 0) {
        min_target_len = target_len;
    }

    if ((cmd_len > target_len) || (cmd_len < min_target_len)) {
        return NO;
    }

    for (int i=0; i<cmd_len; i++) {
        if (tolower(cmd[i]) != tolower(target[i])) {
            return NO;
        }
    }

    return YES;
}

static void print_help(void) {
    printk("Commands are:\n");
    printk("  byteedit [<address>] [[=] <expr> [, <expr> ...]]\n");
    printk("  cat <filename>\n");
    printk("  cd <path>\n");
    printk("  cftest <drive> <sector>\n");
    printk("  chmod <octal mode> <file> ...\n");
    printk("  cls\n");
    printk("  color [<foreground> [<background>]]\n");
    printk("  e2test <mount>\n");
    printk("  echo [-n] [<word> ...]\n");
    printk("  eject [cf0|cf1]\n");
    printk("  dir [ <path> ]\n");
    printk("  disassemble <address>\n");
    printk("  dump [<start_address> [<count>]]\n");
    printk("  eval <expression>\n");
    printk("  go <address>]\n");
    printk("  history [-c]\n");
    printk("  keyboard [probe|on|off|uk|us]\n");
    printk("  load\n");
    printk("  longedit [<address>] [[=] <expr> [, <expr> ...]]\n");
    printk("  memtest [<start> <end> [<passes>]]\n");
    printk("  mkdir [-p] <directory> ...\n");
    printk("  mount [cf0|cf1]\n");
    printk("  palette [<entry> [<red> <green> <blue>]] | reset\n");
    printk("  probe\n");
    printk("  rm [-f] <file> ...\n");
    printk("  rmdir <directory> ...\n");
    printk("  rtc (erase) | (time [hh:mm[:ss]]) | (date [yyyy:mm:dd])\n");
    printk("  run [-a <address>|-a any] <file> [<args> ...]\n");
    printk("  ser1|2 baud <baudrate>\n");
    printk("  set [<name>=<value>]\n");
    printk("  unset <name> ...\n");
    printk("  wordedit [<address>] [[=] <expr> [, <expr> ...]]\n");
    printk("  test <condition>, let <name> <expression>, not <command>, true, false\n");
    printk("  sleep <milliseconds> | <seconds>s\n");
    printk("  (in scripts) if, elif, else, endif, while, endwhile, for, endfor, break, continue, exit\n");
    printk("  quit\n\n");
}

const char *command_name(unsigned int i) {
    if (i >= NUM_COMMANDS) {
        return NULL;
    }
    return (commands[i].type == PREFIX) ? "" : commands[i].command;
}

static command_t *find_command(char *cmd) {
    // printk("find_command: looking up '%s'\n", cmd);

    for (unsigned int i=0; i<NUM_COMMANDS; i++) {
        if (is_command(cmd, commands[i].command, commands[i].min_required, commands[i].type) == YES) {
            return &commands[i];
        }
    }

    return NULL;
}

/*
 * name = the current directory pwd and rel joined, without a doubled '/'
 * or leading "./": "/cf0a/" and "./prog" give "/cf0a/prog"
 */
static void join_cwd(char *name, const char *pwd, const char *rel) {
    size_t len = strlen(pwd);

    while ((len > 0) && (pwd[len - 1] == '/')) {
        len--;
    }
    while ((rel[0] == '.') && (rel[1] == '/')) {
        rel += 2;
        while (*rel == '/') {
            rel++;
        }
    }
    snprintf(name, PATH_MAX, "%.*s/%s", (int)len, pwd, rel);
}

/*
 * Is there a file called cmd in dir? Then open it, leaving its full path in
 * name (PATH_MAX bytes). dir can be relative, or empty for the current
 * directory.
 */
static int try_dir(const char *dir, size_t dir_len, const char *cmd, char *name) {
    char pwd[PATH_MAX];
    char rel[PATH_MAX];
    struct stat sb;

    while ((dir_len > 1) && (dir[dir_len - 1] == '/')) {
        dir_len--;
    }

    if ((dir_len > 0) && (dir[0] == '/')) {
        snprintf(name, PATH_MAX, "%.*s/%s", (int)((dir_len == 1) ? 0 : dir_len), dir, cmd);
    }
    else {
        if (getcwd(pwd, sizeof(pwd)) == NULL) {
            return NOT_OK;
        }
        if ((dir_len == 0) || ((dir_len == 1) && (dir[0] == '.'))) {
            snprintf(rel, sizeof(rel), "%s", cmd);
        }
        else {
            snprintf(rel, sizeof(rel), "%.*s/%s", (int)dir_len, dir, cmd);
        }
        join_cwd(name, pwd, rel);
    }

    if ((stat(name, &sb) == OK) && S_ISREG(sb.st_mode)) {
        return open(name, O_RDONLY);
    }

    return NOT_OK;
}

/*
 * Look for cmd in the directories on PATH, separated by ':'. An empty one,
 * or ".", is the current directory. A '*' as the first part of one means
 * every mounted disk, in mount order: '/', '*', "/bin" is each disk's bin.
 * Without a PATH, the default one is used.
 */
static int search_path(const char *cmd, char *name) {
    const char *path = env_get("PATH");
    const char *p;

    if (path == NULL) {
        path = DEFAULT_PATH;
    }

    p = path;
    for (;;) {
        size_t len = strcspn(p, ":");
        int fd = NOT_OK;

        if ((len >= 2) && (p[0] == '/') && (p[1] == '*') && ((len == 2) || (p[2] == '/'))) {
            for (int i=0; (i<MAX_MOUNTS) && (fd == NOT_OK); i++) {
                vmp_t *mp = vfs_get_mount(i);
                char dir[PATH_MAX];

                if ((mp != NULL) && (mp->mounted == YES)) {
                    int dlen = snprintf(dir, sizeof(dir), "/%s%.*s", mp->name, (int)(len - 2), p + 2);

                    if ((dlen > 0) && (dlen < (int)sizeof(dir))) {
                        fd = try_dir(dir, (size_t)dlen, cmd, name);
                    }
                }
            }
        }
        else {
            fd = try_dir(p, len, cmd, name);
        }

        if (fd != NOT_OK) {
            return fd;
        }

        if (p[len] == EOS) {
            break;
        }
        p += len + 1;
    }

    return NOT_OK;
}

/*
 * Find a program on disk and open it. The path it was found at is left in
 * name (PATH_MAX bytes), so the program can be told where it is.
 */
int find_command_on_disk(char *cmdline, char *name) {
    char *argv[1];
    char pwd[PATH_MAX];
    struct stat sb;

    // It's the command's name alone, already without quotes
    argv[0] = cmdline;
    if (cmdline[0] == EOS) {
        return NOT_OK;
    }

    /*
     * A name with a '/' in it is the program's path (from the current
     * directory, if it doesn't start with one): nowhere else is looked at
     */
    if (strchr(argv[0], '/') != NULL) {
        if ((stat(argv[0], &sb) == OK) && S_ISREG(sb.st_mode)) {
            if (argv[0][0] == '/') {
                snprintf(name, PATH_MAX, "%s", argv[0]);
            }
            else if (getcwd(pwd, sizeof(pwd)) != NULL) {
                join_cwd(name, pwd, argv[0]);
            }
            else {
                snprintf(name, PATH_MAX, "%s", argv[0]);
            }
            return open(name, O_RDONLY);
        }
        return NOT_OK;
    }

    /*
     * Look in each directory on PATH (in the environment of whatever is
     * running the command), in turn
     */
    return search_path(argv[0], name);
}

/*
 * Run a script found on disk, as source would: "name a b" runs
 * "source <path> a b". The first line, "#!", can give source's options
 * after it, with or without the word "source" first:
 *
 *   #!source -e
 *   #! -e -x
 *
 * Anything else on that line is an error, so a script written for
 * another system's shell isn't run by mistake.
 */
static void run_script(const char *path, char *cmdline) {
    char first[MAX_LINE];
    char *argv[MAX_ARGS];
    char *opts[MAX_ARGS];
    char *src_argv[MAX_ARGS];
    int argc, nopts, n = 0;
    FILE *fp;

    fp = fopen(path, "r");
    if ((fp == NULL) || (fgets(first, sizeof(first), fp) == NULL)) {
        if (fp != NULL) {
            fclose(fp);
        }

        command_failed();
        printk("%s: can't read the script\n", path);
        return;
    }

    fclose(fp);

    first[strcspn(first, "\r\n")] = EOS;

    // The options on the "#!" line
    nopts = split_str(&first[2], ' ', opts, MAX_ARGS);
    for (int i=0; i<nopts; i++) {
        if (opts[i][0] == EOS) {
            continue;                       // spaces
        }

        if ((n == 0) && ((strcmp(opts[i], "source") == 0) || (strcmp(opts[i], ".") == 0))) {
            continue;
        }

        if (opts[i][0] != '-') {
            command_failed();
            printk("%s: not a monitor script (\"%s\" on its #! line)\n", path, opts[i]);
            return;
        }

        if (n < MAX_ARGS - 2) {
            src_argv[++n] = opts[i];
        }
    }

    // source [options] <path> [the arguments it was given]
    src_argv[0] = "source";
    src_argv[++n] = (char *)path;

    argc = split_args(cmdline, argv, MAX_ARGS, NO);
    if (argc == NOT_OK) {
        command_failed();
        return;
    }
    for (int i=1; (i < argc) && (n < MAX_ARGS - 1); i++) {
        src_argv[++n] = argv[i];
    }

    handle_source_command(n + 1, src_argv);
}

// Run one command line: a built-in command, or a program found on disk
static void run_command(char *cmdline) {
    command_t *cmd;
    char cmdstr[MAX_LINE];
    char *first[1];
    int n;

    command_status = OK;

    // The command's name: the first word, without any quotes
    strcpy(cmdstr, cmdline);
    n = split_args(cmdstr, first, 1, YES);
    if (n == NOT_OK) {
        command_failed();
        return;
    }
    if (n == 0) {
        return;
    }
    memmove(cmdstr, first[0], strlen(first[0]) + 1);

    cmd = find_command(cmdstr);

    if (cmd == NULL) {
        int res;
        uint32_t entry;
        char *argv[MAX_ARGS];
        int argc;
        executable_type_t et;

        // It's not a builtin command. Search the disk
        char path[PATH_MAX];
        int fd = find_command_on_disk(cmdstr, path);
        if (fd == NOT_OK) {
            command_failed();
            printk("'%s': unrecognised command\n", cmdstr);
            return;
        }

        et = find_exe_format(fd);
        switch (et) {
            case EX_SCRIPT:
                close(fd);
                run_script(path, cmdline);
                break;

            case EX_ELF:
                if (program_running == YES) {
                    /*
                     * A program's system() call is running this: the
                     * program is still in memory, waiting, so run this one
                     * as it would with spawnv(), and come back
                     */
                    char *pargv[MAX_ARGS + 1];
                    int status;

                    close(fd);
                    argc = split_args(cmdline, pargv, MAX_ARGS, NO);
                    if (argc == NOT_OK) {
                        command_failed();
                        return;
                    }
                    pargv[0] = path;
                    pargv[argc] = NULL;

                    if (exec_program(path, pargv, &status, env_vars()) == NOT_OK) {
                        command_failed();
                        printk("%s: not run (errno %d)\n", path, errno);
                        return;
                    }
                    command_status = status;
                    break;
                }

                res = load_elf(fd, &entry);
                close(fd);

                if (res == NOT_OK) {
                    command_failed();
                    printk("%s: not loaded\n", path);
                    return;
                }
            
                // The program is told where it was found (argv[0] is the full
                // path), and 'go' on its own will re-run it
                snprintf(program_name, sizeof(program_name), "%s", path);
                go_address = entry;
                argc = split_args(cmdline, argv, MAX_ARGS, NO);
                if (argc == NOT_OK) {
                    command_failed();
                    return;
                }
                argv[0] = program_name;
                go_run(argc, argv);
                
                break;

            case EX_NONE:
            default:
                close(fd);
                command_failed();
                printk("Unknown executable type for '%s'\n", cmdstr);
                break;
        }

    }
    else {
        /* 
        * We've found a builtin command, but it might be an alias
        * or a prefix (or NULL)
        */
        while ((cmd->type != COMMAND)) {
            // printk("handle_command: found %s '%s'\n",
            //     (cmd->type == ALIAS)?"alias":"prefix", cmd->command);
            cmd = find_command(cmd->cmd);
        }

        if (cmd == NULL) {
            command_failed();
            printk("'%s': Unrecognised command.\n", cmdstr);
            return;
        }

        // printk("handle_command: calling handler for'%s'\n", cmd->command);

        switch (cmd->args) {
            case NONE:
                cmd->handler();
                break;

            case STR:
                cmd->handler(cmdline);
                break;
            
            case VEC:
                {
                    char *argv[MAX_ARGS];
                    int argc = split_args(cmdline, argv, MAX_ARGS, NO);

                    if (argc == NOT_OK) {
                        command_failed();
                        return;
                    }
                    cmd->handler(argc, argv);
                }
                break;

            case BOTH:
                {
                    char *argv[MAX_ARGS];
                    int argc = split_args(cmdline, argv, MAX_ARGS, NO);

                    if (argc == NOT_OK) {
                        command_failed();
                        return;
                    }
                    cmd->handler(argc, argv, cmdline);
                }
                break;
        }
    }
}

/*
 * not <command>: runs it, and works if it failed (and fails if it worked),
 * for a script's if or while
 */
void handle_not_command(char *cmdline) {
    char *s = cmdline;

    while (*s == ' ') {
        s++;
    }
    s += strcspn(s, " ");           // past "not"
    while (*s == ' ') {
        s++;
    }
    if (*s == EOS) {
        command_failed();
        printk("usage: not <command>\n");
        return;
    }

    run_command(s);
    command_status = (command_status == OK) ? NOT_OK : OK;
}

// if, while, ... typed at the prompt: they're only for scripts (source_cmd.c)
static void handle_script_keyword(char *cmdline) {
    char *s = cmdline;

    while (*s == ' ') {
        s++;
    }
    command_failed();
    printk("'%.*s' only works in a script\n", (int)strcspn(s, " "), s);
}

/*
 * Run one command line, typed or from a script or a program's system():
 * its variables ($NAME, ${NAME}) are replaced first, then it's run, or, if
 * it's "NAME=value", a variable set.
 */
void handle_command(char *cmdline) {
    int last_status = command_status;
    redirections_t *redirs;
    redirect_saved_t saved;
    char *line;
    char *s;

    command_status = OK;

    // From the heap: the monitor's stack is small, and scripts nest
    line = malloc(MAX_LINE);
    redirs = malloc(sizeof(redirections_t));
    if ((line == NULL) || (redirs == NULL)) {
        command_failed();
        printk("out of memory\n");
        free(line);
        free(redirs);
        return;
    }

    if (env_expand(cmdline, line, MAX_LINE, last_status) != OK) {
        command_failed();
        free(line);
        free(redirs);
        return;
    }

    // Redirections (redirect.c) come out of the line, and are done around it
    if (redirect_parse(line, redirs) != OK) {
        command_failed();
        free(line);
        free(redirs);
        return;
    }
    if ((redirs->count > 0) && (redirect_apply(redirs, &saved) != OK)) {
        command_failed();
        free(line);
        free(redirs);
        return;
    }

    for (s = line; *s == ' '; s++) {
    }

    if (env_assignment(s) == NO) {
        run_command(line);
    }

    if (redirs->count > 0) {
        redirect_restore(&saved);
    }

    free(line);
    free(redirs);
}

/*
 * Run a startup script, if it's there, as source would (a failing command
 * doesn't stop it, and a break does)
 */
static void run_startup_script(const char *path) {
    char line[PATH_MAX + 16];
    struct stat sb;

    if ((stat(path, &sb) != OK) || !S_ISREG(sb.st_mode)) {
        return;
    }

    printk("Running %s\n", path);
    break_requested = NO;

    snprintf(line, sizeof(line), "source %s", path);
    command_running = YES;
    handle_command(line);
    command_running = NO;
}

/*
 * At startup: /rom0/etc/rc, then home/profile on each mounted disk, in
 * mount order (as /rom0/home/profile, /cf0a/home/profile, ...), so the
 * environment (PATH, ...) can be set up
 */
static void run_startup_scripts(void) {
    char path[PATH_MAX];

    run_startup_script("/rom0/etc/rc");

    for (int i=0; i<MAX_MOUNTS; i++) {
        vmp_t *mp = vfs_get_mount(i);

        if ((mp != NULL) && (mp->mounted == YES)) {
            snprintf(path, sizeof(path), "/%s/home/profile", mp->name);
            run_startup_script(path);
        }
    }

    // The prompt starts afresh
    command_status = OK;
    break_requested = NO;
}

void main(void) {
    char cmdline[MAX_LINE];
    char cwd[PATH_MAX];
    char prompt[PATH_MAX + 4];

    setup();
    env_init();
    run_startup_scripts();

    printk("Ready.\n");

    while (1) {
        if (getcwd(cwd, PATH_MAX) == NULL) {
            strcpy(cwd, "");
        }

        snprintf(prompt, sizeof(prompt), "%s# ", cwd);

        // (edit_line notices CF cards going in or out while it waits)
        if (edit_line(prompt, cmdline, MAX_LINE) != NULL) {
            printk("\r");

            // A break that arrived while nothing was running is forgotten
            break_requested = NO;
            command_running = YES;
            handle_command(cmdline);
            command_running = NO;
        }
    }
}