"""IDT7025 84-pin PLCC (J84-1) pinout: signal name -> pin number.
Read from the IDT7025S datasheet, "Pin Configurations", 2683 drw 02
(84-pin PLCC/flatpack, top view)."""
VERIFIED = True

SIGNALS = (["A%dL" % i for i in range(13)] + ["IO%dL" % i for i in range(16)] +
           ["~{CE}L", "R~{W}L", "~{OE}L", "~{UB}L", "~{LB}L", "~{SEM}L", "~{INT}L", "~{BUSY}L"] +
           ["A%dR" % i for i in range(13)] + ["IO%dR" % i for i in range(16)] +
           ["~{CE}R", "R~{W}R", "~{OE}R", "~{SEM}R", "~{INT}R", "~{BUSY}R", "~{UB}R", "~{LB}R"] +
           ["M/~{S}"])

_left_io = [3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 19, 20]      # I/O0L..I/O15L
_left_a = [67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79]               # A0L..A12L
_right_io = [23, 24, 25, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 40]  # I/O0R..I/O15R
_right_a = [60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48]              # A0R..A12R

PIN = {}
for i, n in enumerate(_left_io):
    PIN["IO%dL" % i] = str(n)
for i, n in enumerate(_left_a):
    PIN["A%dL" % i] = str(n)
for i, n in enumerate(_right_io):
    PIN["IO%dR" % i] = str(n)
for i, n in enumerate(_right_a):
    PIN["A%dR" % i] = str(n)
PIN.update({"~{CE}L": "82", "R~{W}L": "84", "~{OE}L": "2", "~{UB}L": "81", "~{LB}L": "80",
            "~{SEM}L": "83", "~{INT}L": "66", "~{BUSY}L": "65",
            "~{CE}R": "45", "R~{W}R": "42", "~{OE}R": "41", "~{UB}R": "46", "~{LB}R": "47",
            "~{SEM}R": "44", "~{INT}R": "61", "~{BUSY}R": "62",
            "M/~{S}": "63"})
POWER = {"VCC": ["1", "21", "26"], "GND": ["5", "18", "22", "39", "43", "64"]}

_all = list(PIN.values()) + POWER["VCC"] + POWER["GND"]
assert set(PIN) == set(SIGNALS), set(SIGNALS) ^ set(PIN)
assert len(_all) == 84 and sorted(map(int, _all)) == list(range(1, 85)), "pin list incomplete"
