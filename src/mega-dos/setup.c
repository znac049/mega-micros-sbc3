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
#include <unistd.h>
#include <errno.h>
#include <machine.h>
#include <extras.h>

#include "micromon.h"
#include "memory.h"
#include "acrtc.h"
#include "mini_curses.h"
#include "coproc.h"

#define PAD_COL 35

static int major = 0;
static int minor = 7;
static int MAGIC_BUILD_NUMBER = 232;


uint32_t ram_low_size;
static int bank1_test = NOT_OK;     // result of bank 1's boot-time test
uint32_t ram_high_size;

uint32_t ram_end;
bool_t duart_present;
bool_t pit_present;
bool_t cf_present;
bool_t hex_display_present;
bool_t acrtc3_present;
bool_t rtc_present;
bool_t oled_present;
bool_t experimental;

static uint8_t jumpers;

char program_name[PATH_MAX];

static char *jumper_txt[6] = {"TxA_EN", "TxB_EN", "XR_EN", "EMU_Boot", "Experimental", "ACRTC_MODE"};

static void pr_section(const char *name, void *start, void *end, int newline) {
    printk(" %-8s $%06X-$%06X  %-7d", name, start, end, (uint32_t)end - (uint32_t)start - 1);
    if (newline != NO) {
        printk("\n");
    }
    else {
        printk(" | ");
    }
}

static void padstr(const char *s, int cols) {
    int l = strlen(s);

    if (l > cols) {
        l = cols;
    }

    for (int i=0; i<l; i++) {
        kputchar(s[i]);
    }

    for (int i=l; i<cols; i++) {
        kputchar('.');
    }
}

static void pr_info(const char *msg, uint32_t start, uint32_t end, int print_nl) {
    kputchar(' ');
    padstr(msg, PAD_COL);
    if ((start & 0xff000000) || (end & 0xff000000)) {
        printk(" [ $%08X-$%08X ]", start, end);
    }
    else {
        printk(" [ $%06X-$%06X     ]", start, end);
    }
    if (print_nl) {
        printk("\n");
    }
}

static void pr_i2c(const char *msg, uint8_t addr) {
    uint8_t mask = 0x40;

    kputchar(' ');
    padstr(msg, PAD_COL);
    printk(" [ Device ID:");

    while (mask) {
        if (addr & mask) {
            kputchar('1');
        }
        else {
            kputchar('0');
        }
        mask = mask >> 1;
    }
    printk("x  ]\n");
}

static void pr_jumpers(uint8_t jumpers) {
    int list_started = NO;

    printk("\n Jumpers JB2: ");
    for (int i=0; i<6; i++) {
        if (jumpers & (1<<i)) {
            if (list_started == YES) {
                printk(", ");
            }
            printk("%s", jumper_txt[i]);
            list_started = YES;
        }
    }
    printk("\n");

}

/*
 * With the PS/2 keyboard as the console's input (so the console's on the
 * screen), a few seconds to stop the boot and read the banner before it
 * scrolls away. SPACE pauses; then any key goes on. Other keys while it
 * counts down are thrown away. The line's erased after, so the boot's
 * output carries on where it was.
 */
#define PAUSE_SECONDS   3

static void boot_pause(void) {
    uint32_t start;
    int shown = -1;

    if ((console_in != CON_SER2) || !ikbd_present) {
        return;
    }

    // A key typed before now (or held at power-on) doesn't count
    while (console_avail() > 0) {
        (void)console_getc();
    }

    start = ticks();
    for (;;) {
        const int left = PAUSE_SECONDS - (int)((ticks() - start) / 1000);

        if (left <= 0) {
            break;
        }
        if (left != shown) {
            printk("\rPress Spacebar to pause boot... %d ", left);
            shown = left;
        }

        console_idle();                 // (the screen's cursor)
        if (console_avail() > 0)  {
            if (console_getc() == ' ') {
                printk("\r\033[KPress Spacebar to continue ");
                while (console_getc() != ' ') {
                    ;
                }
                break;
            }
            else {
                break;
            }
        }
    }

    printk("\r\033[K");
}

