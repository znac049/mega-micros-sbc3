#!/usr/bin/python3
"""Build the DVG card PCB from the schematic netlist (KiCad 7 pcbnew API).

usage: /usr/bin/python3 pcb_build.py <netlist> <out.kicad_pcb>

Board: 160 x 100 mm Eurocard, 4 layers (F.Cu / In1 GND+GNDA / In2 +5V / B.Cu),
JLCPCB/PCBWay standard rules.  Viewed from the component side with the long
edges top and bottom, the DIN 41612 is at the bottom right and the analog
outputs are on the left short edge.
"""
import math
import sys
import pcbnew
import sexp

FPDIR = "/usr/share/kicad/footprints/"
MM = pcbnew.FromMM
X0, Y0, BW, BH = 20.0, 20.0, 160.0, 100.0          # board origin and size (mm)
X1, Y1 = X0 + BW, Y0 + BH

# ---------------------------------------------------------------------------
# Regions (mm, absolute).  Analog = left column + top-left block.
# ---------------------------------------------------------------------------
ANALOG = [(X0, Y0, 51.0, Y1), (X0, Y0, 91.0, 58.0)]
DIGITAL = [(51.0, 58.0, X1, Y1), (91.0, Y0, X1, 58.0)]

ANALOG_NETS = None
# Analog ground (In1) outline: the rest of In1 is GND.  The boundary runs under
# the DACs (analog pins on the GNDA side) and around U10 (digital).
GNDA_POLY = [(X0 + 0.5, Y0 + 0.5), (106.5, Y0 + 0.5), (106.5, 34.0), (91.0, 34.0), (91.0, 57.5),
             (42.2, 57.5), (42.2, 90.0), (52.0, 90.0), (52.0, 100.5), (46.0, 100.5),
             (46.0, Y1 - 0.5), (X0 + 0.5, Y1 - 0.5)]


def in_poly(x, y, poly):
    c = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]; xj, yj = poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            c = not c
        j = i
    return c


def dist_to_poly_edge(x, y, poly):
    best = 1e9
    for i in range(len(poly)):
        (xa, ya), (xb, yb) = poly[i], poly[(i + 1) % len(poly)]
        dx, dy = xb - xa, yb - ya
        t = max(0.0, min(1.0, ((x - xa) * dx + (y - ya) * dy) / (dx * dx + dy * dy)))
        best = min(best, math.hypot(x - (xa + t * dx), y - (ya + t * dy)))
    return best  # filled from the netlist (nets touching only analog parts)


def pt(x, y):
    return pcbnew.VECTOR2I(MM(x), MM(y))


def load_netlist(path):
    t = sexp.parse(open(path).read())[0]
    comps = []
    for c in sexp.find_all(sexp.find(t, "components"), "comp"):
        ref = sexp.find(c, "ref")[1]
        fp = sexp.find(c, "footprint")
        val = sexp.find(c, "value")[1]
        sp = sexp.find(c, "sheetpath")
        tst = sexp.find(sp, "tstamps")[1]
        ts = sexp.find(c, "tstamps")
        comps.append(dict(ref=ref, fp=fp[1] if fp else None, value=val,
                          path=tst + ts[1]))
    nets = {}
    for n in sexp.find_all(sexp.find(t, "nets"), "net"):
        name = sexp.find(n, "name")[1]
        nodes = [(sexp.find(x, "ref")[1], sexp.find(x, "pin")[1]) for x in sexp.find_all(n, "node")]
        nets[name] = nodes
    return comps, nets


def bbox_mm(fp, pad=0.0):
    b = fp.GetBoundingBox(False, False)
    return (b.GetLeft() / 1e6 - pad, b.GetTop() / 1e6 - pad,
            b.GetRight() / 1e6 + pad, b.GetBottom() / 1e6 + pad)


def overlap(a, b):
    return not (a[2] <= b[0] or b[2] <= a[0] or a[3] <= b[1] or b[3] <= a[1])


def inside(bb, regions):
    """bbox entirely inside the union of rectangles (checked on corners+centre)."""
    pts = [(bb[0], bb[1]), (bb[2], bb[1]), (bb[0], bb[3]), (bb[2], bb[3]),
           ((bb[0] + bb[2]) / 2, (bb[1] + bb[3]) / 2)]
    return all(any(r[0] <= x <= r[2] and r[1] <= y <= r[3] for r in regions) for x, y in pts)


