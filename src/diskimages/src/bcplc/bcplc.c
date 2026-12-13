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

/*
 * bcplc: compiles and links BCPL programs to 68030 machine code on the
 * board, as cc does for C, by running bcpl2sial, sial-68k, vasm and vlink
 * in turn (with spawnv): what the nbc script does, with cc's options.
 *
 *   bcplc hello.b                  compile and link to a.out
 *   bcplc -o hello hello.b         ... to hello
 *   bcplc -c hello.b               compile to hello.o, don't link
 *   bcplc -S hello.b               compile to hello.asm (assembler)
 *   bcplc -o hello hello.o util.o  link objects
 *
 * Files ending .b are compiled (bcpl2sial, then sial-68k), .sial
 * translated (sial-68k), .asm and .s assembled, and anything else (.o,
 * .a) passed to the linker, in the order given, with the -l libraries.
 * A program can have only one BCPL file (though it may have several
 * sections): separately compiled BCPL files would each need their global
 * initialisation routine called, which the run time doesn't do yet.
 * Objects from C or assembler can be linked with it.
 *
 * Options:
 *   -c -S              stop after assembling, or after making assembler
 *   -o file            the output (a.out when linking)
 *   -Idir              look for GET's headers in dir, after the current
 *                      directory and before the system's (BCPLHDRS, or
 *                      bcpl/g on the tools disk)
 *   -Ldir -lname       the linker
 *   -s                 strip the program
 *   -comments          put each Sial instruction in the assembler, as a
 *                      comment (sial-68k's COMMENTS)
 *   -Wb,a,b -Ws,a,b    pass a and b to bcpl2sial (its keywords: eqcases,
 *                      nonames, xref, ...) or sial-68k
 *   -Wl,a,b -Wa,a,b    pass a and b to vlink or vasm
 *   -B dir             the tools disk is dir, not where bcplc is
 *   -k                 keep the intermediate files
 *   -v                 show each command before running it
 *   Ignored: -g, -pipe, -O, and other -W, -f and -m options.
 *
 * The compiler, the run-time library and the tools are found from where
 * bcplc itself is: bcplc in /cf0a/bin uses /cf0a/bin, /cf0a/lib and
 * /cf0a/bcpl/g, so it works whatever the tools disk is mounted as.
 *
 * Intermediate files go in the current directory, named bc<n>.sial,
 * bc<n>.asm and bc<n>.o, and are removed afterwards.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

#define PROG            "bcplc"
#define TOOL_ARGS       64

enum stage { STAGE_ASSEMBLER, STAGE_OBJECT, STAGE_LINK };
enum kind { KIND_BCPL, KIND_SIAL, KIND_ASM, KIND_OTHER };

static enum stage stop_at = STAGE_LINK;
static const char *output;
static int verbose;
static int keep_temps;
static int strip;
static int comments;

static char root[256];

// Options for each tool, from the command line
static const char **bc_opts;        // bcpl2sial
static int n_bc_opts;
static const char **sial_opts;      // sial-68k
static int n_sial_opts;
static const char **as_opts;        // vasm
static int n_as_opts;
static const char **ld_opts;        // vlink: -L, -Wl
static int n_ld_opts;
static const char **ld_inputs;      // objects and -l, in order
static int n_ld_inputs;
static const char **hdr_dirs;       // -I
static int n_hdr_dirs;

// Files to remove at the end
static char **temps;
static int n_temps;
static int temp_seq;

static void *xmalloc(size_t n) {
    void *p = malloc(n);

    if (p == NULL) {
        fprintf(stderr, PROG ": out of memory\n");
        exit(1);
    }
    return p;
}

static char *xstrdup(const char *s) {
    char *p = xmalloc(strlen(s) + 1);

    strcpy(p, s);
    return p;
}

static char *concat(const char *a, const char *b) {
    char *p = xmalloc(strlen(a) + strlen(b) + 1);

    strcpy(p, a);
    strcat(p, b);
    return p;
}

static int file_exists(const char *path) {
    struct stat sb;

    return (stat(path, &sb) == 0) && S_ISREG(sb.st_mode);
}

static void remove_temps(void) {
    if (keep_temps) {
        return;
    }
    for (int i = 0; i < n_temps; i++) {
        unlink(temps[i]);
    }
    n_temps = 0;
}

static void fail(void) {
    remove_temps();
    exit(1);
}

static char *new_temp(const char *suffix) {
    char name[32];

    snprintf(name, sizeof(name), "bc%d%s", temp_seq++, suffix);
    temps[n_temps++] = xstrdup(name);
    return temps[n_temps - 1];
}

// Is dir the tools disk, with the BCPL run-time library on it?
static int is_root(const char *dir) {
    char check[300];

    snprintf(check, sizeof(check), "%s/lib/libbcpl.a", dir);
    return file_exists(check);
}

/*
 * Where bcplc's own disk is: the directory above the one bcplc is in.
 * When it was run by a bare name, look through the mounts for one with
 * the BCPL library on it.
 */