static void pr_banner(void) {
    char tmp_str[64];

    cursor_home();
    clear_screen();
    printk("Mega-680x0 Computer System\n");
    printk("Mega-DOS System ROM V%d.%d_%03d starting.\n", major, minor, MAGIC_BUILD_NUMBER);
 
 
    /* Hardware info */
    printk("\nHardware:\n");

    // CPU, and FPU if there's one
    printk(" 68030 Enhanced 32-bit Processor\n");
    if (fpu_type) {
        printk(" %d Floating-Point Coprocessor (FPU)\n", fpu_type);
    }
    else {
        printk(" No Floating-Point Coprocessor (FPU)\n");
    }
    printk(" CPU Clock %dMHz\n", measure_cpu_clock());
    
    // RAM
    if (ram_high_size != 0) {
        snprintf(tmp_str, sizeof(tmp_str), "%dMB RAM detected (Bank 0)", (ram_low_size)/ONE_MEG);
    }
    else {
        snprintf(tmp_str, sizeof(tmp_str), "%dMB RAM detected", (ram_low_size)/ONE_MEG);
    }

    pr_info(tmp_str, RAM_LOW_BASE, RAM_LOW_BASE + ram_low_size-1, NO);
    // Below ram_test_start() was tested by ram_test.asm at reset
    test_ram(ram_test_start(), RAM_LOW_BASE + ram_low_size-1);
    // printk("\n");

    if (ram_high_size != 0) {
        snprintf(tmp_str, sizeof(tmp_str), "%dMB RAM detected (Bank 1)", (ram_high_size)/ONE_MEG);
        pr_info(tmp_str, ram_high_base, ram_high_base + ram_high_size-1, NO);
        bank1_test = test_ram(ram_high_base, ram_high_base + ram_high_size-1);
        // printk("\n");

        // The CPLD's MEM_MAP 1: both banks, one after the other (bank 0 is at 0 too)
        if (ram_block) {
            snprintf(tmp_str, sizeof(tmp_str), "%dMB RAM block (Banks 0+1)",
                     (ram_high_base - RAM_HIGH_BASE + ram_high_size)/ONE_MEG);
            pr_info(tmp_str, RAM_HIGH_BASE, ram_high_base + ram_high_size-1, NO);
        }
    }

    // PI/T
    if (pit_present) {
        pr_info("68230 PI/T detected", (uint32_t)pit_base, (uint32_t)pit_tsr, YES);
    }

    // CF
    if (cf_present) {
        pr_info("Compact Flash hardware detected", (uint32_t)cf_base, (uint32_t)cf_reg_command, YES);
    }

    // Duart
    snprintf(tmp_str, sizeof(tmp_str), "%s duart running at %sMHz",
            (jumpers & 0x04)?"XR68C681":"68681",
            duart_clock_doubled()?"7.3728":"3.6864"
        );
    pr_info(tmp_str, (uint32_t)duart_base, (uint32_t)duart_opr_reset, YES);

    // Hex Display
    if (hex_display_present) {
        pr_info("Hex Display board detected", 0xab0000, 0xab0003, YES);
    }

    // ACRTC3
    if (acrtc3_present) {
        pr_info("63484 ACRTC3 detected", 0xaa0000, 0xaa0002, YES);
        pr_info("Video RAMDAC detected", 0xa90000, 0xa9ffff, YES);
    }

    if (rtc_present) {
        pr_i2c("I2C RTC detected", DS1307_ADDR);
    }

    if (oled_present) {
        pr_i2c("I2C oled display detected", SH1107_ADDR);
        if (sh1107_init() < 0) {
            printk(" --> not functioning correctly - disabling\n");
            oled_present = NO;
        }
    }

    // Jumpers
    pr_jumpers(jumpers);


    /* Firmware info */
    printk("\nFirmware:\n");
    pr_section("init",    &_pretext_start, &_postinit_end, NO);
    pr_section("ro data", &_rodata_start,  &_rodata_end, YES);

    pr_section("code",    &_code_start,    &_code_end, NO);
    pr_section("rw data", &_d_start,       &_data_length, YES);
    // printk   ("%-8s $%06X-$%06X   %d          <-- relocated from $%08X\n", "rw data", (uint32_t)&_d_start, (uint32_t)&_d_start + (uint32_t)&_data_length, (uint32_t)&_data_length, (uint32_t)&_data_load_start);

    pr_section("bss",     &_bss_start,     &_bss_end, YES);

    if (rtc_present) {
        ds1307_time_t t;
        int status;

        i2c_speed(100);
        status = ds1307_read_time(&t);
        if (status >= 0) {
            status = ds1307_read_time(&t);

            printk("\nThe current time is: %02u:%02u:%02u on %02u-%02u-%04u %s\n", 
                t.hours, t.minutes, t.seconds,
                t.date, t.month, t.year+2000,
                (status == 1)?"(halted)":""            );
        }
    }

    if (oled_present) {
        i2c_speed(400);
        sh1107_clear();
        sh1107_pstr(0, 0, "SBC-3\n\nser1@230400\nser2@230400", NULL);
        sh1107_display();
    }

    boot_pause();
}

/*
 * BIOS_RAM_BANK: where a RAM bank is and how much usable RAM it has, as
 * found at boot. A bank that isn't fitted, or failed its boot-time test,
 * has a size of 0.
 */
int bios_ram_bank(int bank, uint32_t *base, uint32_t *size) {
    switch (bank) {
        case 0:
            *base = RAM_LOW_BASE;
            *size = ram_low_size;
            return OK;

        case 1:
            *base = ram_high_base;
            *size = (bank1_test == OK)?ram_high_size:0;
            return OK;

        default:
            errno = EINVAL;
            return NOT_OK;
    }
}

