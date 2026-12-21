#!/usr/bin/env python3
"""DVG card for the 68030 SBC-3B3: schematic generator.

Every connection is recorded in sheet.conns as (ref, pin, net) so the
KiCad netlist can be checked against it afterwards (verify.py).
"""
import sys
import lib
import sch
import project
import pinmap
import ram_pinout

FP = {
    "R": "Resistor_SMD:R_0805_2012Metric",
    "C": "Capacitor_SMD:C_0805_2012Metric",
    "CP": "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm",
    "FB": "Inductor_SMD:L_0805_2012Metric",
    "POT": "Potentiometer_THT:Potentiometer_Bourns_3296W_Vertical",
    "PLCC84": "Package_LCC:PLCC-84_THT-Socket",
    "DIP20": "Package_DIP:DIP-20_W7.62mm_Socket",
    "DIP8": "Package_DIP:DIP-8_W7.62mm_Socket",
    "TSSOP20": "Package_SO:TSSOP-20_4.4x6.5mm_P0.65mm",
    "SOT23": "Package_TO_SOT_SMD:SOT-23",
    "SOT23-5": "Package_TO_SOT_SMD:SOT-23-5",
    "DIN96": "Connector_DIN:DIN41612_C_3x32_Male_Horizontal_THT",
    "OSC": "Oscillator:Oscillator_DIP-8",
    "DCDC": "Converter_DCDC:Converter_DCDC_XP_POWER-IHxxxxD_THT",
    "BNC": "Connector_Coaxial:BNC_Amphenol_031-6575_Horizontal",
    "H1x3": "Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Vertical",
    "H1x6": "Connector_PinHeader_2.54mm:PinHeader_1x06_P2.54mm_Horizontal",
    "H2x3": "Connector_PinHeader_2.54mm:PinHeader_2x03_P2.54mm_Vertical",
    "H2x5": "Connector_PinHeader_2.54mm:PinHeader_2x05_P2.54mm_Vertical",
    "H2x7": "Connector_PinHeader_2.54mm:PinHeader_2x07_P2.54mm_Vertical",
    "DIPSW8": "Button_Switch_THT:SW_DIP_SPSTx08_Slide_9.78x22.5mm_W7.62mm_P2.54mm",
    "RN9": "Resistor_THT:R_Array_SIP9",
}

# ---------------------------------------------------------------------------
# Custom symbols
# ---------------------------------------------------------------------------
def sym_epm7128():
    left, right = [], []
    order = list(range(1, 85))
    def entry(n):
        if n in pinmap.DEDICATED:
            return (pinmap.DEDICATED[n], str(n), "input")
        if n in pinmap.JTAG:
            return (pinmap.JTAG[n], str(n), "input" if pinmap.JTAG[n] != "TDO" else "output")
        if n in pinmap.IO:
            return ("IO%d" % n, str(n), "bidirectional")
        return None
    sig = [n for n in order if n not in pinmap.VCCINT + pinmap.VCCIO + pinmap.GND]
    half = len(sig) // 2
    left = [entry(n) for n in sig[:half]]
    right = [entry(n) for n in sig[half:]]
    top = [("VCCINT", str(n), "power_in") for n in pinmap.VCCINT] + \
          [("VCCIO", str(n), "power_in") for n in pinmap.VCCIO]
    bottom = [("GND", str(n), "power_in") for n in pinmap.GND]
    return lib.make_symbol("EPM7128SLC84", "U", "EPM7128SLC84",
                           [dict(width=50.8, left=left, right=right, top=top, bottom=bottom)],
                           footprint=FP["PLCC84"], tb_pitch=5.08,
                           description="Altera MAX 7000S CPLD, 128 macrocells, PLCC-84")


def sym_idt7025():
    P = ram_pinout.PIN
    L = [(s.replace("L", "", 1) if False else s, P[s], "bidirectional" if s.startswith("IO") else "input")
         for s in ram_pinout.SIGNALS if s.endswith("L")]
    R = [(s, P[s], "bidirectional" if s.startswith("IO") else "input")
         for s in ram_pinout.SIGNALS if s.endswith("R")]
    def fix(t):
        nm, num, ty = t
        if "BUSY" in nm or "INT" in nm:
            ty = "output"
        return (nm, num, ty)
    L = [fix(t) for t in L]; R = [fix(t) for t in R]
    top = [("VCC", n, "power_in") for n in ram_pinout.POWER["VCC"]] + [("M/~{S}", P["M/~{S}"], "input")]  # M/S tied high
    bottom = [("GND", n, "power_in") for n in ram_pinout.POWER["GND"]]
    return lib.make_symbol("IDT7025_PLCC84", "U", "IDT7025S25J",
                           [dict(width=45.72, left=L, right=R, top=top, bottom=bottom)],
                           footprint=FP["PLCC84"], tb_pitch=5.08,
                           description="IDT7025 8K x 16 dual-port static RAM, PLCC-84"
                           + ("" if ram_pinout.VERIFIED else " (PINOUT NOT YET VERIFIED)"))


DIN_A = {1: "D16", 2: "D18", 3: "D20", 4: "D22", 5: "D24", 6: "D26", 7: "D28", 8: "D30",
         9: "~{AS}", 10: "~{LDS}", 11: "~{DTACK}", 12: "~{BGACK}", 13: "~{HALT}",
         14: "CLK3", 15: "E", 16: "~{BERR}", 17: "~{IPL1}", 18: "FC2", 19: "FC0",
         20: "A2", 21: "A4", 22: "A6", 23: "A8", 24: "A10", 25: "A12", 26: "A14",
         27: "A16", 28: "A18", 29: "A20", 30: "A22", 31: "+5V", 32: "GND"}
