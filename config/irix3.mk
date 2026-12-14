# config/irix3.mk - IRIX 3.3.x on MIPS, gcc 3.0.4.  IRIX 3 has no X11
# (4Sight only), so "make irix3" builds the tests only.  Not SGI cc: its
# ccom refuses named parameters in function pointer members.  No -O:
# gcc 3.0.4 crashes on two files with it.
PLATFORM = irix3
CC       = gcc
# irix3.h: memmove() and fsync()
DEFS     = -DOC_IRIX3 -include src/port/irix3.h
OPT      =
WARN     = -Wall
XINC     =
XLIBDIR  =
XLIBS    =
SYSLIBS  = -lm
LDFLAGS  =
