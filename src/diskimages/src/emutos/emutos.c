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
 * emutos [<loader>]
 *
 * Loads a raw binary (by default /rom0/boot/emutos_loader) at $380000 and
 * jumps to its first byte. It never comes back.
 *
 * The file is staged in a block from the monitor's heap first, as the
 * netbsd command does with a kernel: the monitor's own tables (mounts,
 * open files) live at the top of the heap, which may well be where the
 * loader is going, and they're needed until the file has been read. Then
 * a trampoline (boot.asm), copied up beyond the staged file with its own
 * stack, turns interrupts and the caches off, copies the file to $380000
 * and jumps there.
 *
 * The trampoline copies forwards, so the staged copy may overlap the
 * destination as long as it starts at or above it. A staged copy below
 * the destination mustn't reach it.
 *
 * Like netbsd, this puts the CompactFlash card back into 16-bit transfer
 * mode first: the monitor uses 8-bit mode, and drivers that read the data
 * register 16 bits at a time get one byte per read in that mode.
 *
 * It also stops the interrupts the monitor set up. The monitor's PI/T
 * timer interrupts every millisecond (level 1, vector 68), and EmuTOS
 * doesn't know about the PI/T: its vector 68 is 0, so the first tick after
 * EmuTOS lowers the interrupt mask sends the CPU to address 0. The DUART's
 * interrupts are masked too; EmuTOS sets up its own.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stddef.h>
#include <ctype.h>
#include <fcntl.h>
#include <unistd.h>

#include <bios.h>

#define LOAD_ADDR       0x380000UL
#define DEFAULT_LOADER  "/rom0/boot/emutos_loader"

#define NUM_BANKS       2
#define BOOT_STACK      1024            // trampoline's stack

#define ALIGN4(x)       (((x) + 3) & ~3UL)

typedef struct {
    uint32_t base;
    uint32_t size;                      // 0 if missing (or failed its test)
} ram_bank_t;

#define CF_REG(n)       (*(volatile uint8_t *)(0xAE0000 + 2 * (n)))
#define CF_FEATURE      CF_REG(1)
#define CF_DRIVE_HEAD   CF_REG(6)
#define CF_COMMAND      CF_REG(7)
#define CF_STATUS       CF_REG(7)
#define CF_ST_BUSY      0x80
#define CF_ST_ERROR     0x01
#define CF_CMD_SET_FEATURES     0xEF
#define CF_FEATURE_16BIT        0x81    /* disable 8-bit data transfers */

// 68230 PI/T timer (odd addresses, from $AF0001)
#define PIT_REG(n)      (*(volatile uint8_t *)(0xAF0001 + 2 * (n)))
#define PIT_TCR         PIT_REG(0x10)   // timer control
#define PIT_TIVR        PIT_REG(0x11)   // timer interrupt vector
#define PIT_TSR         PIT_REG(0x1a)   // timer status: write 1 to clear ZDS

// 68681 DUART (odd addresses, from $AD0001)
#define DUART_REG(n)    (*(volatile uint8_t *)(0xAD0001 + 2 * (n)))
#define DUART_IMR       DUART_REG(5)    // interrupt mask (write)
#define DUART_STOP_CTR  DUART_REG(15)   // read: stop the counter/timer

// From boot.asm - treated as bytes to copy, never called in place
extern const uint8_t boot_trampoline[];
extern const uint8_t boot_trampoline_end[];

typedef void (*trampoline_t)(uint32_t len, const void *src, void *dest, void *entry, void *new_sp);


static int cf_wait_not_busy(void) {
    for (long i = 0; i < 1000000; i++) {
        if (!(CF_STATUS & CF_ST_BUSY)) {
            return OK;
        }
    }
    return NOT_OK;
}

static void cf_restore_16bit(void) {
    CF_DRIVE_HEAD = 0xE0;               /* select the master */
    if (cf_wait_not_busy() != OK) {
        printf("CF: card busy, not switching back to 16-bit mode\n");
        return;
    }
    CF_FEATURE = CF_FEATURE_16BIT;
    CF_COMMAND = CF_CMD_SET_FEATURES;
    for (int i = 0; i < 5; i++) {       /* BSY can take 400 ns to appear */
        (void)CF_STATUS;
    }
    if (cf_wait_not_busy() != OK || (CF_STATUS & CF_ST_ERROR)) {
        printf("CF: couldn't switch the card back to 16-bit mode (status $%02x)\n",
            CF_STATUS);
    }
}

/*
 * Leave the PI/T and DUART as quiet as after a reset, so nothing
 * interrupts EmuTOS before it has set them up (or, for the PI/T, ever).
 * Interrupts are off: console output must already have gone.
 */
