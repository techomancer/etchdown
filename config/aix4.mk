# config/aix4.mk - AIX 4.x (and 5.x) on POWER/PowerPC, gcc, X11R6 +
# Motif 1.2 from the AIXwindows filesets (/usr/include/Xm,
# /usr/lib/libXm.a).  OGLDEFS, OGLLIBS: config/aixgl.mk (OpenGL: aix4gl)
# or config/aixigl.mk (IBM GL 3.2: aix4igl).

PLATFORM = aix4
CC       = gcc
DEFS     = -DOC_AIX4 -D_ALL_SOURCE $(OGLDEFS)
# no fused multiply-add: the same rounding as the other platforms
# (linux.mk: -ffp-contract=off; gcc before 4.6 spells it this way)
OPT      = -O -mno-fused-madd
WARN     = -Wall
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