DIN_C = {1: "D17", 2: "D19", 3: "D21", 4: "D23", 5: "D25", 6: "D27", 7: "D29", 8: "D31",
         9: "~{UDS}", 10: "R/~{W}", 11: "~{BG}", 12: "~{BR}", 13: "~{RESET}",
         14: "~{VMA}", 15: "~{VPA}", 16: "~{IPL2}", 17: "~{IPL0}", 18: "FC1", 19: "A1",
         20: "A3", 21: "A5", 22: "A7", 23: "A9", 24: "A11", 25: "A13", 26: "A15",
         27: "A17", 28: "A19", 29: "A21", 30: "A23", 31: "+5V", 32: "GND"}
DIN_B = {i + 1: "D%d" % i for i in range(16)}
DIN_B.update({17 + i: "~{IRQ%d}" % (i + 1) for i in range(7)})
DIN_B.update({i: "B%d" % i for i in range(24, 31)})
DIN_B.update({31: "+5V", 32: "GND"})


def sym_din96():
    units = []
    for row, m in (("a", DIN_A), ("b", DIN_B), ("c", DIN_C)):
        pins = [(m[i], "%s%d" % (row, i), "power_in" if m[i] in ("+5V", "GND") else "passive")
                for i in range(1, 33)]
        units.append(dict(width=12.7, right=pins, label="Row " + row.upper()))
    return lib.make_symbol("DIN41612_03x32_ABC", "J", "DIN41612 96-way", units,
                           footprint=FP["DIN96"],
                           description="DIN 41612 type C, 3 rows x 32 (a/b/c), pin names per SBC-3B3 backplane")


def sym_dac7821():
    left = [("~{CS}", "16", "input"), None] + \
           [("DB%d" % b, str(4 + (11 - b)), "input") for b in range(11, -1, -1)] + \
           [("R/~{W}", "17", "input")]
    right = [("RFB", "20", "passive"), None, ("IOUT1", "1", "output"), ("IOUT2", "2", "passive"),
             None, ("VREF", "19", "input")]
    return lib.make_symbol("DAC7821", "U", "DAC7821", [dict(width=17.78, left=left, right=right,
                           top=[("VDD", "18", "power_in")], bottom=[("GND", "3", "power_in")])],
                           footprint=FP["TSSOP20"],
                           description="TI DAC7821 12-bit parallel multiplying DAC, TSSOP-20")


EPM, IDT, DIN, DAC = sym_epm7128(), sym_idt7025(), sym_din96(), sym_dac7821()
CUSTOM = [EPM, IDT, DIN, DAC]

# ---------------------------------------------------------------------------
# helpers
# ---------------------------------------------------------------------------
def passive(sh, kind, ref, value, x, y, n1, n2, fp=None):
    libname = {"R": "Device:R", "C": "Device:C", "CP": "Device:C_Polarized",
               "FB": "Device:FerriteBead_Small"}[kind]
    p = sh.add(libname, ref, value, x, y, footprint=fp or FP[kind])
    sh.connect(p, {"1": n1, "2": n2})
    return p


def decoupling(sh, refs, x, y, net_p="+5V", net_n="GND", value="100nF", dx=10.16):
    for i, r in enumerate(refs):
        passive(sh, "C", r, value, x + i * dx, y, net_p, net_n)


def cpld(sh, ref, x, y, sigmap, netmap, value):
    u = sh.add(None, ref, value, x, y, sym=EPM)
    used = {}
    for sig, pin in sigmap.items():
        used[pin] = netmap[sig]
    sh.tie(u, [str(n) for n in pinmap.VCCINT + pinmap.VCCIO], "+5V")
    sh.tie(u, [str(n) for n in pinmap.GND], "GND")
    for n in range(1, 85):
        if n in pinmap.VCCINT + pinmap.VCCIO + pinmap.GND:
            continue
        elif n in pinmap.JTAG:
            name = pinmap.JTAG[n]
            sh.conn(u, str(n), {"A": {"TDI": "TDI", "TDO": "TDO_A", "TMS": "TMS", "TCK": "TCK"},
                                "B": {"TDI": "TDO_A", "TDO": "TDO", "TMS": "TMS", "TCK": "TCK"}}
                    [value[-1]][name])
        elif n in used:
            sh.conn(u, str(n), used[n])
        else:
            sh.conn(u, str(n), None)
    return u


TB = {"title": "DVG card for 68030 SBC-3B3", "date": "2026-11-10", "rev": "0.1",
      "company": "Atari DVG reproduction",
      "comments": ["Generated schematic - check before layout",
                   "CPLD pins match quartus/*_pins.tcl",
                   "" if ram_pinout.VERIFIED else "IDT7025 PINOUT NOT YET VERIFIED"]}

# ===========================================================================
# Sheet 1: bus interface, address decode, CPLD A
# ===========================================================================
s1 = sch.Sheet("Bus & CPLD A", "bus_cpld_a.kicad_sch", "Bus interface and CPLD A", 2)
s1.text("Backplane connector (mates with CN3/CN5/CN8 on the SBC).\n"
        "Card is a 16-bit port on D16-D31: card D0 = backplane D16.\n"
        "UDS = D31-D24, LDS = D23-D16.  Unused backplane pins are left open.", 20.32, 20.32)
