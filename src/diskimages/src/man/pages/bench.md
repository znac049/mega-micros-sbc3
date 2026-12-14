# bench - how the caches change how fast things run

## Synopsis

```
bench [-n scale] [test ...]
```

## Description

**bench** runs some workloads with the 68030's instruction and data caches
in each combination of on and off, and shows how long each took, and how
many times faster than with both caches off. It switches the caches with
the **icache** and **dcache** commands, and puts them back as they were at
the end.

| Test | What it does | What it shows |
|---|---|---|
| loop | arithmetic in registers | almost all instruction fetches: the instruction cache |
| calls | recursion (Fibonacci) | code, and the stack's reads and writes |
| small | sums a 128-byte array over and over | it fits in the 256-byte data cache, so reads hit |
| large | sums 512KB | far bigger than the data cache: misses, little help |
| copy | memcpy() of 64KB | reads and writes (writes always go to RAM) |
| sieve | primes below 65536 | a 64KB array, read and written |
| fixed | fixed-point multiplies | arithmetic, as **mandel** does |

With test names, only those are run. Each test does the same work every
time; its checksum must be the same in every column, or something's wrong
(**CHECKSUMS DIFFER!**). **-n** multiplies the work (1 to 100), for longer,
steadier times. Interrupts stay on, so times vary by a few ms.

It needs about 800KB of memory. If the ROM's **dcache** can't be turned on
(a ROM from before the data cache used the MMU), only the first two
columns are run.

## Examples

```
bench                  everything, in all four combinations
bench -n 5 loop small  just those two, five times the work
bench > results.txt    keep the table
```

## See also

**icache**, **dcache** (in **man megados**), **mandel**