static void find_root(const char *argv0) {
    const char *slash = (argv0 != NULL) ? strrchr(argv0, '/') : NULL;
    DIR *dir;
    struct dirent *de;

    if (slash != NULL) {
        size_t len = slash - argv0;
        char *p;

        if (len >= sizeof(root)) {
            len = sizeof(root) - 1;
        }
        memcpy(root, argv0, len);
        root[len] = '\0';

        // Drop the last part (bin), and any "." or empty parts before it
        for (;;) {
            p = strrchr(root, '/');
            if (p == NULL) {
                root[0] = '\0';
                break;
            }
            if ((strcmp(p, "/.") == 0) || (p[1] == '\0')) {
                *p = '\0';
                continue;
            }
            *p = '\0';
            break;
        }

        if ((root[0] != '\0') && is_root(root)) {
            return;
        }
    }

    dir = opendir("/");
    if (dir != NULL) {
        while ((de = readdir(dir)) != NULL) {
            char candidate[300];

            if (de->d_name[0] == '.') {
                continue;
            }
            snprintf(candidate, sizeof(candidate), "/%s", de->d_name);
            if (is_root(candidate)) {
                snprintf(root, sizeof(root), "%s", candidate);
                closedir(dir);
                return;
            }
        }
        closedir(dir);
    }

    fprintf(stderr, PROG ": can't find the tools disk (its lib/libbcpl.a); use -B\n");
    exit(1);
}

// A tool's full name: in root's bin if it's there, otherwise searched for
static const char *tool_path(const char *name) {
    static char path[300];

    snprintf(path, sizeof(path), "%s/bin/%s", root, name);
    return file_exists(path) ? path : name;
}

// Run a tool, returning its exit status (or -1 if it couldn't be run)
static int run(const char *argv[]) {
    int status;

    if (verbose) {
        for (int i = 0; argv[i] != NULL; i++) {
            printf("%s%s", (i == 0) ? "" : " ", argv[i]);
        }
        printf("\n");
    }

    status = spawnv(argv[0], (char *const *)argv);
    if (status < 0) {
        fprintf(stderr, PROG ": can't run %s (errno %d)\n", argv[0], errno);
        return -1;
    }
    return status;
}

// The name of a file with its directory and suffix changed: "dir/x.b" -> "x.o"
static char *base_with(const char *src, const char *suffix) {
    const char *b = strrchr(src, '/');
    const char *dot;
    char *out;
    size_t len;

    b = (b != NULL) ? b + 1 : src;
    dot = strrchr(b, '.');
    len = (dot != NULL) ? (size_t)(dot - b) : strlen(b);
    out = xmalloc(len + strlen(suffix) + 1);
    memcpy(out, b, len);
    strcpy(out + len, suffix);
    return out;
}

static const char *suffix_of(const char *name) {
    const char *b = strrchr(name, '/');
    const char *dot;

    b = (b != NULL) ? b + 1 : name;
    dot = strrchr(b, '.');
    return (dot != NULL) ? dot : "";
}

static enum kind kind_of(const char *name) {
    const char *sfx = suffix_of(name);

    if (strcmp(sfx, ".b") == 0) {
        return KIND_BCPL;
    }
    if (strcmp(sfx, ".sial") == 0) {
        return KIND_SIAL;
    }
    if ((strcmp(sfx, ".asm") == 0) || (strcmp(sfx, ".s") == 0)) {
        return KIND_ASM;
    }
    return KIND_OTHER;
}

static void add(const char ***list, int *n, const char *s) {
    (*list)[(*n)++] = s;
}