units = {}
for i, row in enumerate("abc"):
    units[row] = s1.add(None, "J1", "DIN41612 96-way", 38.1 + i * 50.8, 101.6, unit=i + 1, sym=DIN)
USED_BUS = {"D%d" % i for i in range(16, 32)} | {"A%d" % i for i in range(1, 24)} | \
    {"~{AS}", "~{UDS}", "~{LDS}", "R/~{W}", "~{DTACK}", "~{RESET}", "FC0", "FC1", "FC2"} | \
    {"~{IRQ%d}" % i for i in range(1, 8)}
for row, m in (("a", DIN_A), ("b", DIN_B), ("c", DIN_C)):
    for i in range(1, 33):
        nm = m[i]
        net = nm if nm in ("+5V", "GND") else (("R~{W}" if nm == "R/~{W}" else nm) if nm in USED_BUS else None)
        s1.conn(units[row], "%s%d" % (row, i), net)

# Address comparator: A23..A16 against DIP switch (closed = 0)
u1 = s1.add("74xx:74HCT688", "U1", "74HCT688", 198.12, 66.04, footprint=FP["DIP20"])
s1.conn(u1, "1", "~{AS}")
s1.conn(u1, "19", "~{BSEL}")
s1.conn(u1, "20", "+5V")
s1.conn(u1, "10", "GND")
for b in range(8):
    s1.conn(u1, "P%d" % b, "A%d" % (16 + b))
    s1.conn(u1, "R%d" % b, "BASE%d" % (16 + b))
sw = s1.add("Switch:SW_DIP_x08", "SW1", "BASE A23-A16", 254.0, 50.8, footprint=FP["DIPSW8"])
for b in range(8):
    s1.conn(sw, str(b + 1), "BASE%d" % (16 + b))
s1.tie(sw, [str(9 + b) for b in range(8)], "GND")
rn = s1.add("Device:R_Network08", "RN1", "10k", 254.0, 96.52, footprint=FP["RN9"])
s1.conn(rn, "1", "+5V")
for b in range(8):
    s1.conn(rn, str(b + 2), "BASE%d" % (16 + b))
s1.text("SW1: switch ON = address bit 0.\nWindow = 64 KB at A23-A16:\n"
        "  base+$0000-$3FFF  dual-port RAM\n  base+$8000-$FFFF  DVG registers", 228.6, 116.84)

# IRQ level select
jp1 = s1.add("Connector_Generic:Conn_02x07_Odd_Even", "JP1", "IRQ level", 198.12, 149.86,
             footprint=FP["H2x7"])
for i in range(7):
    s1.conn(jp1, str(2 * i + 1), "~{DVG_IRQ}")
    s1.conn(jp1, str(2 * i + 2), "~{IRQ%d}" % (i + 1))
s1.text("JP1: fit one link to choose the interrupt level\n(IRQ1 = pins 1-2 ... IRQ7 = pins 13-14).\n"
        "The SBC must autovector that level.", 172.72, 170.18)

ua = cpld(s1, "U2", 340.36, 132.08, pinmap.CPLD_A, pinmap.NET_A, "CPLD_A")
s1.text("U2 = CPLD A: dvg_cpld_a (sequencer, bus interface, decode)", 304.8, 20.32)
decoupling(s1, ["C1", "C2", "C3", "C4", "C5", "C6", "C7", "C8"], 228.6, 228.6)
decoupling(s1, ["C9"], 314.96, 228.6)
passive(s1, "CP", "C10", "47uF", 325.12, 228.6, "+5V", "GND")
s1.text("Decoupling: C1-C8 one per U2 VCC pin, C9 for U1.  C10 bulk at J1.", 228.6, 243.84)

# ===========================================================================
# Sheet 2: dual-port RAM
# ===========================================================================
s2 = sch.Sheet("Dual-port RAM", "dpram.kicad_sch", "Dual-port RAM", 3)
u3 = s2.add(None, "U3", "IDT7025S25J", 200.66, 132.08, sym=IDT)
P = ram_pinout.PIN
left = {"~{CE}L": "~{RAML_CE}", "R~{W}L": "R~{W}", "~{OE}L": "~{RAML_OE}",
        "~{UB}L": "~{UDS}", "~{LB}L": "~{LDS}", "~{SEM}L": "+5V", "~{INT}L": None,
        "~{BUSY}L": "~{RAML_BUSY}"}
right = {"~{CE}R": "~{RAMR_CE}", "R~{W}R": "~{RAMR_WE}", "~{OE}R": "~{RAMR_OE}",
         "~{SEM}R": "+5V", "~{INT}R": None, "~{BUSY}R": None}
for i in range(13):
    s2.conn(u3, P["A%dL" % i], "A%d" % (i + 1))
    s2.conn(u3, P["A%dR" % i], "RA%d" % i)
for i in range(16):
    s2.conn(u3, P["IO%dL" % i], "D%d" % (16 + i))
    s2.conn(u3, P["IO%dR" % i], "RD%d" % i)
for k, v in list(left.items()) + list(right.items()):
    s2.conn(u3, P[k], v)