static void quiet_devices(void) {
    __asm__ volatile ("move.w #0x2700,%%sr" ::: "memory");

    PIT_TCR = 0x00;                     // timer off, no interrupts
    PIT_TSR = 0x01;                     // clear a pending zero-detect
    PIT_TIVR = 0x0f;                    // the reset value ("uninitialised")

    DUART_IMR = 0x00;                   // no DUART interrupts
    (void)DUART_STOP_CTR;               // and clear the counter's
}

// The ACRTC-3 video card: the HD63484 at $AA0000, its RAMDAC at $A90000
#define ACRTC_AR        (*(volatile uint16_t *)0xAA0000)   // write: address reg
#define ACRTC_SR        (*(volatile uint16_t *)0xAA0000)   // read: status
#define ACRTC_DR        (*(volatile uint16_t *)0xAA0002)
#define DAC_PIXEL_MASK  (*(volatile uint8_t *)0xA90005)
#define ACRTC_SR_WFR    0x02
#define ACRTC_IDLE      0x23            // CED, WFR, WFE: set after an abort

static void acrtc_reg(uint16_t reg, uint16_t val) {
    ACRTC_AR = reg;
    ACRTC_DR = val;
}

static int acrtc_put(uint16_t w) {
    for (long i = 0; i < 100000; i++) {
        if (ACRTC_SR & ACRTC_SR_WFR) {
            ACRTC_DR = w;
            return OK;
        }
    }
    return NOT_OK;
}

/*
 * Leave the ACRTC as Steve Crompton's monitor does before its EM command
 * starts EmuTOS: idle with empty FIFOs, in 640x480 16-colour mode, with
 * its drawing set up. EmuTOS assumes all of that, and waits without limit
 * for the ACRTC, so anything else (a command half sent, say) hangs it.
 * The values are the ones in Steve's ROM (v2.05). Returns NO if the
 * ACRTC stopped taking commands.
 */
static bool_t reset_acrtc(void) {
    int ok = OK;

    // CCR: abort, which empties the FIFOs. Give the status a moment to
    // settle, but carry on whatever it says: the card is there (a missing
    // one would have bus-errored on the write), and the set-up below also
    // clears CCR's ABT bit, which must never be left set: while it is,
    // the ACRTC ignores every command, so nothing would be drawn.
    acrtc_reg(0x02, 0x8000);
    uint16_t status = 0;
    for (long i = 0; i < 10000; i++) {
        status = ACRTC_SR & 0xff;
        if ((status & ACRTC_IDLE) == ACRTC_IDLE) {
            break;
        }
    }
    if ((status & ACRTC_IDLE) != ACRTC_IDLE) {
        printf("ACRTC3: status $%02x after an abort (expected $%02x set)\n",
               status, ACRTC_IDLE);
    }

    acrtc_reg(0x04, 0x8028);            // OMR, stopped while it's set up
    acrtc_reg(0x82, 0x630C);            // VGA timing
    acrtc_reg(0x84, 0x024F);
    acrtc_reg(0x86, 0x020D);
    acrtc_reg(0x88, 0x2002);
    acrtc_reg(0x8A, 0x01E0);
    acrtc_reg(0x98, 0x5D10);
    acrtc_reg(0xE8, 0xFF00);
    acrtc_reg(0xEA, 0x0000);
    DAC_PIXEL_MASK = 0x0F;              // mode 16: 16 colours
    acrtc_reg(0xCA, 160);               // MWR
    acrtc_reg(0xCC, 0);                 // start address
    acrtc_reg(0xCE, 0);
    acrtc_reg(0x02, 0x0200);            // CCR: 4 bits per pixel, running
    acrtc_reg(0x06, 0xC00B);            // DCR
    acrtc_reg(0x04, 0xC028);            // OMR: started

    ACRTC_AR = 0x00;                    // the FIFO, from here on
    {
        static const uint16_t setup[] = {
            0x0805, 0x0000,             // WPR Pr05-Pr07: pattern control
            0x0806, 0x0000,
            0x0807, 0x70F0,
            0x0800, 0x0000,             // WPR CL0, CL1
            0x0801, 0x8888,
            0x1800, 0x0010,             // WPTN: 16 words of ones
            0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
            0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
            0x0400, 0x4000, 0x0000,     // ORG: base screen, word 0
        };

        for (size_t i = 0; i < sizeof(setup) / sizeof(setup[0]) && ok == OK; i++) {
            ok = acrtc_put(setup[i]);
        }
    }

    if (ok != OK) {
        printf("The video card isn't accepting commands\n");
        return NO;
    }
    return YES;
}

