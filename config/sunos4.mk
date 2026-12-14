# config/sunos4.mk - SunOS 4.1.x on SPARC, gcc.  OpenWindows 3 has X11
# and Xt but no Motif, so "make sunos4" builds the tests only (edtest,
# edfuzz, eddrive).  With a Motif 1.2 for SunOS 4, build the program:
#   make -f build.mk XINC=-I<motif>/include XLIBDIR=-L<motif>/lib all
PLATFORM = sunos4
CC       = gcc
# sunos4.h: the prototypes and functions SunOS 4 lacks;
# ED_NEED_DECLS: gettimeofday() and fsync()
DEFS     = -DOC_SUNOS4 -DED_NEED_DECLS -include src/port/sunos4.h
OPT      = -O
WARN     = -Wall
XINC     = -I/usr/openwin/include
XLIBDIR  = -L/usr/openwin/lib
XLIBS    = -lXm -lXt -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