s2.tie(u3, ram_pinout.POWER["VCC"] + [P["M/~{S}"]], "+5V")
s2.tie(u3, [P["~{UB}R"], P["~{LB}R"]], "GND")
s2.tie(u3, ram_pinout.POWER["GND"], "GND")
s2.text("Left port = 68030 (A1-A13, D16-D31).  Right port = DVG (CPLD A).\n"
        "M/S high: master, BUSY outputs are push-pull.  BUSY-L goes to CPLD A,\n"
        "which holds DTACK until it is clear.  The DVG enables its port\n"
        "only while fetching, so CPU waits are short.  DVG stack: words $1FF8-$1FFB\n"
        "($1FFE/$1FFF are the RAM's interrupt mailboxes; INT pins unused).", 20.32, 20.32)
decoupling(s2, ["C11", "C12", "C13"], 160.02, 228.6)
s2.text("C11-C13: one per U3 VCC pin (1, 21, 26).", 160.02, 243.84)
passive(s2, "CP", "C14", "10uF", 190.5, 228.6, "+5V", "GND")

# ===========================================================================
# Sheet 3: CPLD B, clock, JTAG
# ===========================================================================
s3 = sch.Sheet("CPLD B, clock, JTAG", "cpld_b.kicad_sch", "CPLD B, clock and JTAG", 4)
ub = cpld(s3, "U4", 251.46, 132.08, pinmap.CPLD_B, pinmap.NET_B, "CPLD_B")
s3.text("U4 = CPLD B: dvg_cpld_b (vector generator).  RD0-RD15 inputs only.", 215.9, 20.32)
x1 = s3.add("Oscillator:CXO_DIP8", "X1", "12.096MHz", 60.96, 66.04, footprint=FP["OSC"])
x1.fields_below = True
s3.connect(x1, {"1": "+5V", "8": "+5V", "4": "GND", "5": "CLK_OSC"})
passive(s3, "R", "R1", "33R", 101.6, 66.04, "CLK_OSC", "CLK12")
s3.text("Clock: 12.096 MHz (Asteroids master clock).  Any 5 V\nDIP-8 can oscillator; R1 damps the 2-load clock net.", 40.64, 40.64)
j2 = s3.add("Connector_Generic:Conn_02x05_Odd_Even", "J2", "JTAG (USB-Blaster)", 66.04, 147.32,
            footprint=FP["H2x5"])
s3.connect(j2, {"1": "TCK", "2": "GND", "3": "TDO", "4": "+5V", "5": "TMS", "6": None,
                "7": None, "8": None, "9": "TDI", "10": "GND"})
passive(s3, "R", "R2", "1k", 106.68, 134.62, "TCK", "GND")
passive(s3, "R", "R3", "1k", 121.92, 134.62, "+5V", "TMS")
passive(s3, "R", "R4", "1k", 137.16, 134.62, "+5V", "TDI")
s3.text("JTAG chain: J2 TDI -> U2 (CPLD A) -> U4 (CPLD B) -> J2 TDO.\n"
        "Altera 10-pin ByteBlaster/USB-Blaster pinout.", 40.64, 172.72)
decoupling(s3, ["C15", "C16", "C17", "C18", "C19", "C20", "C21", "C22"], 160.02, 228.6)
decoupling(s3, ["C23"], 248.92, 228.6)
s3.text("C15-C22: one per U4 VCC pin.  C23: X1.", 160.02, 243.84)

# ===========================================================================
# Sheet 4: DACs and analog outputs (drawn with real wiring)
# ===========================================================================
s4 = sch.Sheet("DACs & outputs", "analog.kicad_sch", "DACs and analog outputs", 5)
s4.text("X/Y: DAC7821 (12-bit, top 10 bits used) -> I/V converter (A) -> bipolar summing stage\n"
        "with gain and offset trims (B).  Vout = Vref x (D/512 - 1) x Rf/20k, Vref = +10 V (D = 10-bit DAC code).\n"
        "Atari XY monitor: X +/-10 V, Y +/-7.5 V into 2.5k.  Scope outputs are about /10.",
        20.32, 15.24)

OPA = "Amplifier_Operational:OPA2134"
W, J = s4.wire, s4.junction


def gnd_at(part, key, net="GNDA"):
    """Power symbol straight on a pin (no stub), hanging downwards."""
    x, y = s4.wired(part, key, net)
    s4.label(net, x, y, 270)


def rh(ref, value, x, y, fp=None):
    """Horizontal resistor: returns (part, left_xy, right_xy)."""
    p = s4.add("Device:R", ref, value, x, y, footprint=fp or FP["R"], rot=90)
    return p, p.xy("1"), p.xy("2")


def ch(ref, value, x, y):
    p = s4.add("Device:C", ref, value, x, y, footprint=FP["C"], rot=90)
    return p, p.xy("1"), p.xy("2")


def opamp(ref, x, y, unit):
    """Op-amp unit drawn with the inverting input on top."""
    return s4.add(OPA, ref, "OPA2134", x, y, unit=unit, footprint=FP["DIP8"], mirror=True)


def opamp_power(ref, x, y, cref1, cref2):
    pc = s4.add(OPA, ref, "OPA2134", x, y, unit=3, footprint=FP["DIP8"])
    s4.connect(pc, {"8": "+15V", "4": "-15V"})
    passive(s4, "C", cref1, "100nF", x + 10.16, y - 3.81, "+15V", "GNDA")
    passive(s4, "C", cref2, "100nF", x + 20.32, y + 3.81, "GNDA", "-15V")