class Placer:
    def __init__(self, board):
        self.board = board
        self.occ = {"F": [], "B": []}

    def set(self, fp, x, y, rot=0, side="F"):
        fp.SetPosition(pt(x, y))
        fp.SetOrientationDegrees(rot)
        if side == "B" and not fp.IsFlipped():
            fp.Flip(fp.GetPosition(), False)
        self.occ[side].append(bbox_mm(fp, 0.3))
        if fp.HasThroughHolePads():          # THT parts block the other side too (leads)
            other = "B" if side == "F" else "F"
            for p in fp.Pads():
                if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH:
                    b = p.GetBoundingBox()
                    self.occ[other].append((b.GetLeft() / 1e6 - 0.3, b.GetTop() / 1e6 - 0.3,
                                            b.GetRight() / 1e6 + 0.3, b.GetBottom() / 1e6 + 0.3))

    def center(self, fp, cx, cy, rot=0, side="F"):
        fp.SetPosition(pt(0, 0))
        fp.SetOrientationDegrees(rot)
        if side == "B" and not fp.IsFlipped():
            fp.Flip(fp.GetPosition(), False)
        b = bbox_mm(fp)
        ox, oy = (b[0] + b[2]) / 2, (b[1] + b[3]) / 2
        self.set(fp, cx - ox, cy - oy, rot, side)

    def auto(self, fp, hx, hy, regions, side="F", rots=(0, 90), step=0.5, maxr=40.0):
        """Nearest free spot to (hx, hy) inside regions."""
        best = None
        r = 0.0
        while r <= maxr and best is None:
            n = max(1, int(2 * math.pi * r / step)) if r > 0 else 1
            cands = []
            for k in range(n):
                a = 2 * math.pi * k / n
                cands.append((hx + r * math.cos(a), hy + r * math.sin(a)))
            for (x, y) in cands:
                x, y = round(x / 0.25) * 0.25, round(y / 0.25) * 0.25
                for rot in rots:
                    fp.SetPosition(pt(0, 0)); fp.SetOrientationDegrees(rot)
                    if side == "B" and not fp.IsFlipped():
                        fp.Flip(fp.GetPosition(), False)
                    b0 = bbox_mm(fp, 0.3)
                    ox, oy = (b0[0] + b0[2]) / 2, (b0[1] + b0[3]) / 2
                    bb = (b0[0] - ox + x, b0[1] - oy + y, b0[2] - ox + x, b0[3] - oy + y)
                    if not inside(bb, regions):
                        continue
                    if any(overlap(bb, o) for o in self.occ[side]):
                        continue
                    best = (x - ox, y - oy, rot)
                    break
                if best:
                    break
            r += step
        if best is None:
            raise RuntimeError("no room for %s near (%.1f, %.1f)" % (fp.GetReference(), hx, hy))
        self.set(fp, best[0], best[1], best[2], side)


