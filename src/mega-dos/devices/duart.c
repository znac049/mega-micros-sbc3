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
#include <string.h>
#include <errno.h>
#include <machine.h>
#include <extras.h>

#include "redirect.h"
#include "micromon.h"
#include "console.h"
#include "ikbd.h"

static kduart_port_t channel_a;
static kduart_port_t channel_b;
static kduart_port_t *channels[] = {&channel_a, &channel_b};
static kduart_t duart;

// The IMR is write-only, so keep a copy of what's in it
static uint8_t imr_shadow;

#define SR_IPL_MASK     0x0700

// Change the IMR (call with interrupts off)
static inline void imr_set(uint8_t bits) {
    imr_shadow |= bits;
    *duart_imr = imr_shadow;
}

static inline void imr_clear(uint8_t bits) {
    imr_shadow &= ~bits;
    *duart_imr = imr_shadow;
}

/*
 * Feed the transmitter from the buffer for as long as it will take
 * characters. Once the buffer is empty, stop asking for TxRDY interrupts -
 * TxRDY stays set while the transmitter is idle, so leaving it enabled
 * would interrupt continuously.
 *
 * Called from the interrupt handler, or with interrupts off.
 */
static void tx_service(kduart_port_t *channel) {
    while ((channel->tx_count > 0) && (*channel->sr_csr_reg & SR_TX_READY)) {
        *channel->data_reg = channel->tx_buff[channel->tx_remove];
        channel->tx_remove = (channel->tx_remove + 1) & (TX_BUFFER_SIZE - 1);
        channel->tx_count--;
    }

    if (channel->tx_count == 0) {
        imr_clear(channel->tx_imr_bit);
    }
}

static void tx_flush(kduart_port_t *channel);

/*
 * Put a received character in the channel's buffer (from the interrupt
 * handler, or with interrupts off)
 */
static void rx_put(kduart_port_t *channel, uint8_t ch) {
    // Is there room in the buffer?
    if (channel->rx_count >= RX_BUFFER_SIZE) {
        // The buffer is already full. This should only happen if the sending
        // side has ignored our RTS signal. Set an error led and drop the
        // received char on the floor
        *duart_opr_set = 0x40;
        return;
    }

    channel->rx_buff[channel->rx_insert] = ch;
    channel->rx_insert++;

    if (channel->rx_insert >= RX_BUFFER_SIZE) {
        channel->rx_insert = 0;
    }

    channel->rx_count++;

    // Check that the buffer isn't filling up
    if ((channel->rx_count == HIGH_WATER_MARK) && (channel->rts_asserted == YES)) {
        // Deassert RTS
        *duart_opr_reset = channel->rts_bit;
        channel->rts_asserted = NO;
    }
}

// For the keyboard decoder (ikbd.c), from the DUART's interrupt
void duart_rx_insert(uint8_t port, uint8_t ch) {
    if (port <= 1) {
        rx_put(channels[port], ch);
    }
}

static inline void handle_channel_irq(uint8_t interrupt_status_reg, kduart_port_t *channel) {
    /* Transmitter ready for more? (Only if we asked to be told) */
    if ((interrupt_status_reg & ISR_TX_READY) && (imr_shadow & channel->tx_imr_bit)) {
        tx_service(channel);
    }

    /* Character received interrupt? Take everything the FIFO holds */
    if (interrupt_status_reg & ISR_RX_READY) {
        uint8_t status = *channel->sr_csr_reg;

        while (status & SR_RX_READY) {
            // The status is the character's at the top of the FIFO: read it first
            uint8_t ch = *channel->data_reg;

            /*
             * A break on the console's input (SER1, or SER2 with the
             * ACRTC MODE jumper): drop its null, and stop the program
             */
            if ((status & SR_RECEIVED_BREAK) && (channel == channels[console_in])) {
                break_received();
            }
            else if (status & SR_CHAR_ERRORS) {
                // A bad character: discard it, and set the error LED
                *duart_opr_set = 0x40;
            }
            else if ((channel == &channel_b) && ikbd_present) {
                // The keyboard controller: its own decoder makes the characters
                ikbd_rx(ch);
            }
            else {
                // (With an overrun, this one's good: it's the ones after it that were lost)
                rx_put(channel, ch);
            }

            /*
             * The overrun flag stays set until it's cleared, and while
             * it's set every character would look bad: clear it (and the
             * others), and show the error LED
             */
            if (status & SR_ALL_ERRORS) {
                if (status & SR_OVERRUN_ERROR) {
                    *duart_opr_set = 0x40;
                }

                *channel->cmd_reg = CR_RESET_ERROR;
            }

            status = *channel->sr_csr_reg;
        }
    }
}