def inverting_stage(ref, unit, x, y, n_inv, n_out, inputs, feedback, cap=None):
    """Inverting amplifier.  inputs: list of (ref, value, source_net) - the first
    on the inverting-input row, the rest stacked below.  feedback: list of
    elements in series from the summing node to the output: ("R", ref, value)
    or ("RHEO", ref, value).  cap: optional (ref, value) across the feedback.
    Returns (summing-node point, output point)."""
    pin_inv, pin_ni, pin_out = {1: ("2", "3", "1"), 2: ("6", "5", "7")}[unit]
    A = opamp(ref, x, y, unit)
    a_in = s4.wired(A, pin_inv, n_inv)
    gnd_at(A, pin_ni)
    a_out = s4.wired(A, pin_out, n_out)
    p_sum = (x - 12.7, a_in[1])
    p_o = (x + 12.7, y)
    W(a_in, p_sum); W(a_out, p_o)
    J(*p_o)
    # inputs
    last = p_sum
    for i, (rref, rval, src) in enumerate(inputs):
        ry = a_in[1] + 10.16 * i
        rp, l, r = rh(rref, rval, x - 22.86, ry)
        s4.conn(rp, "1", src) if src else None
        s4.wired(rp, "2", n_inv)
        if i == 0:
            W(r, p_sum)
        else:
            W(r, (p_sum[0], ry), last)
        last = (p_sum[0], ry)
        if 0 < i < len(inputs) - 1:
            J(*last)
    # feedback above
    yf = y - 12.7
    W(p_sum, (p_sum[0], yf))
    J(*p_sum)
    pts = [(p_sum[0], yf)]
    xcur = x - 7.62
    nodes = []
    for k, el in enumerate(feedback):
        kind, eref, evalue = el
        if kind == "R":
            ep, l, r = rh(eref, evalue, xcur + 3.81, yf)
            s4.wired(ep, "1", n_inv if k == 0 else "FB_" + eref)
            s4.wired(ep, "2", n_out if k == len(feedback) - 1 else "FB_" + feedback[k + 1][1])
            W(pts[-1], l); pts.append(r); xcur += 7.62
        else:   # trimmer used as a rheostat, wiper to the output side
            ep = s4.add("Device:R_Potentiometer_Trim", eref, evalue, xcur + 6.35, yf,
                        footprint=FP["POT"], rot=90)
            g1 = s4.wired(ep, "1", n_inv if k == 0 else "FB_" + eref)
            g2 = s4.wired(ep, "2", n_out); g3 = s4.wired(ep, "3", n_out)
            W(pts[-1], g1); W(g2, (g3[0], g2[1]), g3); pts.append(g3); xcur += 10.16
    W(pts[-1], (p_o[0], yf), p_o)
    if cap:
        cp, l, r = ch(cap[0], cap[1], x, yf - 10.16)
        s4.wired(cp, "1", n_inv); s4.wired(cp, "2", n_out)
        W((p_sum[0], yf), (p_sum[0], l[1]), l)
        W(r, (p_o[0], r[1]), (p_o[0], yf))
        J(p_sum[0], yf); J(p_o[0], yf)
    return p_sum, p_o


