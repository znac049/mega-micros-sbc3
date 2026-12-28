# Mega-DOS User Guide
This manual provides full documentation for the Mega-DOS monitor/DOS for the [Mega-Micros 68030 SBC-3 board](https://mega-micros.co.uk/index_68030.htm).

Mega-DOS is an alternative to the monitor supplied with the board, which better suited my needs and also gave me the opportunity to really get to grips with understanding the board and it's hardware.

It is written predominantly in C with a minimal amount of assembly language.

## Features
- Takes care of all low-level initialisation of the board.
  - Detects the amount of memory
  - Detects which duart variant is being used and if it is being overclocked.
- Allows memory to be inspected and edited
- A command line that can be edited, with a history of the commands typed and Tab completion
- Allows programs to be loaded and then run via serial port, in [Motorola S-Record format](https://en.wikipedia.org/wiki/Motorola_S-record)
- Provides a number of bios/system calls for the user program which provide many low level system access, including:
  - Both serial ports
  - LED control
  - Access to the onboard DS-1307 real time clock.
  - Compact Flash (ext2 or FAT filesystem)
  - ROM based disk (ext2 filesystem)
- ROM validity checked on reset.
- Memory test.
- Alongside the monitor a C runtime library is included which provided a comprehensive (and getting more complete every day) set of many of the standard functions you'd expect to find on any linux or unix system.

## Startup
### Startup errors
How startup errors are displayed depends on how early in the initialisation code they occur. If an error occurs before the duart has been initialise, LEDs and the Hex Display card will be used to indicate what has occurred. If the system has initialised the duart, it will display an appropriate error message on the console serial port.


### Where the console is
Straight after the serial ports, the monitor sets up the ACRTC-3 video card, if there is one. Then the **ACRTC MODE** jumper (JB2, IP5) decides where the console is:

| | ACRTC MODE open ("console supported") | ACRTC MODE fitted ("graphics only") |
|---|---|---|
| Console input | SER2 (`//ser2`) | SER1 (`//ser1`) |
| Console output | the screen (`//con`) | SER1 |
| Errors | the screen | SER1 |

That's the original ROM's sense of the jumper. So with the jumper open, the board is a computer in its own right: a keyboard (or terminal) on SER2, and the screen. With it fitted, everything is on the serial terminal on SER1. Errors always go where the console's output does. A line saying where the console has gone is printed where it was. With no ACRTC-3, the console's on SER1 whatever the jumper; if the card's there but its screen isn't working, it stays on SER1 too, and says so. **video console on|off** moves it while the monitor is running.

With the jumper fitted and no keyboard controller answering on SER2, nothing will type on the screen, so instead of an empty screen the card shows its test card: "Mega-DOS" and "ACRTC-3 640x480" over the 16 colours in bars, which says the card and monitor are working. The screen's terminal takes over from it when it's wanted (**video console on**, or a program opening `//con`).

"Errors" are what programs write to standard error (fd 2, `stderr`). The console is what the monitor itself prints and reads, and programs' standard input and output (fds 0 and 1, and BIOS port 0).

SER2 starts at 230400 baud, for the network bridge; `ser2 baud <rate>` sets it for a terminal, and it can go in **/rom0/etc/rc** or a profile. A **break**, to stop a program, comes from wherever the console's input is: SER2 with the jumper open, SER1 with it fitted.

With the keyboard as the console's input, the boot stops for a moment once the hardware's been listed: **Press SPACE to pause boot...** counts down from 4 seconds. SPACE pauses it, to read the banner, until another key's pressed; otherwise it carries on. Other keys during the countdown are ignored.

### The keyboard
Two jumpers connect SER2 either to the USB2 connector or to the board's keyboard controller: an ATmega328 that makes a PS/2 keyboard (and mouse) look like an Atari ST keyboard (an IKBD), running [KEMOJO](https://github.com/codesmythe/KEMOJO)'s firmware. The monitor can't see those jumpers, so at startup it asks: it sets SER2 to 9600 baud and sends the IKBD reset command (`$80 $01`). If the answer (`$F1`) comes back, it prints **Keyboard controller on SER2**, turns the mouse and joysticks off and leaves SER2 at 9600. Otherwise SER2 goes back to its usual speed. A terminal on USB2 may see a couple of stray characters while the monitor asks.

With the keyboard controller there, what it sends (which key went down or came up) is turned into characters as it arrives, so `//ser2`, and the console when its input is SER2, read as a terminal's keyboard would: ASCII, Return as CR, Backspace as BS, and VT100 sequences for the cursor keys (`ESC [ A`-`D`), Home and End (`ESC [ H`, `ESC [ F`), Page Up and Page Down (`ESC [ 5~`, `ESC [ 6~`), Insert and Delete (`ESC [ 2~`, `ESC [ 3~`) and F1-F12 (`ESC O P`-`S`, `ESC [ 15~`... `ESC [ 24~`). Shift, Ctrl, Caps Lock and Alt (which puts an `ESC` in front) work as usual. **Pause/Break** (with or without Ctrl) is a break when the keyboard is the console's input; it needs KEMOJO firmware that sends it (as `$46`). **Ctrl-Alt-Delete** starts the board again straight away, whatever's running and wherever the console is: the CPU's caches and MMU are turned off, its RESET instruction resets the rest of the board, and Mega-DOS starts from the ROM as at power-on (the memory test and all). Anything not yet written to a card is lost. **Shift+Page Up** and **Shift+Page Down**, when the console's on the screen, page back and forward through what's scrolled off the top (up to 240 rows, kept since startup), a screen less a row at a time; any other key, or more output, goes back to the screen. They work while the console's waiting for input (at the prompt, or a program reading it), and not in a program that has the alternate screen (an editor, say), which gets them as Page Up and Page Down. Num Lock, Scroll Lock and the Windows and Menu keys do nothing. The layout is UK (`£` on Shift-3, `#` and `~` by Return), or US with **keyboard us**. See [keyboard](#keyboard---the-keyboard-controller-on-ser2).

### Startup scripts
Once the disks are mounted, and before the prompt, the monitor runs these scripts, if they're there:

1. **/rom0/etc/rc**, on the ROM disk.
2. **home/profile** on each mounted disk, in mount order: **/rom0/home/profile**, then **/cf0a/home/profile**, and so on.

Each runs as `source` would run it: one command per line, as at the prompt, with `#` starting a comment. A line saying **Running _<path>_** comes first. A command that fails doesn't stop the script (to stop at the first failure, put the commands in another script and run it with `source -e`), and a break (Ctrl-C) stops the one that's running. They're the place to set environment variables, such as **PATH**, which then stay set for the prompt:
```
# /cf0a/home/profile
set HOME /cf0a/home
PATH=/cf0a/bin:/rom0/bin:.
cd $HOME
```
A card put in later doesn't have its profile run.

## The command line
The line being typed at the prompt can be edited, with the keys a VT100 or xterm terminal sends (and the keyboard controller's keys, which are turned into the same):

| Key | Does |
| --- | --- |
| Left, Right (or Ctrl-B, Ctrl-F) | move a character |
| Alt-B, Alt-F (or `ESC b`, `ESC f`) | move a word |
| Home, End (or Ctrl-A, Ctrl-E) | go to the start or the end of the line |
| Backspace (BS or DEL) | delete the character before the cursor |
| Delete (or Ctrl-D) | delete the character under the cursor |
| Ctrl-W | delete the word before the cursor |
| Ctrl-K, Ctrl-U | delete to the end, or to the start, of the line |
| Up, Down (or Ctrl-P, Ctrl-N) | go back and forward through the commands typed before |
| Tab | complete a command or file name (see below) |
| Ctrl-C | give up on the line |
| Return | run it, wherever the cursor is |

**Tab** completes the word before the cursor. In the first word it's the name of a built-in command or of a program in a directory on **PATH**; anywhere else, or with a `/` in it, the name of a file, a directory, or a device (`//con`, `//ser1`, `//ser2`). Names are matched ignoring case. As much is added as all the names that fit have in common: with only one, the whole name and a space after it (or a `/` after a directory, to go on into it). When nothing can be added, a second Tab lists the names that fit. A space, a quote, a backslash or a wildcard in a name is added with a backslash before it, or inside the quote if the word began with one. Files whose names begin with `.` are only offered when the word does too.

The last 50 commands are kept (not blank ones, or one the same as the command before it); **history** lists them. They're forgotten when the board is reset. Lines from scripts aren't kept. A line longer than the screen is wide wraps, and the cursor can't then be moved back past the wrap, so a long line can only be edited on its last screen line.

## Redirection
A command's standard input, output and errors can come from, or go to, a file (or a device, such as `//ser2`), as in a Unix shell:

| | |
| --- | --- |
| `<` _file_ | standard input (fd 0) from the file |
| `>` _file_ | standard output (fd 1) to the file, emptying it first (or making it) |
| `>>` _file_ | standard output added to the end of the file |
| `2>` _file_, `2>>` _file_ | errors (fd 2) to the file, or added to it |
| `2>&1` | errors to wherever standard output is going |
| `>&2` (or `1>&2`) | standard output to wherever errors are going |

They can go anywhere in the line (`dir > list.txt`, `>list.txt dir`), with or without a space before the file name, and are done in the order they're written: `prog > log 2>&1` puts the output and the errors in log, while `prog 2>&1 > log` sends the errors where the output was (the console) and only the output to log. Afterwards, everything goes back to the console. A name with spaces in it can be quoted: `dir > "my list"`. Variables are replaced first, so `> ${HOME}/log` works.

Programs get the files as their file descriptors 0, 1 and 2. The monitor's own commands (**dir**, **help**, **history**, scripts run with **source**, ...) print their output to the file too, and read from the standard input file, if they read anything. The monitor doesn't separate its messages from its errors, so its error messages go with its output, and `2>` only affects programs. Lines written to a file end with just a newline, not the carriage return that the console needs.

`<` and `>` are only characters again in quotes, or with a backslash before them: `echo "a > b"`, `echo a\>b`. So the comparisons in **test** and the shifts in **eval** need quotes (`eval "1<<4"`), or, for **test**, its other operators: `test ${n} -lt 10` rather than `test ${n} < 10`.

## Monitor Commands

### help - print help message
Simply prints a brief summary of each command the monitor accepts.

### byteset, wordset, longset - edit data in memory
__Aliases__: **sb**, **sw**, **sl**
__Shortform__: **!**

```
sb [ = <expr> [, <expr> ...]]
sb <address> [ [ = ] <expr> [, <expr> ...]]
![b|w|l] [ <address> ] [ [ = ] <expr> [, <expr> ...]]
```

### bytedump, worddump, longdump - dump contents of memory
__Aliases__: **dump**, **bd**, **wd**, **ld**
__Shortform__: **?**
```
wd [ <address> [ <number_of_items> ]]
```

### cat - display the contents of a file
#### Synopsis
```
cat <filename>
``` 
#### Details
The file specified by **_<filename>_** is displayed on the console. If **_<filename>_** does not contain a path part, it will be read from the current directory.

### cd - change directory
#### Synopsis
```
```

### chmod - change a file's permissions
#### Synopsis
```
chmod <octal mode> <file> [<file> ...]
```
#### Details
Sets the permission bits of each **_<file>_** (or directory) to **_<octal mode>_**, given in octal as for the Unix command: `755`, `0644`, `4755`... The file's type is unchanged. The filesystem must be writable, so not the ROM disk.

On a FAT filesystem, which only has a read-only flag, a mode with no write bits sets that flag and any other mode clears it.


### copy - copy files and directories
#### Synopsis
```
copy [-r] [-v] <from> <to>
copy [-r] [-v] <from> [<from> ...] <directory>
```
`cp` is another name for it.
#### Details
Copies **_<from>_** to **_<to>_**, on the same filesystem or another one (from the ROM disk to a Compact Flash card, or between an ext2 card and a FAT one). If the last name is a directory, each **_<from>_** is copied into it, keeping its name; with more than one **_<from>_**, it has to be.

A file that's there already is overwritten. A new file gets the permissions of the one it's a copy of (on FAT, only whether it's read-only); its time is now, not the original's.

Directories need **-r**, which copies everything in them. Copying a directory into itself (`copy -r src src/backup`) copies everything but the copy. **-v** names each file and directory as it's copied.

Names can have wildcards in their last part and **\x** escapes, as for **rm**. As the command line is split at spaces, a space in a name is typed as **\x20**: `copy report.txt /cf1/My\x20Documents`.

### cls - clear the screen
#### Synopsis
```
cls
```
#### Details
Simply clears the screen and returns the cursor to the home position.


### color - the console's colours
__Aliases__: **colour**
#### Synopsis
```
color [<foreground> [<background>]]
```
#### Details
Sets the colours text is written in, as numbers from 0 to 15; without a background, it stays as it is. On its own, says what they are. They can't be the same.

| | | | |
| --- | --- | --- | --- |
| 0 black | 1 blue | 2 green | 3 cyan |
| 4 red | 5 magenta | 6 brown | 7 light grey |
| 8 dark grey | 9 light blue | 10 light green | 11 light cyan |
| 12 light red | 13 light magenta | 14 yellow | 15 white |

On the screen (the ACRTC-3), everything already on it changes to the new colours, and they're the ones text goes back to when a program resets its colours (`ESC [ 0 m`) or clears the screen; they last until the board is reset, so **color** can go in **/rom0/etc/rc** or a profile. The default is 15 on 1 (white on blue). On a serial terminal, the colours are asked for with an ANSI escape sequence: the text already there stays as it was, and a program that resets its colours puts the terminal's own back.

### dcache - control the data cache
#### Synopsis
```
dcache [ on [ram | rom] | off ]
mmu [ on | off ]
```
#### Details
Turns the 68030's data cache on or off, or on its own says whether it's on, and whether the MMU is. It's off at startup.

The data cache mustn't hold the I/O devices' registers, from $800000 to $BFFFFF (the ACRTC, DUART, CF, PI/T, ...), or a program reading a status register would see an old value. So **dcache on** first turns on the MMU, with page tables that map every address to itself (nothing moves) and mark that area, and every address outside the RAM and ROM, as not to be cached. RAM ($000000-$7FFFFF, and bank 1 if it's fitted) and the ROM ($C00000-$FFFFFF) are cached. With the CPLD's memory map 1, bank 0's second appearance at $10000000 isn't cached, as a write through one address would leave a stale copy cached at the other. **dcache off** turns both off again.

To find what's wrong if it misbehaves, **dcache on ram** caches only the RAM, and **dcache on rom** only the ROM; **mmu on** and **mmu off** turn the MMU on and off by itself, with the same tables but the data cache left as it is (off, unless it's on).

The memory tests turn the data cache off while they run. **go** to an address (an OS loaded into RAM, say) turns the data cache and the MMU off first, as that code may set up memory its own way.

### debug - the Hex Display card
#### Synopsis
```
debug on | off
debug b <byte> [, <byte> [, <byte> [, <byte>]]]
debug w <word> [, <word>]
debug l <long>
```
#### Details
Writes to the Hex Display card's eight digits. **debug off** blanks the display and **debug on** shows it again (reading the card's first address blanks it; reading its second shows it).

**debug b** writes up to four bytes, two digits each, from the left; **debug w** up to two words, four digits each; and **debug l** a long, all eight. Each value is an expression, as **eval** takes them, and spaces around them don't matter. A value left out leaves its digits as they were: `debug b ,,3,4` sets just the right-hand four digits, and `debug b 3,4` just the left-hand four (the same as `debug b 3,4,,`). A byte can be -128 to 255 and a word -32768 to 65535; if any value's wrong, nothing's written.

```
debug l $12345678
debug b , , $ff
debug w 1000/2, 7*3
```

### dir - list the contents of a directory
__Alias__: **ls**
#### Synopsis
```
dir [-a] [-b] [<path> ...]
```
#### Details
Lists each directory given, or the current directory, sorted by name. For each entry it shows the type and permissions, the number of links, the size in bytes, the time it was last changed (UTC) and the name, with a `/` after directories:
```
drwxr-xr-x   2      2048 2026-11-26 14:24  bin/
-rwxr-xr-x   1    412345 2026-11-26 14:24  vasm
-rw-r--r--   1        62 -                 motd
```
A time of `-` means it was never set (it was written without the RTC). Characters in a name that don't print are shown as `\x` and two hex digits (`\x1b`), and a backslash as `\\`, so a name with hidden characters can be seen, and typed to **rm**. A summary of the number of directories and files, and their total size, follows. A file given as **_<path>_** is listed on its own line.

- **-b** lists just the names (brief), with `/` after directories
- **-a** also lists the `.` and `..` entries

### disassemble - disassemble machine code
#### Synopsis
```
```

### eject - get a CF card ready to take out
#### Synopsis
```
eject [cf0|cf1]
```
#### Details
Unmounts every partition of the CF card in drive 0 (or the drive given: `0`, `cf1` and `cf0a` all work), so everything written to it is on the card, and puts the card into standby. Then it can be pulled out. If a file on the card is open (a script running from it, say), nothing is unmounted and the eject fails. A current directory on the card moves to `/rom0`.

While the monitor waits at its prompt, it notices cards going in and out:

- a card plugged in is set up and its partitions mounted, as at startup;
- a card pulled out is unmounted. If it wasn't ejected first, a warning says so: anything not yet written to it is lost, and its filesystem may need checking.

Nothing is noticed while a command or program is running; that waits for the prompt.

A card plugged in while the board's running comes up as the IDE slave, whichever socket it's in: it powers up before its CSEL pin connects, so it can't see its adapter's master jumper, and it stays the slave until the board's next reset. Which socket it's in can't be told, so it gets the drive that was last taken out (or the lowest that's free): eject `cf0`, put it back, and it's `cf0` again, talked to as the slave. With a card in use in the slave socket, though, a card put back into the master socket clashes with it (both are the slave): `eject` says so. Put it back with the board off, or press reset straight after putting it in.

### echo - print a line
#### Synopsis
```
echo [-n] [<word> ...]
```
#### Details
Prints the words, separated by single spaces, and then a new line, unless **-n** is given. For scripts and Makefiles.

### eval - evaluate expressions
__Shortform__: **=**
#### Synopsis
```
eval <expression> [, <expression> ... ]
```
#### Details
Evaluate one or more integer expressions. Numbers can be entered in hexadecimal (prefix with '$' or '0x') or decimal. Operators accepted are (`<<` and `>>` in quotes, as they'd otherwise be [redirection](#redirection): `eval "1<<4"`):
```
+
-
*
/
<<
>>
%
```
The result is printed in both decimal and hexadecimal.

The following constants can be used:
```
ACRTC_BASE
DAC_BASE
DUART_BASE
CF_BASE
HEX_DISPLAY_BASE
PIT_BASE
ROM_BASE
RAM_BASE
```

__Example__
```
/# eval ROM_BASE+27
-> 12582939 (0x00c0001b)
/#
```

To minimise typing, an alias exists, ```=``` which can be used instead:
```
/# =7*6
-> 42 (0x0000002a)
/~
```
Note that there is no need for a space between the ```=``` and the expression.

### go - run a user program
#### Synopsis
```
go [ <address> ]
```
#### Details
Transfers control to a user program. If **_<address>_** is omitted, the load address from the last **_load_** command is used.

A running program can be stopped by sending a **break** on the console port (see [Stopping a program](#stopping-a-program)).

### history - list the commands typed
#### Synopsis
```
history [-c]
```
#### Details
Lists the commands typed at the prompt that are kept (see [The command line](#the-command-line)), numbered, the oldest first. **-c** forgets them.

### icache - control the instruction cache
#### Synopsis
```
icache [ <on> | <off> ]
```
#### Details
Turns the 68030's instruction cache on or off (emptying it either way), or on its own shows the cache control register, CACR (bit 0 set: the instruction cache is on). It's off at startup, so code that writes code (and then runs it) works without having to empty the cache first. With it on, everything runs two to three times as fast, as instructions come from the cache rather than over the bus: **icache on** turns it on, and can go in **/rom0/etc/rc**. Loading a program empties it, so there's no need to turn it off to run a new program; only code a program writes while it runs needs the cache emptied before it's run (set the CI bit, bit 3, of CACR).

### keyboard - the keyboard controller on SER2
#### Synopsis
```
keyboard [probe | reset | on | off | uk | us]
```
#### Details
On its own, says whether SER2 is the keyboard controller (see [The keyboard](#the-keyboard)), and the layout. **probe** looks for it again, as at startup. **reset** resets it first: on the SBC-4 the controller's RESET is the DUART's OP5, not the board's reset, and the monitor pulses it at startup too (on the SBC-3, OP5 just lights an LED for a moment). **on** treats SER2 as the keyboard controller without asking (at 9600 baud), and **off** as a plain serial port again, at its usual speed. **uk** and **us** choose the layout, and can go in **/rom0/etc/rc** or a profile.

### load - load a program from the console port.
#### Synopsis
```
load
```
#### Details
The monitor loads a program, in Motorola S-Record format, from the console port. A countdown is displayed and if no data has been received when it hits zero, the load is aborted. If a start address record is present, it will be remembered and used by the **_go_** command, if no other address is specified.

### mkdir - make directories
#### Synopsis
```
mkdir [-p] <directory> [<directory> ...]
```
#### Details
Makes each **_<directory>_**, with permissions 755. The directory it goes in must already exist, unless **-p** is given: then any missing parents are made too, and a directory that's already there isn't an error. The filesystem must be writable, so not the ROM disk.

### palette - the screen's colours
__Aliases__: **pallette**
#### Synopsis
```
palette [<entry> [<red> <green> <blue>]]
palette reset
```
#### Details
Changes the RAMDAC's palette on the ACRTC-3: what each of the 16 colours (the numbers **color** takes) looks like on the screen. Red, green and blue are 0 to 255 (or in hex, as `0xff`); the RAMDAC uses the top 6 bits of each, so 0-3 look the same, and so on. The change shows at once, on everything already on the screen in that colour.

On its own, **palette** lists the 16 entries, each with a swatch of its colour, marking those changed from the CGA colours; with just an entry, it shows that one. On the screen the swatch is the entry itself; on a serial terminal it's sent as 24-bit colour (`ESC [ 48;2;r;g;b m`), which most terminal programs show (one that doesn't shows a blank, or its nearest colour). **palette reset** puts the CGA colours back.

The palette lasts until the board is reset: it's put back after a program that loaded its own (showpcx, say), and it can go in **/rom0/etc/rc** or a profile. For example, a softer white for the console's text, and a dark blue background:
```
palette 7 200 200 190
palette 0 0 0 40
```

### mount - mount a CF card that's still in
#### Synopsis
```
mount [cf0|cf1]
```
#### Details
Mounts the partitions of a CF card that was ejected but not taken out, or that couldn't be mounted when it went in. A card that's plugged in is mounted without this.

### pwd - print current directory
#### Synopsis
```
pwd
```

### rename - rename or move files and directories
#### Synopsis
```
rename [-v] <from> <to>
rename [-v] <from> [<from> ...] <directory>
```
It can be shortened to `ren`, and `mv` and `move` are other names for it.
#### Details
Renames **_<from>_** to **_<to>_**, or moves it to another directory. If the last name is a directory, each **_<from>_** is moved into it, keeping its name; with more than one **_<from>_**, it has to be.

On the same filesystem nothing is copied, so moving a big directory is quick, and a file that's open can be renamed. Moving to another filesystem copies the file or directory (as **copy -r**), then deletes the original, but only if everything was copied.

If **_<to>_** is there already, it is replaced, as long as it's the same kind of thing: a file for a file, and an empty directory for a directory. A directory can't be moved into itself, and the top directory of a mount can't be moved at all. On FAT, a change of case alone (`rename readme.txt ReadMe.txt`) works.

If the current directory, or one it's in, is moved, **pwd** shows its new name. **-v** shows each move. Wildcards and escapes work as for **copy**.

### rm - delete files
#### Synopsis
```
rm [-f] <file> [<file> ...]
```
#### Details
Deletes each **_<file>_**. A directory needs **rmdir**, and a file that's open (by a program that's still running, for instance) can't be deleted. If the file has other names (hard links), only this name goes. The filesystem must be writable, so not the ROM disk.

The last part of a name can have wildcards in it, as in a Unix shell: **\*** matches any characters, **?** any one character, and **[...]** any one of those in the brackets (`rm /cf0/src/*.o`). A name starting with **.** is only matched by a pattern that starts with one. A pattern that matches nothing is an error, as is a file that isn't there, unless **-f** is given (as in Makefiles' `rm -f`). A character that doesn't print can be typed as **\x** and two hex digits, as **dir** shows it, and a backslash as **\\\\**.

### rmdir - delete empty directories
#### Synopsis
```
rmdir <directory> [<directory> ...]
```
#### Details
Deletes each **_<directory>_**, which must be empty. The current directory, and the top directory of a mount, can't be deleted.

### rtc - configure/show clock settings
#### Synopsis
```
```

### run - load and run a program from a file
#### Synopsis
```
run [-a <address> | -a any] <file> [ <args> ... ]
```
#### Details
Loads **_<file>_**, which must be a 32-bit big-endian m68k ELF executable (as produced by the standard program build), and runs it. The program receives **_<file>_** as `argv[0]`, followed by any **_<args>_**.

Programs are linked to run at $00040000, and go there if they can: between there and the end of RAM, not overlapping memory the monitor is using. If that space isn't free, a program built with its relocations kept (the standard build does: `ld -q`, or `vlink -q` on the board) is loaded wherever there's room instead, and moved to run there. Then a line says where it went, and the offset to add to the addresses in its map file. A program built without them can only go at $00040000.

**-a** chooses: **-a any** loads it wherever there's room, and **-a _<address>_** at that address (its lowest segment goes there; the address must be aligned as the program needs, usually to 16 bytes). Either way, the program has to be movable: one with 16- or 8-bit absolute addresses can't be, and is refused.

The whole file is checked before anything is loaded, so a bad file leaves memory unchanged. The program's memory is then kept for it until another program is loaded, so nothing the program (or the monitor) allocates can land on it.

The program runs on a stack of its own, 64KB unless it was linked with `-z stack-size=<bytes>` (the BIOS calls it makes use it too, needing up to about 5KB). If the program uses all, or nearly all, of it, a warning is printed when it ends.

After a successful **_run_**, **_go_** on its own runs the same program again without reloading it. Its data is not reset, so reload it with **_run_** if it depends on its initial values.

### showmount - list the mounted filesystems
#### Synopsis
```
showmount
```
#### Details
Lists each mounted filesystem: its path, filesystem type, the device it's on, whether it's read-only (**ro**) or read-write (**rw**), its total size, how much is used and free, and the percentage used:
```
Path       FS Type  Driver    Mode    Size    Used    Free  Use%
------------------------------------------------------------------
/rom0      ext2     rom0      ro      1.9M    1.7M    204K   90%
/cf0       ext2     cf0       rw      1.0G   58.3M  965.7M    6%
```
Sizes are in K, M or G (units of 1024). Space used includes the filesystem's own structures, such as its inode tables. Free includes the blocks ext2 reserves for root (5% by default), as the monitor doesn't keep them back, so Linux's `df` will show less available. A filesystem that can't report its size shows `-`. On FAT, Size and Used count the data area only.

When a filesystem on a writable device has been mounted read-only, a line after the list says why: that it wasn't cleanly unmounted, for instance, or uses features the monitor can't write.

### sleep - wait
#### Synopsis
```
sleep <milliseconds>
sleep <seconds>s
```
#### Details
Waits: `sleep 250` (or `sleep 250ms`) for a quarter of a second, `sleep 2s` for two seconds; at most a day. A break on the console ends it early, and it fails then, so a script it's in stops as well. For pacing loops in scripts:
```
# blink.scr: flash the background red ${1} times
let n 0
while test ${n} -lt ${1}
    palette 0 170 0 0
    sleep 300
    palette 0 0 0 0
    sleep 300
    let n ${n}+1
endwhile
```

### source - run a script
#### Synopsis
```
source [-e] [-x] <file> [<arg> ...]
. [-e] [-x] <file> [<arg> ...]
```
#### Details
Runs **_<file>_** as a script: a file of monitor commands, one per line, each run as though it had been typed. Blank lines, and lines whose first non-blank character is **#**, are skipped.

Before a line runs, these are replaced in it:

| | |
|---|---|
| `${0}` | the script's name |
| `${1}`, `${2}`, ... | its arguments; empty if there aren't that many |
| `${#}` | how many arguments there are |
| `${*}` | all the arguments, separated by spaces |
| `${?}` | the status of the last command: 0 if it worked |

Then, as for any command, environment variables (`$NAME`, `${NAME}`) are replaced: see [Environment variables](#environment-variables). Anything else in `${...}`, such as `${1x}`, is an error, and the line isn't run.

Options:
- **-e** stops the script at the first command that fails. Without it, the script carries on.
- **-x** prints each command, after the replacements, before running it.

A command fails if it reports an error (a usage message, a file that can't be opened, and so on), and a program fails if it exits with anything but 0, which is then its status. A script's own status is that of its last command, or a failure if **-e** stopped it, so a script run with **-e** from another stops that one too. Scripts can run scripts, up to 8 deep.

```
# build.scr: assemble and link ${1}.s
vasm -quiet -Felf -m68030 -o ${1}.o ${1}.s
vlink -b elf32m68k -T/cf0/lib/program.ld -L/cf0/lib -o ${1} /cf0/lib/crt0.o ${1}.o -lmega -lgcc
```
`source -e build.scr hello` assembles and links hello.s, and stops if vasm fails.

A script whose first line starts with **#!** can also be run by name, like a program: it's looked for on **PATH**. `build hello` runs `source <path of build> hello`. Options for **source** can follow the **#!**, with or without the word **source**:
```
#!source -e
# build: assemble and link ${1}.s
...
```
A **#!** line with anything else on it, such as `#!/bin/sh`, is refused, so a script for another system isn't run by mistake.

#### Ifs and loops
A script can choose what runs, and repeat it. Each of these starts its own line, and they can be inside each other (up to 32 deep):

| | |
|---|---|
| `if` _command_ | the lines up to the next **elif**, **else** or **endif** run if the command works (its status is 0) |
| `elif` _command_ | otherwise, the lines up to the next **elif**, **else** or **endif** run if this command works |
| `else` | otherwise, the lines up to **endif** run |
| `endif` (or `fi`) | the end of the **if** |
| `while` _command_ | the lines up to **endwhile** run, again and again, while the command works |
| `endwhile` (or `done`) | the end of the loop |
| `for` _name_ `in` _word_ ... | the lines up to **endfor** run once for each word, with the environment variable _name_ set to it |
| `endfor` (or `done`) | the end of the loop |
| `break` | leave the loop the line is in, straight away |
| `continue` | go round that loop again (for **for**, with the next word) |
| `exit` [_status_] | stop the script; its status is _status_ (0: it worked, anything else: it failed), or, without one, the last command's |

The condition can be any command, though these are made for it: **test** compares strings and numbers, and checks files; **not** runs a command and turns its status round; **true** always works and **false** always fails; **let** does sums; and **sleep** paces a loop. A loop that ends because its condition failed, or an **if** with no branch run, isn't a failure: the script's status is still that of the last command run before it.

A **for** loop's words are found as a command's arguments are: variables replaced, quotes keeping spaces in a word, and a word with wildcards replaced by the files that match it (none, if none do). `for f in *.s` goes through the .s files in the current directory; `for a in ${*}` through the script's arguments. The variable keeps the last word after the loop.

The whole script is read, and its ifs and loops checked, before any of it runs, so an **if** without an **endif**, say, is found straight away, with the line it's on. A break on the console stops a script in a loop, as it does any other.

```
# count.scr: count up to ${1}, saying which numbers are even
let n 1
while test ${n} -le ${1}
    let half ${n}%2
    if test ${half} -eq 0
        echo ${n} is even
    else
        echo ${n}
    endif
    let n ${n}+1
endwhile
```
```
# assemble every .s file, and stop at the first one that fails
for f in *.s
    if not vasm -quiet -Felf -m68030 -o ${f}.o ${f}
        echo ${f} failed
        exit 1
    endif
endfor
```


### ser1 | ser2
#### Synopsis
```
```

### set - set or list environment variables
#### Synopsis
```
set
set <name>=<value>
set <name> <value>
<name>=<value>
```
#### Details
With no arguments, lists the environment variables, in name order. Otherwise sets **_<name>_** to **_<value>_**, which is the rest of the line: it can have spaces in it, or be empty. Quotes are taken out of it, as for arguments (see [Quoting](#quoting)), so `set X "a  b"` keeps both spaces. A line that's just **_<name>_=_<value>_** does the same. Names are letters, digits and **_**, not starting with a digit. See [Environment variables](#environment-variables).
```
set HOME /cf0a
PATH=$PATH:$HOME/games
```

### test - check a condition
#### Synopsis
```
test <string>
test -z|-n <string>
test -e|-f|-d <path>
test <a> = <b>
test <a> != <b>
test <a> -eq|-ne|-lt|-le|-gt|-ge <b>
test <a> "=="|"<"|"<="|">"|">=" <b>
```
#### Details
Works (status 0) if the condition is true, and fails, saying nothing, if it isn't: for a script's **if** and **while** (see [Ifs and loops](#ifs-and-loops)).

- A string on its own: it isn't empty. **-z**: it's empty; **-n**: it isn't.
- **-e**: the path is there; **-f**: it's a file; **-d**: it's a directory.
- **=** and **!=** compare strings, exactly.
- **-eq**, **-ne**, **-lt** (less than), **-le**, **-gt** and **-ge** compare numbers. So do **==**, **<**, **<=**, **>** and **>=**, but they have to be in quotes, as they'd otherwise be [redirection](#redirection): `test ${n} "<" 10`. Each side is an expression, as **eval** takes them, so `test ${n}+1 -lt 10` works.

A wrong operator, or a number that isn't one, gives a message as well as failing.

### let - set a variable to a sum
#### Synopsis
```
let <name> <expression>
let <name>=<expression>
```
#### Details
Works out the expression, as **eval** does, and sets the environment variable **_<name>_** to the result, in decimal. `let n ${n}+1` adds one to **n**.

### not - turn a command's status round
#### Synopsis
```
not <command>
```
#### Details
Runs the command, and works if it failed, and fails if it worked: `if not test -d /cf0a/tmp`.

### true, false
**true** does nothing, and works; **false** does nothing, and fails. `while true` loops until a **break** (or a break on the console).

### unset - remove environment variables
#### Synopsis
```
unset <name> ...
```
#### Details
Removes each variable. One that isn't set is ignored.

### video - the ACRTC-3 video card
#### Synopsis
```
video
video init [dual|single]
video console on|off
video speed
```
#### Details
With no arguments, measures the card's line and frame rates. **init** sets the card up again. **console on** puts the console on the screen, as the ACRTC MODE jumper does at startup: input from SER2, output and errors on the screen. **console off** puts it all back on SER1. See [Where the console is](#where-the-console-is). **speed** fills the screen with text and says how fast it was drawn, in characters a second (the report goes wherever the console's output is).

The screen is a text terminal, `//con`: 80 columns by 30 lines of 8 x 16 characters (MegaMono, from IBM Plex Mono), in the 16 CGA colours. It shows what's sent to it, the console or errors, and nothing else; reading `//con` reads the console's input. It understands the usual ANSI (VT100) escape sequences: cursor movement and positioning (`ESC [ A B C D E F G H d f`), erasing (`J`, `K`, `X`), inserting and deleting lines and characters (`L`, `M`, `@`, `P`), colours and attributes (`m`: bold, reverse, the 8 colours and their bright versions as foreground and background), saving and restoring the cursor (`s`, `u`, `ESC 7`, `ESC 8`), showing and hiding it (`ESC [ ?25h` / `l`), `ESC D`, `ESC E`, `ESC M` and `ESC c`. `ESC [ ?1049h` (as on an xterm) keeps the text and gives a program a clear screen, starting at the beginning of video memory, to draw on itself (as **showpcx** does); `ESC [ ?1049l` brings back the console's colours and text. If a program that asked for the screen ends without giving it back (a break, say), the monitor gives it back. Others are ignored, and questions such as the cursor position report aren't answered: programs that ask (kilo) assume 80 x 24. `set LINES 30` gives curses programs, and man, the whole screen.

## Environment variables
The monitor keeps a set of environment variables, **_<name>_=_<value>_**, set with **set** (or a line **_<name>_=_<value>_**) and removed with **unset**. Programs get them, through `getenv()` and `environ`, as on Unix.

### In command lines
Before any command line runs (typed, from a script, or from a program's `system()`), its variables are replaced by their values:

| | |
|---|---|
| `$NAME` | the variable's value: nothing if it isn't set |
| `${NAME}` | the same, for a name followed by letters or digits (`${HOME}src`) |
| `$?` or `${?}` | the status of the last command: 0 if it worked |
| `\$` | a `$` that isn't replaced |

`$` also starts a hex number, so `$NAME` is only a variable if **NAME** isn't all hex digits: `$PATH` and `$HOME` are variables, but `$AA0000`, `$C0DE` and `$CC` are numbers, as before. Use `${CC}` for a variable whose name could be a number. This happens for every command, built in or not: `cd $HOME`, `copy $SRC/*.c .`, `echo $PATH`. A value with spaces in it becomes more than one argument, unless it's in double quotes (`"$NAME"`): see [Quoting](#quoting).

### PATH
A command that isn't built in, and has no `/` in it, is looked for in each directory on **PATH** in turn, separated by `:`. An empty one, or `.`, is the current directory. One whose first part is `*` stands for every mounted disk, in mount order, so `/*/bin` is the **bin** directory on each, including cards put in later. PATH starts as:
```
PATH=/*/bin:.
```
which is the bin directory on every disk, then the current directory. To run only what's on the ROM disk and the first card, say, `set PATH /rom0/bin:/cf0a/bin`. Without a PATH, that starting one is used. Scripts that are run by name, and programs run by others (`spawnv()`, `system()`), are found the same way.

### Programs
A program starts with a copy of the variables of whatever ran it: the monitor's, or the program that ran it with `spawnv()` or `system()`. Changes it makes (`setenv()`, `unsetenv()`, `putenv()`) are its own: the programs and commands it runs get them, but the monitor, and the program that ran it, don't. So `make` passes **MAKEFLAGS** to the makes it runs. Likewise, a **set** run with `system()` only lasts until `system()` returns.

## Quoting
A command line is split into its arguments at spaces (and tabs). Quotes keep spaces in an argument, as in a Unix shell:

| | |
|---|---|
| `"..."` | spaces are kept; `$NAME` is still replaced |
| `'...'` | everything is kept as it is: spaces, `$` and `\` |
| `\"`, `\'`, `\ ` | a quote, or a space, that's just a character |

The quotes themselves are taken out, and can be in the middle of an argument: `-DMSG="hello world"` is one argument, `-DMSG=hello world`. `""` is an empty argument. A quote that isn't closed is an error, and the command isn't run.
```
echo "two  spaces"           prints: two  spaces
set GREETING 'Hello, $USER'  the value has $USER in it, as it is
cc "-DNAME=$NAME" -o x x.c   one argument, even if $NAME has spaces
```
Variables are replaced first, and quotes in a variable's value (or a script's `${1}`) are just characters: they don't start or end a quoted part. Other backslashes are left alone, for wildcards' `\x41` and `\\`. Quotes don't stop wildcards (`rm "*.o"` still matches every .o file): use `\x2a` for a `*` in a name.

This applies to built-in commands that take separate arguments, programs, and scripts' arguments. **set** takes the quotes out of its value too, so `set CFLAGS "-O -DX=1"` and `CFLAGS="-O -DX=1"` give `-O -DX=1`. Commands that read the whole line themselves (**eval**, **byteset** and the like, `=`, `!`) see it as typed.

## FAT filesystems
As well as ext2, the monitor can use FAT12, FAT16 and FAT32 filesystems (as made by Windows, `mkfs.fat` or a camera), so a Compact Flash card can be written on a PC and read on the board, or the other way round. Everything that works on ext2 works on FAT: reading, writing, creating and deleting files, `mkdir`, `rmdir`, `rm`, `chmod`, `dir`, `showmount`, scripts and running programs. The monitor tries ext2 first, then FAT, so nothing needs saying about which a card holds.

A few things differ, because FAT is a simpler filesystem:

- **Long file names** (as Windows writes them) are read and written, up to 255 characters. Names are matched without regard to case, as on Windows, but kept in the case they were given. A name that won't fit the old 8.3 form also gets a short name, such as `ADIREC~1`, for systems that only see those.
- Characters outside Latin-1 in a name written elsewhere show as `?`. The characters `\ / : * ? " < > |` can't be used in names.
- **Permissions**: FAT only has a read-only flag (see `chmod`). Files show as `rw-r--r--` (or `r--r--r--` when read-only) and directories as `rwxr-xr-x`, and anything can be run.
- **Times** come from the real-time clock; without one, new files are dated 1 January 1980. FAT keeps times to two seconds.
- The root directory of FAT12 and FAT16 has a fixed number of entries (usually 512, fewer with long names), so it can fill up while there is still space on the disk. Subdirectories, and the root on FAT32, grow as needed.
- Sectors can be 512, 1024 or 2048 bytes; filesystems with 4096-byte sectors aren't mounted.
- There is no journal, as with ext2: if the board is reset while writing, run a check (`fsck.fat`, or `chkdsk` on Windows) on the card.

## Stopping a program
Sending a **break** on the console's input port (SER1, or SER2 with the ACRTC MODE jumper open: see [Where the console is](#where-the-console-is)) stops whatever program is running and brings you back to the prompt, with `*** Break`. The program ends as though it had called `exit(130)`, as a Ctrl-C does in a Unix shell: its files are closed and its memory freed, and a script that ran it stops (whether or not it was run with **-e**), saying where. A break at the prompt, with nothing running, does nothing.

How to send a break depends on the terminal program:

| Terminal | Break |
|---|---|
| minicom | Ctrl-A F |
| picocom | Ctrl-A Ctrl-\\ |
| screen | Ctrl-A b |
| PuTTY | right-click the title bar, Special Command, Break |
| Tera Term | Alt-B |

If the program is in the middle of a BIOS call (writing a file, say), the call finishes first, so a filesystem isn't left half-changed; one that's waiting for console input gives up straight away. A program that has turned interrupts off (SR $2700) can't be stopped this way, and anything it changed itself (exception vectors, devices) stays changed; nor are its **atexit()** functions run.

## BIOS calls

Programs run by the monitor use its services (the serial ports, files, memory and the clock) through BIOS calls. There are 29 of them, numbered from 0, and the numbers are defined in `bios.h` as `BIOS_PUTCHAR` and so on. Programs built with libmega rarely make them directly: the library functions do it for them (`open()` makes **BIOS_OPEN**, `malloc()` makes **BIOS_MALLOC**, and so on), and each call below names the library functions that use it.

### Making a call
A call is a `trap #0`, with its number and up to three arguments, each a long word, on the stack. From C, use the library's `syscall()`:

```
#include <bios.h>
#include <unistd.h>

int res = syscall(BIOS_TICKS, 0, 0, 0);
```

`syscall()` calls `do_trap0(number, arg1, arg2, arg3, &err)`, which is in the program startup code (`crt0`) and is just `trap #0` followed by `rts`. In assembler, do the same: push a pointer to a long word for the error number, then the three arguments (unused ones can be anything) and the call number, and `jsr do_trap0`. The trap handler expects that return address on the stack, between the exception frame and the call number, so `trap #0` can't be used inline.

```
        pea     err_num                 ; where the error number goes
        clr.l   -(sp)                   ; argument 3
        clr.l   -(sp)                   ; argument 2
        clr.l   -(sp)                   ; argument 1
        move.l  #4,-(sp)                ; the call number: BIOS_TICKS
        jsr     do_trap0
        lea     20(sp),sp
        ; d0 holds the result
```

The result comes back in `d0`. The trap handler saves and restores `d1`–`d7` and `a0`–`a6`, so only `d0` changes.

### Results and errors
Most calls return 0 (`OK`) when they work and -1 (`NOT_OK`) when they fail. Calls that return a count, a position or a pointer say so below. When a call fails, the monitor's `errno` value is stored in the long word given for it, and `syscall()` copies it into the program's `errno`. Check `errno` only after a call has failed: when one works, it can still hold the value from an earlier failure. A call number of 29 or more returns -1 and doesn't set the error number.

### Conventions
- **Serial ports** are numbered: 0 for the console, wherever it is (SER1, or with the ACRTC MODE jumper open, input from SER2 and output on the screen), and 1 for SER2. Any other number fails. Opened as files, the ports themselves are `//ser1` and `//ser2`, and the screen is `//con`.
- **Files**: a program starts with file descriptors 0 (standard input), 1 (standard output) and 2 (standard error) open on the console's input, output and errors: see [Where the console is](#where-the-console-is). Opening a file gives it the lowest free descriptor, and up to 32 can be open at once, including those three. Files the program leaves open are closed when it ends.
- **Paths** are like the monitor's: `/<mount>/...` from the top, such as `/cf0/bin/nethack`, or relative to the current directory. The current directory is shared with the monitor, so it's still in effect after the program ends.
- **Owners**: the memory calls take the caller's process ID, which is what the library's `getpid()` returns: 2 for a program, 1 for the monitor. A program's memory is freed when it ends.

### The calls

| Number | Name | Arguments | Returns |
|---|---|---|---|
| 0 | BIOS_PUTCHAR | port, character | the character |
| 1 | BIOS_GETCHAR | port | a character |
| 2 | BIOS_CHAR_AVAILABLE | port | 1 or 0 |
| 3 | BIOS_EXIT | status, pid | doesn't return |
| 4 | BIOS_TICKS | | milliseconds |
| 5 | BIOS_OPEN | path, flags, mode | a file descriptor |
| 6 | BIOS_CLOSE | fd | OK |
| 7 | BIOS_CREAT | path, mode | a file descriptor |
| 8 | BIOS_READ | fd, buffer, count | bytes read |
| 9 | BIOS_WRITE | fd, buffer, count | bytes written |
| 10 | BIOS_RESET_TICKS | | 0 |
| 11 | BIOS_CHDIR | path | OK |
| 12 | BIOS_GETCWD | buffer, size | the buffer |
| 13 | BIOS_MALLOC | size, pid | a pointer |
| 14 | BIOS_FREE | pointer, pid | nothing |
| 15 | BIOS_GETDENTS | fd, buffer, size | bytes stored |
| 16 | BIOS_TEST | three numbers | 42 |
| 17 | BIOS_SEEK | fd, offset, whence | the new position |
| 18 | BIOS_ISATTY | fd | 1 or 0 |
| 19 | BIOS_STAT | path, struct stat | OK |
| 20 | BIOS_FSTAT | fd, struct stat | OK |
| 21 | BIOS_FLUSH | port | 0 |
| 22 | BIOS_RAM_BANK | bank, base, size | OK |
| 23 | BIOS_REALLOC | pointer, size, pid | a pointer |
| 24 | BIOS_TIME | time | seconds since 1970 |
| 25 | BIOS_UNLINK | path | OK |
| 26 | BIOS_RMDIR | path | OK |
| 27 | BIOS_CHMOD | path, mode | OK |
| 28 | BIOS_MKDIR | path, mode | OK |
| 29 | BIOS_RENAME | from, to | OK |
| 30 | BIOS_EXEC | path, argv, status | OK |
| 31 | BIOS_SYSTEM | command | its status |
| 32 | BIOS_ENVIRON | vars | the environment |
| 33 | BIOS_KEYS | op | OK, or an event |
| 34 | BIOS_FPU | | 0, 68881 or 68882 |
| 35 | BIOS_CPU_CLOCK | | the CPU clock in kHz |
| 36 | BIOS_SER_READ | port, buf, max | bytes read |
| 37 | BIOS_SER_WRITE | port, buf, len | len |
| 38 | BIOS_SER_BAUD | port, baud | OK |
| 39 | BIOS_SET_TIME | seconds | OK |

#### 0: BIOS_PUTCHAR - send a character
`int putchar(int port, int c)`

Sends **c** to serial **port**, waiting if its output buffer is full, and returns it. Nothing is added: the library's `putchar()` sends `\r` before each `\n` itself.

#### 1: BIOS_GETCHAR - read a character
`int getchar(int port)`

Waits for a character from serial **port** and returns it. Used by `getchar()`.

#### 2: BIOS_CHAR_AVAILABLE - check for input
`int char_available(int port)`

Returns 1 if a character from serial **port** is waiting to be read, otherwise 0. It doesn't wait. Used by the library's `char_available()`.

#### 3: BIOS_EXIT - end the program
`void exit(int status, pid_t pid)`

Frees the memory owned by **pid**, closes the files the program left open, and goes back to the monitor. It doesn't return. The library's `exit()` first runs the `atexit()` functions and the C++ destructors, and the program's startup code calls `exit()` with `main()`'s return value.

#### 4: BIOS_TICKS - read the millisecond counter
`uint32_t ticks(void)`

Returns the number of milliseconds since the monitor started, or since the last **BIOS_RESET_TICKS**. It goes back to 0 after about 49 days. Used by `ticks()`, `sleep()` and `usleep()`.

#### 5: BIOS_OPEN - open a file
`int open(const char *path, int flags, mode_t mode)`

Opens **path** and returns a file descriptor. **flags** is made up of these bits, from `fcntl.h`. Their values differ from Unix: `O_RDONLY` is 1, not 0, and must be given to read.

| Flag | Value | Meaning |
|---|---|---|
| O_RDONLY | $001 | open for reading |
| O_WRONLY | $002 | open for writing |
| O_RDWR | $003 | both |
| O_CREAT | $008 | create the file if it isn't there |
| O_DIRECTORY | $010 | it must be a directory (to read with **BIOS_GETDENTS**) |
| O_TRUNC | $040 | empty the file first |
| O_APPEND | $080 | write at the end of the file |
| O_EXCL | $100 | with O_CREAT: fail (EEXIST) if the file is there |

**mode** gives the permissions of a file that `O_CREAT` creates. The filesystem must be writable to create or write a file, so not the ROM disk. Used by `open()`, `fopen()` and `opendir()`.

#### 6: BIOS_CLOSE - close a file
`int close(int fd)`

Closes **fd**, writing out anything still buffered. Closing a serial port waits until what was written to it has been sent.

#### 7: BIOS_CREAT - create a file
`int creat(const char *path, mode_t mode)`

The same as **BIOS_OPEN** with `O_CREAT | O_WRONLY | O_TRUNC`.

#### 8: BIOS_READ - read from a file
`int read(int fd, char *buffer, size_t count)`

Reads up to **count** bytes into **buffer** and returns how many it read, 0 at the end of the file, or -1. It can return fewer bytes than asked for, even in the middle of a file, as it doesn't read past the end of the 2KB block it's in: call it again for the rest. From a serial port, it waits for the first character, then takes whatever else has already arrived, unchanged. A directory can't be read: use **BIOS_GETDENTS**.

#### 9: BIOS_WRITE - write to a file
`int write(int fd, const char *buffer, size_t count)`

Writes **count** bytes from **buffer** and returns how many it wrote, or -1. A file opened with `O_APPEND` is written at its end. On a serial port, each `\n` is sent as `\r\n`.

#### 10: BIOS_RESET_TICKS - reset the millisecond counter
`uint32_t reset_ticks(void)`

Sets the counter that **BIOS_TICKS** reads to 0, and returns 0.

#### 11: BIOS_CHDIR - change directory
`int chdir(const char *path)`

Makes **path** the current directory, for the program and for the monitor.

#### 12: BIOS_GETCWD - get the current directory
`char *getcwd(char *buffer, size_t size)`

Stores the current directory's path in **buffer**, which has room for **size** bytes, and returns **buffer**.

#### 13: BIOS_MALLOC - allocate memory
`void *malloc(size_t size, pid_t pid)`

Allocates **size** bytes, rounded up to a whole number of long words, for **pid**, and returns a pointer to them, or 0 (ENOMEM) if there isn't enough memory. The memory isn't cleared. It comes from bank 1 if that's fitted, then the top of bank 0, and it's freed when the program ends. A **size** of 0 prints the heap on the console (for debugging) and returns 0. Used by `malloc()`, `calloc()` and C++'s `new`.

#### 14: BIOS_FREE - free memory
`void free(void *pointer, pid_t pid)`

Frees memory from **BIOS_MALLOC** or **BIOS_REALLOC**. Memory that isn't owned by **pid** isn't freed (EPERM), and a pointer that isn't to an allocation is ignored.

#### 15: BIOS_GETDENTS - read a directory
`ssize_t getdents(int fd, struct dirent *buffer, size_t size)`

Reads entries from a directory opened with **BIOS_OPEN**, into **buffer**, which has room for **size** bytes. Each entry is a whole `struct dirent` (from `dirent.h`), so **size** must be at least one of those. Returns the number of bytes stored, a multiple of `sizeof(struct dirent)`, 0 when there are no more, or -1. Used by `readdir()`.

```
struct dirent {
    ino_t           d_ino;          // inode number
    off_t           d_off;
    unsigned short  d_reclen;
    unsigned char   d_type;         // DT_REG, DT_DIR, DT_LNK, ...
    char            d_name[256];
};
```

#### 16: BIOS_TEST - test the BIOS call mechanism
`int test(int p1, int p2, int p3)`

Prints its three arguments, in hex, on the console, and returns 42.

#### 17: BIOS_SEEK - move in a file
`off_t lseek(int fd, off_t offset, int whence)`

Moves the position in **fd** to **offset** bytes from the start (`SEEK_SET`, 0), the current position (`SEEK_CUR`, 1) or the end (`SEEK_END`, 2), and returns the new position. A serial port can't seek (ESPIPE). Used by `lseek()`, `fseek()` and `ftell()`.

#### 18: BIOS_ISATTY - is it a terminal?
`int isatty(int fd)`

Returns 1 if **fd** is a serial port, otherwise 0 (ENOTTY).

#### 19: BIOS_STAT - get a file's details
`int stat(const char *path, struct stat *st)`

Fills in **st** (from `sys/stat.h`) for **path**, without opening it.

```
struct stat {
    dev_t       st_dev;         // which mount the file is on
    ino_t       st_ino;         // inode number (0 if the filesystem has none)
    mode_t      st_mode;        // file type (S_IFREG, S_IFDIR, ...) and permissions
    nlink_t     st_nlink;       // number of hard links
    uid_t       st_uid;
    gid_t       st_gid;
    off_t       st_size;        // size in bytes
    time_t      st_atime;       // last access
    time_t      st_mtime;       // last modification
    time_t      st_ctime;       // last status change
    blksize_t   st_blksize;     // best size for reads and writes
    blkcnt_t    st_blocks;      // space used, in 512-byte units
};
```

#### 20: BIOS_FSTAT - get an open file's details
`int fstat(int fd, struct stat *st)`

The same as **BIOS_STAT**, for an open file. For a serial port, only `st_mode` (`S_IFCHR`, permissions 666) and `st_nlink` are filled in.

#### 21: BIOS_FLUSH - wait for output to be sent
`int flush(int port)`

Waits until everything written to serial **port** has been sent, and returns 0. Used by `fflush()`, for SER1.

#### 22: BIOS_RAM_BANK - find a RAM bank
`int ram_bank(int bank, uint32_t *base, uint32_t *size)`

Stores where RAM **bank** (0 or 1) starts in **\*base**, and how much usable RAM it has in **\*size**. A bank that isn't fitted, or that failed its test at boot, has a size of 0. Any other bank number fails (EINVAL).

Bank 0 is always at 0. Where bank 1 is depends on the CPLD's memory map (`MEM_MAP` in `firmware/cpld/sbc3_glue.v`), which Mega-DOS finds at boot: with map 0 it's at $10000000; with map 1 it's straight after bank 0's second appearance at $10000000, so $10800000 with 8MB banks. In map 1 the two banks are one block from $10000000, the first part of which is the same RAM as at 0: don't use both addresses as different memory.

#### 23: BIOS_REALLOC - resize memory
`void *realloc(void *pointer, size_t size, pid_t pid)`

Resizes an allocation to **size** bytes, keeping its contents up to the smaller of the two sizes, and returns where it now is, which may have moved. A **pointer** of 0 is the same as **BIOS_MALLOC**, and a **size** of 0 frees it and returns 0. If there isn't enough memory, it returns 0 and the old allocation is left as it was.

#### 24: BIOS_TIME - get the time
`time_t time(time_t *t)`

Returns the time from the real-time clock, in seconds since 1 January 1970, and stores it in **\*t** too, unless **t** is 0. Without a clock, or if it doesn't hold a sensible time, it returns 0. Used by `time()`.

#### 25: BIOS_UNLINK - delete a file
`int unlink(const char *path)`

Deletes **path**, which can't be a directory (EISDIR) or a file that's open (EBUSY). If the file has other names (hard links), only this one goes. Used by `unlink()` and `remove()`.

#### 26: BIOS_RMDIR - delete a directory
`int rmdir(const char *path)`

Deletes the directory **path**, which must be empty (ENOTEMPTY). The current directory, and the top directory of a mount, can't be deleted. Used by `rmdir()` and `remove()`.

#### 27: BIOS_CHMOD - set permissions
`int chmod(const char *path, mode_t mode)`

Sets the permissions of **path** to the low 12 bits of **mode** (the read, write and execute bits, setuid, setgid and sticky).

#### 28: BIOS_MKDIR - make a directory
`int mkdir(const char *path, mode_t mode)`

Makes the directory **path**, with permissions **mode**. The directory it goes in must already exist (ENOENT), and **path** mustn't (EEXIST).

#### 29: BIOS_RENAME - rename or move
`int rename(const char *from, const char *to)`

Renames **from** to **to**, which must be on the same filesystem (EXDEV otherwise: copy it, then delete the original, as the **rename** command does). Whatever is at **to** is replaced if it's the same kind of thing (an empty directory, for a directory): otherwise EISDIR, ENOTDIR or ENOTEMPTY. Moving a directory inside itself gives EINVAL, and the top directory of a mount EBUSY.

#### 30: BIOS_EXEC - run another program, and come back
`int spawnv(const char *path, char *const argv[])`, `int spawnl(const char *path, const char *arg0, ..., NULL)` (`<unistd.h>`)

Loads a program and runs it; when it ends, the program that asked carries on, and gets its exit status. **path** is the program's file, or, with no `/` in it, a name looked for on the caller's **PATH**, as the prompt does. **argv** is its arguments, ending with NULL (NULL on its own gives it just its path). The call itself takes a third parameter, where the status goes, and returns OK; `spawnv()` returns the status, or -1 if the program couldn't be run, with errno set: ENOENT (not found), ENOEXEC (not a program, or one that can't be moved), ENOMEM (no room), EAGAIN (nested too deeply: 8 programs below the one run from the prompt). errno is 0 when a program has run.

It gets the caller's environment variables (see BIOS_ENVIRON). The program that asked is still in memory, usually where programs are linked, so the new one goes wherever there's room: it must be relocatable (see **run**). It gets its own stack, its memory (and anything it mallocs) is freed when it ends, and any files it leaves open are closed; the caller's are left as they were. A break stops it, and the program that ran it too, and so on up to the prompt.

#### 31: BIOS_SYSTEM - run a command line, and come back
`int system(const char *command)` (`<stdlib.h>`)

Runs **command** as though it had been typed at the prompt: a built-in command, a script or a program (run as BIOS_EXEC runs one, so it must be relocatable), and the program that asked carries on afterwards. Leading spaces and tabs are skipped, and tabs count as spaces. Returns the command's status: 0 if it worked, a program's exit status, or non-zero if it failed; `system(NULL)` returns 1. **go** can't be used this way (it would replace the program that asked), and **run** runs its program as BIOS_EXEC does. The command sees the caller's environment variables, for `$NAME` and the programs it runs; a **set** in it is forgotten when it returns.

#### 32: BIOS_ENVIRON - a program's environment variables
`extern char **environ`, `char *getenv(const char *name)`, `int setenv(const char *name, const char *value, int overwrite)`, `int unsetenv(const char *name)`, `int putenv(char *string)` (`<stdlib.h>`, `<unistd.h>`)

With **vars** NULL, returns the environment the program was given when it started: **_<name>_=_<value>_** strings, ending with NULL. They belong to the monitor, so mustn't be changed. The C library calls this before `main()` to set `environ`, and copies it before the first change.

With **vars** not NULL, tells the monitor that this is now the program's environment, which programs and commands it runs next will get (BIOS_EXEC, BIOS_SYSTEM). `spawnv()` and `system()` do this first, with `environ`.

#### 33: BIOS_KEYS - key presses and releases from the PS/2 keyboard
`int keys_start(void)`, `void keys_stop(void)`, `int key_event(key_event_t *e)`, `void key_wait(key_event_t *e)`, `int key_held(int key)`, `const char *key_name(int key)`, `const char *key_sequence(int key)` (`<keys.h>`)

For games and the like: with **op** KEYS_ON (1), every key on the PS/2 keyboard going down or up becomes an event, queued for the program (up to 64), and the keyboard stops typing. A key held down gives one event when it goes down and one when it comes up; its auto-repeat is left out. The modifiers (Shift, Ctrl, Alt) are events too. Pause/Break still stops the program, and Ctrl-Alt-Delete still starts the board again. Fails with ENODEV if there's no keyboard controller.

With **op** KEYS_GET (2), returns the next event, or -1 at once if there isn't one: the key's code in the low 16 bits, 0x10000 if it came up, and the modifiers held (KEYMOD_SHIFT, KEYMOD_CTRL, KEYMOD_ALT) from bit 17. A key's code is the character it types without Shift (as the keyboard layout has it: `'a'`, `'1'`, `';'`, `' '`), 0x1b, 0x09, 0x08 and 0x0d for Escape, Tab, Backspace and Return, or a KEY_ code from `<keys.h>` for the rest: KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN, KEY_INSERT, KEY_DELETE, KEY_F(1) to KEY_F(12), KEY_LSHIFT, KEY_RSHIFT, KEY_CTRL, KEY_ALT, KEY_CAPSLOCK, KEY_BREAK, the keypad's KEY_KP(0) to KEY_KP(9), KEY_KPDOT, KEY_KPENTER, KEY_KPPLUS, KEY_KPMINUS, KEY_KPSTAR, KEY_KPSLASH, KEY_KPLPAREN and KEY_KPRPAREN, and KEY_SCAN(_code_) for any other key, by its Atari scan code.

With **op** KEYS_OFF (0), the keyboard types again. That happens by itself when the program ends, however it ends.

The library's `key_event()` turns an event into a `key_event_t` (**key**, **released**, **mods**), and keeps track of which keys are down for `key_held()`. `key_name()` gives a key's name as VT100 and ANSI terminals name them (`"Up"`, `"PgDn"`, `"F5"`, `"KP7"`, `"Escape"`, `"a"`), and `key_sequence()` what it types (`"\033[A"` for Up, as the keyboard does when it's typing). The **keys** program on the tools disk shows them.

```c
#include <keys.h>

if (keys_start() != 0) ...              // no keyboard
for (;;) {
    key_event_t e;

    while (key_event(&e)) {             // doesn't wait
        if ((e.key == KEY_ESCAPE) && !e.released) ...
        if ((e.key == ' ') && !e.released) ...   // fire
    }
    if (key_held(KEY_LEFT)) ...         // move while it's held
    if (key_held(KEY_RIGHT)) ...
    ...
}
keys_stop();
```

#### 34: BIOS_FPU - the floating point coprocessor
`int fpu_available(void)`, `void fpu_use(int on)` (`<fpu.h>`)

Returns which floating point coprocessor the board has: 0 (none: an SBC-3), 68881 or 68882 (an SBC-4). The monitor looks for one at startup, and says what it found.

A program doesn't need to do anything to use it. Programs are built the same way for both boards: libmega does its floating point arithmetic (`+`, `-`, `*` and `/` on `float` and `double`) with the FPU when there's one, and in software when there isn't, with the same results; it asks BIOS_FPU the first time. `fpu_available()` gives the answer, and `fpu_use(0)` makes libmega do it in software anyway (`fpu_use(1)` puts it back), to compare.

Each program gets the FPU as it is after a reset, and the program that ran it (with `system()`, say) gets it back as it was. On a board without an FPU, a program that uses an FPU instruction itself (one built with `-m68881`) is stopped there, with exit status 132, rather than the system halting.

#### 35: BIOS_CPU_CLOCK - how fast the CPU is
`syscall(BIOS_CPU_CLOCK, 0, 0, 0)`

Returns the CPU's clock in kHz (33333 for 33.33MHz), as the monitor measured it at startup for its banner: a loop of a known number of clocks, run from the instruction cache (which it turns on for the loop), timed against the PI/T's counter. **fptest** reports it.

#### 36-38: BIOS_SER_READ, BIOS_SER_WRITE, BIOS_SER_BAUD - raw serial
`syscall(BIOS_SER_READ, port, (int)buf, max)`, `syscall(BIOS_SER_WRITE, port, (int)buf, len)`, `syscall(BIOS_SER_BAUD, port, baud, 0)`

For a program that runs its own protocol on a serial port, such as PPP (libnet, `src/net`). The port is the DUART's: 0 is SER1 and 1 is SER2 (not the console-first numbering of BIOS_PUTCHAR and the like). BIOS_SER_READ returns whatever has arrived, up to **_max_** bytes, without waiting (0 if nothing has); BIOS_SER_WRITE sends **_len_** bytes exactly as they are (no `\r` before a `\n`), waiting only for room in the send buffer; BIOS_SER_BAUD sets the port's speed, as **ser1 baud** does. A port that's the console's input or output is refused, with errno EBUSY, as the console would take the program's bytes or mix its own in.

#### 39: BIOS_SET_TIME - set the clock
`syscall(BIOS_SET_TIME, t, 0, 0)`

Sets the DS1307 to **_t_**, seconds since 1 January 1970, as BIOS_TIME returns them: date, time and day of the week together. The DS1307 keeps two digits of the year, so **_t_** must be in 2000 to 2099 (EINVAL otherwise); ENODEV if there's no RTC. The DS1307 starts its second again when the seconds are written, so a program that knows the time to better than a second (**ntp**) sets it just as a second begins.
