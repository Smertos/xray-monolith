#!/bin/bash
# dll2def.sh FOO.dll OUT.def : export names -> .def, no gendef needed
{ echo "LIBRARY $(basename "$1")"; echo EXPORTS; llvm-readobj-20 --coff-exports "$1" | sed -n 's/^  Name: \(..*\)$/\1/p'; } > "$2"
