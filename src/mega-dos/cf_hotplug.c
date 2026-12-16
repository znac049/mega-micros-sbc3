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
 * Taking CF cards out and putting them in while Mega-DOS is running.
 *
 * Use "eject" before taking a card out: it unmounts the card's
 * filesystems, so everything written so far is on the card, and puts the
 * card into standby. Then pull it.
 *
 * While the monitor sits at its prompt, cf_hotplug_poll() looks at each
 * drive position every few hundred milliseconds:
 *   - a card that's been plugged in is set up and its partitions mounted;
 *   - a card that's been pulled out without "eject" is unmounted anyway,
 *     and any files open on it closed. Whatever hadn't been written yet is
 *     lost, and the filesystem may need checking.
 *
 * "mount" mounts a card that's still in after an eject (or that couldn't
 * be mounted when it went in).
 *
 * A card plugged in while the board's running comes up as the IDE slave,
 * whichever socket it's in (it powers up before its CSEL pin connects, so
 * it can't see its adapter's master jumper), until the board's next reset.
 * Which socket it's in can't be told, so it gets the drive that was taken
 * out last (or the lowest that's free), and is talked to as the slave
 * (cf.c). With a card in the other socket in use, that one's the slave
 * already, and the two would clash: put the card back with the board off,
 * or press reset straight after putting it in.
 *
 * Polling only happens at the prompt, never while a command or program is
 * running, so nothing ever talks to the card behind a driver's back.
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <limits.h>
#include <errno.h>
#include <machine.h>

#include "micromon.h"

#define NUM_DRIVES          2
#define POLL_INTERVAL_MS    250
#define START_TIMEOUT_MS    5000    // for a card to start up once it's in

typedef enum {
    SLOT_UNKNOWN,           // not looked at yet
    SLOT_EMPTY,             // no card
    SLOT_MOUNTED,           // a card, in use
    SLOT_EJECTED,           // a card, ejected: waiting for it to come out
    SLOT_FAILED,            // a card we couldn't use: left alone till it's out
} slot_state_t;

static slot_state_t slot_state[NUM_DRIVES] = { SLOT_UNKNOWN, SLOT_UNKNOWN };

// A change at a bus position has to be seen twice running before it counts (contact bounce)
static bool_t pending[NUM_DRIVES];

static int last_out = -1;       // the drive a card was last taken out of

static uint32_t last_poll;

static bool_t drive_has_devices(int drive) {
    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        if (cf_dev_on_drive(&block_devices[i], drive) == YES) {
            return YES;
        }
    }

    return NO;
}

/*
 * Unmount and forget the block devices for a drive. With gone = NO, gives
 * up (and leaves things as they were) if a file on one of them is open.
 */
static int drop_devices(int drive, bool_t gone) {
    if (gone == NO) {
        // Check them all first, so it's all or nothing
        for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
            block_device_t *dev = &block_devices[i];

            if ((cf_dev_on_drive(dev, drive) == YES) && (vfs_device_busy(dev) == YES)) {
                return NOT_OK;
            }
        }
    }

    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        block_device_t *dev = &block_devices[i];

        if (cf_dev_on_drive(dev, drive) == YES) {
            if (vfs_unmount_device(dev, gone) == NOT_OK) {
                return NOT_OK;
            }
            dev->active = NO;
            dev->name[0] = EOS;
        }
    }

    return OK;
}

// A card has gone in: set it up and mount what's on it
static void card_in(int drive) {
    int made;
    int mounted = 0;

    printk("\nCF card #%d inserted\n", drive);

    if (cf_wait_card_ready(drive, START_TIMEOUT_MS) == NO) {
        printk("CF card #%d didn't become ready - take it out and try again\n", drive);
        slot_state[drive] = SLOT_FAILED;
        return;
    }

    made = cf_add_card(drive);
    if (made <= 0) {
        printk("CF card #%d: nothing usable on it\n", drive);
        slot_state[drive] = SLOT_FAILED;
        return;
    }

    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        block_device_t *dev = &block_devices[i];

        if ((cf_dev_on_drive(dev, drive) == YES) && (vfs_mount_device(dev) != NULL)) {
            mounted++;
        }
    }

    slot_state[drive] = (mounted > 0) ? SLOT_MOUNTED : SLOT_FAILED;
}

// A card has come out
static void card_out(int drive) {
    slot_state_t was = slot_state[drive];

    printk("\nCF card #%d removed\n", drive);

    if (drive_has_devices(drive) == YES) {
        if (was == SLOT_MOUNTED) {
            printk("It wasn't ejected first: anything not yet written to it is lost\n");
        }
        drop_devices(drive, YES);
    }

    slot_state[drive] = SLOT_EMPTY;
    last_out = drive;
    cf_set_bus_device(drive, drive);    // as after a reset, till it's used again
}

// The drive using a bus position (0: master, 1: slave), or -1
static int drive_at(int device) {
    for (int drive=0; drive<NUM_DRIVES; drive++) {
        if ((slot_state[drive] != SLOT_EMPTY) && (slot_state[drive] != SLOT_UNKNOWN) &&
            (cf_bus_device(drive) == device)) {
            return drive;
        }
    }

    return -1;
}

