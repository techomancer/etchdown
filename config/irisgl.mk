# config/irisgl.mk - IRIS GL faces (src/render/r_igl.c), after
# config/irix4.mk or irix5.mk: "make irix4gl", "make irix5gl".  The
# platform's file names the library (IGLLIB).  On by itself only where
# the board draws (not the Indy's XL, nor the Indigo's Entry): -gl
# forces it.
OGLDEFS  = -DED_HAVE_IGL
OGLLIBS  = $(IGLLIB)
