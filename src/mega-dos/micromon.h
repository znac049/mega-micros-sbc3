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

#pragma once

#include <setjmp.h>
#include <limits.h>

#include "blockdev.h"
#include "filesystems.h"
#include "expr.h"
#include "duart.h"
#include "cf.h"
#include "disk.h"
#include "acrtc.h"
#include "acrtc_term.h"
#include "console.h"
#include "ikbd.h"
#include "pit.h"
#include "i2c.h"
#include "sh1107.h"
#include "ds1307.h"
#include "hex_display.h"
#include "filetype.h"

#define MAX_LINE 512
#define MAX_ARGS 32

#define PIT_VECTOR_NUMBER 68

#define DEFAULT_PROGRAM_NAME "s.rec"

enum cmd_type {ANY=0, COMMAND=1, ALIAS, PREFIX};
typedef enum cmd_type cmd_type_t;

enum arg_type {NONE, BOTH, STR, VEC};
typedef enum arg_type arg_type_t;

enum loc_size {BYTE=1, WORD, LONG};
typedef enum loc_size loc_size_t;


struct command {
    const char *command;
    int min_required;
    cmd_type_t type;
    union {
        void (*handler)();
        char *cmd;
    };
    arg_type_t args;
};

typedef struct command command_t;


// Link time variables
extern uint32_t _d_start, _data_load_start, _data_length;
extern uint32_t _pretext_start, _postinit_end;
extern uint32_t _code_start, _code_end;
extern uint32_t _rodata_start, _rodata_end;
extern uint32_t _bss_start, _bss_end;

extern char program_name[PATH_MAX];

extern uint32_t ram_end;
extern uint32_t ram_low_size;
extern uint32_t ram_high_size;
extern uint32_t ram_high_base;      // where bank 1 is (memory.c)
extern bool_t ram_block;            // the CPLD's MEM_MAP 1: banks 0 and 1 as one block at RAM_HIGH_BASE

extern bool_t duart_present;
extern bool_t pit_present;
extern bool_t cf_present;
extern bool_t hex_display_present;
extern bool_t acrtc3_present;
extern bool_t rtc_present;
extern bool_t oled_present;
extern bool_t experimental;

// mon_crt0.asm
uint32_t get_cacr(void);
uint32_t set_cacr(uint32_t cacr);
void die(void) __attribute__((noreturn));
void cpu_reboot(void) __attribute__((noreturn));      // Ctrl-Alt-Delete (_misc.asm)

// bios_calls.c
int bios_exit(int exit_code, pid_t pid);
int bios_test(int p1, int p2, int p3);
int bios_ram_bank(int bank, uint32_t *base, uint32_t *size);
void *bios_realloc(void *mem, size_t nbytes, pid_t pid);
time_t bios_time(time_t *t);


// block_devices.c
int bd_init(void);
int bd_read(block_device_t *dev, uint32_t block_num, uint8_t *buff);
int bd_read_sectors(block_device_t *dev, uint32_t sector, uint32_t count, uint8_t *buff);
bool_t bd_reads_sectors(block_device_t *dev);
int bd_write(block_device_t *dev, uint32_t block_num, uint8_t *buff);


//block_devices/cf_block.c
int create_cf_devs(void);
int cf_add_card(int drive_num);
bool_t cf_dev_on_drive(block_device_t *dev, int drive_num);


// cf_hotplug.c
void cf_hotplug_poll(void);
void handle_eject_command(int argc, char *argv[]);
void handle_mount_command(int argc, char *argv[]);


// cli.c
int ansi_getchar(void);
char *ansi_gets(char *s);


//block_devices/rom_block.c
int create_rom_dev(block_device_t *dev);


// cache_cmd.c
void handle_dcache_cmd(int argc, char *argv[]);
void handle_icache_cmd(int argc, char *argv[]);
void handle_mmu_cmd(int argc, char *argv[]);


// rm_cmd.c
void handle_rm_command(int argc, char *argv[]);
void handle_copy_command(int argc, char *argv[]);

// cmd/wildcard.c: file names on command lines
void cmd_unescape(const char *in, char *out, size_t size, bool_t keep_escapes);
bool_t cmd_has_wildcards(const char *s);
void cmd_shown(const char *name, char *out, size_t size);
int cmd_expand(const char *cmd, const char *arg, char ***names);
int cmd_expand_quiet(const char *cmd, const char *arg, char ***names, bool_t quiet);
void handle_echo_command(int argc, char *argv[]);
void cmd_free_names(char **names, int count);
void handle_rename_command(int argc, char *argv[]);
void handle_rmdir_command(int argc, char *argv[]);
void handle_chmod_command(int argc, char *argv[]);
void handle_mkdir_command(int argc, char *argv[]);