def axis(ax, X0, Y0, dac_ref, op_ref, r0, c0, rv0, rf_fixed, cs_net):
    dac = s4.add(None, dac_ref, "DAC7821", X0, Y0, sym=DAC)
    m = {"DB%d" % b: "DACD%d" % (b - 2) for b in range(2, 12)}
    m.update({"~{CS}": cs_net, "VDD": "+5V", "GND": "GND", "IOUT2": "GNDA", "VREF": "VREF10"})
    s4.connect(dac, m)
    # DB1, DB0, R/W tied to GND with one wire
    g = [s4.wired(dac, k, "GND") for k in ("DB1", "DB0", "R/~{W}")]
    gx = g[0][0] - 2.54
    for pt in g:
        W(pt, (gx, pt[1]))
    W((gx, g[0][1]), (gx, g[2][1] + 2.54))
    J(gx, g[1][1]); J(gx, g[2][1])
    s4.label("GND", gx, g[2][1] + 2.54, 270)
    iout = s4.wired(dac, "IOUT1", "IOUT" + ax)
    rfb = s4.wired(dac, "RFB", "V%s1" % ax)
    # stage A: I/V converter, DAC feedback resistor (RFB) to the output
    xa, ya = iout[0] + 25.4, iout[1] + 2.54
    A = opamp(op_ref, xa, ya, 1)
    a_in = s4.wired(A, "2", "IOUT" + ax); gnd_at(A, "3"); a_out = s4.wired(A, "1", "V%s1" % ax)
    p_in, p_out = (xa - 12.7, a_in[1]), (xa + 12.7, ya)
    W(iout, p_in, a_in); J(*p_in)
    W(a_out, p_out); J(*p_out)
    cf, c1, c2 = ch("C%d" % c0, "10pF", xa, ya - 12.7)
    s4.wired(cf, "1", "IOUT" + ax); s4.wired(cf, "2", "V%s1" % ax)
    W(p_in, (p_in[0], c1[1]), c1)
    W(c2, (p_out[0], c2[1]), p_out)
    top = ya - 22.86
    W(rfb, (rfb[0] + 2.54, rfb[1]), (rfb[0] + 2.54, top), (p_out[0], top), (p_out[0], c2[1]))
    J(p_out[0], c2[1])
    s4.text("RFB: DAC internal feedback resistor", rfb[0] + 5.08, top - 3.81, size=1.27)
    W(p_out, (p_out[0] + 7.62, ya)); s4.label("V%s1" % ax, p_out[0] + 7.62, ya, 0)
    # stage B: bipolar summing amplifier with gain and offset trims
    xb, yb = xa + 81.28, ya
    p_sum, p_o = inverting_stage(
        op_ref, 2, xb, yb, "SUM" + ax, "V%sO" % ax,
        [("R%d" % r0, "20k 0.1%", "VREF10"), ("R%d" % (r0 + 1), "10k 0.1%", "V%s1" % ax),
         ("R%d" % (r0 + 2), "1M", None)],
        [("R", "R%d" % (r0 + 3), rf_fixed), ("RHEO", "RV%d" % rv0, "5k GAIN " + ax)],
        cap=("C%d" % (c0 + 1), "22pF"))
    ofs_r = [p for p in s4.parts if p.ref == "R%d" % (r0 + 2)][0]
    pot = s4.add("Device:R_Potentiometer_Trim", "RV%d" % (rv0 + 1), "10k OFFSET " + ax,
                 xb - 44.45, ofs_r.y, footprint=FP["POT"])
    pot.fields_left = True
    s4.conn(pot, "1", "+15V"); s4.conn(pot, "3", "-15V")
    W(s4.wired(pot, "2", "OFS" + ax), ofs_r.xy("1"))
    s4.conns.append((ofs_r.ref, "1", "OFS" + ax))
    # output, monitor and scope divider
    ro, l, r = rh("R%d" % (r0 + 4), "100R", xb + 20.32, yb)
    s4.wired(ro, "1", "V%sO" % ax); s4.wired(ro, "2", ax + "_OUT")
    W(p_o, l)
    n_out = (xb + 29.21, yb)
    W(r, n_out, (n_out[0] + 7.62, yb)); J(*n_out)
    s4.label(ax + "_OUT", n_out[0] + 7.62, yb, 0)
    rd = s4.add("Device:R", "R%d" % (r0 + 5), "9.1k", n_out[0], yb + 7.62, footprint=FP["R"])
    s4.wired(rd, "1", ax + "_OUT"); d2 = s4.wired(rd, "2", ax + "_SCOPE")
    W(n_out, rd.xy("1"))
    n_sc = (n_out[0], d2[1] + 2.54)
    rg = s4.add("Device:R", "R%d" % (r0 + 6), "1k", n_out[0], n_sc[1] + 5.08, footprint=FP["R"])
    s4.wired(rg, "1", ax + "_SCOPE"); s4.conn(rg, "2", "GNDA")
    W(d2, n_sc, rg.xy("1")); J(*n_sc)
    W(n_sc, (n_sc[0] + 7.62, n_sc[1]))
    s4.label(ax + "_SCOPE", n_sc[0] + 7.62, n_sc[1], 0)
    opamp_power(op_ref, xb + 63.5, yb + 2.54, "C%d" % (c0 + 2), "C%d" % (c0 + 3))
    passive(s4, "C", "C%d" % (c0 + 4), "100nF", X0 - 22.86, Y0 - 25.4, "+5V", "GND")


axis("X", 40.64, 86.36, "U5", "U7", 10, 30, 1, "18k", "~{WRX}")
axis("Y", 40.64, 162.56, "U6", "U8", 20, 40, 3, "13k", "~{WRY}")
s4.text("Gain (RV1/RV3): X about +/-9 to +/-11.5 V, Y about +/-6.5 to +/-9 V.\n"
        "Offset (RV2/RV4): about +/-0.3 V.  C30/C40 stabilise the I/V stage.", 40.64, 208.28)

# ---- Z: weighted summer (U9A) and inverter (U9B)
zx, zy = 304.8, 63.5
p_sum, p_zo = inverting_stage("U9", 1, zx, zy, "SUMZ", "ZNEG",
                              [("R50", "10k", "Z3"), ("R51", "20k", "Z2"), ("R52", "39k", "Z1"),
                               ("R53", "82k", "Z0")],
                              [("R", "R54", "2.2k"), ("RHEO", "RV5", "5k Z LEVEL")])
ix = zx + 55.88
p_i, p_io = inverting_stage("U9", 2, ix, zy, "SUMZ2", "ZPOS", [("R55", "10k", None)],
                            [("R", "R56", "10k")])
r55 = [p for p in s4.parts if p.ref == "R55"][0]
s4.conns.append(("R55", "1", "ZNEG"))
W(p_zo, (p_zo[0] + 5.08, zy), (p_zo[0] + 5.08, r55.xy("1")[1]), r55.xy("1"))
J(p_zo[0] + 5.08, zy) if False else None
W(p_io, (p_io[0] + 7.62, zy)); s4.label("ZPOS", p_io[0] + 7.62, zy, 0)
W((p_zo[0] + 5.08, zy), (p_zo[0] + 5.08, zy - 7.62)); J(p_zo[0] + 5.08, zy)
s4.label("ZNEG", p_zo[0] + 5.08, zy - 7.62, 90)
opamp_power("U9", ix + 7.62, zy + 35.56, "C50", "C51")
jp2 = s4.add("Connector_Generic:Conn_01x03", "JP2", "Z polarity", zx + 7.62, zy + 50.8, footprint=FP["H1x3"])
s4.connect(jp2, {"1": "ZPOS", "2": "ZSEL", "3": "ZNEG"})
passive(s4, "R", "R57", "100R", zx + 25.4, zy + 50.8, "ZSEL", "Z_OUT")
s4.text("Z = 4-bit weighted sum (U9A), inverted by U9B.  JP2: 1-2 positive,\n"
        "2-3 negative video.  RV5 sets the full-scale level (about 2 V to 6.8 V).",
        zx - 40.64, zy + 66.04)