// Called by duart_irq_entry (break_entry.asm), which handles the exception frame
void duart_service(void);

void duart_service(void) {
    register uint8_t interrupt_status_reg = *duart_isr;

    handle_channel_irq(interrupt_status_reg, &channel_a);
    handle_channel_irq(interrupt_status_reg >> 4, &channel_b);
}

// The first two rows work on all 68681 variants, but the last two only work
// on the Exar xr68c681
static uint32_t baud_rate_table[4][13] = {
    {50, 110, 134, 200, 300,  600,   1200,  1050,  2400,   4800, 7200, 9600, 38400},
    {75, 110, 134, 150, 300,  600,   1200,  2000,  2400,   4800, 1800, 9600, 19200},
    {75, 110, 134, 150, 3600, 14400, 28800, 57600, 115200, 4800, 1800, 9600, 19200},
    {50, 110, 134, 200, 3600, 14400, 28800, 57600, 115200, 4800, 7200, 9600, 38400},
};

static int find_baudrate(uint32_t baud, uint32_t *table) {
    for (int i=0; i<13; i++) {
        if (table[i] == baud) {
            return i;
        }
    }

    return -1;
}

static int set_baud(kduart_port_t *channel, uint32_t baud) {
    int table = 0;
    uint32_t br = baud;
    int table_offset;
    uint8_t acr = 0;
    int extended = NO;

    if (duart.clock_doubled) {
        br = br >> 1;
    }

    table_offset = find_baudrate(br, baud_rate_table[table]);
    if (table_offset == -1) {
        acr = 0x80;
        table_offset = find_baudrate(br, baud_rate_table[++table]);
    }

    if (table_offset == -1 && duart.is_xr68c681) {
        extended = YES;
        acr = 0;

        table_offset = find_baudrate(br, baud_rate_table[++table]);

        if (table_offset == -1) {
            acr = 0x80;
            table_offset = find_baudrate(br, baud_rate_table[++table]);
        }
    }

    if (table_offset == -1) {
        return NOT_OK;
    }

    // Let anything already queued go at the old speed
    if (channel->tx_irq == YES) {
        tx_flush(channel);
    }

    if (channel != &channel_b) {
        bios_printf(1, "SB(%d): X=%d, ACR=$%02x, CSR=$%02x\n", baud, extended, acr, (table_offset<<4)|table_offset);
    }

    if (extended == YES) {
        *channel->cmd_reg = CR_SET_EXT_RX;
        NOP();
        *channel->cmd_reg = CR_SET_EXT_TX;
        NOP();
    }   
    else {
        *channel->cmd_reg = CR_CLEAR_EXT_RX;
        NOP();
        *channel->cmd_reg = CR_CLEAR_EXT_TX;
        NOP();
    }

    // Select baud rate table 0 or 1
    *channel->acr_reg = acr | ACR_CK_DIV_16;
    *channel->sr_csr_reg = (table_offset << 4) | table_offset;  // Same for Tx and Rx

    return OK;
}

// The speed the ports start at
static uint32_t default_baud(void) {
    if (duart.is_xr68c681) {
        return (duart.clock_doubled)?230400:115200;
    }

    return 38400;
}

static void set_default_baud(kduart_port_t *channel) {
    if (set_baud(channel, default_baud()) == NOT_OK) {
        if (set_baud(channel, 9600) == NOT_OK) {
            *channel->sr_csr_reg = 0x88;
        }
    }
}

