# config/irix4.mk - IRIX 4.0.x on MIPS, SGI cc (IDO 4.1), X11R4 +
# Motif 1.1.  As irix5.mk; -lPW: Motif 1.1's libXm uses regcmp() and
# regex().  ui/xmcompat.h covers the Motif 1.2 names.
PLATFORM = irix4
CC       = cc
DEFS     = -DOC_IRIX4
OPT      = -O -Olimit 3000
WARN     = -xansi
XINC     =
XLIBDIR  =
XLIBS    = -lXm -lXt -lX11 -lPW
SYSLIBS  = -lm
LDFLAGS  =
