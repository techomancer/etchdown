# config/irixgl.mk - OpenGL faces (src/render/r_ogl.c) with SGI's
# OpenGL and GLU, after config/irix6.mk: "make irix6gl".  On by
# itself where the board draws and on the Indy's XL24 (r_sgi.c: no
# readback, overlays in the overlay planes); -nogl turns it off.
OGLDEFS  = -DED_HAVE_OGL
OGLLIBS  = -lGLU -lGL
