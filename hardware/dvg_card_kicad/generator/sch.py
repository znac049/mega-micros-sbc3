"""KiCad 7 (20230121) schematic writer.  Parts are connected by a short wire
stub from each pin to a net label (local or global) or a power symbol."""
import uuid
import lib
from sexp import Sym, dump

NS = uuid.UUID("6b1c3a52-0f3c-4f7e-9a1c-2d5e8c7b9a10")
PROJECT = "dvg_card"
STUB = 2.54
_PWR = 0

POWER_NETS = {"+5V": ("power", "+5V"), "GND": ("power", "GND"),
              "+15V": ("power", "+15V"), "-15V": ("power", "-15V"),
              "GNDA": ("power", "GNDA")}


def uid(*parts):
    return str(uuid.uuid5(NS, "/".join(str(p) for p in parts)))


def S(x):
    return Sym(x)


def _eff(justify=None, hide=False, size=1.27):
    e = [S("effects"), [S("font"), [S("size"), size, size]]]
    if justify:
        e.append([S("justify")] + [S(j) for j in justify.split()])
    if hide:
        e.append(S("hide"))
    return e


def snap(v, g=1.27):
    return round(round(v / g) * g, 4)


class Part:
    def __init__(self, sheet, sym, lib_id, ref, value, x, y, unit, footprint, fields):
        self.sheet, self.sym, self.lib_id = sheet, sym, lib_id
        self.ref, self.value, self.x, self.y, self.unit = ref, value, x, y, unit
        self.footprint, self.fields = footprint, fields
        self.pins = [p for p in lib.pins_of(sym) if p["unit"] in (0, unit)]

    def pin(self, key):
        """Find pin by number (preferred) or name."""
        for p in self.pins:
            if p["number"] == str(key):
                return p
        cands = [p for p in self.pins if p["name"] == str(key)]
        if len(cands) == 1:
            return cands[0]
        raise KeyError("%s: no unique pin %r" % (self.ref, key))

    def pin_xy(self, p):
        import math
        r = math.radians(getattr(self, "rot", 0))
        qy = -p["y"] if getattr(self, "mirror", False) else p["y"]
        px = p["x"] * math.cos(r) - qy * math.sin(r)
        py = p["x"] * math.sin(r) + qy * math.cos(r)
        return snap(self.x + px), snap(self.y - py)

    def pin_angle(self, p):
        a = p["angle"]
        if getattr(self, "mirror", False):
            a = {0: 0, 180: 180, 90: 270, 270: 90}[a]
        return int(a + getattr(self, "rot", 0)) % 360

    def body_box(self):
        """Body bounding box in schematic coords (from the unit's rectangle or
        polylines; falls back to the pins)."""
        import math
        from sexp import find, find_all
        pts = []
        name = self.lib_id.split(":", 1)[1]
        for sub in find_all(self.sym, "symbol"):
            u = int(sub[1].split("_")[-2])
            if u not in (0, self.unit):
                continue
            for r in find_all(sub, "rectangle"):
                pts += [(float(find(r, "start")[1]), float(find(r, "start")[2])),
                        (float(find(r, "end")[1]), float(find(r, "end")[2]))]
            for pl in find_all(sub, "polyline"):
                for xy in find_all(find(pl, "pts"), "xy"):
                    pts.append((float(xy[1]), float(xy[2])))
        if not pts:
            pts = [(q["x"], q["y"]) for q in self.pins] or [(0, 0)]
        r = math.radians(getattr(self, "rot", 0))
        if getattr(self, "mirror", False):
            pts = [(a, -b) for a, b in pts]
        xs, ys = [], []
        for (px, py) in pts:
            rx = px * math.cos(r) - py * math.sin(r)
            ry = px * math.sin(r) + py * math.cos(r)
            xs.append(self.x + rx); ys.append(self.y - ry)
        return min(xs), min(ys), max(xs), max(ys)

    def xy(self, key):
        return self.pin_xy(self.pin(key))