static int read_fully(int fd, uint8_t *dest, uint32_t num_bytes) {
    while (num_bytes > 0) {
        int got = read(fd, dest, num_bytes);

        if (got <= 0) {
            if (got == 0) {
                errno = EIO;            // file shorter than lseek said
            }

            return NOT_OK;
        }

        dest += got;
        num_bytes -= got;
    }

    return OK;
}

int main(int argc, char *argv[]) {
    uint32_t tramp_size = boot_trampoline_end - boot_trampoline;
    uint32_t size, want, image, tramp, stack_top, block_end;
    ram_bank_t banks[NUM_BANKS];
    int fits = 0;
    char *loader = DEFAULT_LOADER;
    uint8_t *block;
    off_t end;
    int fd;

    if (argc > 2) {
        printf("usage: emutos [<loader binary>]\n");
        return 1;
    }

    if (argc == 2) {
        loader = argv[1];
    }

    // What RAM did the monitor find?
    for (int b = 0; b < NUM_BANKS; b++) {
        if (syscall(BIOS_RAM_BANK, b, (int)&banks[b].base, (int)&banks[b].size) != OK) {
            printf("The monitor can't report its RAM: is it out of date?\n");
            return 2;
        }
    }

    printf("Loading '%s'...\n", loader);
    fd = open(loader, O_RDONLY);
    if (fd < 0) {
        printf("Couldn't open '%s' (errno=%d)\n", loader, errno);
        return 3;
    }

    end = lseek(fd, 0, SEEK_END);
    if ((end <= 0) || (lseek(fd, 0, SEEK_SET) != 0)) {
        printf("'%s' is empty, or its size can't be found\n", loader);
        close(fd);
        return 3;
    }

    size = (uint32_t)end;

    // All of it has to land in RAM that's there
    for (int b = 0; b < NUM_BANKS; b++) {
        if ((banks[b].size != 0) && (LOAD_ADDR >= banks[b].base) &&
            (LOAD_ADDR + size <= banks[b].base + banks[b].size)) {
            fits = 1;
        }
    }

    if (!fits) {
        printf("$%08lx-$%08lx isn't all in working RAM (is bank 1 fitted?)\n",
               LOAD_ADDR, LOAD_ADDR + size - 1);
        close(fd);
        return 4;
    }

    printf("Loader: %u bytes, to $%08lx-$%08lx\n", size, LOAD_ADDR, LOAD_ADDR + size - 1);

    /*
     * One block for the file, the trampoline and its stack. It isn't
     * freed: if we get as far as using it, we never come back, and if we
     * don't, the monitor frees it when this program exits.
     */
    want = 4 + ALIGN4(size) + ALIGN4(tramp_size) + BOOT_STACK;
    block = malloc(want);
    if (block == NULL) {
        printf("Not enough free memory to stage the loader (%u bytes needed)\n", want);
        close(fd);
        return 4;
    }

    image = ((uint32_t)block + 3) & ~3UL;
    tramp = image + ALIGN4(size);
    stack_top = (tramp + ALIGN4(tramp_size) + BOOT_STACK) & ~3UL;
    block_end = (uint32_t)block + want;

    /*
     * A forward copy is safe if the staged file starts at or above where
     * it's going (and then the trampoline, after it, is clear of the
     * copy). Below it, the block mustn't reach the destination at all.
     */
    if ((image < LOAD_ADDR) && (block_end > LOAD_ADDR)) {
        printf("The staging area ($%08x-$%08x) overlaps $%08lx: not enough free memory\n",
               image, block_end - 1, LOAD_ADDR);
        close(fd);
        return 4;
    }

    if (read_fully(fd, (uint8_t *)image, size) != OK) {
        printf("Failed to read '%s' (errno=%d)\n", loader, errno);
        close(fd);
        return 5;
    }

    close(fd);

    cf_restore_16bit();

    memcpy((void *)tramp, boot_trampoline, tramp_size);

    printf("Starting the loader at $%08lx...\n", LOAD_ADDR);

    // Console output is sent under interrupts, which the trampoline turns
    // off: make sure it has all gone before anything is overwritten
    fflush(NULL);

    quiet_devices();

    /*
     * EmuTOS expects the ACRTC set up as Steve's monitor leaves it. That's
     * done last, with interrupts off: the console draws on the card too
     * (keeping a glyph in its pattern RAM, its colours, its origin), so
     * anything printed after it would undo some of it. (Nothing can be
     * printed now, so a complaint from it isn't seen: EmuTOS will hang.)
     */
    (void)reset_acrtc();

    // There's no coming back from here
    ((trampoline_t)tramp)(size, (void *)image, (void *)LOAD_ADDR, (void *)LOAD_ADDR, (void *)stack_top);

    return 0;                           // not reached
}