// Add each comma-separated part of s (after its "-Wx,")
static void add_commas(const char ***list, int *n, const char *s) {
    char *copy = xstrdup(s);
    char *p = copy;

    while (p != NULL) {
        char *comma = strchr(p, ',');

        if (comma != NULL) {
            *comma++ = '\0';
        }
        if (*p != '\0') {
            add(list, n, p);
        }
        p = comma;
    }
}

static void build_args(const char *args[], int *n, const char **opts, int n_opts) {
    for (int i = 0; i < n_opts; i++) {
        if (*n < TOOL_ARGS - 1) {
            args[(*n)++] = opts[i];
        }
    }
}

static int too_many(int n) {
    if (n >= TOOL_ARGS - 1) {
        fprintf(stderr, PROG ": too many options\n");
        return 1;
    }
    return 0;
}

/*
 * The -I directories, ahead of the system's headers, in BCPLHDRS for
 * bcpl2sial (which gets bcplc's environment). The compiler looks in the
 * current directory first anyway.
 */
static void set_headers(void) {
    const char *system_hdrs = getenv("BCPLHDRS");
    char deflt[300];
    size_t len = 1;
    char *path;

    if (n_hdr_dirs == 0) {
        return;
    }
    if (system_hdrs == NULL) {
        // As bcpl2sial would choose: BCPLROOT's g, or the tools disk's bcpl/g
        const char *bcpl_root = getenv("BCPLROOT");

        if (bcpl_root != NULL) {
            snprintf(deflt, sizeof(deflt), "%s/g", bcpl_root);
        }
        else {
            snprintf(deflt, sizeof(deflt), "%s/bcpl/g", root);
        }
        system_hdrs = deflt;
    }

    for (int i = 0; i < n_hdr_dirs; i++) {
        len += strlen(hdr_dirs[i]) + 1;
    }
    len += strlen(system_hdrs);
    path = xmalloc(len);
    path[0] = '\0';
    for (int i = 0; i < n_hdr_dirs; i++) {
        strcat(path, hdr_dirs[i]);
        strcat(path, ";");
    }
    strcat(path, system_hdrs);

    if (setenv("BCPLHDRS", path, 1) != 0) {
        fprintf(stderr, PROG ": can't set BCPLHDRS\n");
        exit(1);
    }
    if (verbose) {
        printf("BCPLHDRS=%s\n", path);
    }
}

// BCPL to Sial
static int compile(const char *src, const char *out) {
    const char *args[TOOL_ARGS];
    int n = 0;

    args[n++] = tool_path("bcpl2sial");
    args[n++] = src;
    args[n++] = "to";
    args[n++] = out;
    build_args(args, &n, bc_opts, n_bc_opts);
    if (too_many(n)) {
        return 1;
    }
    args[n] = NULL;

    if (run(args) != 0) {
        unlink(out);
        return 1;
    }
    return 0;
}

// Sial to assembler
static int translate(const char *src, const char *out) {
    const char *args[TOOL_ARGS];
    int n = 0;

    args[n++] = tool_path("sial-68k");
    args[n++] = src;
    args[n++] = "to";
    args[n++] = out;
    if (comments) {
        args[n++] = "comments";
    }
    build_args(args, &n, sial_opts, n_sial_opts);
    if (too_many(n)) {
        return 1;
    }
    args[n] = NULL;

    if (run(args) != 0) {
        unlink(out);
        return 1;
    }
    return 0;
}

static int assemble(const char *src, const char *out) {
    const char *args[TOOL_ARGS];
    int n = 0;

    args[n++] = tool_path("vasm");
    args[n++] = "-quiet";
    args[n++] = "-Felf";
    args[n++] = "-m68030";
    build_args(args, &n, as_opts, n_as_opts);
    args[n++] = "-o";
    args[n++] = out;
    args[n++] = src;
    if (too_many(n)) {
        return 1;
    }
    args[n] = NULL;

    if (run(args) != 0) {
        unlink(out);
        return 1;
    }
    return 0;
}

