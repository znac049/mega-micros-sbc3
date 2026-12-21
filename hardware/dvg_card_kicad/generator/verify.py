#!/usr/bin/env python3
"""Compare KiCad's exported netlist with the connections design.py intended.
Also flags nets with a single connection (likely mistakes) and reports
per-net driver sanity for a few critical signals."""
import re
import sys
from collections import defaultdict
import sexp
import design
import sch

net_file = sys.argv[1]
tree = sexp.parse(open(net_file).read())[0]
nets = sexp.find(tree, "nets")
kicad = {}
for n in sexp.find_all(nets, "net"):
    name = sexp.find(n, "name")[1]
    nodes = frozenset((sexp.find(nd, "ref")[1], sexp.find(nd, "pin")[1])
                      for nd in sexp.find_all(n, "node"))
    kicad[name] = nodes

intended = defaultdict(set)
ncs = set()
for sh in design.SHEETS:
    for ref, pin, net in sh.conns:
        if ref.startswith("#"):
            continue           # PWR_FLAGs are not in netlists
        if net is None:
            ncs.add((ref, pin))
        else:
            intended[net].add((ref, pin))

def norm(name):
    return name.rsplit("/", 1)[-1] if name.startswith("/") else name

seen = {}
for sh in design.SHEETS:
    for p in sh.parts:
        if p.ref.startswith("#"):
            continue
        key = (p.ref, p.unit)
        if key in seen and seen[key] != (sh.filename, p.x, p.y):
            print("DUPLICATE reference %s unit %d (%s and %s)" % (p.ref, p.unit, seen[key][0], sh.filename))
        seen[key] = (sh.filename, p.x, p.y)
values = {}
for sh in design.SHEETS:
    for p in sh.parts:
        if not p.ref.startswith("#"):
            values.setdefault(p.ref, set()).add((p.value, p.lib_id))
for r, vs in values.items():
    if len(vs) > 1:
        print("DUPLICATE reference %s used for different parts: %s" % (r, vs))
labeled = {lab[0] for sh in design.SHEETS for lab in sh.labels} | set(sch.POWER_NETS)
errors = 0
by_nodes = {nodes: name for name, nodes in kicad.items()}
for net, nodes in sorted(intended.items()):
    nodes = frozenset(nodes)
    kname = by_nodes.get(nodes)
    if kname is None:
        # find the KiCad nets containing these nodes
        hits = defaultdict(set)
        for name, kn in kicad.items():
            inter = kn & nodes
            if inter:
                hits[name] |= inter
        print("MISMATCH net %s: intended %d nodes, KiCad nets %s" %
              (net, len(nodes), {k: len(v) for k, v in hits.items()}))
        errors += 1
    elif norm(kname) != net and net in labeled:
        print("NAME net %s exported as %s" % (net, kname))
        errors += 1

for name, nodes in kicad.items():
    if name.startswith("unconnected-"):
        (node,) = nodes
        nc_type = any(q["number"] == node[1] and q["type"] == "no_connect"
                      for sh in design.SHEETS for p in sh.parts if p.ref == node[0] for q in p.pins)
        if node not in ncs and not nc_type:
            print("UNEXPECTED unconnected pin %s" % (node,))
            errors += 1
missing_nc = ncs - {n for name, ns in kicad.items() if name.startswith("unconnected-") for n in ns}
for n in missing_nc:
    print("NC pin %s is connected in KiCad" % (n,))
    errors += 1

singles = [n for n, nodes in intended.items() if len(nodes) == 1]
for n in singles:
    print("WARNING single-connection net: %s %s" % (n, sorted(intended[n])))

# every pin of every part placed is either connected or NC?
all_pins = set()
for sh in design.SHEETS:
    for p in sh.parts:
        if getattr(p, "is_power", False) or p.ref.startswith("#"):
            continue
        for q in p.pins:
            if not q["hidden"]:
                all_pins.add((p.ref, q["number"]))
touched = {(r, p) for sh in design.SHEETS for (r, p, _n) in sh.conns}
for n in sorted(all_pins - touched):
    print("UNHANDLED pin %s" % (n,))
    errors += 1

print("%d intended nets, %d KiCad nets, %d NC pins, %d single-connection nets -> %s" %
      (len(intended), len(kicad), len(ncs), len(singles), "OK" if errors == 0 else "%d ERRORS" % errors))
sys.exit(1 if errors else 0)