// cat_cmd.c
void handle_cat_command(int argc, char *argv[]);


// cftest_cmd.c
void handle_cftest_command(int argc, char *argv[]);


// cls_cmd.c
void handle_cls_cmd(int argc, char *argv[]);

// color_cmd.c
void handle_color_command(int argc, char *argv[]);


// cpu.c
int measure_cpu_clock(void);
extern uint32_t cpu_clock_khz;
int bios_cpu_clock(int unused1, int unused2, int unused3);
int bios_set_time(uint32_t t, int unused2, int unused3);

// detect.c
bool_t is_pit_present(void);
bool_t is_duart_present(void);
bool_t is_rtc_present(void);
bool_t is_oled_present(void);
bool_t is_acrtc_present(void);
bool_t is_hex_display_present(void);


// dir_cmd.c
void handle_cd_command(int argc, char *argv[]);
void handle_dir_command(int argc, char *argv[]);
void handle_pwd_command(void);


// diasm_cmd.c
void handle_disasm_command(int argc, char *argv[]);


// dump.c
void dump(void *vbuf, loc_size_t size, size_t count, uint8_t print_zeroes, const char *heading, bool_t absolute_addresses);


// dump_cmd.c
void handle_bytedump_command(int argc, char *argv[]);
void handle_worddump_command(int argc, char *argv[]);
void handle_longdump_command(int argc, char *argv[]);


// elf.c
int is_elf(int fd);
int load_elf(int fd, uint32_t *entry);

// Where load_elf_at() should put a program
#define LOAD_DEFAULT    0xffffffffU     // its link address, or anywhere if that isn't free
#define LOAD_ANYWHERE   0xfffffffeU     // wherever there's room (it must be relocatable)
int load_elf_at(int fd, uint32_t *entry, uint32_t where, pid_t owner);


// endian.c
uint16_t le16(const uint8_t *p);
uint32_t le32(const uint8_t *p);
uint64_t le64(const uint8_t *p);


// e2test_cmd.c
void handle_e2test_command(int argc, char *argv[]);


// eval_cmd.c
void handle_eval_command(char *cmdline);

// debug_cmd.c
void handle_debug_command(char *cmdline);

// filesystems.c
int vfs_init(void);
void vfs_console_changed(void);
vmp_t *vfs_mount_device(block_device_t *dev);
int vfs_unmount_device(block_device_t *dev, bool_t gone);
bool_t vfs_device_busy(block_device_t *dev);
int vfs_shutdown(void);
vmp_t *vfs_get_mount(int i);

int bios_chdir(const char *path);
int bios_getcwd(char*buff, size_t size);
int bios_isatty(int fd);
vfile_t *bios_locate(const char *path);
int bios_creat(const char *pathname, mode_t mode);
int bios_unlink(const char *pathname);
int bios_rmdir(const char *pathname);
int bios_chmod(const char *pathname, mode_t mode);
int bios_mkdir(const char *pathname, mode_t mode);
int bios_rename(const char *from, const char *to);
int bios_open(const char *pathname, int flags, mode_t mode);
int bios_close(int fd);
int bios_read(int fd, char *buff, size_t num_bytes);
off_t bios_seek(int fd, off_t offset, int whence);
size_t bios_write(int fd, const char *buff, size_t num_bytes);
ssize_t bios_getdents(int fd, void *dirp, size_t count);


// filetype.c
executable_type_t find_exe_format(int fd);


// go_cmd.c
extern uint32_t go_address;
extern uint32_t program_stack_size;
int call_on_stack(uint32_t fn, int argc, char *argv[], void *stack_top);

/*
 * Who owns memory on the heap: the monitor (as getpid() says in the bare
 * library), the program it's running (the BIOS library's getpid()), and
 * the program's own code and data, which stay claimed after it exits, so
 * that 'go' can run it again, until the next program is loaded.
 */
// break.c: stopping a program with a break on the console
#define EXIT_BREAK              130     // a stopped program's exit status, as for Ctrl-C in a shell
#define EXIT_ILLEGAL            132     // ... stopped for an instruction it can't have (as SIGILL in a shell)
extern volatile bool_t break_requested;
extern volatile bool_t program_running;
extern volatile bool_t command_running;
extern volatile uint32_t program_traps;
void break_received(void);
bool_t break_waiting(void);
void program_break(void) __attribute__((noreturn));
void duart_irq_entry(void);
void pit_irq_entry(void);
int break_abort_now(uint32_t return_pc);
int break_abort_after_trap(void);