// CACR bits (cmd/cache.cmds.c has them all)
#define CACR_CI         (1 << 3)    // empty the instruction cache

void setup(void) {
    int is_xr;

    size_ram(&ram_low_size, &ram_high_size);
    if (ram_low_size == 0) {
        // This cannot be - we're running in something!
        ram_low_size = FOUR_MEG;
    }
    ram_end = RAM_LOW_BASE + ram_low_size - 1;

    /*
     * The 68030's caches off (and the instruction cache emptied), whatever
     * a warm start left them as. With the instruction cache on, Mega-DOS
     * runs two to three times as fast, but code that writes code has to
     * empty it before running what it wrote: "icache on" turns it on (in
     * /rom0/etc/rc, say). Loading a program empties it (elf.c), so stale
     * code isn't run. The data cache stays off: "dcache on" sets it up.
     */
    set_cacr(CACR_CI);

    /*
     * Now we know how much memory we have, we can
     * safely initialise the heap
     */
    HEXB1(1);
    init_heap();

    HEXB1(2);
    pit_present = is_pit_present();

    HEXB1(3);
    duart_present = is_duart_present();

    cf_present = YES;
    
    HEXB1(4);
    hex_display_present = is_hex_display_present();

    HEXB1(5);
    acrtc3_present = is_acrtc_present();
    
    HEXB1(6);
    rtc_present = is_rtc_present();

    HEXB1(7);
    oled_present = is_oled_present();


    HEXB1(8);
    strcpy(program_name, DEFAULT_PROGRAM_NAME);

    /*
     * The PI/T will always be present on the SBC-3
     */
    HEXB1(9);
    if (pit_present == YES) {
        HEXB1(8);
        *pit_tivr = PIT_VECTOR_NUMBER;
        _claim_pit();

        // Set PIT ports A and B as outputs so we can drive the
        // LEDs (if present).
        *pit_paddr = 0xff;
        *pit_pbddr = 0xff;
    }


    /* Take a look at the jumper settings */
    jumpers = (~(*duart_ip)) & 0x3f;

    // DIAGNOSTIC: show the jumper bits as read (XR_EN is $04)
    // HEXB2(jumpers);
    
    /* Jumper to select XR version of the 68681 duart */
    is_xr = (jumpers & 0x04)?YES:NO;

    /* Jumper to enable experimental features */
    experimental = (jumpers & 0x10)?YES:NO;

    /* 
     * Now we've read the XR jumper, we can setup the duart.
     * From this point on, we can print stuff
     */
    HEXB1(10);
    setup_duart(is_xr);

    /*
     * Is SER2 the keyboard controller (the ATmega328 that makes a PS/2
     * keyboard into an Atari IKBD), or the USB2 connector? It depends on
     * two jumpers, which we can't read, so ask it. On the SBC-4 it's reset
     * first (through the DUART's OP5): the board's reset doesn't reach it.
     */
    ikbd_hardware_reset();
    bool_t keyboard = ikbd_probe();
    if (keyboard) {
        printk("Atari keyboard controller on SER2\n");
    }

    /*
     * The video card next, as with the ACRTC MODE jumper open it's the
     * console, and everything from here on should be on it. The jumper's
     * sense is the original ROM's: open, "console supported" (the console
     * on the screen); fitted, "graphics only" (the console on SER1).
     *
     * The screen's terminal is started even with the console on SER1, if
     * there's a keyboard to use it with (//con, "video console on"). With
     * neither, the screen shows the test card instead, to say the card's
     * working; the terminal takes over from it when it's wanted.
     */
    bool_t want_screen = (jumpers & ACRTC_MODE_JUMPER) ? NO : YES;

    if (acrtc3_present) {
        printk("Configuring ACRTC-3\n");
        acrtc_console = (want_screen || keyboard) ? YES : NO;
        acrtc_init();
    }
    console_route(want_screen);

    /* constants used by the expression evaluator */
    init_constants();

    /* Handlers for system calls via Trap #0/#14 */
    set_isr_handler(32, (unsigned int)trap0_handler);
    set_isr_handler(46, (unsigned int)trap14_handler);

    /* Is there a floating point coprocessor? (An SBC-4 has one) */
    fpu_init();

    /* 
     * Tell the world about the hardware and firmware
     */
    pr_banner();

    /*
     * Bank 1 joins the heap now, after the boot test (which can't test
     * memory the heap is using), and only if it passed.
     */
    if (ram_high_size != 0) {
        if (bank1_test == OK) {
            heap_add_region(ram_high_base, ram_high_base + ram_high_size - 1);
        }
        else {
            printk("Bank 1 failed its test: not using it\n");
        }
    }

    /* Activate any block devices */
    bd_init();

    printk("Mount: ");
    vfs_init();
    printk("\n");;
    
    /* Prepare filesystems for use */
    if (experimental) {
        printk("Activating experimental features.\n");
    }

    printk("\n");
}
