# Building a C program on the board with make and cc.
#
#     cd src            (in the tools disk)
#     make              builds hello from hello.c
#     make clean        deletes what make built
#
# cc runs vbcc, vasm and vlink for each step, and finds the headers and
# the library on the disk it's on, whatever that's mounted as. Each file is
# only remade when what it's made from has changed.

CC       = cc
CFLAGS   = -O
LDFLAGS  =
LDLIBS   =

PROGRAM  = hello
OBJECTS  = hello.o

$(PROGRAM): $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

# make's own .c.o rule does the rest: $(CC) $(CFLAGS) -c hello.c

clean:
	rm -f $(PROGRAM) $(OBJECTS)
