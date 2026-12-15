# config/sunos4.mk - SunOS 4.1.x on SPARC, gcc.  OpenWindows 3 has only
# X11R4 libraries and no Motif, so the program builds on the X11R6.3
# client libraries and LessTif (a free Motif), static, in XDIR.  The
# program then runs on any SunOS 4.1 with OpenWindows.
PLATFORM = sunos4
CC       = gcc
# sunos4.h: the prototypes and functions SunOS 4 lacks;
# ED_NEED_DECLS: gettimeofday() and fsync()
DEFS     = -DOC_SUNOS4 -DED_NEED_DECLS -include src/port/sunos4.h
OPT      = -O
WARN     = -Wall
XDIR     = /usr/X11R6.3
# -isystem: the R6.3 Xlib.h declares functions without "int"
XINC     = -isystem $(XDIR)/include
XLIBDIR  = -L$(XDIR)/lib
XLIBS    = -lXm -lXt -lSM -lICE -lXp -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
