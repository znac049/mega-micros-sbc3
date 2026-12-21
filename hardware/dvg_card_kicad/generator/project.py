"""Writes a hierarchical KiCad 7 project from Sheet objects."""
import copy
import json
import os
from sexp import Sym, dump
import sch
from sch import S, uid, _eff


def write_project(outdir, name, sheets, title_block, root_notes=(), custom_syms=()):
    os.makedirs(outdir, exist_ok=True)
    root_uuid = uid(name, "root")
    where = {}
    for sh in sheets:
        for (net, *_r) in sh.labels:
            where.setdefault(net, set()).add(sh.filename)
    global_nets = set(where)          # all labels drawn as global labels (consistent look)
    root = [S("kicad_sch"), [S("version"), 20230121], [S("generator"), S("eeschema")],
            [S("uuid"), root_uuid], [S("paper"), "A4"],
            [S("title_block"), [S("title"), title_block["title"]], [S("date"), title_block["date"]],
             [S("rev"), title_block["rev"]], [S("company"), title_block["company"]]],
            [S("lib_symbols")]]
    x, y = 25.4, 40.64
    for i, sh in enumerate(sheets):
        su = uid(name, "sheetsym", sh.filename)
        sh.sheet_uuid = su
        root.append([S("sheet"), [S("at"), x, y], [S("size"), 50.8, 15.24], [S("fields_autoplaced")],
                     [S("stroke"), [S("width"), 0.1524], [S("type"), S("solid")]],
                     [S("fill"), [S("color"), 0, 0, 0, 0.0]],
                     [S("uuid"), su],
                     [S("property"), "Sheetname", sh.name, [S("at"), x, y - 0.7, 0], _eff("left bottom")],
                     [S("property"), "Sheetfile", sh.filename, [S("at"), x, y + 15.84, 0], _eff("left top")],
                     [S("instances"), [S("project"), sch.PROJECT,
                                       [S("path"), "/" + root_uuid, [S("page"), str(sh.page)]]]]])
        x += 63.5
        if x > 220:
            x = 25.4
            y += 30.48
    ty = y + 35
    for t in root_notes:
        root.append([S("text"), t, [S("at"), 25.4, ty, 0], _eff("left top"), [S("uuid"), uid(name, "note", ty)]])
        ty += 6 + 3.2 * t.count("\n")
    root.append([S("sheet_instances"), [S("path"), "/", [S("page"), "1"]]])
    open(os.path.join(outdir, name + ".kicad_sch"), "w").write(dump(root) + "\n")
    for sh in sheets:
        tb = dict(title_block)
        tb["title"] = title_block["title"] + " - " + sh.title
        open(os.path.join(outdir, sh.filename), "w").write(
            dump(sh.to_sexp(root_uuid, sh.sheet_uuid, global_nets, tb)) + "\n")
    pro = {"meta": {"filename": name + ".kicad_pro", "version": 1},
           "sheets": [[root_uuid, "Root"]] + [[sh.sheet_uuid, sh.name] for sh in sheets],
           "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []},
           "boards": [], "libraries": {"pinned_footprint_libs": [], "pinned_symbol_libs": []}}
    json.dump(pro, open(os.path.join(outdir, name + ".kicad_pro"), "w"), indent=2)
    if custom_syms:
        libtree = [S("kicad_symbol_lib"), [S("version"), 20220914], [S("generator"), S("kicad_symbol_editor")]]
        for sym in custom_syms:
            c = copy.deepcopy(sym)
            c[1] = c[1].split(":", 1)[1]
            libtree.append(c)
        open(os.path.join(outdir, "dvg.kicad_sym"), "w").write(dump(libtree) + "\n")
        open(os.path.join(outdir, "sym-lib-table"), "w").write(
            '(sym_lib_table\n  (lib (name "DVG")(type "KiCad")(uri "${KIPRJMOD}/dvg.kicad_sym")(options "")(descr "DVG card custom symbols"))\n)\n')
    return global_nets