// Back to the speed it started at (after looking for the keyboard, say)
int duart_default_baud(uint8_t port) {
    if (port > 1) {
        return NOT_OK;
    }

    set_default_baud(channels[port]);

    return OK;
}

/* Channel independent config */
static inline void init_duart_channel(kduart_port_t *channel) {

    *channel->cmd_reg = CR_RESET_MR_PTR;
    NOP();
    *channel->cmd_reg = CR_RESET_TX;
    NOP();
    *channel->cmd_reg = CR_RESET_RX;
    NOP();

    // if (duart.is_xr68c681 == YES) {
    //     *channel->cmd_reg = CR_SET_EXT_RX;  // Set X bit on xr68c681 for RX
    //     NOP();
    //     *channel->cmd_reg = CR_SET_EXT_TX;  // Set X bit on xr68c681 for TX
    //     NOP();
    // }

    // RTS Rx handshaking is taken care of in code, not hardware
    *channel->mode_regs = 0x13;         // MR1: No RX Handshake, No Parity, 8-bits
    *channel->mode_regs = 0x07;         // MR2: Normal mode, No Tx handshake, Stop bit length=1.000

    *channel->cmd_reg = CR_ENABLE_RX;
    NOP();
    *channel->cmd_reg = CR_ENABLE_TX;
    NOP();

    *duart_opr_set = channel->rts_bit;  // Assert RTS
    channel->rts_asserted = YES;

    set_default_baud(channel);

    channel->rx_insert = 0;
    channel->rx_remove = 0;
    channel->rx_count = 0;

    channel->tx_insert = 0;
    channel->tx_remove = 0;
    channel->tx_count = 0;
}

static void init_duart_structures(void) {
    channel_a.mode_regs = duart_mr1a;
    channel_a.sr_csr_reg = duart_sra;
    channel_a.cmd_reg = duart_cra;
    channel_a.acr_reg = duart_acr;
    channel_a.data_reg = duart_rba;
    channel_a.rts_bit = 1;
    channel_a.tx_imr_bit = IMR_TXRDY_A;

    channel_b.mode_regs = duart_mr1b;
    channel_b.sr_csr_reg = duart_srb;
    channel_b.cmd_reg = duart_crb;
    channel_b.acr_reg = duart_acr;
    channel_b.data_reg = duart_rbb;
    channel_b.rts_bit = 2;
    channel_b.tx_imr_bit = IMR_TXRDY_B;
}

static inline void set_counter(uint16_t val) {
    *duart_ctur = (val>>8);
    *duart_ctlr = (val&0xff);
}

static inline uint16_t get_counter(void) {
    register uint16_t hi = *duart_cur;
    register uint16_t lo = *duart_clr;

    return (hi << 8) | lo;
}

static int is_clock_doubled(void) {
    uint8_t x =*duart_stop_counter;
    uint32_t now = ticks();
    uint32_t target = now + 100;

    uint16_t count;

    (void)x;

    set_counter(0);

    x = *duart_start_counter;
    while (ticks() < target) {
        ;
    }

    x = *duart_stop_counter;
    count = (uint16_t)0xffff - get_counter();

    // DIAGNOSTIC: about $5A for a 3.6864MHz clock, $B4 if doubled
    // HEXB3(count >> 8);

    return (count > 44000)?YES:NO; 
}


int duart_clock_doubled(void) {
    return duart.clock_doubled;
}

void early_duart_setup(int is_xr) {
    init_duart_structures();

    duart.is_xr68c681 = is_xr;
    duart.clock_doubled = is_xr;
}

