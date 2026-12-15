#ifndef _IKBD_H_
#define _IKBD_H_

/*
 * The SBC-3's keyboard controller: an ATmega328 that turns a PS/2 keyboard
 * (and mouse) into an Atari ST "intelligent keyboard" (IKBD). Jumpers
 * connect it, instead of the USB2 connector, to the DUART's port B (SER2).
 *
 * At startup ikbd_probe() asks SER2 whether it's there (an IKBD answers a
 * reset). If it is, everything that arrives on SER2 goes through the
 * decoder here, which turns key presses into characters - ASCII, and VT100
 * escape sequences for the cursor and function keys - so //ser2 (and the
 * console, when its input is SER2) reads like a terminal. The mouse and
 * joysticks are turned off.
 *
 * On the SBC-4 the controller's RESET is the DUART's OP5, rather than the
 * board's reset: ikbd_hardware_reset() pulses it, at startup before the
 * probe. (On the SBC-3, OP5 only lights an LED.)
 */

typedef enum {
    KBD_UK = 0,
    KBD_US = 1
} kbd_layout_t;

extern volatile bool_t ikbd_present;

bool_t ikbd_probe(void);            // look for it, and use it if it's there
void ikbd_hardware_reset(void);     // SBC-4: reset the ATmega (OP5), and let it start
void ikbd_enable(bool_t on);        // use it (or not) without asking
void ikbd_set_layout(kbd_layout_t layout);
kbd_layout_t ikbd_layout(void);
uint8_t ikbd_version(void);         // its answer to reset ($F1), or 0

// Every byte from SER2, while it's in use (from the DUART's interrupt)
void ikbd_rx(uint8_t b);

// Key events for programs (keys.h): the BIOS call, and a program ending
int bios_keys(int op, int unused1, int unused2);
void ikbd_program_ended(pid_t pid);

#endif
