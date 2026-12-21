"""CPLD pin assignments (EPM7128SLC84).  Used for the schematic and for the
Quartus pin-assignment script, so the two can't drift apart.

Pin groups follow the PLCC sides so related buses run out of one side:
  bottom (33-52) RAM data bus, right (54-69) RAM address / DAC data,
  left (12-31) 68000 bus, top (4-10, 75-77) control and chip-to-chip.
"""

# EPM7128SLC84 pin functions (from the SBC schematic sheet 2 / Altera datasheet)
VCCINT = [3, 43]
VCCIO = [13, 26, 38, 53, 66, 78]
GND = [7, 19, 32, 42, 47, 59, 72, 82]
DEDICATED = {83: "INPUT/GCLK1", 2: "INPUT/OE2/GCLK2", 84: "INPUT/OE1", 1: "INPUT/GCLRn"}
JTAG = {14: "TDI", 23: "TMS", 62: "TCK", 71: "TDO"}
IO = [4, 5, 6, 8, 9, 10, 11, 12, 15, 16, 17, 18, 20, 21, 22, 24, 25, 27, 28, 29, 30,
      31, 33, 34, 35, 36, 37, 39, 40, 41, 44, 45, 46, 48, 49, 50, 51, 52, 54, 55, 56,
      57, 58, 60, 61, 63, 64, 65, 67, 68, 69, 70, 73, 74, 75, 76, 77, 79, 80, 81]
assert len(IO) == 60

RAM_D_PINS = [33, 34, 35, 36, 37, 39, 40, 41, 44, 45, 46, 48, 49, 50, 51, 52]
RIGHT_PINS = [54, 55, 56, 57, 58, 60, 61, 63, 64, 65, 67, 68, 69]

# signal (HDL port name) -> pin
CPLD_A = {
    "clk": 83, "reset_n": 1, "rw": 2, "bsel_n": 84,
    "fc0": 12, "fc1": 15, "fc2": 16, "a1": 17, "a2": 18, "a14": 20, "a15": 21,
    "uds_n": 22, "lds_n": 24, "d[0]": 25, "d[1]": 27, "d[2]": 28,
    "dtack_n": 29, "irq_n": 30, "raml_busy_n": 31,
    "raml_ce_n": 4, "raml_oe_n": 5, "ld0": 6, "ld1": 8, "vrst": 9, "busy": 10,
    "ram_ce_n": 75, "ram_we_n": 76, "ram_oe_n": 77,
}
for i, p in enumerate(RAM_D_PINS):
    CPLD_A["ram_d[%d]" % i] = p
for i, p in enumerate(RIGHT_PINS):
    CPLD_A["ram_a[%d]" % i] = p

CPLD_B = {
    "clk": 83, "vrst": 1, "ld0": 2, "ld1": 84,
    "busy": 4, "z[0]": 5, "z[1]": 6, "z[2]": 8, "z[3]": 9, "blank_n": 10,
    "dac_wrx_n": 67, "dac_wry_n": 68,
}
for i, p in enumerate(RAM_D_PINS):
    CPLD_B["ram_d[%d]" % i] = p
for i, p in enumerate(RIGHT_PINS[:10]):
    CPLD_B["dac_d[%d]" % i] = p

for m in (CPLD_A, CPLD_B):
    pins = list(m.values())
    assert len(pins) == len(set(pins)), "duplicate pin"
    for p in pins:
        assert p in IO or p in DEDICATED, p

# HDL port -> schematic net name
NET_A = {
    "clk": "CLK12", "reset_n": "~{RESET}", "rw": "R~{W}", "bsel_n": "~{BSEL}",
    "fc0": "FC0", "fc1": "FC1", "fc2": "FC2", "a1": "A1", "a2": "A2", "a14": "A14",
    "a15": "A15", "uds_n": "~{UDS}", "lds_n": "~{LDS}",
    "d[0]": "D16", "d[1]": "D17", "d[2]": "D18",
    "dtack_n": "~{DTACK}", "irq_n": "~{DVG_IRQ}", "raml_busy_n": "~{RAML_BUSY}",
    "raml_ce_n": "~{RAML_CE}", "raml_oe_n": "~{RAML_OE}",
    "ld0": "LD0", "ld1": "LD1", "vrst": "VRST", "busy": "BUSY",
    "ram_ce_n": "~{RAMR_CE}", "ram_we_n": "~{RAMR_WE}", "ram_oe_n": "~{RAMR_OE}",
}
for i in range(16):
    NET_A["ram_d[%d]" % i] = "RD%d" % i
for i in range(13):
    NET_A["ram_a[%d]" % i] = "RA%d" % i

NET_B = {
    "clk": "CLK12", "vrst": "VRST", "ld0": "LD0", "ld1": "LD1", "busy": "BUSY",
    "z[0]": "Z0", "z[1]": "Z1", "z[2]": "Z2", "z[3]": "Z3", "blank_n": "BEAM_ON",
    "dac_wrx_n": "~{WRX}", "dac_wry_n": "~{WRY}",
}
for i in range(16):
    NET_B["ram_d[%d]" % i] = "RD%d" % i
for i in range(10):
    NET_B["dac_d[%d]" % i] = "DACD%d" % i


def quartus_tcl(m, top):
    lines = ["# Pin assignments for %s (EPM7128SLC84) - generated with the schematic" % top,
             "# Source this in the Quartus Tcl console:  source %s_pins.tcl" % top,
             "set_global_assignment -name FAMILY \"MAX7000S\"",
             "set_global_assignment -name DEVICE EPM7128SLC84-15",
             "set_global_assignment -name TOP_LEVEL_ENTITY %s" % top,
             "set_global_assignment -name RESERVE_ALL_UNUSED_PINS \"AS OUTPUT DRIVING GROUND\"",
             "set_global_assignment -name MAX7000_ENABLE_JTAG_BST_SUPPORT ON"]
    for sig, pin in sorted(m.items(), key=lambda kv: kv[1]):
        lines.append("set_location_assignment PIN_%d -to {%s}" % (pin, sig))
    return "\n".join(lines) + "\n"