void setup_duart(int is_xr) {
    *duart_acr = 0x30;  // Baud rate table: set 1, counter is clock/16

    duart.is_xr68c681 = is_xr;
    duart.clock_doubled = is_clock_doubled();

    // Interrupt handler
    *duart_ivr = DUART_VECTOR_NUMBER;
    set_isr_handler(DUART_VECTOR_NUMBER, (unsigned int)duart_irq_entry);

    init_duart_channel(&channel_b);
    init_duart_channel(&channel_a);

    {
        lock_state_t sr;

        LOCK(sr);

        /*
         * RX interrupts on both channels: SER2 can be the console's input
         * (the ACRTC MODE jumper), and the network bridge's data shouldn't
         * wait for something else to interrupt. TxRDY interrupts get
         * turned on as needed.
         */
        imr_shadow = IMR_RXRDY_A | IMR_RXRDY_B;
        *duart_imr = imr_shadow;

        channel_a.tx_irq = DUART_TX_INTERRUPTS?YES:NO;
        channel_b.tx_irq = DUART_TX_INTERRUPTS?YES:NO;

        UNLOCK(sr);
    }
}

static int buffered_rx_char(kduart_port_t *channel) {
    lock_state_t sr;
    int ch;

    // Wait for a character to appear in the buffer (or a break, to stop a program)
     while (channel->rx_count == 0) {
        if (break_waiting() == YES) {
            return -1;
        }
     }

     LOCK(sr);

     ch = channel->rx_buff[channel->rx_remove];

     channel->rx_remove++;
     if (channel->rx_remove >= RX_BUFFER_SIZE) {
        channel->rx_remove = 0;
     }

     // Do we need to assert RTS?
     channel->rx_count--;
     if ((channel->rx_count == LOW_WATER_MARK) && (channel->rts_asserted == NO)) {
        // ReAssert RTS
        *duart_opr_set = channel->rts_bit;
        channel->rts_asserted = YES;
     }

    //  *pit_padr = ~channel->rx_count;

     UNLOCK(sr);

     return ch;
}

static int buffered_rx_available(kduart_port_t *channel) {
    return channel->rx_count;
}

static void polled_tx_char(int ch, kduart_port_t *channel) {
    while ((*channel->sr_csr_reg & SR_TX_READY) == 0) {
        ;
    }

    *channel->data_reg = ch;
}

/*
 * Queue a character for the interrupt handler to send.
 *
 * If the buffer is full we feed the transmitter ourselves while waiting,
 * in case our caller is running at a level that keeps the handler out.
 * With every interrupt masked (IPL 7 - at reset, or in a fault handler)
 * the handler can't run at all, so send what's queued and then this
 * character the old way, keeping everything in order.
 */
static void buffered_tx_char(int ch, kduart_port_t *channel) {
    lock_state_t sr;

    LOCK(sr);

    if ((sr & SR_IPL_MASK) == SR_IPL_MASK) {
        while (channel->tx_count > 0) {
            tx_service(channel);
        }

        polled_tx_char(ch, channel);
        UNLOCK(sr);

        return;
    }

    while (channel->tx_count >= TX_BUFFER_SIZE) {
        tx_service(channel);

        // Let the interrupt handler in for a moment
        UNLOCK(sr);
        LOCK(sr);
    }

    channel->tx_buff[channel->tx_insert] = (uint8_t)ch;
    channel->tx_insert = (channel->tx_insert + 1) & (TX_BUFFER_SIZE - 1);
    channel->tx_count++;

    // Start things off if the transmitter is idle, then let TxRDY drive the rest
    tx_service(channel);

    if (channel->tx_count > 0) {
        imr_set(channel->tx_imr_bit);
    }

    UNLOCK(sr);
}

/*
 * Wait until everything queued has been sent and the transmitter has
 * finished with the last character.
 */
static void tx_flush(kduart_port_t *channel) {
    bool_t empty;

    do {
        lock_state_t sr;

        LOCK(sr);
        tx_service(channel);
        empty = (channel->tx_count == 0)?YES:NO;

        UNLOCK(sr);
    } while (empty == NO);

    while ((*channel->sr_csr_reg & SR_TX_EMPTY) != SR_TX_EMPTY) {
        ;
    }
}

/*
 * The ports themselves: 0 is SER1 (port A), 1 is SER2 (port B). These are
 * //ser1 and //ser2.
 */
