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
 * man: show a manual page, a Markdown document, formatted for the terminal
 * and a screen at a time.
 *
 *   man                  list the pages there are
 *   man <name>           show <name>.md, from a directory on MANPATH
 *   man <file>           show that file (a name with a '/' in it, or that
 *                        ends in .md and is there)
 *   man -k <word>        the pages whose name or title has <word> in it
 *   man -c <name|file>   print it, formatted, without paging
 *
 * MANPATH is a list of directories, separated by ':', as PATH is; a '*' as
 * the first part of one means every mounted disk. If it isn't set, it's
 * the man directory on each disk (DEFAULT_MANPATH).
 *
 * The screen is the terminal's: LINES and COLUMNS in the environment, or
 * 24 by 80. See man.md (man man) for the keys.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>

#include "man.h"

#define PROG            "man"
#define DEFAULT_MANPATH "/*/man"
#define MAX_PAGES       512

const char *pager_help =
    "# Moving around\n"
    "\n"
    "| Keys | |\n"
    "|---|---|\n"
    "| `Space` `f` `PgDn` | a screen on |\n"
    "| `b` `w` `PgUp` | a screen back |\n"
    "| `Return` `j` `Down` | a line on |\n"
    "| `k` `y` `Up` | a line back |\n"
    "| `d` `u` | half a screen on, or back |\n"
    "| `g` `<` `Home` | the top |\n"
    "| `G` `>` `End` | the end |\n"
    "| `/` *text* `Return` | search for *text*, in any case |\n"
    "| `n` `N` | the next match, or the one before |\n"
    "| `Ctrl-L` | redraw the screen |\n"
    "| `h` `?` | this help |\n"
    "| `q` | quit (from here, back to the page) |\n";

static void *xmalloc(size_t n) {
    void *p = malloc(n);

    if (p == NULL) {
        fprintf(stderr, PROG ": out of memory\n");
        exit(1);
    }
    return p;
}

static bool is_file(const char *path) {
    struct stat sb;

    return (stat(path, &sb) == 0) && S_ISREG(sb.st_mode);
}

static bool is_dir(const char *path) {
    struct stat sb;

    return (stat(path, &sb) == 0) && S_ISDIR(sb.st_mode);
}

// dir = a + b (b up to blen characters); FALSE if it's too long
static bool join(char *dir, size_t size, const char *a, const char *b, size_t blen) {
    size_t alen = strlen(a);

    if (alen + blen + 1 > size) {
        return FALSE;
    }
    memcpy(dir, a, alen);
    memcpy(dir + alen, b, blen);
    dir[alen + blen] = '\0';
    return TRUE;
}

static bool ends_with(const char *s, const char *end) {
    size_t a = strlen(s), b = strlen(end);

    return (a >= b) && (strcmp(s + a - b, end) == 0);
}

/*
 * Call fn for each directory on MANPATH that's there, in order, until it
 * returns TRUE. Returns TRUE if one did.
 */
static bool each_dir(bool (*fn)(const char *dir, void *arg), void *arg) {
    const char *path = getenv("MANPATH");
    const char *p;

    if ((path == NULL) || (path[0] == '\0')) {
        path = DEFAULT_MANPATH;
    }

    for (p = path; ; ) {
        size_t len = strcspn(p, ":");
        char dir[256];

        if ((len >= 2) && (p[0] == '/') && (p[1] == '*') && ((len == 2) || (p[2] == '/'))) {
            // On each mounted disk
            DIR *root = opendir("/");
            struct dirent *de;

            if (root != NULL) {
                while ((de = readdir(root)) != NULL) {
                    if (de->d_name[0] == '.') {
                        continue;
                    }
                    char mount[256];

                    if (!join(mount, sizeof(mount), "/", de->d_name, strlen(de->d_name)) ||
                        !join(dir, sizeof(dir), mount, p + 2, len - 2)) {
                        continue;
                    }
                    if (is_dir(dir) && fn(dir, arg)) {
                        closedir(root);
                        return TRUE;
                    }
                }
                closedir(root);
            }
        }
        else if ((len > 0) && join(dir, sizeof(dir), "", p, len)) {
            if (is_dir(dir) && fn(dir, arg)) {
                return TRUE;
            }
        }

        if (p[len] == '\0') {
            break;
        }
        p += len + 1;
    }
    return FALSE;
}

