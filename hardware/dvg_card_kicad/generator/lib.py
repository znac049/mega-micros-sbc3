"""Symbol extraction from KiCad libraries (with 'extends' flattening) and
generation of custom symbols."""
import copy
from sexp import parse, find, find_all, Sym

LIBDIR = "/usr/share/kicad/symbols"
_cache = {}


def _load_lib(lib):
    if lib not in _cache:
        tree = parse(open("%s/%s.kicad_sym" % (LIBDIR, lib)).read())[0]
        _cache[lib] = {s[1]: s for s in find_all(tree, "symbol")}
    return _cache[lib]


def _rename_units(sym, old, new):
    for e in sym:
        if isinstance(e, list) and e and e[0] == "symbol":
            if e[1].startswith(old + "_"):
                e[1] = new + e[1][len(old):]


def library_symbol(lib, name):
    """Return a flattened symbol tree named 'lib:name'."""
    syms = _load_lib(lib)
    s = copy.deepcopy(syms[name])
    ext = find(s, "extends")
    if ext:
        parent = copy.deepcopy(syms[ext[1]])
        props = find_all(s, "property")
        body = [e for e in parent if not (isinstance(e, list) and e and e[0] == "property")]
        out = body[:2] + props + body[2:]
        _rename_units(out, ext[1], name)
        s = out
    s[1] = "%s:%s" % (lib, name)
    return s


def pins_of(sym):
    """List of dicts: unit, number, name, x, y, angle, type, hidden."""
    res = []
    for sub in find_all(sym, "symbol"):
        nm = sub[1]
        unit = int(nm.split("_")[-2])
        for p in find_all(sub, "pin"):
            at = find(p, "at")
            name = find(p, "name")[1]
            number = find(p, "number")[1]
            hidden = any(isinstance(e, Sym) and e == "hide" for e in p)
            res.append(dict(unit=unit, number=number, name=name, x=float(at[1]),
                            y=float(at[2]), angle=int(float(at[3])), type=str(p[1]),
                            hidden=hidden))
    return res


def unit_count(sym):
    units = {int(sub[1].split("_")[-2]) for sub in find_all(sym, "symbol")}
    return max(units) if units else 1


# ---------------------------------------------------------------------------
# Custom symbols
# ---------------------------------------------------------------------------
def _font():
    return [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]]]


def _prop(key, val, x, y, hide=False, justify=None):
    eff = _font()
    if justify:
        eff.append([Sym("justify"), Sym(justify)])
    if hide:
        eff.append(Sym("hide"))
    return [Sym("property"), key, val, [Sym("at"), x, y, 0], eff]


def make_symbol(name, ref, value, units, footprint="", datasheet="", description="",
                power_pins_unit=None, tb_pitch=2.54):
    """units: list of dicts {width, left:[(name,num,type)|None], right:[...],
    top:[...], bottom:[...]} ; None = gap.  Pin pitch 2.54 mm, length 2.54."""
    P, L = 2.54, 2.54
    top_name = "DVG:" + name
    sym = [Sym("symbol"), top_name,
           [Sym("pin_names"), [Sym("offset"), 0.762]],
           [Sym("in_bom"), Sym("yes")], [Sym("on_board"), Sym("yes")]]
    u0 = units[0]
    h0 = max(len(u0.get("left", [])), len(u0.get("right", []))) * P + P
    sym.append(_prop("Reference", ref, 0, h0 / 2 + 2.54))
    sym.append(_prop("Value", value, 0, -h0 / 2 - 2.54))
    sym.append(_prop("Footprint", footprint, 0, 0, hide=True))
    sym.append(_prop("Datasheet", datasheet, 0, 0, hide=True))
    sym.append(_prop("ki_description", description, 0, 0, hide=True))
    for ui, u in enumerate(units, start=1):
        left, right = u.get("left", []), u.get("right", [])
        top, bottom = u.get("top", []), u.get("bottom", [])
        rows = max(len(left), len(right), 1)
        cols = max(len(top), len(bottom), 0)
        w = u.get("width", max(cols * tb_pitch + 2 * P, 15.24))
        w = round(w / (2 * P)) * 2 * P
        h = rows * P + P
        h = round(h / (2 * P)) * 2 * P
        y0 = (rows - 1) * P / 2
        y0 = round(y0 / 1.27) * 1.27
        g = [Sym("symbol"), "%s_%d_1" % (name, ui),
             [Sym("rectangle"), [Sym("start"), -w / 2, h / 2], [Sym("end"), w / 2, -h / 2],
              [Sym("stroke"), [Sym("width"), 0.254], [Sym("type"), Sym("default")]],
              [Sym("fill"), [Sym("type"), Sym("background")]]]]

        def pin(t, x, y, ang, nm, num):
            return [Sym("pin"), Sym(t), Sym("line"), [Sym("at"), x, y, ang],
                    [Sym("length"), L],
                    [Sym("name"), nm, _font()], [Sym("number"), num, _font()]]
        for i, p in enumerate(left):
            if p:
                g.append(pin(p[2], -w / 2 - L, y0 - i * P, 0, p[0], p[1]))
        for i, p in enumerate(right):
            if p:
                g.append(pin(p[2], w / 2 + L, y0 - i * P, 180, p[0], p[1]))
        TP = tb_pitch
        x0 = -(len(top) - 1) * TP / 2
        x0 = round(x0 / 1.27) * 1.27
        for i, p in enumerate(top):
            if p:
                g.append(pin(p[2], x0 + i * TP, h / 2 + L, 270, p[0], p[1]))
        x0 = -(len(bottom) - 1) * TP / 2
        x0 = round(x0 / 1.27) * 1.27
        for i, p in enumerate(bottom):
            if p:
                g.append(pin(p[2], x0 + i * TP, -h / 2 - L, 90, p[0], p[1]))
        sym.append(g)
    return sym
