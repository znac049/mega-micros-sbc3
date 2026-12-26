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
 * bootcheck: a stand-in for a Linux kernel, to check what the linux command
 * hands over without needing a real one. It's linked as Linux/m68k is (from
 * $1000, entered at $2000, with bootinfo expected at _end), and prints what
 * it finds on DUART channel A, at whatever speed the monitor left it.
 *
 *      linux -i <any file> /rom0/boot/bootcheck some arguments
 *
 * It isn't a Mega-DOS program: it uses nothing but the hardware. It only
 * works loaded at RAM starting at 0, as it isn't position-independent.
 */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

#define DUART_REG(n)    (*(volatile u8 *)(0xAD0001 + 2 * (n)))
#define DUART_SRA       DUART_REG(1)
#define DUART_TBA       DUART_REG(3)
#define PIT_TCR         (*(volatile u8 *)0xAF0021)

extern u8 _end[], _bss_start[];

// What Linux looks like at its start: a branch, then the magic number
__asm__ (
    ".section .head,\"ax\"\n"
    "       bra.s   1f\n"
    "       .long   0x4249561a, 0\n"
    "1:     bra.l   _start\n"
    "       .org    0x1000\n"
    "       .globl  _start\n"
    "_start: lea    stack_top,%sp\n"
    "       jbsr    check\n"
    "1:     stop    #0x2700\n"
    "       bra.s   1b\n"
    ".previous\n"
);

u8 stack[2048] __attribute__((aligned(4)));
__asm__ (".globl stack_top\n.set stack_top, stack+2048\n");

static u32 not_zeroed[64];              // to check the BSS has been

static void put(char c) {
    if (c == '\n') {
        put('\r');
    }
    while (!(DUART_SRA & 4)) {
    }
    DUART_TBA = c;
}

static void puts_(const char *s) {
    while (*s) {
        put(*s++);
    }
}

static void hex(u32 v) {
    for (int i = 28; i >= 0; i -= 4) {
        put("0123456789abcdef"[(v >> i) & 15]);
    }
}

static void item(const char *name, u32 v) {
    puts_(name);
    hex(v);
}

void check(void) {
    static u32 tc = 0xffffffff;
    u32 cacr, sr = 0, vbr, bad = 0, sum = 0, tag;
    u8 *p = _end;

    __asm__ volatile ("movec %%cacr,%0" : "=d" (cacr));
    __asm__ volatile ("movec %%vbr,%0" : "=d" (vbr));
    __asm__ volatile ("move.w %%sr,%0" : "+d" (sr));
    __asm__ volatile ("pmove %%tc,%0" : "=m" (tc));

    puts_("\n\nbootcheck: started\n");
    item("  SR=", sr);
    item(" CACR=", cacr);
    item(" TC=", tc);
    item(" VBR=", vbr);
    item(" PIT TCR=", PIT_TCR);
    puts_("\n");

    for (int i = 0; i < 64; i++) {
        bad |= not_zeroed[i];
    }
    puts_(bad ? "  BSS: NOT ZEROED\n" : "  BSS: zeroed\n");
    item("  bootinfo at ", (u32)p);
    puts_("\n");

    do {
        u32 size = ((u16 *)p)[1];

        tag = ((u16 *)p)[0];
        item("    tag ", tag);
        item(" size ", size);
        if (tag == 7) {
            puts_(" \"");
            puts_((char *)p + 4);
            puts_("\"");
        }
        else {
            for (u32 i = 4; tag != 0 && i < size; i += 4) {
                item(" ", *(u32 *)(p + i));
            }
        }
        puts_("\n");

        if (tag == 6) {
            u8 *r = *(u8 **)(p + 4);
            u32 n = *(u32 *)(p + 8);


            for (u32 i = 0; i < n; i++) {
                sum += r[i];
            }
            item("      ramdisk: sum of its bytes ", sum);
            puts_("\n");
        }

        if ((tag != 0) && ((size < 4) || (size & 3))) {
            puts_("    BAD SIZE\n");
            break;
        }
        p += size;
    } while (tag != 0);

    puts_("bootcheck: done\n");
}
