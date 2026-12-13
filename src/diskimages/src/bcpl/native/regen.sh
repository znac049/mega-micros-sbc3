#!/bin/sh
#
# Make the assembler for BLIB, DLIB, bcpl2sial and sial-68k (blib.asm,
# dlib.asm, bcpl2sial.asm and sial-68k.asm) from their BCPL sources. The
# build uses these, so this is only needed when a source changes.
#
# It needs a BCPL Cintcode system for this machine: cintsys on the PATH,
# with BCPLROOT and BCPLPATH set for it (as for any use of cintsys), and
# bcpl2sial among its commands. It compiles sial-68k with it, then
# translates each source. The headers are the ones in ../cintcode/g.
#
# The same can be done on the board, with the Cintcode system there, or
# with bcplc -S (which runs bcpl2sial and sial-68k).

set -e

here=$(cd "$(dirname "$0")" && pwd)
tree=$here/../cintcode
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

export BCPLHDRS="$tree/g"

{
  echo "bcpl com/sial-68k.b to $tmp/sial-68k"
  for prog in blib dlib bcpl2sial sial-68k; do
    case $prog in
      blib)      src=$here/blib.b;   init=bcpl_blibinit ;;
      dlib)      src=sysb/dlib.b;    init=bcpl_dlibinit ;;
      *)         src=com/$prog.b;    init=bcplinit ;;
    esac
    echo "bcpl2sial $src to $tmp/$prog.sial"
    echo "$tmp/sial-68k $tmp/$prog.sial to $here/$prog.asm init $init"
  done
  echo "logout"
} > "$tmp/commands"

# In the tree, so that GET "com/..." finds the compiler's sources
cd "$tree"
cintsys < "$tmp/commands" > "$tmp/log" 2>&1 || true

if grep -iE 'error|trouble|bad |failed' "$tmp/log"; then
  echo "regen.sh: failed (the log is above)" >&2
  exit 1
fi
echo "regen.sh: made blib.asm, dlib.asm, bcpl2sial.asm and sial-68k.asm"
