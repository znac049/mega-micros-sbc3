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

// BIOS calls
#define BIOS_PUTCHAR		0
#define BIOS_GETCHAR		1
#define BIOS_CHAR_AVAILABLE	2
#define BIOS_EXIT			3
#define BIOS_TICKS			4
#define BIOS_OPEN			5
#define BIOS_CLOSE			6
#define BIOS_CREAT          7
#define BIOS_READ			8
#define BIOS_WRITE			9
#define BIOS_RESET_TICKS    10
#define BIOS_CHDIR          11
#define BIOS_GETCWD         12
#define BIOS_MALLOC         13
#define BIOS_FREE           14
#define BIOS_GETDENTS       15
#define BIOS_TEST           16
#define BIOS_SEEK           17
#define BIOS_ISATTY         18
#define BIOS_STAT           19
#define BIOS_FSTAT          20
#define BIOS_FLUSH          21     // wait until a serial port has sent its output
#define BIOS_RAM_BANK       22     // base and size of a RAM bank (0 or 1)
#define BIOS_REALLOC        23     // resize a malloc()ed block
#define BIOS_TIME           24     // seconds since 1970, from the RTC
#define BIOS_UNLINK         25     // delete a file
#define BIOS_RMDIR          26     // delete an empty directory
#define BIOS_CHMOD          27     // set a file's permissions
#define BIOS_MKDIR          28     // make a directory
#define BIOS_RENAME         29     // rename or move a file or directory
#define BIOS_EXEC           30     // run another program, and come back
#define BIOS_SYSTEM         31     // run a command line, as at the prompt
#define BIOS_ENVIRON        32     // the environment a program was given
#define BIOS_KEYS           33     // key presses and releases (keys.h)
#define BIOS_FPU            34     // the floating point coprocessor (fpu.h)
#define BIOS_CPU_CLOCK      35     // the CPU clock in kHz, as measured at startup
#define BIOS_SER_READ       36     // raw serial: what's arrived on a DUART port (0 SER1, 1 SER2)
#define BIOS_SER_WRITE      37     // raw serial: bytes to a DUART port, untouched
#define BIOS_SER_BAUD       38     // raw serial: a DUART port's speed
#define BIOS_SET_TIME       39     // set the RTC: seconds since 1970

#define NUM_BIOS_CALLS	    40



void bios_free(void *ptr, pid_t pid);
void *bios_malloc(size_t size, pid_t pid);


int do_trap0(uint32_t syscall_num, uint32_t arg1, uint32_t arg2, uint32_t arg3, int *err_num);


int bios_close(int fd);
int bios_isatty(int fd);

struct stat;
int bios_stat(const char *pathname, struct stat *st);
int bios_fstat(int fd, struct stat *st);
int bios_open(const char *pathname, int flags, mode_t mode);
int bios_read(int fd, char *buff, size_t num_bytes);
off_t bios_seek(int fd, off_t offset, int whence);
size_t bios_write(int fd, const char *buff, size_t num_bytes);