def fanout(board, netinfo):
    VIA_D, VIA_DR, CLR = 0.6, 0.3, 0.3
    obstacles = []                         # (x0, y0, x1, y1, netname, layers)
    for fp in board.GetFootprints():
        for p in fp.Pads():
            b = p.GetBoundingBox()
            obstacles.append((b.GetLeft() / 1e6, b.GetTop() / 1e6, b.GetRight() / 1e6,
                              b.GetBottom() / 1e6, p.GetNetname(), p))
    vias = []
    def free(x, y, net):
        r = VIA_D / 2 + CLR
        if not (X0 + 1.0 < x < X1 - 1.0 and Y0 + 1.0 < y < Y1 - 1.0):
            return False
        for (a, b_, c, d, n, p) in obstacles:
            if n == net:
                continue
            dx = max(a - x, 0, x - c); dy = max(b_ - y, 0, y - d)
            if math.hypot(dx, dy) < r:
                return False
        for (vx, vy) in vias:
            if math.hypot(vx - x, vy - y) < VIA_D + CLR:
                return False
        return True
    def region_ok(x, y, net):
        if net == "+5V":
            return True
        inside = in_poly(x, y, GNDA_POLY)
        margin = dist_to_poly_edge(x, y, GNDA_POLY) > 0.75
        return margin and (inside if net == "GNDA" else not inside)
    def seg_free(xa, ya, xb, yb, w, net, own):
        n = max(2, int(math.hypot(xb - xa, yb - ya) / 0.1))
        for i in range(n + 1):
            x = xa + (xb - xa) * i / n; y = ya + (yb - ya) * i / n
            for (a, b_, c, d, nn, p) in obstacles:
                if nn == net or p is own:
                    continue
                dx = max(a - x, 0, x - c); dy = max(b_ - y, 0, y - d)
                if math.hypot(dx, dy) < w / 2 + 0.25:
                    return False
        return True
    done = missed = 0
    for fp in board.GetFootprints():
        fc = fp.GetBoundingBox(False, False).Centre()
        fcx, fcy = fc.x / 1e6, fc.y / 1e6
        for p in fp.Pads():
            net = p.GetNetname()
            if net not in ("GND", "GNDA", "+5V") or p.GetAttribute() != pcbnew.PAD_ATTRIB_SMD:
                continue
            px, py = p.GetPosition().x / 1e6, p.GetPosition().y / 1e6
            b = p.GetBoundingBox()
            hw, hh = b.GetWidth() / 2e6, b.GetHeight() / 2e6
            layer = pcbnew.B_Cu if p.IsOnLayer(pcbnew.B_Cu) else pcbnew.F_Cu
            tw = 0.25 if min(hw, hh) < 0.3 else min(0.4, 2 * min(hw, hh))
            # directions, outward from the part's centre first
            ox, oy = px - fcx, py - fcy
            dirs = [(1, 0), (-1, 0), (0, 1), (0, -1), (0.7, 0.7), (-0.7, 0.7), (0.7, -0.7), (-0.7, -0.7)]
            dirs.sort(key=lambda u: -(u[0] * ox + u[1] * oy) / (math.hypot(*u) * (math.hypot(ox, oy) + 1e-9)))
            paths = []
            for k in range(1, 7):                       # straight out
                d = 0.35 + 0.4 * k
                for (ux, uy) in dirs:
                    ex = hw if ux else 0
                    ey = hh if uy else 0
                    paths.append([(px, py), (px + ux * (ex + d), py + uy * (ey + d))])
            for (ux, uy) in dirs[:4]:                   # out, then sideways (dog-leg)
                if ux and uy:
                    continue
                for d in (0.9, 1.3, 1.7):
                    ax_, ay_ = px + ux * ((hw if ux else 0) + d), py + uy * ((hh if uy else 0) + d)
                    for lat in (0.6, -0.6, 1.0, -1.0, 1.4, -1.4, 1.8, -1.8, 2.4, -2.4):
                        paths.append([(px, py), (ax_, ay_), (ax_ + uy * lat, ay_ + ux * lat)])
            for path in paths:
                x, y = path[-1]
                if not (region_ok(x, y, net) and free(x, y, net)):
                    continue
                if not all(seg_free(a[0], a[1], b_[0], b_[1], tw, net, p) for a, b_ in zip(path, path[1:])):
                    continue
                via = pcbnew.PCB_VIA(board)
                via.SetPosition(pt(x, y)); via.SetWidth(MM(VIA_D)); via.SetDrill(MM(VIA_DR))
                via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); via.SetNet(netinfo[net])
                via.SetLocked(True); board.Add(via)
                for a, b_ in zip(path, path[1:]):
                    t = pcbnew.PCB_TRACK(board)
                    t.SetStart(pt(*a)); t.SetEnd(pt(*b_)); t.SetWidth(MM(tw))
                    t.SetLayer(layer); t.SetNet(netinfo[net]); t.SetLocked(True); board.Add(t)
                    obstacles.append((min(a[0], b_[0]) - tw / 2, min(a[1], b_[1]) - tw / 2,
                                      max(a[0], b_[0]) + tw / 2, max(a[1], b_[1]) + tw / 2, net, None))
                vias.append((x, y))
                obstacles.append((x - 0.3, y - 0.3, x + 0.3, y + 0.3, net, None))
                done += 1
                break
            else:
                missed += 1
                print("  fan-out: no via spot for %s pad %s (%s)" % (fp.GetReference(), p.GetNumber(), net))
    print("fan-out vias: %d placed, %d left to the router" % (done, missed))


