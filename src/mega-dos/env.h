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

#ifndef _ENV_H_
#define _ENV_H_

/*
 * The environment: "NAME=value" strings, as a C program's environ.
 *
 * The monitor has its own (set at the prompt, or in scripts, with set,
 * unset or NAME=value), which commands typed at the prompt see. A program
 * gets a copy of whichever environment ran it: changes it makes (setenv())
 * are its own, and go to the programs and commands it runs, but not back.
 */
typedef struct env {
    char **vars;            // ends with NULL
    int count;
    int room;               // 0: vars isn't the monitor's, so copy it first
} env_t;

/*
 * What PATH starts as: bin on every mounted disk (a '*' as a path's first
 * part stands for each mount, in mount order), then the current directory.
 */
#define DEFAULT_PATH    "/*/bin:."

void env_init(void);

const char *env_get(const char *name);
int env_set(const char *name, const char *value);
int env_unset(const char *name);
char **env_vars(void);
bool_t env_valid_name(const char *name, size_t len);

/*
 * Commands run for a program (its system()) see the program's environment,
 * and changes they make are forgotten afterwards:
 *
 *   env_t tmp;
 *   env_t *was = env_enter(&tmp, program_env);
 *   ...
 *   env_leave(&tmp, was);
 */
env_t *env_enter(env_t *tmp, char **vars);
void env_leave(env_t *tmp, env_t *was);

int env_expand(const char *in, char *out, size_t size, int last_status);

bool_t env_assignment(char *line);
void handle_set_command(char *cmdline);
void handle_unset_command(int argc, char *argv[]);

#endif
