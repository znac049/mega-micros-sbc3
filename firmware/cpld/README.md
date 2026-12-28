# SBC3 glue logic (EPM7128S, IC3)

This is a Verilog replacement for the glue CPLD on the Mega-Micros 68030 SBC-3B3, written from the rev 1.0 schematic. The original CPLD design wasn't available, so this is a reconstruction. Check the assumptions below before programming a board.

| File | What it is |
|---|---|
| `sbc3_glue.v` | The design. All tunable choices are parameters at the top |
| `sbc3_glue.qsf`, `sbc3_glue.qpf` | Quartus II project, with your pin allocation |
| `sbc3_glue_tb.v` | Icarus Verilog testbench, for either memory map (`-DMEM_MAP=1`) |
| `sbc3_glue.sdc` | Timing constraint (the 40 MHz clock), so Quartus reports real delays |

## Building

- **MAX 7000S:** use Quartus II **13.0sp1**, the last Quartus version that supports this family (Web Edition is free). Open `sbc3_glue.qpf` and compile. Set `DEVICE` in the `.qsf` to your chip's speed grade first (`EPM7128SLC84-15`, `-10`, `-7`…).
- **Programming:** program the chip in-circuit through CN6 (JTAG) with the `.pof` file and a USB-Blaster.
- **Simulation:** `iverilog -g2012 -o tb sbc3_glue_tb.v sbc3_glue.v && vvp tb`, and for the other memory map, the same with `-DMEM_MAP=1`.

The design uses about 22 flip-flops plus roughly 40 output functions, well within the 128 macrocells.

## What it does

| Address | Device | Port | Ended by |
|---|---|---|---|
| $000000–$1FFFFF | RAM bank 0 (IC17–20) | 32-bit | DSACK0+1 after `RAM_WAIT` |
| $200000–$3FFFFF | RAM bank 1 (IC5–8) | 32-bit | DSACK0+1 after `RAM_WAIT` |
| $400000–$7FFFFF | none | | bus error |
| $800000–$BFFFFF | backplane I/O: CF and PI/T (via IC10), Hex Display… | 16-bit | /DTACK → DSACK1, or /VPA → 6800 cycle |
| $AD0000–$ADFFFF | also /68681_CE | 16-bit | the 68681's /DTACK (J1) |
| $C00000–$FFFFFF | ROM (27C322) | 16-bit | DSACK1 after `ROM_WAIT` (writes are ignored) |
| CPU space, IACK | backplane; level 1 → /B24 (PI/T TIACK), level 2 → /B25 (68681 /IACK) | 16-bit | /DTACK with the vector |
| CPU space, other | e.g. FPU cycles | | immediate bus error, so FPU instructions take the F-line trap |

The table shows 2 MB banks (`RAM_MB = 2`). The design's default is 8 MB banks (`RAM_MB = 8`, 2Mx8 SRAMs), and where the banks go is set by `MEM_MAP`:

| `MEM_MAP` | 8 MB banks | 2 MB banks |
|---|---|---|
| 0 (default: as before) | bank 0 $000000–$7FFFFF; bank 1 $10000000–$107FFFFF | bank 0 $000000–$1FFFFF; bank 1 $200000–$3FFFFF |
| 1 | bank 0 $10000000–$107FFFFF, bank 1 $10800000–$10FFFFFF: one 16 MB block; bank 0 also at $000000–$7FFFFF | bank 0 $10000000–$101FFFFF, bank 1 $10200000–$103FFFFF: one 4 MB block; bank 0 also at $000000–$1FFFFF ($200000–$3FFFFF bus-errors) |

### Choosing the memory map

`MEM_MAP` is a parameter at the top of `sbc3_glue.v`. Set it to 1 for the single block, or leave it at 0 for the map that's known to work, then recompile. Nothing else changes: the pins, the timing and the rest of the map are the same.

With `MEM_MAP = 1`, bank 0 appears twice: at 0, where the reset vectors and the monitor's low memory are, and at the start of the block at $10000000. It is the same RAM in both places. Software must take that into account:

- **Don't treat $10000000 as a separate bank.** Mega-DOS currently sizes and tests "bank 1" at $10000000 (`RAM_HIGH_BASE` in `memory.h`). With `MEM_MAP = 1` that's bank 0's second appearance. Testing it as bank 1 would overwrite the vectors and everything else in low RAM, so Mega-DOS needs updating for the new map before you boot it.
- **Use either address, but not as two different memories.** `$10001000` and `$001000` are the same long word.
- **The second bank starts at $10800000** (or $10200000 with 2 MB banks), straight after the first, so the block runs continuously from $10000000. The 68030 splits a long word that crosses the edge into two bus cycles itself, so no special handling is needed there.

`sbc3_glue_tb.v` checks both maps: `iverilog -g2012 -DMEM_MAP=1 -o tb1 sbc3_glue_tb.v sbc3_glue.v && vvp tb1`.

