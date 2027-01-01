PROJECT := snap
PROJECT_TYPE := synth

CSRC = header.c
CXXSRC = unit.cc
ASMSRC =
ASMXSRC =

UINCDIR =
ULIBDIR =
ULIBS = -lm
ULIBS += -lc
UDEFS =

# For units/build.sh: check/check.cc fits this unit
SOUND_CHECK := yes
