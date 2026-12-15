# config/phigs.mk - HP-PHIGS faces (src/render/r_phigs.c), after
# config/hpux10.mk: "make hpux10phigs".  Needs HP-PHIGS in
# /opt/graphics/phigs (HP-UX 10.20 and 11.x; 32-bit only), and the
# binary then needs libphigs and the graphics libraries to start.
PHDEFS   = -DED_HAVE_PHIGS
PHINC    = -isystem /opt/graphics/phigs/include
PHLIBS   = -L/opt/graphics/phigs/lib -L/opt/graphics/common/lib \
           -lphigs -lXwindow -ldl -lhpgfx -lXhp11 -lXi
PHSYS    = -ldld
