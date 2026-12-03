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

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <machine.h>
#include <extras.h>

#include "micromon.h"
#include "expr.h"

#define DONE 1

#define TICKS_PER_SECOND 1000

static int calculated_xsum = 0;
static uint32_t data_records = 0;       // S1/S2/S3 records read, for S5/S6 to check
static uint32_t bad_records = 0;

static inline int hexval(char c) {
    if (('0' <= c) && (c <= '9')) {
        return c - '0';
    }

    c = tolower(c);
    if (('a' <= c) && (c <= 'f')) {
        return c - 'a' + 10;
    }

    return -1;
}

static int get_hex_bytes(int num_bytes, bool_t *error) {
    int res = 0;
    int nibble;
    int byte = 0;

    if (error != NULL) {
        *error = NO;
    }

    if ((num_bytes < 0) || (num_bytes > 8)) {
        if (error != NULL) {
            *error = YES;
        }

        return 0;
    }

    for (int i=0; i<num_bytes; i++) {
        nibble = hexval(kgetchar());

        if (nibble == -1) {
            printk("ERROR\n");
            if (error != NULL) {
                *error = YES;
            }

            return 0;
        }

        if (i & 1) {
            byte = byte | nibble;
            res = (res << 8) | byte;

            calculated_xsum += byte;
        }
        else {
            byte = nibble << 4;
        }
    }

    return res;
}

int compare_xsums(void) {
    int calc = ~calculated_xsum & 0xff;
    int rx_xsum = get_hex_bytes(2, NULL);

    // printk("\nComparing checksums: %02x and %02x\n", calc, rx_xsum);

    return (calc == rx_xsum)?OK:NOT_OK;
}

static int read_data(uint8_t *address, size_t count) {
    bool_t error;

    for (size_t i=0; i<count; i++) {
        int val = get_hex_bytes(2, &error);

        if (error == YES) {
            return NOT_OK;
        }

        *address++ = (uint8_t)val;
    }

    return OK;
}