# ---- scope Z / blanking
u10 = s4.add("74xGxx:74LVC1G04", "U10", "74LVC1G04", zx - 17.78, zy + 101.6, footprint=FP["SOT23-5"])
u10.fields_below = True
s4.connect(u10, {"2": "BEAM_ON", "4": "BEAM_OFF", "5": "+5V", "3": "GND"})
passive(s4, "C", "C52", "100nF", zx - 63.5, zy + 101.6, "+5V", "GND")
jp3 = s4.add("Connector_Generic:Conn_02x03_Odd_Even", "JP3", "Scope Z source", zx + 33.02, zy + 101.6,
             footprint=FP["H2x3"])
s4.connect(jp3, {"1": "Z_OUT", "3": "BEAM_ON", "5": "BEAM_OFF", "2": "ZS_SEL", "4": "ZS_SEL", "6": "ZS_SEL"})
passive(s4, "R", "R58", "100R", zx + 58.42, zy + 101.6, "ZS_SEL", "Z_SCOPE")
s4.text("JP3 (scope Z input): 1-2 analog Z, 3-4 high = beam on,\n5-6 high = blanked (most scopes).",
        zx - 25.4, zy + 119.38)

# ---- +10 V reference, buffered
vx, vy = 241.3, 228.6
rv = s4.add("Device:R", "R59", "1.5k", vx, vy - 10.16, footprint=FP["R"])
s4.conn(rv, "1", "+15V"); r2p = s4.wired(rv, "2", "VREF_RAW")
u11 = s4.add("Reference_Voltage:LM4040DBZ-10", "U11", "LM4040-10.0", vx, vy + 5.08,
             footprint=FP["SOT23"], rot=90)
u11.fields_left = True
k = s4.wired(u11, "1", "VREF_RAW"); s4.conn(u11, "2", "GNDA")
VB = opamp("U12", vx + 35.56, vy - 5.08, 1)
vin = s4.wired(VB, "3", "VREF_RAW"); vneg = s4.wired(VB, "2", "VREF10"); vout = s4.wired(VB, "1", "VREF10")
n = (vx, vin[1])
W(r2p, n, k); J(*n)
cn = s4.add("Device:C", "C53", "100nF", vx + 10.16, vin[1] + 5.08, footprint=FP["C"])
c1 = s4.wired(cn, "1", "VREF_RAW"); s4.conn(cn, "2", "GNDA")
W(n, (c1[0], n[1]), vin); J(c1[0], n[1]); W((c1[0], n[1]), c1)
p_v = (vout[0] + 5.08, vout[1])
W(vout, p_v, (p_v[0], vneg[1] - 5.08), (vneg[0] - 2.54, vneg[1] - 5.08), (vneg[0] - 2.54, vneg[1]), vneg)
W(p_v, (p_v[0] + 7.62, p_v[1])); J(*p_v)
s4.label("VREF10", p_v[0] + 7.62, p_v[1], 0)
SB = opamp("U12", vx + 81.28, vy - 5.08, 2)
gnd_at(SB, "5"); sneg = s4.wired(SB, "6", "U12B_FB"); sout = s4.wired(SB, "7", "U12B_FB")
p_s = (sout[0] + 5.08, sout[1])
W(sout, p_s, (p_s[0], sneg[1] - 5.08), (sneg[0] - 2.54, sneg[1] - 5.08), (sneg[0] - 2.54, sneg[1]), sneg)
opamp_power("U12", vx + 109.22, vy - 2.54, "C54", "C55")
s4.text("+10 V reference (U11), buffered by U12A.\nU12B is spare, wired as a grounded follower.",
        vx - 12.7, vy - 30.48)

# ---- output connectors
jx = 172.72
j4 = s4.add("Connector_Generic:Conn_01x06", "J4", "XY monitor", jx, 223.52, footprint=FP["H1x6"])
s4.connect(j4, {"1": "X_OUT", "2": "Y_OUT", "3": "Z_OUT"})
gp = [s4.wired(j4, str(k), "GNDA") for k in (4, 5, 6)]
for pt in gp:
    W(pt, (pt[0] - 2.54, pt[1]))
W((gp[0][0] - 2.54, gp[0][1]), (gp[0][0] - 2.54, gp[2][1] + 2.54))
J(gp[0][0] - 2.54, gp[1][1]); J(gp[0][0] - 2.54, gp[2][1])
s4.label("GNDA", gp[0][0] - 2.54, gp[2][1] + 2.54, 270)
for i, (ref, net, name) in enumerate([("J5", "X_SCOPE", "X scope"), ("J6", "Y_SCOPE", "Y scope"),
                                      ("J7", "Z_SCOPE", "Z scope")]):
    bnc = s4.add("Connector:Conn_Coaxial", ref, name, jx - 106.68 + i * 30.48, 238.76, footprint=FP["BNC"])
    s4.connect(bnc, {"1": net, "2": "GNDA"})
s4.text("J4 to the monitor harness: 1 X, 2 Y, 3 Z, 4-6 GND.", jx - 20.32, 241.3)