class Sheet:
    def __init__(self, name, filename, title, page, paper="A3"):
        self.name, self.filename, self.title, self.page = name, filename, title, page
        self.paper = paper
        self.parts, self.items, self.libsyms = [], [], {}
        self.conns = []          # (ref, pin_number, net)
        self.labels = []         # (net, x, y, angle) resolved later to local/global
        self.n = 0
        self.texts = []

    def _id(self, *p):
        self.n += 1
        return uid(self.filename, self.n, *p)

    def add(self, lib_name, ref, value, x, y, unit=1, footprint="", fields=None,
            sym=None, rot=0, mirror=False):
        if sym is None:
            l, n = lib_name.split(":")
            sym = lib.library_symbol(l, n)
        lib_id = sym[1]
        self.libsyms[lib_id] = sym
        if not footprint:          # fall back to the symbol's own footprint field
            from sexp import find_all
            for pr in find_all(sym, "property"):
                if pr[1] == "Footprint" and pr[2]:
                    footprint = pr[2]
        p = Part(self, sym, lib_id, ref, value, snap(x, 1.27), snap(y, 1.27), unit,
                 footprint, fields or {})
        p.rot = rot
        p.mirror = mirror
        self.parts.append(p)
        return p

    # ---- connections ----------------------------------------------------
    def _stub(self, part, p, length=STUB):
        x, y = part.pin_xy(p)
        a = part.pin_angle(p)
        dx, dy, la = {0: (-1, 0, 180), 180: (1, 0, 0), 90: (0, 1, 270), 270: (0, -1, 90)}[a]
        x2, y2 = snap(x + dx * length), snap(y + dy * length)
        self.items.append([S("wire"), [S("pts"), [S("xy"), x, y], [S("xy"), x2, y2]],
                           [S("stroke"), [S("width"), 0], [S("type"), S("default")]],
                           [S("uuid"), self._id("w")]])
        return x2, y2, la

    def conn(self, part, key, net):
        p = part.pin(key)
        self.conns.append((part.ref, p["number"], net))
        if net is None:            # no connect
            x, y = part.pin_xy(p)
            self.items.append([S("no_connect"), [S("at"), x, y], [S("uuid"), self._id("nc")]])
            return
        x2, y2, la = self._stub(part, p)
        if net in POWER_NETS:
            self.power(net, x2, y2, la)
        else:
            self.labels.append((net, x2, y2, la))

    def power(self, net, x, y, la):
        l, n = POWER_NETS[net]
        sym = lib.library_symbol(l, n)
        self.libsyms[sym[1]] = sym
        global _PWR
        _PWR += 1
        ref = "#PWR%03d" % _PWR
        # ground-type symbols drawn downwards, supplies upwards
        rot = 0
        if net in ("GND", "GNDA", "-15V"):
            rot = {270: 0, 90: 180, 0: 90, 180: 270}[la]
        else:
            rot = {90: 0, 270: 180, 0: 270, 180: 90}[la]
        p = Part(self, sym, sym[1], ref, net, x, y, 1, "", {})
        p.rot = rot
        p.is_power = True
        self.parts.append(p)

    # ---- explicit wiring ------------------------------------------------
    def wire(self, *pts):
        pts = [(snap(x), snap(y)) for x, y in pts]
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            if (x1, y1) == (x2, y2):
                continue
            assert x1 == x2 or y1 == y2, "non-orthogonal wire"
            self.items.append([S("wire"), [S("pts"), [S("xy"), x1, y1], [S("xy"), x2, y2]],
                               [S("stroke"), [S("width"), 0], [S("type"), S("default")]],
                               [S("uuid"), self._id("w")]])

    def junction(self, x, y):
        self.items.append([S("junction"), [S("at"), snap(x), snap(y)], [S("diameter"), 0],
                           [S("color"), 0, 0, 0, 0], [S("uuid"), self._id("j")]])

    def wired(self, part, key, net):
        """Record a pin whose wiring is drawn explicitly."""
        p = part.pin(key)
        self.conns.append((part.ref, p["number"], net))
        return part.pin_xy(p)

    def label(self, net, x, y, angle=0):
        """Net label placed on a wire end/point."""
        if net in POWER_NETS:
            self.power(net, snap(x), snap(y), angle)
        else:
            self.labels.append((net, snap(x), snap(y), angle))

    def tie(self, part, keys, net):
        """Tie several pins on one side of a part with a bus wire across their
        stub ends and a single power symbol / label."""
        ends = []
        for k in keys:
            p = part.pin(k)
            self.conns.append((part.ref, p["number"], net))
            ends.append(self._stub(part, p))
        ends.sort(key=lambda e: (e[0], e[1]))
        for a, b in zip(ends, ends[1:]):
            self.wire((a[0], a[1]), (b[0], b[1]))
        x, y, la = ends[-1] if ends[0][2] in (90, 270) else ends[-1]
        # symbol beyond the last stub end, along the bus
        if ends[0][2] in (90, 270):        # pins on top/bottom: horizontal bus
            ex, ey = ends[-1][0] + 2.54, ends[-1][1]
        else:                              # pins on a side: vertical bus
            ex, ey = ends[-1][0], ends[-1][1] + 2.54
        self.wire((ends[-1][0], ends[-1][1]), (ex, ey))
        for e in ends[1:-1]:
            self.junction(e[0], e[1])
        if len(ends) > 1:
            self.junction(ends[-1][0], ends[-1][1])
        ang = 270 if net in ("GND", "GNDA", "-15V") else 90
        if ends[0][2] in (0, 180) and net not in ("GND", "GNDA", "-15V"):
            ang = 270
        self.label(net, ex, ey, ang)

    def connect(self, part, mapping):
        for k, net in mapping.items():
            self.conn(part, k, net)

    def text(self, s, x, y, size=1.8):
        self.texts.append((s, x, y, size))

    def _split_wires(self):
        """Split wire segments wherever another wire end, a junction or a pin
        connection point lies strictly inside them (KiCad only connects at
        segment ends)."""
        wires = [it for it in self.items if it[0] == "wire"]
        others = [it for it in self.items if it[0] != "wire"]
        pts = set()
        for w in wires:
            a, b = w[1][1], w[1][2]
            pts.add((a[1], a[2])); pts.add((b[1], b[2]))
        for it in others:
            if it[0] == "junction":
                pts.add((it[1][1], it[1][2]))
        for p in self.parts:
            for q in p.pins:
                pts.add(p.pin_xy(q))
        out = []
        for w in wires:
            (x1, y1), (x2, y2) = (w[1][1][1], w[1][1][2]), (w[1][2][1], w[1][2][2])
            inner = []
            for (px, py) in pts:
                if x1 == x2 == px and min(y1, y2) < py < max(y1, y2):
                    inner.append((px, py))
                elif y1 == y2 == py and min(x1, x2) < px < max(x1, x2):
                    inner.append((px, py))
            inner.sort(key=lambda p: abs(p[0] - x1) + abs(p[1] - y1))
            chain = [(x1, y1)] + inner + [(x2, y2)]
            for (a, b) in zip(chain, chain[1:]):
                out.append([S("wire"), [S("pts"), [S("xy"), a[0], a[1]], [S("xy"), b[0], b[1]]],
                            [S("stroke"), [S("width"), 0], [S("type"), S("default")]],
                            [S("uuid"), self._id("ws")]])
        return out + others

    # ---- output -------------------------------------------------------------
    def to_sexp(self, root_uuid, sheet_uuid, global_nets, title_block):
        out = [S("kicad_sch"), [S("version"), 20230121], [S("generator"), S("eeschema")],
               [S("uuid"), uid(self.filename, "sheet")], [S("paper"), self.paper]]
        tb = [S("title_block"), [S("title"), title_block["title"]],
              [S("date"), title_block["date"]], [S("rev"), title_block["rev"]],
              [S("company"), title_block["company"]]]
        for i, c in enumerate(title_block.get("comments", []), start=1):
            tb.append([S("comment"), i, c])
        out.append(tb)
        out.append([S("lib_symbols")] + list(self.libsyms.values()))
        out += self._split_wires()
        for (net, x, y, la) in self.labels:
            just = {0: "left", 180: "right", 90: "left", 270: "right"}[la]
            if net in global_nets:
                out.append([S("global_label"), net, [S("shape"), S("passive")],
                            [S("at"), x, y, la], [S("fields_autoplaced")],
                            _eff(just), [S("uuid"), self._id("gl", net)],
                            [S("property"), "Intersheetrefs", "${INTERSHEET_REFS}",
                             [S("at"), x, y, 0], _eff(just, hide=True)]])
            else:
                out.append([S("label"), net, [S("at"), x, y, la], [S("fields_autoplaced")],
                            _eff(just + " bottom"), [S("uuid"), self._id("l", net)]])
        for (s, x, y, size) in self.texts:
            out.append([S("text"), s, [S("at"), x, y, 0], _eff("left top", size=size),
                        [S("uuid"), self._id("t")]])
        path = "/%s" % root_uuid + ("/%s" % sheet_uuid if sheet_uuid else "")
        for p in self.parts:
            rot = getattr(p, "rot", 0)
            is_power = getattr(p, "is_power", False)
            sy = [S("symbol"), [S("lib_id"), p.lib_id], [S("at"), p.x, p.y, rot]]
            if getattr(p, "mirror", False):
                sy.append([S("mirror"), S("x")])
            sy += [[S("unit"), p.unit], [S("in_bom"), S("no" if is_power else "yes")],
                  [S("on_board"), S("no" if is_power else "yes")], [S("dnp"), S("no")],
                  [S("uuid"), uid(self.filename, "sym", p.ref, p.unit)]]
            if is_power:
                sy.append([S("property"), "Reference", p.ref, [S("at"), p.x, p.y, 0], _eff(hide=True)])
                import math
                g = p.value in ("GND", "GNDA", "-15V")
                vx, vy = 0.0, (-1.0 if g else 1.0)
                r = math.radians(rot)
                dx = vx * math.cos(r) - vy * math.sin(r)
                dy = vx * math.sin(r) + vy * math.cos(r)
                tx, ty = snap(p.x + 4.445 * dx), snap(p.y - 4.445 * dy)
                just = "left" if dx > 0.5 else ("right" if dx < -0.5 else None)
                sy.append([S("property"), "Value", p.value, [S("at"), tx, ty, 0], _eff(just)])
            else:
                bx0, by0, bx1, by1 = p.body_box()
                big = len(p.pins) > 4 or getattr(p, "label_above", False)
                bottom_pins = any(p.pin_angle(q) == 90 for q in p.pins)
                if big and not getattr(p, "fields_below", False) and bottom_pins:
                    sy.append([S("property"), "Reference", p.ref,
                               [S("at"), snap(bx0), snap(by0 - 3.81), 0], _eff("left bottom")])
                    sy.append([S("property"), "Value", p.value,
                               [S("at"), snap(bx0), snap(by0 - 1.27), 0], _eff("left bottom")])
                elif big and not getattr(p, "fields_below", False):
                    sy.append([S("property"), "Reference", p.ref,
                               [S("at"), snap(bx0), snap(by0 - 1.27), 0], _eff("left bottom")])
                    sy.append([S("property"), "Value", p.value,
                               [S("at"), snap(bx0), snap(by1 + 1.27), 0], _eff("left top")])
                elif getattr(p, "fields_below", False):
                    sy.append([S("property"), "Reference", p.ref,
                               [S("at"), p.x, snap(by1 + 2.54), 0], _eff()])
                    sy.append([S("property"), "Value", p.value,
                               [S("at"), p.x, snap(by1 + 5.08), 0], _eff()])
                elif getattr(p, "fields_left", False):
                    sy.append([S("property"), "Reference", p.ref,
                               [S("at"), snap(bx0 - 1.27), snap(p.y - 1.27), 0], _eff("right")])
                    sy.append([S("property"), "Value", p.value,
                               [S("at"), snap(bx0 - 1.27), snap(p.y + 1.27), 0], _eff("right")])
                elif getattr(p, "rot", 0) in (90, 270):
                    a = getattr(p, "rot", 0)
                    sy.append([S("property"), "Reference", p.ref,
                               [S("at"), p.x, snap(by0 - 2.54), a], _eff()])
                    sy.append([S("property"), "Value", p.value,
                               [S("at"), p.x, snap(by1 + 2.54), a], _eff()])
                elif getattr(p, "fields_left", False):
                    sy.append([S("property"), "Reference", p.ref,
                               [S("at"), snap(bx0 - 1.27), snap(p.y - 1.27), 0], _eff("right")])
                    sy.append([S("property"), "Value", p.value,
                               [S("at"), snap(bx0 - 1.27), snap(p.y + 1.27), 0], _eff("right")])
                else:
                    sy.append([S("property"), "Reference", p.ref,
                               [S("at"), snap(bx1 + 1.27), snap(p.y - 1.27), 0], _eff("left")])
                    sy.append([S("property"), "Value", p.value,
                               [S("at"), snap(bx1 + 1.27), snap(p.y + 1.27), 0], _eff("left")])
            sy.append([S("property"), "Footprint", p.footprint, [S("at"), p.x, p.y, 0], _eff(hide=True)])
            sy.append([S("property"), "Datasheet", "", [S("at"), p.x, p.y, 0], _eff(hide=True)])
            for k, v in p.fields.items():
                sy.append([S("property"), k, v, [S("at"), p.x, p.y, 0], _eff(hide=True)])
            for q in p.pins:
                sy.append([S("pin"), q["number"], [S("uuid"), uid(self.filename, "pin", p.ref, p.unit, q["number"])]])
            sy.append([S("instances"), [S("project"), PROJECT,
                                        [S("path"), path, [S("reference"), p.ref], [S("unit"), p.unit]]]])
            out.append(sy)
        return out