def main(netpath, outpath):
    comps, nets = load_netlist(netpath)
    board = pcbnew.BOARD()
    board.SetCopperLayerCount(4)
    board.SetLayerType(pcbnew.In1_Cu, pcbnew.LT_POWER)
    board.SetLayerType(pcbnew.In2_Cu, pcbnew.LT_POWER)
    board.SetLayerName(pcbnew.In1_Cu, "In1.Cu")
    board.SetLayerName(pcbnew.In2_Cu, "In2.Cu")
    ds = board.GetDesignSettings()
    # ---- JLCPCB/PCBWay standard-capability rules (with margin)
    ds.m_TrackMinWidth = MM(0.15)
    ds.m_MinClearance = MM(0.15)
    ds.m_ViasMinSize = MM(0.6)
    ds.m_MinThroughDrill = MM(0.3)
    ds.m_ViasMinAnnularWidth = MM(0.13)
    ds.m_CopperEdgeClearance = MM(0.4)
    ds.m_HoleClearance = MM(0.25)
    ds.m_HoleToHoleMin = MM(0.5)
    ns = ds.m_NetSettings
    dflt = ns.m_DefaultNetClass
    dflt.SetClearance(MM(0.2)); dflt.SetTrackWidth(MM(0.2))
    dflt.SetViaDiameter(MM(0.6)); dflt.SetViaDrill(MM(0.3))
    pwr = pcbnew.NETCLASS("Power")
    pwr.SetClearance(MM(0.25)); pwr.SetTrackWidth(MM(0.5))
    pwr.SetViaDiameter(MM(0.8)); pwr.SetViaDrill(MM(0.4))
    ns.m_NetClasses["Power"] = pwr
    ana = pcbnew.NETCLASS("Analog")
    ana.SetClearance(MM(0.25)); ana.SetTrackWidth(MM(0.3))
    ana.SetViaDiameter(MM(0.6)); ana.SetViaDrill(MM(0.3))
    ns.m_NetClasses["Analog"] = ana

    # ---- nets
    netinfo = {}
    for name in nets:
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        netinfo[name] = ni
    POWER = {"+5V", "GND", "GNDA", "+15V", "-15V", "+15V_RAW", "-15V_RAW", "+5V_DCDC"}
    ANALOG_N = {"X_OUT", "Y_OUT", "Z_OUT", "X_SCOPE", "Y_SCOPE", "Z_SCOPE", "VREF10", "VREF_RAW",
                "ZPOS", "ZNEG", "ZSEL", "ZS_SEL", "VX1", "VY1", "IOUTX", "IOUTY"}
    CLASS_OF = {}
    for name in nets:
        short = name.rsplit("/", 1)[-1]
        if short in POWER or short.startswith("Net-(U13"):
            CLASS_OF[name] = "Power"
        elif short in ANALOG_N:
            CLASS_OF[name] = "Analog"
    for name, cls in CLASS_OF.items():
        netinfo[name].SetNetClass(ns.m_NetClasses[cls])
    main.CLASS_OF = CLASS_OF
    # ---- footprints
    fps = {}
    for c in comps:
        lib, name = c["fp"].split(":")
        fp = pcbnew.FootprintLoad(FPDIR + lib + ".pretty", name)
        fp.SetReference(c["ref"]); fp.SetValue(c["value"])
        fp.SetPath(pcbnew.KIID_PATH(c["path"]))
        fp.SetFPID(pcbnew.LIB_ID(lib, name))
        board.Add(fp)
        fps[c["ref"]] = fp
    for name, nodes in nets.items():
        for ref, pin in nodes:
            for p in fps[ref].Pads():
                if p.GetNumber() == pin:
                    p.SetNet(netinfo[name])

    # ---- outline
    def edge(xa, ya, xb, yb):
        s = pcbnew.PCB_SHAPE(board)
        s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(pt(xa, ya)); s.SetEnd(pt(xb, yb))
        s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(MM(0.1))
        board.Add(s)
    edge(X0, Y0, X1, Y0); edge(X1, Y0, X1, Y1); edge(X1, Y1, X0, Y1); edge(X0, Y1, X0, Y0)

    # ---- placement
    P = Placer(board)
    F = fps
    # Fixed: connectors on the edges
    P.set(F["J1"], 168.0, Y1 - 5.3, 180)                     # DIN, bottom right, a1 at right
    for i, ref in enumerate(["J5", "J6", "J7"]):              # BNCs, left edge
        P.set(F[ref], X0 + 14.5, 31.0 + 18.0 * i, 90)
    P.set(F["J4"], X0 + 10.6, 100.0, 180)                     # monitor header, pins to the left
    # Big ICs
    P.center(F["U2"], 155.0, 52.0, 180)                       # CPLD A
    P.center(F["U3"], 111.0, 52.0, 180)                       # RAM
    P.center(F["U4"], 70.0, 82.0, 180)                        # CPLD B
    P.center(F["U13"], 103.0, 26.0, 270)                      # DC-DC: outputs (left) on the analog side
    # Bus logic strip above the DIN
    P.center(F["U1"], 156.0, 82.0, 90)
    P.center(F["SW1"], 156.0, 96.5, 90)
    P.center(F["RN1"], 128.0, 96.5, 0)
    P.center(F["JP1"], 128.0, 82.0, 90)
    P.center(F["X1"], 104.0, 84.0, 0)
    P.center(F["J2"], 160.0, 25.5, 90)                        # JTAG along the top edge
    # Analog: op-amps, DACs, trimmers along the top edge
    P.center(F["U7"], 46.0, 42.0, 0)
    P.center(F["U8"], 62.0, 42.0, 0)
    P.center(F["U9"], 78.0, 42.0, 0)
    P.center(F["U12"], 62.0, 53.5, 0)
    P.center(F["U5"], 44.0, 64.0, 90)
    P.center(F["U6"], 44.0, 79.0, 90)
    for i, ref in enumerate(["RV1", "RV2", "RV3", "RV4", "RV5"]):
        P.center(F[ref], 42.0 + 11.0 * i, 24.0, 0)

    # Decoupling under the sockets (bottom side, inside the pin ring)
    import pinmap, ram_pinout
    def under(ic, caps, vcc_pins):
        fp = F[ic]
        c = fp.GetBoundingBox(False, False).Centre()
        cx, cy = c.x / 1e6, c.y / 1e6
        for cref, pin in zip(caps, vcc_pins):
            pad = [p for p in fp.Pads() if p.GetNumber() == str(pin)][0]
            px, py = pad.GetPosition().x / 1e6, pad.GetPosition().y / 1e6
            dx, dy = cx - px, cy - py
            d = math.hypot(dx, dy)
            hx, hy = px + dx / d * 5.0, py + dy / d * 5.0
            rot = 0 if abs(dx) > abs(dy) else 90
            P.auto(F[cref], hx, hy, [(cx - 13, cy - 13, cx + 13, cy + 13)], side="B", rots=(rot, 90 - rot))
    under("U2", ["C1", "C2", "C3", "C4", "C5", "C6", "C7", "C8"], pinmap.VCCINT + pinmap.VCCIO)
    under("U4", ["C15", "C16", "C17", "C18", "C19", "C20", "C21", "C22"], pinmap.VCCINT + pinmap.VCCIO)
    under("U3", ["C11", "C12", "C13"], ram_pinout.POWER["VCC"])

    # Everything else: nearest free spot to the pads it connects to, in its region
    fixed = set(r for r in F if F[r].GetPosition() != pt(0, 0))
    analog_refs = {"U5", "U6", "U7", "U8", "U9", "U10", "U11", "U12", "J4", "J5", "J6", "J7",
                   "JP2", "JP3", "RV1", "RV2", "RV3", "RV4", "RV5"}
    analog_refs |= {"R%d" % i for i in list(range(10, 17)) + list(range(20, 27)) + list(range(50, 60))}
    analog_refs |= {"C%d" % i for i in list(range(30, 35)) + list(range(40, 45)) + list(range(50, 57))}
    analog_refs |= {"C61", "C62", "C63", "C64", "FB2", "FB3"}
    pad_xy = {}
    def neighbours(ref):
        pts = []
        for p in F[ref].Pads():
            n = p.GetNetname()
            if n in ("GND", "GNDA", "+5V", "+15V", "-15V") or n.startswith("unconnected"):
                continue
            for name, nodes in [(n, nets.get(n, []))]:
                for (r2, pin2) in nodes:
                    if r2 != ref and r2 in placed:
                        for q in F[r2].Pads():
                            if q.GetNumber() == pin2:
                                pts.append((q.GetPosition().x / 1e6, q.GetPosition().y / 1e6))
        return pts
    placed = set(fixed)
    P.center(F["R70"], 42.2, 72.5, 180)                       # GND/GNDA tie, across the split
    placed.add("R70")
    hints = {"C34": (46.0, 58.75), "C44": (46.0, 85.0), "C52": (48.5, 108.0), "C10": (90.0, 104.0), "C14": (111.0, 72.0), "C9": (156.0, 72.0),
             "FB1": (118.0, 24.0), "C60": (118.0, 29.0), "R1": (104.0, 76.0), "C23": (96.0, 84.0),
             "R2": (149.0, 23.5), "R3": (149.0, 27.0), "R4": (144.0, 25.5)}
    order = sorted((r for r in F if r not in placed),
                   key=lambda r: (0 if r.startswith(("U", "J")) else 1, r))
    pending = list(order)
    for _ in range(4):
        rest = []
        for ref in pending:
            nb = neighbours(ref)
            if ref in hints:
                hx, hy = hints[ref]
            elif nb:
                hx = sum(p[0] for p in nb) / len(nb); hy = sum(p[1] for p in nb) / len(nb)
            else:
                rest.append(ref); continue
            region = ANALOG if ref in analog_refs else DIGITAL
            if ref == "R70":
                region = [(X0, Y0, X1, Y1)]
            P.auto(F[ref], hx, hy, region)
            placed.add(ref)
        pending = rest
        if not pending:
            break
    for ref in pending:                         # parts with no placed neighbours yet
        P.auto(F[ref], 60.0, 60.0, ANALOG if ref in analog_refs else DIGITAL)

    # ---- plane fan-out: a short stub and a via for every SMD pad on a plane net
    fanout(board, netinfo)

    # ---- planes: In1 split GND (digital) / GNDA (analog); In2 solid +5V
    def zone(layer, netname, poly, prio=0):
        z = pcbnew.ZONE(board)
        z.SetLayer(layer)
        z.SetNetCode(netinfo[netname].GetNetCode())
        o = z.Outline(); o.NewOutline()
        for (x, y) in poly:
            o.Append(MM(x), MM(y))
        z.SetMinThickness(MM(0.25))
        z.SetLocalClearance(MM(0.3))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
        z.SetAssignedPriority(prio) if hasattr(z, "SetAssignedPriority") else z.SetPriority(prio)
        board.Add(z)
        return z
    e = 0.5
    zone(pcbnew.In1_Cu, "GNDA", GNDA_POLY, prio=1)
    zone(pcbnew.In1_Cu, "GND", [(X0 + e, Y0 + e), (X1 - e, Y0 + e), (X1 - e, Y1 - e), (X0 + e, Y1 - e)], prio=0)
    zone(pcbnew.In2_Cu, "+5V", [(X0 + e, Y0 + e), (X1 - e, Y0 + e), (X1 - e, Y1 - e), (X0 + e, Y1 - e)])
    pcbnew.SaveBoard(outpath, board)
    # KiCad 7 keeps net-class assignments as patterns in the project file
    import json, os
    pro = os.path.splitext(outpath)[0] + ".kicad_pro"
    pj = json.load(open(pro))
    pj["net_settings"]["netclass_patterns"] = [
        {"netclass": cls, "pattern": name} for name, cls in sorted(CLASS_OF.items())]
    json.dump(pj, open(pro, "w"), indent=2)
    return board


def fill_zones(path):
    """Zone filling only works on a board loaded with its project."""
    b = pcbnew.LoadBoard(path)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    pcbnew.SaveBoard(path, b)
    return b


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
    fill_zones(sys.argv[2])
    print("board written", sys.argv[2])