int duart_getc(uint8_t port) {
    if (port > 1) {
        return NOT_OK;
    }

    /*
     * Waiting for the console's input - at the prompt, or a program
     * reading its stdin (opened on this port): show the screen's cursor,
     * if the console's output is the screen, and keep the screen looking
     * back as Shift+Page Up/Down ask (they type nothing) while it waits
     */
    if (port == console_in) {
        while (duart_avail(port) == 0) {
            console_idle();
            if (break_waiting() == YES) {
                return -1;
            }
        }
    }

    return buffered_rx_char(channels[port]);
}

int duart_putc(uint8_t port, int c) {
    if (port > 1) {
        return NOT_OK;
    }

    if (channels[port]->tx_irq == YES) {
        buffered_tx_char(c, channels[port]);
    }
    else {
        polled_tx_char(c, channels[port]);
    }

    return c;
}

int duart_avail(uint8_t port) {
    if (port > 1) {
        return NO;
    }

    return buffered_rx_available(channels[port]);
}

int duart_flush(uint8_t port) {
    if (port > 1) {
        return -1;
    }

    tx_flush(channels[port]);

    return 0;
}

/*
 * BIOS ports, for programs and the monitor: 0 is the console, wherever it
 * is (console.c: SER1, or SER2 and the screen), and 1 is SER2.
 */
int bios_getchar(uint8_t port) {
    if (port == 0) {
        if (redirect_stdin() == YES) {
            // Standard input is redirected (redirect.c): from fd 0, -1 at its end
            char ch;

            return (bios_read(0, &ch, 1) == 1) ? (uint8_t)ch : -1;
        }
        return console_getc();
    }

    return duart_getc(port);
}

int kgetchar(void) {
    return bios_getchar(0);
}

int bios_putchar(uint8_t port, int c) {
    if (port == 0) {
        if (redirect_stdout() == YES) {
            // Standard output is redirected (redirect.c): to fd 1, without
            // the '\r's the console needs (a device there adds its own)
            if (c != '\r') {
                char ch = (char)c;

                bios_write(1, &ch, 1);
            }
            return c;
        }
        return console_putc(c);
    }

    return duart_putc(port, c);
}

int kputchar(int c) {
    return bios_putchar(0, c);
}

int bios_char_available(uint8_t port) {
    if (port == 0) {
        if (redirect_stdin() == YES) {
            return 1;           // (at the end, the read gets -1)
        }
        return console_avail();
    }

    return duart_avail(port);
}

int kchar_available(void) {
    return bios_char_available(0);
}

char *bios_gets(uint8_t port, char *s) {
    int ch;
    int i = 0;

    if (port > 1) {
        return NULL;
    }

    while ((ch = bios_getchar(port)) != -1) {
        switch(ch) {
            case '\r': case '\n':
                s[i] = EOS;
                bios_putchar(port, '\n');

                return s;

            case BS:
                if (i) {
                    bios_putchar(port, BS);
                    bios_putchar(port, ' ');
                    bios_putchar(port, BS);
                    i--;
                }
                break;

            default:
                bios_putchar(0, ch);
                s[i++] = ch;
                break;
        }
    }

    return NULL;
}

char *kgets(char *s) {
    return bios_gets(0, s);
}

int bios_puts(uint8_t port, const char *s) {
    while (*s) {
        bios_putchar(port, *s++);
    }

    return 0;
}

int kputs(const char *s) {
    return bios_puts(0, s);
}

int kprintf(const char *format, ...) {
	int res;
	va_list args;
	char buffer[512];

	va_start(args, format);
	res = vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);

	bios_puts(0, buffer);

	return res;
}

int bios_printf(uint8_t port, const char *format, ...) {
	int res;
	va_list args;
	char buffer[512];

	va_start(args, format);
	res = vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);

	bios_puts(port, buffer);

	return res;
}

int bios_set_baud(uint8_t port, uint32_t baudrate) {
    if (port > 1) {
        return NOT_OK;
    }

    return set_baud(channels[port], baudrate);
}

