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
 * The floating point coprocessor: a 68881 or 68882, if the board has one
 * (an SBC-4 does, an SBC-3 doesn't).
 *
 * The monitor doesn't use it itself (it's built for software floating
 * point). Each program gets it as at reset, and the state of the one that
 * ran it is put back after (go_cmd.c), so a program run by another, with
 * system() or spawn(), doesn't change the other's. Programs use it through
 * libmega (fpu.h), which asks BIOS_FPU whether there's one.
 *
 * Without one, an FPU instruction is an F-line exception: in a program,
 * that stops the program (as Pause/Break does), rather than the system.
 */

#include <stdint.h>
#include <stddef.h>
#include <setjmp.h>

#include "micromon.h"
#include "coproc.h"

extern char CODE_START[];       // the start of the monitor's code (ROM)

#define FRAME_68881     0x18    // the size of an idle FSAVE frame
#define FRAME_68882     0x38

int fpu_type = 0;
static uint32_t fline_pc;

void fpu_init(void) {
    const int frame = fpu_probe();

    fpu_type = (frame == 0) ? 0 : (frame == FRAME_68881) ? 68881 : 68882;
    if (fpu_type) {
        fpu_reset();
    }
}

// BIOS_FPU: 0, 68881 or 68882
int bios_fpu(int unused1, int unused2, int unused3) {
    (void)unused1;
    (void)unused2;
    (void)unused3;

    return fpu_type;
}

/*
 * From the F-line exception's handler, with the address of the instruction:
 * stop the program there and then? Only if it's in the program's own code.
 */
int fline_stops_program(uint32_t pc) {
    if ((program_running == YES) && (program_traps == 0) && (pc < (uint32_t)CODE_START)) {
        fline_pc = pc;
        return 1;
    }

    return 0;
}

/* Where the program goes instead (from fline_abort): it ends, as for a break */
void program_fline(void) {
    program_running = NO;

    if (fpu_type == 0) {
        printk("\n*** The program used a floating point coprocessor instruction (at %08lx), "
               "and this board hasn't got one\n", (unsigned long)fline_pc);
    }
    else {
        printk("\n*** The program used an instruction this processor hasn't got (F-line, at %08lx)\n",
               (unsigned long)fline_pc);
    }

    clean_heap(current_program_pid);
    program_exit_code = EXIT_ILLEGAL;
    longjmp(go_env, 1);
}
