#!/usr/bin/python3
"""Import a Freerouting session, refill zones, run DRC and print a summary.

usage: /usr/bin/python3 pcb_finish.py board.kicad_pcb session.ses report.txt
"""
import re
import sys
import pcbnew

brd, ses, rpt = sys.argv[1:4]
b = pcbnew.LoadBoard(brd)
if ses != "-":
    # drop any previous routing first so re-imports don't stack up
    locked_via = set(); locked_seg = set()
    for t in list(b.GetTracks()):
        if t.IsLocked():
            if t.GetClass() == "PCB_VIA":
                locked_via.add((t.GetPosition().x // 1000, t.GetPosition().y // 1000))
            else:
                a_, b_ = t.GetStart(), t.GetEnd()
                locked_seg.add(frozenset([(a_.x // 1000, a_.y // 1000), (b_.x // 1000, b_.y // 1000)]))
            continue
        b.Remove(t)
    import sexp
    tree = sexp.parse(open(ses).read())[0]
    routes = sexp.find(tree, "routes")
    res = sexp.find(routes, "resolution")
    scale = {"um": 1000.0, "mm": 1e6, "mil": 25400.0}[str(res[1])] / float(res[2])   # -> nm
    layer_id = {"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu, "In1.Cu": pcbnew.In1_Cu, "In2.Cu": pcbnew.In2_Cu}
    nw = nv = 0
    for net in sexp.find_all(sexp.find(routes, "network_out"), "net"):
        ni = b.FindNet(str(net[1]))
        assert ni is not None, net[1]
        for w in sexp.find_all(net, "wire"):
            path = sexp.find(w, "path")
            lay, width = layer_id[str(path[1])], int(float(path[2]) * scale)
            c = [float(v) for v in path[3:]]
            pts = [(int(c[i] * scale), int(-c[i + 1] * scale)) for i in range(0, len(c), 2)]
            for (xa, ya), (xb, yb) in zip(pts, pts[1:]):
                if frozenset([(xa // 1000, ya // 1000), (xb // 1000, yb // 1000)]) in locked_seg:
                    continue
                t = pcbnew.PCB_TRACK(b)
                t.SetStart(pcbnew.VECTOR2I(xa, ya)); t.SetEnd(pcbnew.VECTOR2I(xb, yb))
                t.SetWidth(width); t.SetLayer(lay); t.SetNet(ni)
                b.Add(t); nw += 1
        for v in sexp.find_all(net, "via"):
            m = re.search(r"_(\d+):(\d+)_um", str(v[1]))
            dia, drill = int(m.group(1)) * 1000, int(m.group(2)) * 1000
            vx_, vy_ = int(float(v[2]) * scale), int(-float(v[3]) * scale)
            if (vx_ // 1000, vy_ // 1000) in locked_via:
                continue
            via = pcbnew.PCB_VIA(b)
            via.SetPosition(pcbnew.VECTOR2I(int(float(v[2]) * scale), int(-float(v[3]) * scale)))
            via.SetWidth(dia); via.SetDrill(drill)
            via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); via.SetNet(ni)
            b.Add(via); nv += 1
    print("imported %d track segments, %d vias" % (nw, nv))
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(brd, b)
b = pcbnew.LoadBoard(brd)
pcbnew.WriteDRCReport(b, rpt, pcbnew.EDA_UNITS_MILLIMETRES, True)
txt = open(rpt).read()
tracks = [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK"]
vias = [t for t in b.GetTracks() if t.GetClass() == "PCB_VIA"]
length = sum(t.GetLength() for t in tracks) / 1e6
print("tracks %d (%.0f mm), vias %d" % (len(tracks), length, len(vias)))
for line in txt.splitlines():
    if re.match(r"\*\* Found \d+", line):
        print(line)