/*
 * Raw serial access, for programs that run their own protocol on a port
 * (PPP, say): BIOS_SER_READ, BIOS_SER_WRITE and BIOS_SER_BAUD. The port is
 * the DUART's (0 is SER1, 1 is SER2), not the BIOS's console-first
 * numbering. Bytes go through untouched (no "\r\n" for '\n'), and reading
 * doesn't wait. A port that's the console's input or output is refused
 * (EBUSY): the console would take bytes that are the program's, or mix its
 * own in.
 */
static int raw_port_ok(uint32_t port) {
    if (port > 1) {
        errno = EINVAL;
        return NO;
    }
    if (((uint32_t)console_in == port) || ((uint32_t)console_out == port) ||
        ((uint32_t)console_err == port)) {
        errno = EBUSY;
        return NO;
    }
    return YES;
}

// Whatever's arrived, up to max bytes, without waiting: the number read
int bios_ser_read(uint32_t port, uint8_t *buf, uint32_t max) {
    uint32_t n = 0;

    if (!raw_port_ok(port)) {
        return NOT_OK;
    }

    while ((n < max) && (buffered_rx_available(channels[port]) > 0)) {
        const int ch = buffered_rx_char(channels[port]);

        if (ch < 0) {
            break;              // (a break, to stop the program)
        }
        buf[n++] = (uint8_t)ch;
    }

    return (int)n;
}

// len bytes, as they are (waiting for room in the send buffer): len
int bios_ser_write(uint32_t port, const uint8_t *buf, uint32_t len) {
    if (!raw_port_ok(port)) {
        return NOT_OK;
    }

    for (uint32_t i = 0; i < len; i++) {
        duart_putc((uint8_t)port, buf[i]);
    }

    return (int)len;
}

int bios_ser_baud(uint32_t port, uint32_t baud, uint32_t unused) {
    (void)unused;

    if (!raw_port_ok(port)) {
        return NOT_OK;
    }
    if (bios_set_baud((uint8_t)port, baud) == NOT_OK) {
        errno = EINVAL;
        return NOT_OK;
    }
    return OK;
}

int kio_rx_info(void) {
    bios_printf(1, "0: ins=%d, rem=%d, #=%d, rts=%d    ", 
        channel_a.rx_insert, channel_a.rx_remove, channel_a.rx_count, channel_a.rts_asserted);   
    bios_printf(1, "1: ins=%d, rem=%d, #=%d, rts=%d\n", 
        channel_b.rx_insert, channel_b.rx_remove, channel_b.rx_count, channel_b.rts_asserted);

    return channel_a.rx_count;
}

int bios_flush(uint8_t port) {
    if (port == 0) {
        return console_flush();
    }

    return duart_flush(port);
}

// Work out which port a path names
static int duart_open(vfile_t *file, const char *pathname) {
    if (strcasecmp(pathname, "//ser1") == 0) {
        file->minor = 0;
    }
    else if (strcasecmp(pathname, "//ser2") == 0) {
        file->minor = 1;
    }
    else {
        errno = ENOENT;
        return NOT_OK;
    }

    return OK;
}

static int handles_path(const char *pathname) {
    if ((strcasecmp(pathname, "//ser1") == 0) || (strcasecmp(pathname, "//ser2") == 0)) {
        return YES;
    }

    return NO;
}

static int duart_isatty(uint8_t port) {
    if (port > 1) {
        return NOT_OK;
    }

    
    return YES;
}
int setup_vfs_duart_handler(vfs_fs_t *vfs) {
    if (vfs == NULL) {
        return NOT_OK;
    }

    vfs->type = VFS_TYPE_CHAR;
    vfs->handles_path = handles_path;
    vfs->name = "68681 duart";

    // The ports themselves, not the console
    vfs->api.chardev.open = duart_open;
    vfs->api.chardev.putchar = duart_putc;
    vfs->api.chardev.getchar = duart_getc;
    vfs->api.chardev.char_available = duart_avail;
    vfs->api.chardev.flush = duart_flush;
    vfs->api.chardev.isatty = duart_isatty;

    return OK;
}