// Looking for a page: its name in, its path out
typedef struct find {
    const char *name;
    char path[300];
} find_t;

static bool find_in(const char *dir, void *arg) {
    find_t *f = arg;

    snprintf(f->path, sizeof(f->path), "%s/%s.md", dir, f->name);
    if (is_file(f->path)) {
        return TRUE;
    }
    snprintf(f->path, sizeof(f->path), "%s/%s", dir, f->name);
    return is_file(f->path);
}

// The page's file: the name itself, if it's a file, or from MANPATH
static bool find_page(const char *name, char *path, size_t size) {
    find_t f;

    if ((strchr(name, '/') != NULL) || (ends_with(name, ".md") && is_file(name))) {
        snprintf(path, size, "%s", name);
        return is_file(path);
    }

    f.name = name;
    if (each_dir(find_in, &f)) {
        snprintf(path, size, "%s", f.path);
        return TRUE;
    }
    return FALSE;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    long size;
    char *text;
    size_t got;

    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) {
        fclose(f);
        return NULL;
    }
    text = xmalloc((size_t)size + 1);
    got = fread(text, 1, (size_t)size, f);
    text[got] = '\0';
    fclose(f);
    return text;
}

// The pages there are, for listing and -k
typedef struct pages {
    char *names[MAX_PAGES];
    char *paths[MAX_PAGES];
    int count;
} pages_t;

static bool collect(const char *dir, void *arg) {
    pages_t *pages = arg;
    DIR *d = opendir(dir);
    struct dirent *de;

    if (d == NULL) {
        return FALSE;
    }
    while (((de = readdir(d)) != NULL) && (pages->count < MAX_PAGES)) {
        size_t len = strlen(de->d_name);
        bool seen = FALSE;
        char *name;

        if ((len <= 3) || !ends_with(de->d_name, ".md") || (de->d_name[0] == '.')) {
            continue;
        }
        name = xmalloc(len - 2);
        memcpy(name, de->d_name, len - 3);
        name[len - 3] = '\0';

        // The first one found is the one man shows
        for (int i = 0; i < pages->count; i++) {
            if (strcmp(pages->names[i], name) == 0) {
                seen = TRUE;
            }
        }
        if (seen) {
            free(name);
            continue;
        }
        pages->names[pages->count] = name;
        pages->paths[pages->count] = xmalloc(strlen(dir) + len + 2);
        sprintf(pages->paths[pages->count], "%s/%s", dir, de->d_name);
        pages->count++;
    }
    closedir(d);
    return FALSE;                       // all of them
}

static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void sort_pages(pages_t *pages) {
    // Names and paths together: sort the indexes by name
    for (int i = 1; i < pages->count; i++) {
        for (int j = i; (j > 0) && (compare_names(&pages->names[j - 1], &pages->names[j]) > 0); j--) {
            char *t = pages->names[j];
            char *u = pages->paths[j];

            pages->names[j] = pages->names[j - 1];
            pages->paths[j] = pages->paths[j - 1];
            pages->names[j - 1] = t;
            pages->paths[j - 1] = u;
        }
    }
}

static int list_pages(void) {
    pages_t pages;
    int widest = 0, cols, per_col;
    const char *c = getenv("COLUMNS");
    int screen = (c != NULL) ? atoi(c) : 0;

    pages.count = 0;
    each_dir(collect, &pages);
    if (pages.count == 0) {
        printf("There are no manual pages (MANPATH: %s)\n",
               getenv("MANPATH") ? getenv("MANPATH") : DEFAULT_MANPATH);
        return 1;
    }
    sort_pages(&pages);

    for (int i = 0; i < pages.count; i++) {
        int len = (int)strlen(pages.names[i]);

        if (len > widest) {
            widest = len;
        }
    }
    if (screen <= 0) {
        screen = 80;
    }
    cols = (screen - 1) / (widest + 2);
    if (cols < 1) {
        cols = 1;
    }
    per_col = (pages.count + cols - 1) / cols;

    printf("Manual pages (man <name> to read one, man -k <word> to search):\n\n");
    for (int r = 0; r < per_col; r++) {
        printf("  ");
        for (int col = 0; col < cols; col++) {
            int i = col * per_col + r;

            if (i < pages.count) {
                printf("%-*s", widest + 2, pages.names[i]);
            }
        }
        printf("\n");
    }
    return 0;
}

