# DVG card for the 68030 SBC-3B3: schematic and PCB

KiCad 7-format project; KiCad 10 opens it and converts it when you save.

| | |
|---|---|
| Board | 160 x 100 mm Eurocard, 4 layers, 1.6 mm |
| Stack-up | F.Cu signal / In1 GND + GNDA planes / In2 +5 V plane / B.Cu signal |
| Rules | JLCPCB/PCBWay standard: 0.15 mm min track and space (0.2 mm used), 0.3 mm via drill |
| Routing | complete: 0 unconnected, 0 clearance errors (KiCad DRC) |
| Parts | 106 (see `fab/dvg_card_bom.csv`) |

## Files

```
dvg_card.kicad_pro / .kicad_sch / *.kicad_sch   schematic (6 sheets) and project
dvg_card.kicad_pcb                              the board
dvg.kicad_sym, sym-lib-table                    custom symbols (EPM7128SLC84, IDT7025, DAC7821, DIN 96)
quartus/*_pins.tcl                              CPLD pin locks matching the schematic
fab/dvg_card_gerbers.zip                        Gerbers + Excellon drill, ready to upload
fab/dvg_card_bom.csv                            grouped parts list
fab/dvg_card_schematic.pdf                      schematic PDF
fab/renders/*.png                               top, bottom, In1, In2 and assembly views
generator/                                      scripts that produced all of the above
```

## Layout

Viewed from the component side with the long edges top and bottom:

- **J1 (DIN 41612)** sits on the bottom edge at the right, facing down, with pin a1 at the right-hand end. The board edge follows the footprint's "Board edge" mark, so the connector body overhangs by about 8 mm.
- **Left edge, outputs:** the scope BNCs J5/J6/J7 (X, Y, Z, top to bottom) are right-angle parts, with the barrels overhanging the edge. The monitor header J4 (1 X, 2 Y, 3 Z, 4-6 GND) is a right-angle header with its pins pointing out of the edge.
- **Trimmers RV1-RV5** run along the top edge: RV1 X gain, RV2 X offset, RV3 Y gain, RV4 Y offset, RV5 Z level.
- **U2 (CPLD A), U3 (RAM) and U4 (CPLD B)** are PLCC-84 sockets, each turned 180° so its buses face its neighbours:
  - RAM address and data run between U2 and U3.
  - The RAM data bus runs on to U4.
  - The DAC bus runs from U4's left side to the DACs.
- **Bus logic:** U1, SW1, RN1, JP1 and the oscillator X1 sit in the strip above the DIN connector.
- **Decoupling:** the capacitors for U2, U3 and U4 are 0805s on the **underside, inside each socket's pin ring**, one per VCC pin.

### Ground and power
- **In1** is GND under the digital section and GNDA under the analog section, separated by a thin gap. They join only at R70, which sits across the gap between the two DACs.
- **The split runs under each DAC** (U5, U6), so the analog pins (IOUT, VREF, RFB) are over GNDA and the digital pins over GND.
- **DC-DC converter:** U13's input pins sit on the GND side and its outputs on the GNDA side.
- **+5 V** is a solid plane on In2.
- **±15 V** is routed as 0.5 mm tracks, and the analog outputs as 0.3 mm tracks.
- **Planes connect solidly** to through-hole pins (no thermal spokes). The socket pins are dense, so spokes wouldn't fit. Use a reasonably hot iron on the ground and +5 V pins.

## Changes to the schematic in this version

Use these schematic files rather than your earlier copy:

- **Missing footprints fixed:** J1 and U2-U6 previously had empty footprint fields; my custom symbols' footprints weren't carried onto the placed parts. They're now set.
- **Edge connectors:** J5-J7 are now right-angle BNCs (Amphenol 031-6575) and J4 a right-angle header, so both face out of the edge.

Nothing else changed: same nets, same references. The netlist check gives the same result as before (165 nets, 74 no-connects, no mismatches).

## Before ordering

1. **Check J1 against the SBC.** With the card plugged into CN3/CN5/CN8, check which way the component side faces and that pin a1 lines up with a1 on the SBC socket. DIN connectors are keyed, but make sure the card's height and side clearance suit your case.
2. **Check the mechanical parts against what you buy:**
   - the PLCC-84 through-hole sockets
   - the DIP-8 (half-size) can oscillator
   - the IH0515D's SIP footprint
   - the 3296W trimmers
   - the BNC part number
3. **Run DRC in KiCad 10.** Expect no errors. Two kinds of warning are expected: silkscreen clipped at the board edge, which is the connector outlines that overhang it, and, if your library tables differ, footprint-library notices.
4. **Compile both CPLDs in Quartus** with `quartus/*_pins.tcl` sourced, to confirm the fit with the pins locked.

The board was autorouted (Freerouting) after scripted placement and plane fan-out. It's electrically complete and passes DRC, but it isn't hand-tuned. Worth a look in KiCad, mainly in the analog area: the Z0-Z3 and BEAM lines from CPLD B to the Z circuit cross the ground split. At these speeds (1.5 MHz updates) that's acceptable, but you may prefer to re-route them over GND.

## Ordering

Upload `fab/dvg_card_gerbers.zip` and choose:
- 4 layers
- 160 x 100 mm
- 1.6 mm thickness
- 1 oz outer copper
- any colour

JLCPCB's standard 4-layer stack-up is fine; no impedance control is needed.

## Regenerating

```
cd generator
python3 design.py ../                                   # schematic + quartus pin files
kicad-cli sch export netlist -o /tmp/dvg.net ../dvg_card.kicad_sch
python3 verify.py /tmp/dvg.net                          # schematic check
/usr/bin/python3 pcb_build.py /tmp/dvg.net ../dvg_card.kicad_pcb   # place, fan-out, planes
#   then route ../dvg_card.dsn with Freerouting, and:
/usr/bin/python3 pcb_finish.py ../dvg_card.kicad_pcb dvg_card.ses drc.txt
/usr/bin/python3 pcb_silk.py ../dvg_card.kicad_pcb
./pcb_export.sh ../dvg_card.kicad_pcb ../fab
```

The PCB scripts use KiCad 7's Python module (`pcbnew`); KiCad 10 users can open and edit the board directly instead.
