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

#ifndef _CONSOLE_H_
#define _CONSOLE_H_

/*
 * Where the console is: its input, its output, and errors (programs'
 * stderr) each go to one of the serial ports or the ACRTC-3's screen.
 *
 * With the ACRTC MODE jumper open ("console supported", as the original
 * ROM has it), and the card there:
 *     input from SER2, output and errors on the screen (//con)
 * With it fitted ("graphics only"), or no card:
 *     input from, and output and errors to, SER1
 */
typedef enum {
    CON_SER1 = 0,               // //ser1: the DUART's port A
    CON_SER2 = 1,               // //ser2: port B
    CON_SCREEN = 2              // //con: the ACRTC-3's text terminal
} con_dev_t;

extern con_dev_t console_in;
extern con_dev_t console_out;
extern con_dev_t console_err;

void console_route(bool_t screen_mode);
bool_t console_screen_mode(void);
const char *console_path(con_dev_t dev);
const char *console_name(con_dev_t dev);

// The console, wherever it is (BIOS port 0, and the monitor's own I/O)
int console_putc(int c);
int console_getc(void);
int console_avail(void);
int console_flush(void);
void console_idle(void);

int setup_vfs_console_handler(vfs_fs_t *vfs);

#endif
