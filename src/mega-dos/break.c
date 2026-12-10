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


#include <stdint.h>
#include <stddef.h>
#include <setjmp.h>
#include <errno.h>

#include "micromon.h"

/*
 * Stopping a program with a break on the console's input: SER1 (DUART
 * port A), or SER2 (port B) when the console is on the screen (console.c).
 *
 * A break makes the DUART put a null character, marked "received break",
 * into that port's receive FIFO. The receive interrupt sees the mark, drops
 * the character and calls break_received(). What happens then depends on
 * what was interrupted:
 *
 *  - the program's own code (anywhere that isn't the monitor's, which is
 *    all in ROM): the interrupt returns to program_break() instead of to
 *    the program, so even a program stuck in a loop is stopped;
 *  - a BIOS call the program made: the call carries on to the end, so a
 *    filesystem isn't left half-changed, and the program is stopped as the
 *    call returns. A call that's waiting for console input gives up;
 *  - no program at all: scripts stop before their next line.
 *
 * Interrupts that land in monitor code outside a BIOS call (the PI/T's
 * tick handler, say) leave the break pending: the next tick or BIOS call
 * stops the program.
 */

extern char CODE_START[];               // the start of the monitor's code (ROM)

volatile bool_t break_requested = NO;   // a break arrived, not yet dealt with
volatile bool_t program_running = NO;   // between 'go' starting a program and it ending
volatile bool_t command_running = NO;   // a command line (typed, or a startup script's)
volatile uint32_t program_traps = 0;    // how deep in BIOS calls the program is

// From the DUART's receive interrupt
void break_received(void) {
    break_requested = YES;
}

/*
 * From an interrupt handler (via irq_entry in break_entry.asm), with the
 * address it will return to: stop the program there and then?
 */
int break_abort_now(uint32_t return_pc) {
    return ((break_requested == YES) && (program_running == YES) && (program_traps == 0) &&
            (return_pc < (uint32_t)CODE_START))?1:0;
}

// From trap0_handler, as the program's outermost BIOS call returns
int break_abort_after_trap(void) {
    return ((break_requested == YES) && (program_running == YES))?1:0;
}

/*
 * Should a BIOS call that's waiting (for input) give up? Yes for a program,
 * and for a command such as "cat //ser2", which would wait for ever. Not
 * at the prompt, where a break that came while nothing ran is forgotten.
 */
bool_t break_waiting(void) {
    if ((break_requested == YES) && ((program_running == YES) || (command_running == YES))) {
        errno = EINTR;
        return YES;
    }

    return NO;
}

/*
 * Where the program goes instead (from break_abort): it ends as though it
 * had called exit(EXIT_BREAK). Its files are closed by go_run(), as for
 * any other exit. The flag stays set, so scripts stop too; the prompt
 * clears it.
 */
void program_break(void) {
    program_running = NO;

    printk("\n*** Break\n");

    clean_heap(current_program_pid);
    program_exit_code = EXIT_BREAK;
    longjmp(go_env, 1);
}
