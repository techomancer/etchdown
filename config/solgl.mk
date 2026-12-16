# config/solgl.mk - OpenGL faces (src/render/r_ogl.c) with Sun OpenGL
# for Solaris (SUNWglrt, in /usr/openwin), after config/solaris2.mk:
# "make solaris2gl".  The X server needs GLX.  On by itself only where
# the board draws (Creator3D, Elite3D): -gl forces it.
OGLDEFS  = -DED_HAVE_OGL
OGLLIBS  = -lGLU -lGL
