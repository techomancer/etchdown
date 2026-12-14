# config/irixgl.mk - OpenGL faces (src/render/r_ogl.c) with SGI's
# OpenGL and GLU, after config/irix6.mk: "make irix6gl".  On by
# itself only where the board draws (not the Indy's XL): -gl forces it.
OGLDEFS  = -DED_HAVE_OGL
OGLLIBS  = -lGLU -lGL
