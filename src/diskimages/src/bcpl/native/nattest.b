// Tests of the native code system beyond cmpltest: floating point,
// coroutines, SLCT fields, level/longjump, files, arguments and stop.

GET "libhdr"

MANIFEST { f2 = SLCT 4:28:1 }

LET tmpname() = "nattest.tmp"

GLOBAL { failures: ug; tests; lev; lab }

LET check(name, x, y) BE
{ tests := tests+1
  UNLESS x=y DO
  { failures := failures+1
    writef("FAILED %s: %n (%x8) should be %n (%x8)*n", name, x, x, y, y)
  }
}

LET fcheck(name, x, y) BE
{ tests := tests+1
  UNLESS x #= y DO
  { failures := failures+1
    writef("FAILED %s: %8.4f should be %8.4f*n", name, x, y)
  }
}

LET gen(arg) = VALOF
{ // A coroutine that yields arg, arg+1, ...
  LET n = arg
  { cowait(n)
    n := n+1
  } REPEAT
}

LET adder(a) = VALOF
{ // Each callco gives a number to add: yield the running total
  LET total = 0
  { total := total + a
    a := cowait(total)
  } REPEAT
}

LET deep(n) BE TEST n=0 THEN longjump(lev, lab) ELSE deep(n-1)

LET fact(n) = n=0 -> 1.0, FLOAT n #* fact(n-1)

LET start() = VALOF
{ LET argv = VEC 50
  LET x, y, z = 1.5, 2.25, 0
  LET v = VEC 10
  failures, tests := 0, 0

  IF rdargs("WORD,NUM/N,SWITCH/S", argv, 50)=0 DO
  { writef("Bad arguments*n")
    RESULTIS 20
  }
  writef("Arguments: %s %n %n*n", argv!0 -> argv!0, "-",
         argv!1 -> !(argv!1), -1, argv!2)

  // Floating point
  fcheck("add", x #+ y, 3.75)
  fcheck("sub", x #- y, -0.75)
  fcheck("mul", x #* y, 3.375)
  fcheck("div", y #/ x, 1.5)
  fcheck("neg", #- x, -1.5)
  fcheck("float", FLOAT 7, 7.0)
  check("fix", FIX 7.6, 8)
  check("fix neg", FIX -7.6, -8)
  fcheck("fact", fact(10), 3628800.0)
  check("feq", x #= 1.5, TRUE)
  check("fne", x #~= y, TRUE)
  check("fls", x #< y, TRUE)
  check("fgr", x #> y, FALSE)
  check("fle", y #<= x, FALSE)
  check("fge", y #>= x, TRUE)
  check("fls0", #- x #< 0.0, TRUE)
  z := 0
  IF x #< y DO z := z+1
  IF x #> y DO z := z+10
  IF x #= 0.0 DO z := z+100
  UNLESS x #= 0.0 DO z := z+1000
  check("fjumps", z, 1001)
  fcheck("sqrt", sys(Sys_flt, fl_sqrt, 2.0 #* 2.0), 2.0)
  writef("Floats: %8.3f %8.3f %10.5f*n", x, y, x #* y #/ 3.0)
  writef("pi is about %8.5f*n", 4.0 #* sys(Sys_flt, fl_atan, 1.0))

  // Coroutines
  { LET co = createco(gen, 200)
    LET c2 = createco(adder, 200)
    check("createco", co~=0, TRUE)
    check("callco 1", callco(co, 10), 10)
    check("callco 2", callco(co, 0), 11)
    check("callco 3", callco(co, 0), 12)
    check("adder 1", callco(c2, 5), 5)
    check("adder 2", callco(c2, 7), 12)
    check("adder 3", callco(c2, 30), 42)
    deleteco(co)
    deleteco(c2)
  }

  // SLCT fields
  { LET w = VEC 2
    w!0, w!1 := #x12345678, #x0F0F0F0F
    check("selld 1", SLCT 8:4:0 OF w, #x67)
    check("selld 2", f2 OF w, #x0)
    SLCT 8:4:0 OF w := #xAB
    check("selst 1", w!0, #x12345AB8)
    f2 OF w := 9
    check("selst 2", w!1, #x9F0F0F0F)
  }

  // level and longjump
  lev, lab := level(), out
  deep(20)
  check("longjump", 0, 1)    // Not reached
out:
  check("longjumped", 1, 1)

  // Strings and bytes
  { LET s = "Native"
    check("string len", s%0, 6)
    check("byte", s%1, 'N')
    v%0 := 3; v%1 := 'a'; v%2 := 'b'; v%3 := 'c'
    check("compstring", compstring(v, "abc"), 0)
  }

  // SWITCHON, both kinds
  FOR i = -2 TO 12 DO
  { LET r = VALOF SWITCHON i INTO
    { DEFAULT: RESULTIS 0
      CASE 1: RESULTIS 11
      CASE 2: RESULTIS 22
      CASE 3: RESULTIS 33
      CASE 4: RESULTIS 44
      CASE 5: RESULTIS 55
      CASE 6: RESULTIS 66
      CASE 10: RESULTIS 100
    }
    check("switch", r, 1<=i<=6 -> 11*i, i=10 -> 100, 0)
  }
  FOR i = -2000 TO 2000 BY 1000 DO
  { LET r = VALOF SWITCHON i INTO
    { DEFAULT: RESULTIS 0
      CASE -1000: RESULTIS 1
      CASE 1000: RESULTIS 2
      CASE 2000: RESULTIS 3
    }
    check("switch 2", r, i=-1000 -> 1, i=1000 -> 2, i=2000 -> 3, 0)
  }

  // Files
  { LET out = findoutput(tmpname())
    LET old = output()
    LET in, sum, n = 0, 0, 0
    check("findoutput", out~=0, TRUE)
    selectoutput(out)
    FOR i = 1 TO 100 DO writef("%n*n", i)
    endwrite()
    selectoutput(old)
    in := findinput(tmpname())
    check("findinput", in~=0, TRUE)
    selectinput(in)
    { LET k = readn()
      IF result2 BREAK
      sum, n := sum+k, n+1
    } REPEAT
    endread()
    check("file count", n, 100)
    check("file sum", sum, 5050)
    deletefile(tmpname())
    check("deleted", findinput(tmpname()), 0)
  }

  // getvec and freevec
  { LET p = getvec(10000)
    check("getvec", p~=0, TRUE)
    FOR i = 0 TO 10000 DO p!i := i
    check("getvec use", p!9999, 9999)
    freevec(p)
  }

  writef("%n tests, %n failure(s)*n", tests, failures)
  IF failures DO stop(10, 0)
  RESULTIS 0
}
