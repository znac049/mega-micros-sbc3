# fptest - check and time the floating point coprocessor

## Synopsis

```
fptest [-n count]
```

## Description

**fptest** says how fast the CPU is (as the monitor measured it at
startup, BIOS_CPU_CLOCK), whether the board has a floating point
coprocessor (an SBC-4's 68882; an SBC-3 hasn't one), and how fast
libmega's floating point arithmetic is with it and without.

Programs are built the same way for both boards: libmega does its
floating point arithmetic (adding, subtracting, multiplying and dividing
**float**s and **double**s) with the FPU when there's one, and in software
when there isn't, with the same answers. With an FPU, **fptest** checks
that: it does each sum on **count** pairs of random numbers (20000 to
start with) of every kind, with the FPU and without, and says whether the
answers are the same. A NaN may come out with other bits in it, which
doesn't count.

Then it times each sum, both ways, in microseconds.

## Example

```
/cf0a/home# fptest
A 68030 at 33.33MHz.
A 68882 floating point coprocessor: libmega's arithmetic uses it.

Checking 20000 random pairs for each, with the FPU and without:
  double add      the same
  float  add      the same
  ...

Microseconds a sum (20000 of each):
                  software       FPU
  double add       ...
```

## Notes

It exits with 1 if any answers differ.

A program can ask which FPU there is with **fpu_available()**, and make
libmega do its arithmetic in software anyway with **fpu_use(0)**
(**fpu.h**; BIOS_FPU in the monitor's manual).

## See also

**bench**
