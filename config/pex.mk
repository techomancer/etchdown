# config/pex.mk - PEX 5.1 faces (src/render/r_pex.c), after a platform's
# config: "make hpux9pex".  Needs the PEX5 header and library files
# (HP-UX 9: /usr/include/X11R5/X11/PEX5, /usr/lib/libPEX5.sl), and the
# binary then needs libPEX5 to start.
PEXDEFS  = -DED_HAVE_PEX
PEXLIBS  = -lPEX5
PEXSYS   = -ldld