# ===========================================================================
# Sheet 5: power
# ===========================================================================
s5 = sch.Sheet("Power", "power.kicad_sch", "Power", 6)
s5.text("+/-15 V for the analog stages from an isolated 2 W DC-DC (XP Power IH0515D,\n"
        "+/-66 mA).  Analog ground (GNDA) joins GND only at R70 (0 R) - place it\n"
        "near the DACs.", 20.32, 20.32)
W5, J5 = s5.wire, s5.junction


def fb_h(ref, x, y):
    p = s5.add("Device:FerriteBead_Small", ref, "600R", x, y, footprint=FP["FB"], rot=90)
    return p


def cap_v(ref, value, x, y, n_top, n_bot, fp, polar=False, flip=False):
    p = s5.add("Device:C_Polarized" if polar else "Device:C", ref, value, x, y, footprint=fp,
               rot=180 if flip else 0)
    p.fields_left = flip
    top, bot = ("2", "1") if flip else ("1", "2")
    t = s5.wired(p, top, n_top)
    s5.conn(p, bot, n_bot)
    return t


u13 = s5.add("Converter_DCDC:IH0515D", "U13", "IH0515D", 127.0, 101.6, footprint=FP["DCDC"])
vin = s5.wired(u13, "3", "+5V_DCDC"); gin = s5.wired(u13, "1", "GND")
vp = s5.wired(u13, "5", "+15V_RAW"); v0 = s5.wired(u13, "6", "GNDA"); vn = s5.wired(u13, "4", "-15V_RAW")
# input filter
y = vin[1]
s5.label("+5V", 63.5, y, 90)
f1 = fb_h("FB1", 73.66, y)
W5((63.5, y), f1.xy("1")); s5.wired(f1, "1", "+5V"); s5.wired(f1, "2", "+5V_DCDC")
c = cap_v("C60", "10uF", 88.9, y + 3.81, "+5V_DCDC", "GND", "Capacitor_SMD:C_1206_3216Metric")
W5(f1.xy("2"), (88.9, y), vin); J5(88.9, y)
W5(gin, (111.76, gin[1]), (111.76, gin[1] + 5.08)); s5.label("GND", 111.76, gin[1] + 5.08, 270)
W5(v0, (147.32, v0[1])); s5.label("GNDA", 147.32, v0[1], 270)
# +15 V rail
yp = 88.9
W5(vp, (142.24, vp[1]), (142.24, yp), (152.4, yp))
cap_v("C61", "10uF", 152.4, yp + 3.81, "+15V_RAW", "GNDA", "Capacitor_SMD:C_1206_3216Metric")
f2 = fb_h("FB2", 167.64, yp)
s5.wired(f2, "1", "+15V_RAW"); s5.wired(f2, "2", "+15V")
W5((152.4, yp), f2.xy("1")); J5(152.4, yp)
cap_v("C63", "22uF", 180.34, yp + 3.81, "+15V", "GNDA", FP["CP"], polar=True)
W5(f2.xy("2"), (180.34, yp), (190.5, yp)); J5(180.34, yp)
s5.label("+15V", 190.5, yp, 90)
# -15 V rail
yn = 116.84
W5(vn, (142.24, vn[1]), (142.24, yn), (152.4, yn))
cap_v("C62", "10uF", 152.4, yn + 3.81, "-15V_RAW", "GNDA", "Capacitor_SMD:C_1206_3216Metric")
f3 = fb_h("FB3", 167.64, yn)
s5.wired(f3, "1", "-15V_RAW"); s5.wired(f3, "2", "-15V")
W5((152.4, yn), f3.xy("1")); J5(152.4, yn)
cap_v("C64", "22uF", 180.34, yn + 3.81, "-15V", "GNDA", FP["CP"], polar=True, flip=True)
W5(f3.xy("2"), (180.34, yn), (190.5, yn)); J5(180.34, yn)
s5.label("-15V", 190.5, yn, 270)
passive(s5, "R", "R70", "0R", 121.92, 142.24, "GND", "GNDA")
s5.text("R70: single-point analog/digital ground tie.", 101.6, 160.02)
s5.text("FB1-FB3: 600 R at 100 MHz ferrite beads, 0805.", 63.5, 66.04)
for i, net in enumerate(["+5V", "GND", "+15V", "-15V", "GNDA"]):
    f = s5.add("power:PWR_FLAG", "#FLG0%d" % (i + 1), "PWR_FLAG", 60.96 + i * 20.32, 190.5)
    s5.conn(f, "1", net)

SHEETS = [s1, s2, s3, s4, s5]

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "out"
    notes = ["DVG card for the 68030 SBC-3B3 (S. Crompton) - Atari Digital Vector Generator reproduction.",
             "Two EPM7128SLC84 CPLDs (dvg_cpld_a / dvg_cpld_b), IDT7025 8K x 16 dual-port RAM,\n"
             "two DAC7821 for X/Y, analog outputs for an Atari XY monitor or an oscilloscope.",
             "Generated from kicad_gen/design.py - netlist checked by verify.py."]
    project.write_project(out, "dvg_card", SHEETS, TB, notes, CUSTOM)
    import os
    os.makedirs(os.path.join(out, "quartus"), exist_ok=True)
    open(os.path.join(out, "quartus", "dvg_cpld_a_pins.tcl"), "w").write(pinmap.quartus_tcl(pinmap.CPLD_A, "dvg_cpld_a"))
    open(os.path.join(out, "quartus", "dvg_cpld_b_pins.tcl"), "w").write(pinmap.quartus_tcl(pinmap.CPLD_B, "dvg_cpld_b"))
    print("written", out)