- **Reset overlay:** after reset, reads from RAM space come from the ROM, so the 68030 fetches its reset vectors there. The first access to $C00000–$FFFFFF ends the overlay. Writes always go to RAM.
- **Unused space:** with `FULL_DECODE = 1`, any address with A31–A24 ≠ 0 bus-errors.
- **Interrupts:** the seven `/IRQ` lines are priority-encoded onto `/IPL2–0`.
- **Backplane strobes:** `/UDS` and `/LDS` assert one clock after `/AS`, from A0 and SIZ, and go away with `/AS`. `/68681_CE`, `/B24` and `/B25` are timed the same way.
- **6800 cycles:** if a device answers an I/O cycle with `/VPA`, the CPLD waits for E to go low, asserts `/VMA` for one E period, and ends reads 2 clocks before E falls and writes as E falls. E = CLK2 / `E_DIV`: 1 MHz by default at 40 MHz, high for 40% of the period.
- **Bus-error timeout:** if nothing answers within `BERR_TIMEOUT` clocks (255 = 6.4 µs), `/BE` asserts. `/BE` is open-drain, since backplane cards can drive /BERR too. `/DS0` and `/DS1` are driven both ways: the 10K pull-ups on DSACK are far too slow at 40 MHz.

## Check these against your board

1. **Two pins missing from your list: /B24 on pin 41 and /B25 on pin 39.** On the schematic they're the interrupt acknowledges for the PI/T (PC7/TIACK) and the 68681 (/IACK), through R55/R54. Without them neither chip can supply its vector, so the timer and serial interrupts would fail. They're in the `.qsf`.
2. **CLK2 (pin 83)** is assumed to be a 40 MHz MC10H640 output in phase with the CPU clock. All wait-state and timeout counts are in its cycles.
3. **RAM size.** The parts are drawn as AS6C4008 (512Kx8), which gives two 2 MB banks: 4 MB in all, matching your real board's "total memory = 4096 KB". MAME currently gives the board 8 MB (two 4 MB banks), so for 1Mx8 SRAMs set `RAM_BANK_BIT = 22`. Also check that the monitor's RAM sizing copes with a bus error at $400000.
4. **Wait states:** `RAM_WAIT` also sets the RAM write pulse, `RAM_WAIT - 1` clocks, so 3 (50 ns at 40 MHz) is the least for 55 ns SRAM. `ROM_WAIT = 3` or more suits a 100 ns 27C322 (the board uses 5). If the board is unreliable, raise them first. They're cheap.
5. **No autovectors.** The 68030's /AVEC only has a pull-up (RP1); it isn't wired to the CPLD. So every interrupt source must supply a vector with /DTACK. A level that nobody answers ends as a spurious interrupt. For example, CF INTRQ on IPL4, which MAME treats as autovectored, would need a vector from IC10. To support autovectors you would need a wire from /AVEC to a spare CPLD pin (pin 4 is free).
6. **Full decoding** (`FULL_DECODE = 1`) differs from MAME, which repeats the board every 16 MB. Set it to 0 to match the emulator.
7. **/SEL (pin 1, jumper J6) is unused** and available for your own option. Pin 4 (header H1) is free too.
8. **/DTACK is believed from the 2nd clock of a cycle** (`DTACK_MIN`). That gives the previous device's /DTACK time to rise through R1 (1K2). Raise it if you see cycles ending early.

## Timing (rev 2)

The first design didn't meet timing on an EPM7128S-15. Quartus's datasheet report showed the RAM write strobes ending 17–27 ns after their clock edge, after the 68030 had negated /AS and moved to the next address, so writes also landed at the next cycle's address. Address inputs also needed up to 28 ns of setup, more than a clock. Rev 2 changes the bus sequencer:

- **The cycle's state is cleared asynchronously while /AS is negated:** the clock counter, DSACK0/1 and the write strobes. Between back-to-back cycles /AS is high for only about one clock, which a register sampling /AS (19 ns setup) can miss; the next cycle would then start with DSACK already asserted and read garbage.
- **/DSACK0, /DSACK1 and the RAM /WE lines come straight from registers,** about 8 ns from the clock, with no logic after the flip-flop.
- **/WE ends on the edge that asserts DSACK,** a clock or more before /AS negates. It's low for `RAM_WAIT - 1` clocks, so `RAM_WAIT` is now 3, one clock more per RAM access than before.
- **Nothing acts on the address at the first edge of a cycle.** RAM writes, the end of the reset overlay and bus errors for unused space wait for the second edge.

After fitting, check the Datasheet Report: clock-to-output for `ds0_n`, `ds1_n` and `ram*_we_n` should be about 8–10 ns. A faster chip (-10 or -7) gives more margin everywhere.

## Not verified

The testbench checks the logic only: decoding, byte lanes, wait-state counts, termination, the write strobe's timing relative to DSACK, and the 6800 handshake, against an idealised 68030 bus. It does not check real propagation delays, which depend on the speed grade and on Quartus's fit. I couldn't run Quartus here, so rev 2 hasn't been fitted. Read the Datasheet Report before programming (see Timing above).
