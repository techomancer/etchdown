# config/irix6.mk - IRIX 6.x on MIPS, MIPSpro 7.x cc (n32), X11R6 +
# Motif 1.2.  -woff 3970: XtSetArg() and va_arg() cast pointers to
# long, and MIPSpro warns at each use.  -OPT:Olimit=0: the big test
# functions get optimized too.  No -lXext: ld32 warns that nothing
# uses it (no XShm).  OGLDEFS, OGLLIBS: config/irixgl.mk (irix6gl).
PLATFORM = irix6
CC       = cc
DEFS     = -DOC_IRIX6 $(OGLDEFS)
OPT      = -O -OPT:Olimit=0
WARN     = -xansi -woff 3970
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) -lXm -lXt -lX11
SYSLIBS  = -lm
LDFLAGS  =
IGLLIB   = -lgl
