# config/phigs9.mk - HP-PHIGS 3.0 faces (src/render/r_phigs.c) for
# HP-UX 9, after config/hpux9.mk: "make hpux9phigs".  Needs the
# PHIGS-RUN and PHIGS-PRG filesets (/usr/include/phigs.h,
# /usr/lib/libphigs.sl), and the binary then needs libphigs to start.
# -lXwindow before -lsb, or Starbase says "X window support library
# not linked".
PHDEFS   = -DED_HAVE_PHIGS
PHLIBS   = -lphigs -lXwindow -lsbdl -lsb -lXhp11 -lXi
PHSYS    = -ldld
