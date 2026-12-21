#!/usr/bin/python3
"""Tidy silkscreen references: put each one where it doesn't overlap pads,
other silkscreen text, or the board edge.  Tries positions around the part,
then a smaller font, and as a last resort hides the reference (it stays on the
fab layer, so the assembly drawing still shows it).

usage: /usr/bin/python3 pcb_silk.py board.kicad_pcb
"""
import sys
import pcbnew

MM = pcbnew.FromMM
b = pcbnew.LoadBoard(sys.argv[1])
X0, Y0, X1, Y1 = 20.0, 20.0, 180.0, 120.0

pads = {"F": [], "B": []}
for fp in b.GetFootprints():
    for p in fp.Pads():
        bb = p.GetBoundingBox()
        r = (bb.GetLeft() / 1e6 - 0.2, bb.GetTop() / 1e6 - 0.2, bb.GetRight() / 1e6 + 0.2, bb.GetBottom() / 1e6 + 0.2)
        if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH or p.IsOnLayer(pcbnew.F_Cu):
            pads["F"].append(r)
        if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH or p.IsOnLayer(pcbnew.B_Cu):
            pads["B"].append(r)
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        bb = t.GetBoundingBox()
        r = (bb.GetLeft() / 1e6 - 0.15, bb.GetTop() / 1e6 - 0.15, bb.GetRight() / 1e6 + 0.15, bb.GetBottom() / 1e6 + 0.15)
        pads["F"].append(r); pads["B"].append(r)

# other silkscreen graphics (part outlines) count as obstacles for text
silk = {"F": [], "B": []}
for fp in b.GetFootprints():
    side = "B" if fp.IsFlipped() else "F"
    for g in fp.GraphicalItems():
        if g.GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS) and g.GetClass() != "FP_TEXT":
            bb = g.GetBoundingBox()
            silk[side].append((bb.GetLeft() / 1e6, bb.GetTop() / 1e6, bb.GetRight() / 1e6, bb.GetBottom() / 1e6))


def ov(a, c):
    return not (a[2] <= c[0] or c[2] <= a[0] or a[3] <= c[1] or c[3] <= a[1])


def thin(r):   # silk lines: only count if the text box actually crosses them
    return r


placed = {"F": [], "B": []}
moved = shrunk = hidden = 0
for fp in sorted(b.GetFootprints(), key=lambda f: -f.GetBoundingBox(False, False).GetArea()):
    side = "B" if fp.IsFlipped() else "F"
    ref = fp.Reference()
    if not ref.IsVisible():
        continue
    body = fp.GetBoundingBox(False, False)
    bx0, by0, bx1, by1 = body.GetLeft() / 1e6, body.GetTop() / 1e6, body.GetRight() / 1e6, body.GetBottom() / 1e6
    cx, cy = (bx0 + bx1) / 2, (by0 + by1) / 2
    ok = False
    for size in (1.0, 0.8):
        ref.SetTextSize(pcbnew.VECTOR2I(MM(size), MM(size)))
        ref.SetTextThickness(MM(0.15 if size >= 1.0 else 0.12))
        ref.SetTextAngle(pcbnew.EDA_ANGLE(0, pcbnew.DEGREES_T))
        if fp.IsFlipped():
            ref.SetMirrored(True)
        g = 0.3 + size / 2
        cands = [(cx, by0 - g), (cx, by1 + g), (bx0 - g - 1.5, cy), (bx1 + g + 1.5, cy),
                 (bx0, by0 - g), (bx1, by0 - g), (bx0, by1 + g), (bx1, by1 + g)]
        if (bx1 - bx0) > 8 and (by1 - by0) > 8:          # big parts: inside the outline too
            cands.insert(0, (cx, cy))
        for (x, y) in cands:
            ref.SetPosition(pcbnew.VECTOR2I(MM(x), MM(y)))
            tb = ref.GetBoundingBox()
            r = (tb.GetLeft() / 1e6, tb.GetTop() / 1e6, tb.GetRight() / 1e6, tb.GetBottom() / 1e6)
            if r[0] < X0 + 0.6 or r[2] > X1 - 0.6 or r[1] < Y0 + 0.6 or r[3] > Y1 - 0.6:
                continue
            if any(ov(r, p) for p in pads[side]) or any(ov(r, q) for q in placed[side]):
                continue
            if any(ov(r, s) for s in silk[side]):
                continue
            placed[side].append(r)
            ok = True
            break
        if ok:
            if size < 1.0:
                shrunk += 1
            else:
                moved += 1
            break
    if not ok:
        ref.SetVisible(False)
        hidden += 1

# values: fab layer only (they already are in KiCad's libraries; make sure)
for fp in b.GetFootprints():
    v = fp.Value()
    if v.GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS):
        v.SetLayer(pcbnew.B_Fab if fp.IsFlipped() else pcbnew.F_Fab)

pcbnew.SaveBoard(sys.argv[1], b)
print("references placed %d, smaller font %d, hidden (fab only) %d" % (moved, shrunk, hidden))