// A drive for a card that's come in: the one last taken out, or the lowest free
static int free_drive(void) {
    if ((last_out >= 0) && (slot_state[last_out] == SLOT_EMPTY)) {
        return last_out;
    }
    for (int drive=0; drive<NUM_DRIVES; drive++) {
        if (slot_state[drive] == SLOT_EMPTY) {
            return drive;
        }
    }

    return -1;
}

/*
 * Look for cards going in or coming out. Called while the monitor waits at
 * its prompt; does nothing more often than every POLL_INTERVAL_MS.
 */
void cf_hotplug_poll(void) {
    uint32_t now = bios_ticks();
    bool_t changed = NO;

    if (now - last_poll < POLL_INTERVAL_MS) {
        return;
    }
    last_poll = now;

    // Each position on the bus: 0 the master, 1 the slave
    for (int device=0; device<NUM_DRIVES; device++) {
        cf_card_state_t state = cf_device_state(device);
        int drive;
        /*
         * With the slave position selected, a master with no slave may
         * answer for it with odd status values, so only count a slave
         * that says it's ready.
         */
        bool_t present = (device == CF_DRIVE_MASTER) ? (state != CF_CARD_ABSENT)
                                                     : (state == CF_CARD_READY);

        if (slot_state[device] == SLOT_UNKNOWN) {
            // First look: whatever's there was dealt with at boot (drive N at position N)
            slot_state[device] = present ?
                (drive_has_devices(device) ? SLOT_MOUNTED : SLOT_FAILED) : SLOT_EMPTY;
            continue;
        }

        drive = drive_at(device);
        if (present == (drive >= 0)) {
            pending[device] = NO;
            continue;
        }

        if (pending[device] == NO) {
            pending[device] = YES;      // look again next time
            continue;
        }

        pending[device] = NO;

        if (present) {
            drive = free_drive();
            if (drive < 0) {
                continue;               // (both drives in use: can't be)
            }
            changed = YES;
            cf_set_bus_device(drive, device);
            card_in(drive);
            if ((drive != device) && (slot_state[drive] == SLOT_MOUNTED)) {
                printk("(It's cf%d, but it's the IDE slave until the board's next reset:\n"
                       " a card put in while the board's running always is)\n", drive);
            }
        }
        else {
            changed = YES;
            card_out(drive);
        }
    }

    if (changed) {
        // Put the prompt back
        char cwd[PATH_MAX];

        if (getcwd(cwd, PATH_MAX) == NULL) {
            strcpy(cwd, "");
        }
        printk("%s# ", cwd);
    }
}

/*
 * Which drive a command argument names: "0", "1", "cf0", "cf1a", ...
 * No argument means drive 0. Returns -1 if it isn't one.
 */
static int drive_arg(int argc, char *argv[]) {
    const char *a;

    if (argc < 2) {
        return 0;
    }

    a = argv[1];
    if (*a == '/') {
        a++;
    }
    if (strncasecmp(a, "cf", 2) == 0) {
        a += 2;
    }

    if (((a[0] == '0') || (a[0] == '1')) &&
        ((a[1] == EOS) || ((a[1] >= 'a') && (a[1] <= 'z') && (a[2] == EOS)))) {
        return a[0] - '0';
    }

    return -1;
}

void handle_eject_command(int argc, char *argv[]) {
    int drive = drive_arg(argc, argv);

    if ((argc > 2) || (drive < 0)) {
        command_failed();
        printk("usage: eject [cf0|cf1]\n");
        return;
    }

    if (cf_card_state(drive) == CF_CARD_ABSENT) {
        // Tidy up after one pulled out without us noticing yet
        if (drive_has_devices(drive) == YES) {
            card_out(drive);
        }
        else {
            printk("No card in CF drive %d\n", drive);
        }
        return;
    }

    if (drop_devices(drive, NO) == NOT_OK) {
        command_failed();
        printk("Not ejected: close the file first\n");
        return;
    }

    if (cf_standby(drive) != OK) {
        printk("(The card didn't take the standby command - it's still safe to remove)\n");
    }

    slot_state[drive] = SLOT_EJECTED;
    pending[cf_bus_device(drive)] = NO;
    printk("CF card #%d can be removed\n", drive);

    // The other card in, as the slave: a card put back now would clash with it
    if (((slot_state[1 - drive] == SLOT_MOUNTED) || (slot_state[1 - drive] == SLOT_FAILED)) &&
        (cf_bus_device(1 - drive) == CF_DRIVE_SLAVE)) {
        printk("With the other card in, put this one back only with the board off, or\n"
               "press reset straight after: it'd come up as the IDE slave, as the other is\n");
    }
}

void handle_mount_command(int argc, char *argv[]) {
    int drive = drive_arg(argc, argv);

    if ((argc > 2) || (drive < 0)) {
        command_failed();
        printk("usage: mount [cf0|cf1]\n");
        return;
    }

    if (drive_has_devices(drive) == YES) {
        printk("CF card #%d is already mounted\n", drive);
        return;
    }

    if (cf_card_state(drive) == CF_CARD_ABSENT) {
        command_failed();
        printk("No card in CF drive %d\n", drive);
        return;
    }

    card_in(drive);
    pending[cf_bus_device(drive)] = NO;

    if (slot_state[drive] != SLOT_MOUNTED) {
        command_failed();
    }
}
