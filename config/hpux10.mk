# config/hpux10.mk - HP-UX 10.20 and 11.x on PA-RISC, gcc, X11R6 +
# Motif 1.2 (HP's own, in /usr/include/Motif1.2).  HP's ANSI C works
# too: make -f build.mk CC=c89 OPT='-O +Onolimit' WARN= \
#   XINC='-I/usr/include/X11R6 -I/usr/include/Motif1.2' all

PLATFORM = hpux10
CC       = gcc
DEFS     = -DOC_HPUX10 -D_HPUX_SOURCE
OPT      = -O
WARN     = -Wall
XINC     = -isystem /usr/include/X11R6 -isystem /usr/include/Motif1.2
XLIBDIR  = -L/usr/lib/X11R6 -L/usr/lib/Motif1.2
XLIBS    = -lXm -lXt -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
