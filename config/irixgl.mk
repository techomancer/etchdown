# config/irixgl.mk - OpenGL faces (src/render/r_ogl.c) with SGI's
# OpenGL and GLU, after config/irix6.mk: "make irix6gl".  On by
# itself where the board draws, and on the Indy's XL24 if the speed
# test finds it faster there; -gl and -nogl choose.
OGLDEFS  = -DED_HAVE_OGL
OGLLIBS  = -lGLU -lGL