#define MONITOR_PID             1
#define PROGRAM_PID             2       // what every program says it is (getpid())
#define LOADED_PROGRAM_OWNER    3

/*
 * A program run by another (bios_exec()) at depth d (1 for one run by the
 * program run from the prompt) has its own heap owner and image owner, so
 * what it leaves behind can be freed without touching its caller's.
 */
#define MAX_EXEC_DEPTH          8
#define EXEC_PID(d)             (0x10 + (d))
#define EXEC_IMAGE_OWNER(d)     (0x20 + (d))
extern pid_t current_program_pid;
pid_t program_pid(pid_t pid);
int bios_exec(const char *path, char *const argv[], int *status);
int exec_program(const char *path, char *const argv[], int *status, char **envp);
uint32_t bios_environ(char **vars);
int bios_system(const char *command);
int find_command_on_disk(char *cmdline, char *name);

// Command line arguments, with quotes (args.c)
int split_args(char *line, char *argv[], int max, bool_t first_only);
int unquote(char *s);
int escape_quotes(const char *value, char *out, size_t room);
extern jmp_buf go_env;
extern int program_exit_code;
void handle_go_command(int argc, char *argv[]);
int go_run(int argc, char *argv[]);

// Running commands, and how the last one went (see main.c)
extern int command_status;
void command_failed(void);
void handle_command(char *cmdline);
void handle_source_command(int argc, char *argv[]);

// heap.c
void bios_free(void *ptr, pid_t pid);
void *bios_malloc(size_t size, pid_t pid);
void clean_heap(pid_t pid);
int heap_claim_range(uint32_t start, uint32_t end, pid_t owner);
bool_t heap_range_in_use(uint32_t start, uint32_t end);
void init_heap(void);
void heap_add_region(uint32_t start, uint32_t end);
int heap_free_region(int n, uint32_t *start, uint32_t *end);
// void _heap_print_free(void);


// io.c
int dbgf(const char *format, ...);
int printk(const char *format, ...);


// load.c
void handle_load_command(int argc, char *argv[]);


// run_cmd.c
void handle_run_command(int argc, char *argv[]);


// main.c
bool_t is_command(const char *cmd, const char *target, int min_target_len, cmd_type_t type);
int parse_truth(char *val);

// memory.c
uint32_t get_ram_end(void);
uint32_t size_ram_area(uint32_t base);
void size_ram(uint32_t *low_size, uint32_t *high_size);
int test_ram(uint32_t start_addr, uint32_t end_addr);
void handle_memtest_command(int argc, char *argv[]);


// rtc_cmd.c
void handle_rtc_command(int argc, char *argv[]);


// safeio.c
uint8_t peek(volatile uint8_t *addr, int *err);
uint8_t poke(volatile uint8_t *addr, uint8_t val, int *err);
uint16_t peekw(volatile uint16_t *addr, int *err);
uint16_t pokew(volatile uint16_t *addr, uint16_t val, int *err);
uint32_t peekl(volatile uint32_t *addr, int *err);
uint32_t pokel(volatile uint32_t *addr, uint32_t val, int *err);


// lineedit.c: the prompt's line editor and command history
char *edit_line(const char *prompt, char *line, int room);
void handle_history_command(int argc, char *argv[]);

// test_cmd.c: for scripts
void handle_test_command(int argc, char *argv[]);
void handle_let_command(int argc, char *argv[]);
void handle_true_command(int argc, char *argv[]);
void handle_false_command(int argc, char *argv[]);
void handle_sleep_command(int argc, char *argv[]);

// main.c: not <command>
void handle_not_command(char *cmdline);

// main.c: built-in command i's name ("" for a prefix such as '?'), NULL after the last
const char *command_name(unsigned int i);


// serial_cmd.c
void handle_ser_command(int argc, char *argv[]);
void handle_keyboard_command(int argc, char *argv[]);


// set_cmd.c
void handle_setbyte_cmd(char *cmdline);
void handle_setword_cmd(char *cmdline);
void handle_setlong_cmd(char *cmdline);


// setup.c
void setup(void);


// showmount_cmd.c
void handle_showmount_command(int argc, char *argv[]);


// syscall.asm
unsigned int trap0_handler(int call_num, int arg1, int arg2, int arg3);
unsigned int trap14_handler(int call_num, int arg1, int arg2);