static int link_program(void) {
    const char **args = xmalloc(sizeof(char *) * (n_ld_opts + n_ld_inputs + 16));
    char script[300];
    char libdir[300];
    char crt0[300];
    const char *out = (output != NULL) ? output : "a.out";
    int n = 0;

    snprintf(script, sizeof(script), "-T%s/lib/program.ld", root);
    snprintf(libdir, sizeof(libdir), "-L%s/lib", root);
    snprintf(crt0, sizeof(crt0), "%s/lib/crt0.o", root);

    args[n++] = tool_path("vlink");
    args[n++] = "-b";
    args[n++] = "elf32m68k";
    // -q keeps the relocations, so the program can be loaded anywhere
    args[n++] = "-q";
    if (strip) {
        args[n++] = "-s";
    }
    args[n++] = script;
    for (int i = 0; i < n_ld_opts; i++) {
        args[n++] = ld_opts[i];
    }
    args[n++] = libdir;
    args[n++] = "-o";
    args[n++] = out;
    args[n++] = crt0;
    for (int i = 0; i < n_ld_inputs; i++) {
        args[n++] = ld_inputs[i];
    }
    args[n++] = "-lbcpl";
    args[n++] = "-lmega";
    args[n++] = "-lgcc";
    args[n] = NULL;

    if (run(args) != 0) {
        unlink(out);
        return 1;
    }
    return 0;
}

static void usage(void) {
    fprintf(stderr,
        "usage: " PROG " [-c|-S] [-o file] [-Idir] [-Ldir] [-lname] [-s] [-v] [-k]\n"
        "             [-comments] [-Wb,opts] [-Ws,opts] [-Wa,opts] [-Wl,opts] file...\n");
    exit(1);
}

// The argument of an option, either joined (-Idir) or next (-I dir)
static const char *opt_arg(int argc, char *argv[], int *i, int skip) {
    if (argv[*i][skip] != '\0') {
        return &argv[*i][skip];
    }
    if (*i + 1 >= argc) {
        fprintf(stderr, PROG ": %s needs an argument\n", argv[*i]);
        exit(1);
    }
    return argv[++(*i)];
}

