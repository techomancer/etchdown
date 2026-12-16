# config/hpux9.mk - HP-UX 9.x on PA-RISC, gcc 2.x/3.x, X11R5 + Motif 1.2.
# Edit XINC/XLIBDIR if this machine keeps X or Motif somewhere else.

PLATFORM = hpux9
CC       = gcc
# _HPUX_SOURCE exposes the HP-UX/BSD declarations the X11R5 headers need.
# PEXDEFS, PEXLIBS, PEXSYS: set by config/pex.mk ("make hpux9pex");
# PHDEFS, PHLIBS, PHSYS: by config/phigs9.mk ("make hpux9phigs").
DEFS     = -DOC_HPUX9 -D_HPUX_SOURCE -DED_HAVE_XSHM $(PEXDEFS) $(PHDEFS)
OPT      = -O
WARN     = -Wall
# -isystem, not -I: HP's X11R5 Xlib.h and Xutil.h declare about 180
# functions with no return type, and with -I each one is a -Wall warning
# ("type defaults to int") in every file that includes them.
XINC     = -isystem /usr/include/X11R5 -isystem /usr/include/Motif1.2
XLIBDIR  = -L/usr/lib/X11R5 -L/usr/lib/Motif1.2
XLIBS    = $(PEXLIBS) $(PHLIBS) -lXm -lXt -lXext -lX11
# If the link fails on regcmp/regex, this Motif wants libPW:
#SYSLIBS = -lPW -lm
SYSLIBS  = -lm $(PEXSYS) $(PHSYS)
LDFLAGS  =