// A page's title: its first line of text, without the #s
static void page_title(const char *path, char *title, size_t size) {
    FILE *f = fopen(path, "rb");
    char line[200];

    title[0] = '\0';
    if (f == NULL) {
        return;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        char *p = line;
        size_t len;

        while ((*p == '#') || (*p == ' ')) {
            p++;
        }
        len = strcspn(p, "\r\n");
        if (len > 0) {
            snprintf(title, size, "%.*s", (int)len, p);
            break;
        }
    }
    fclose(f);
}

static bool contains(const char *s, const char *word) {
    size_t n = strlen(word);

    for (; *s; s++) {
        size_t k = 0;

        while ((k < n) && s[k] && (tolower((unsigned char)s[k]) == tolower((unsigned char)word[k]))) {
            k++;
        }
        if (k == n) {
            return TRUE;
        }
    }
    return FALSE;
}

static int apropos(const char *word) {
    pages_t pages;
    int found = 0;

    pages.count = 0;
    each_dir(collect, &pages);
    sort_pages(&pages);

    for (int i = 0; i < pages.count; i++) {
        char title[200];

        page_title(pages.paths[i], title, sizeof(title));
        if (contains(pages.names[i], word) || contains(title, word)) {
            printf("%-12s - %s\n", pages.names[i], title);
            found++;
        }
    }
    if (found == 0) {
        printf("%s: nothing about %s\n", PROG, word);
        return 1;
    }
    return 0;
}

// Print it formatted, without the pager (and without attributes)
static void print_page(page_t *pg) {
    for (int i = 0; i < pg->count; i++) {
        for (int k = 0; k < pg->lines[i].len; k++) {
            putchar((int)(pg->lines[i].cells[k] & A_CHARTEXT));
        }
        putchar('\n');
    }
}

static void usage(void) {
    fprintf(stderr,
        "usage: " PROG "              list the pages\n"
        "       " PROG " <name|file>  show a page\n"
        "       " PROG " -c <name>    print it, without paging\n"
        "       " PROG " -k <word>    find pages about <word>\n");
    exit(1);
}

int main(int argc, char *argv[]) {
    bool print = FALSE;
    const char *name = NULL;
    char path[300];
    char *text;
    page_t pg = { NULL, 0, 0 };

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) {
            print = TRUE;
        }
        else if (strcmp(argv[i], "-k") == 0) {
            if (i + 1 >= argc) {
                usage();
            }
            return apropos(argv[i + 1]);
        }
        else if ((argv[i][0] == '-') && (argv[i][1] != '\0')) {
            usage();
        }
        else if (name == NULL) {
            name = argv[i];
        }
        else {
            usage();
        }
    }

    if (name == NULL) {
        return print ? (usage(), 1) : list_pages();
    }

    if (!find_page(name, path, sizeof(path))) {
        fprintf(stderr, "No manual entry for %s (man on its own lists them)\n", name);
        return 1;
    }
    text = read_file(path);
    if (text == NULL) {
        fprintf(stderr, PROG ": can't read %s\n", path);
        return 1;
    }

    if (print) {
        const char *c = getenv("COLUMNS");
        int cols = (c != NULL) ? atoi(c) : 0;

        render_markdown(text, ((cols > 0) ? cols : 80) - 1, &pg);
        print_page(&pg);
    }
    else {
        if (initscr() == NULL) {
            fprintf(stderr, PROG ": can't start the screen\n");
            return 1;
        }
        noecho();
        nonl();
        curs_set(0);

        render_markdown(text, COLS - 1, &pg);
        page_through(&pg, name);

        clear();
        refresh();
        curs_set(1);
        endwin();
    }

    free_page(&pg);
    free(text);
    return 0;
}
