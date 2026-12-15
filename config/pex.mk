# config/pex.mk - PEX 5.1 faces (src/render/r_pex.c), after a platform's
# config: "make hpux9pex", "make hpux10pex".  Needs the PEX5 header and
# library files (HP-UX 9: /usr/include/X11R5/X11/PEX5; 10.20 and 11.x:
# /opt/graphics/PEX5/include; /usr/lib/libPEX5.sl), and the binary then
# needs libPEX5 to start.
PEXDEFS  = -DED_HAVE_PEX
PEXINC   = -isystem /opt/graphics/PEX5/include/X11R6
# 11.x: /usr/lib/libPEX5.sl is a link, and a binary linked through it
# looks for a /usr/lib/libPEX5.1 that is not there
PEXLIBS  = -L/opt/graphics/PEX5/lib -lPEX5
PEXSYS   = -ldld