int main(int argc, char *argv[]) {
    const char **sources;
    int n_sources = 0;
    int n_bcpl = 0;
    int n_to_build = 0;
    int n_inputs = 0;
    size_t cap = argc * 2 + 8;
    const char *root_opt = NULL;

    // Enough room in each list for every option, even split at commas
    for (int i = 1; i < argc; i++) {
        cap += strlen(argv[i]);
    }
    sources = xmalloc(sizeof(char *) * (argc + 1));
    bc_opts = xmalloc(sizeof(char *) * cap);
    sial_opts = xmalloc(sizeof(char *) * cap);
    as_opts = xmalloc(sizeof(char *) * cap);
    ld_opts = xmalloc(sizeof(char *) * cap);
    ld_inputs = xmalloc(sizeof(char *) * cap);
    hdr_dirs = xmalloc(sizeof(char *) * cap);
    temps = xmalloc(sizeof(char *) * cap);

    for (int i = 1; i < argc; i++) {
        char *a = argv[i];

        if ((a[0] != '-') || (a[1] == '\0')) {
            sources[n_sources++] = a;
            continue;
        }

        if (strcmp(a, "-c") == 0) {
            stop_at = STAGE_OBJECT;
        }
        else if (strcmp(a, "-S") == 0) {
            stop_at = STAGE_ASSEMBLER;
        }
        else if (strncmp(a, "-o", 2) == 0) {
            output = opt_arg(argc, argv, &i, 2);
        }
        else if (strcmp(a, "-v") == 0) {
            verbose = 1;
        }
        else if ((strcmp(a, "-k") == 0) || (strcmp(a, "-save-temps") == 0)) {
            keep_temps = 1;
        }
        else if (strcmp(a, "-s") == 0) {
            strip = 1;
        }
        else if (strcmp(a, "-comments") == 0) {
            comments = 1;
        }
        else if (strncmp(a, "-B", 2) == 0) {
            root_opt = opt_arg(argc, argv, &i, 2);
        }
        else if (a[1] == 'I') {
            add(&hdr_dirs, &n_hdr_dirs, opt_arg(argc, argv, &i, 2));
        }
        else if (a[1] == 'L') {
            add(&ld_opts, &n_ld_opts, concat("-L", opt_arg(argc, argv, &i, 2)));
        }
        else if (a[1] == 'l') {
            // Kept in its place among the files: the order matters to vlink
            sources[n_sources++] = concat("-l", opt_arg(argc, argv, &i, 2));
        }
        else if (strncmp(a, "-Wb,", 4) == 0) {
            add_commas(&bc_opts, &n_bc_opts, a + 4);
        }
        else if (strncmp(a, "-Ws,", 4) == 0) {
            add_commas(&sial_opts, &n_sial_opts, a + 4);
        }
        else if (strncmp(a, "-Wl,", 4) == 0) {
            add_commas(&ld_opts, &n_ld_opts, a + 4);
        }
        else if (strncmp(a, "-Wa,", 4) == 0) {
            add_commas(&as_opts, &n_as_opts, a + 4);
        }
        else if ((strncmp(a, "-g", 2) == 0) || (strcmp(a, "-pipe") == 0) ||
                 (a[1] == 'O') || (a[1] == 'W') || (a[1] == 'f') || (a[1] == 'm')) {
            // Accepted, for Makefiles, but they do nothing
        }
        else {
            fprintf(stderr, PROG ": unknown option %s\n", a);
            usage();
        }
    }

    for (int i = 0; i < n_sources; i++) {
        const enum kind k = kind_of(sources[i]);

        if (strncmp(sources[i], "-l", 2) == 0) {
            continue;
        }
        n_inputs++;
        if ((k == KIND_BCPL) || (k == KIND_SIAL)) {
            n_bcpl++;
        }
        if ((k == KIND_BCPL) || (k == KIND_SIAL) || ((k == KIND_ASM) && (stop_at == STAGE_OBJECT))) {
            n_to_build++;
        }
    }

    if (n_inputs == 0) {
        fprintf(stderr, PROG ": no input files\n");
        usage();
    }
    if ((stop_at == STAGE_LINK) && (n_bcpl > 1)) {
        fprintf(stderr, PROG ": a program can have only one BCPL file (it can have several sections)\n");
        exit(1);
    }
    if ((output != NULL) && (stop_at != STAGE_LINK) && (n_to_build > 1)) {
        fprintf(stderr, PROG ": -o can't be used with -c or -S and more than one file\n");
        exit(1);
    }

    if (root_opt != NULL) {
        snprintf(root, sizeof(root), "%s", root_opt);
    }
    else {
        find_root(argv[0]);
    }
    set_headers();

    for (int i = 0; i < n_sources; i++) {
        const char *src = sources[i];
        const enum kind k = kind_of(src);
        const char *sial;
        const char *asm_file;
        const char *o_file;

        if (strncmp(src, "-l", 2) == 0) {
            if (stop_at == STAGE_LINK) {
                add(&ld_inputs, &n_ld_inputs, src);
            }
            continue;
        }

        if (!file_exists(src)) {
            fprintf(stderr, PROG ": %s: no such file\n", src);
            fail();
        }

        if (k == KIND_OTHER) {
            // An object or library, for the linker
            if (stop_at == STAGE_LINK) {
                add(&ld_inputs, &n_ld_inputs, src);
            }
            continue;
        }

        // BCPL to Sial, then Sial to assembler
        if ((k == KIND_BCPL) || (k == KIND_SIAL)) {
            if (k == KIND_BCPL) {
                sial = new_temp(".sial");
                if (compile(src, sial) != 0) {
                    fail();
                }
            }
            else {
                sial = src;
            }

            if (stop_at == STAGE_ASSEMBLER) {
                asm_file = (output != NULL) ? output : base_with(src, ".asm");
            }
            else {
                asm_file = new_temp(".asm");
            }
            if (translate(sial, asm_file) != 0) {
                fail();
            }
            if (stop_at == STAGE_ASSEMBLER) {
                continue;
            }
        }
        else {
            if (stop_at == STAGE_ASSEMBLER) {
                // Nothing to do to an assembler file before assembling
                continue;
            }
            asm_file = src;
        }

        if (stop_at == STAGE_OBJECT) {
            o_file = (output != NULL) ? output : base_with(src, ".o");
        }
        else {
            o_file = new_temp(".o");
        }
        if (assemble(asm_file, o_file) != 0) {
            fail();
        }
        add(&ld_inputs, &n_ld_inputs, o_file);
    }

    if (stop_at == STAGE_LINK) {
        if (link_program() != 0) {
            fail();
        }
    }

    remove_temps();
    return 0;
}
