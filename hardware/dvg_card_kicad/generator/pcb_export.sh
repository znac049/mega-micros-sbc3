#!/bin/sh
# Renders and fabrication outputs for the DVG card.
#   usage: pcb_export.sh <board.kicad_pcb> <outdir>
set -e
B=$1; O=$2
mkdir -p "$O/gerbers" "$O/renders"
kicad-cli pcb export gerbers --layers "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts" \
    --subtract-soldermask -o "$O/gerbers/" "$B" >/dev/null
kicad-cli pcb export drill --format excellon --excellon-separate-th --generate-map --map-format gerberx2 \
    -o "$O/gerbers/" "$B" >/dev/null
( cd "$O/gerbers" && rm -f ../dvg_card_gerbers.zip && zip -q ../dvg_card_gerbers.zip * )
r() {  # name layers [mirror]
    kicad-cli pcb export svg -l "$2" --page-size-mode 2 --exclude-drawing-sheet $3 -o "$O/renders/$1.svg" "$B" >/dev/null 2>&1
    rsvg-convert -w 2000 -b white "$O/renders/$1.svg" -o "$O/renders/$1.png"
}
r top    "F.Cu,F.SilkS,F.Mask,Edge.Cuts"
r bottom "B.Cu,B.SilkS,B.Mask,Edge.Cuts" --mirror
r in1    "In1.Cu,Edge.Cuts"
r in2    "In2.Cu,Edge.Cuts"
r assembly_top "F.SilkS,F.Fab,F.CrtYd,Edge.Cuts"
rm -f "$O"/renders/*.svg