static int load_single_srec(void) {
    char c = kgetchar();
    int res = OK;
    size_t count;
    uint8_t *address;
    bool_t count_error = NO;
    bool_t address_error = NO;

    // printk("Is '%c' (%d) the start of a valid S-Record?\n", isalnum(c)?c:'.', c);

    // Line endings can be CR, LF or CR LF: skip what's left of the last one
    while ((c == '\n') || (c == '\r') || (c == ' ') || (c == '\t')) {
        c = kgetchar();
    }

    if (c != 'S') {
        // Skip the line
        while ((c != '\r') && (c != '\n')) {
            c = kgetchar();
        }

        return NOT_OK;
    }

    calculated_xsum = 0;
    c = kgetchar();

    // printk("S-Record type is '%c' (%d)\n", isalnum(c)?c:'.', c);

    // We have a possible S-Record
    switch(c) {
        case '0':
            // Vendor specific header
            count = get_hex_bytes(2, &count_error);
            address = (uint8_t *)get_hex_bytes(4, &address_error);

            if (count_error || address_error || address != 0 || count < 3) {
                printk("\nProblem reading count/address part of record\n");
                res = NOT_OK;
            }
            else {
                char pname[PATH_MAX];
                char *p = pname;

                printk("Filename: ");
                for (size_t i=0; i<count-3; i++) {
                    uint8_t b = (uint8_t)get_hex_bytes(2, NULL);

                    if (i < PATH_MAX-1) {
                        *p++ = isalnum(b)?b:'.';
                    }
                    kputchar(isalnum(b)?b:'.');
                }
                *p = EOS;

                if (compare_xsums() != OK) {
                    printk(" (Bad checksum)");
                }
                else {
                    strcpy(program_name, pname);
                }
                kputchar('\n');
            }
            break;

        case '1':
            // Data record - 16-bit address
            count = get_hex_bytes(2, &count_error);
            address = (uint8_t *)get_hex_bytes(4, &address_error);

            if (count_error || address_error || count < 3) {
                printk("\nProblem reading count/address part of record\n");
                res = NOT_OK;
            }
            else {
                printk("\r%04x", address);
                if (hex_display_present == YES) {
                    HEXL0(address);
                }

                data_records++;
                if (read_data(address, count-3) == OK) {
                    if (compare_xsums() != OK) {
                        printk(" (failed checksum)");
                        res = NOT_OK;
                    }
                }
                else {
                    res = NOT_OK;
                }
            }
            break;

        case '2':
            // Data record - 24-bit address
            count = get_hex_bytes(2, &count_error);
            address = (uint8_t *)get_hex_bytes(6, &address_error);
            
            if (count_error || address_error || count < 4) {
                printk("\nProblem reading count/address part of record\n");
                res = NOT_OK;
            }
            else {
                printk("\r%06x", address);
                if (hex_display_present == YES) {
                    HEXL0(address);
                }
                
                data_records++;
                if (read_data(address, count-4) == OK) {
                    if (compare_xsums() != OK) {
                        printk(" (failed checksum)");
                        res = NOT_OK;
                    }
                }
                else {
                    res = NOT_OK;
                }
            }
            break;

        case '3':
            // Data record - 32-bit address
            count = get_hex_bytes(2, &count_error);
            address = (uint8_t *)get_hex_bytes(8, &address_error);
            
            if (count_error || address_error || count < 5) {
                printk("\nProblem reading count/address part of record\n");
                res = NOT_OK;
            }
            else {
                printk("\r%08x", address);
                if (hex_display_present == YES) {
                    HEXL0(address);
                }
                
                data_records++;
                if (read_data(address, count-5) == OK) {
                    if (compare_xsums() != OK) {
                        printk(" (failed checksum)");
                        res = NOT_OK;
                    }
                }
                else {
                    res = NOT_OK;
                }
            }
            break;

        case '5':
        case '6': {
            // Record count: how many S1/S2/S3 records there were (16 or 24 bits)
            int digits = (c == '5')?4:6;
            uint32_t expected;

            count = get_hex_bytes(2, &count_error);
            expected = (uint32_t)get_hex_bytes(digits, &address_error);

            if (count_error || address_error || (count != (size_t)(digits / 2) + 1)) {
                printk("\nProblem reading count/address part of record\n");
                res = NOT_OK;
            }
            else if (compare_xsums() != OK) {
                printk("\nRecord count: bad checksum\n");
                res = NOT_OK;
            }
            else if (expected != data_records) {
                printk("\nRecord count is %u, but %u data records arrived\n", expected, data_records);
                res = NOT_OK;
            }
            else {
                printk("\nRecord count is %u: all there\n", expected);
            }
            break;
        }

        case '9':
            // Termination record - 16-bit address
            count = get_hex_bytes(2, &count_error);
            address = (uint8_t *)get_hex_bytes(4, &address_error);
            
            if (count_error || address_error || count < 3) {
                printk("\nProblem with count/address part of record\n");
                res = NOT_OK;
            }
            else {
                if (compare_xsums() != OK) {
                    res = NOT_OK;
                }
                else {
                    printk("\nGO address is 0x%04x\n", address);
                    if (hex_display_present == YES) {
                        HEXL0(address);
                    }
                
                    go_address = (uint32_t) address;
                }
            }
            
            res = DONE;
            break;

        case '8':
            // Termination record - 24-bit address
            count = get_hex_bytes(2, &count_error);
            address = (uint8_t *)get_hex_bytes(6, &address_error);
            
            if (count_error || address_error || count < 4) {
                printk("\nProblem with count/address part of record\n");
                res = NOT_OK;
            }
            else {
                if (compare_xsums() != OK) {
                    res = NOT_OK;
                }
                else {
                    printk("\nGO address is 0x%06x\n", address);
                    go_address = (uint32_t)address;
                }
            }
            
            res = DONE;
            break;

        case '7':
            // Termination record - 32-bit address
            count = get_hex_bytes(2, &count_error);
            address = (uint8_t *)get_hex_bytes(8, &address_error);
            
            if (count_error || address_error || count < 5) {
                printk("\nProblem with count/address part of record\n");
                res = NOT_OK;
            }
            else {
                if (compare_xsums() != OK) {
                    res = NOT_OK;
                }
                else {
                    printk("\nGO address is 0x%08x\n", address);
                    go_address = (uint32_t)address;
                }
            }

            res = DONE;
            break;
    }

    // The last record: don't wait for a line ending that may never come
    if (res == DONE) {
        return res;
    }

    c = kgetchar();

    // Skip any remaining chars, up to the end of the line (CR or LF)
    while ((c != '\r') && (c != '\n')) {
        if (!isspace(c)) {
            res = NOT_OK;
        }

        c = kgetchar();
    }

    if (res == NOT_OK) {
        bad_records++;
    }

    return res;
}

static int wait_for_char_available(uint32_t seconds) {
    uint32_t now = reset_ticks();
    uint32_t target = now + TICKS_PER_SECOND;
    uint32_t timed_out = now + (seconds*TICKS_PER_SECOND);

    // printk("%d - %d - %d\n", now, target, timed_out);

    printk("%3d ", seconds);

    while (!kchar_available()) {
        now = ticks();

        if (now > timed_out) {
            return NOT_OK;
        }
        else if (now > target) {
            kputchar(BS);
            kputchar(BS);
            kputchar(BS);
            kputchar(BS);
            // kputchar(BELL);
            printk("%3d ", --seconds);

            target += TICKS_PER_SECOND;
        }
    }

    return OK;
}

void handle_load_command(int argc, char *argv[]) {
    int status;

    argc++;
    argv[0][0] = EOS;

    printk("Waiting for S-Records...");

    // Wait for serial data to arrive within 60 seconds
    if (wait_for_char_available(60) != OK) {
        command_failed();
        printk("\nTimed out after 60 seconds\n");
        return;
    }

    // This replaces any program loaded from a file: its memory isn't kept
    // for it any more, and its stack size doesn't apply
    clean_heap(LOADED_PROGRAM_OWNER);
    program_stack_size = 0;

    data_records = 0;
    bad_records = 0;

    printk("Reading...\n");
    status = load_single_srec();
    while (status != DONE) {
        status = load_single_srec();
    }

    if (bad_records == 0) {
        printk("Data loaded ok\n");
    }
    else {
        command_failed();
        printk("%u record%s had errors: the data loaded may be wrong\n", bad_records, (bad_records == 1)?"":"s");
    }
}