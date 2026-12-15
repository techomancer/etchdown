# config/hpgl.mk - OpenGL faces (src/render/r_ogl.c) with HP's OpenGL
# 1.1 in /opt/graphics/OpenGL, after config/hpux10.mk (32-bit: "make
# hpux10gl") or config/hpux11.mk (64-bit: "make hpux11gl"; GLSUB names
# the 64-bit libraries).  The binary then needs libGL to start.
# HPOGL_SUPPRESS_FAST_API: gl.h leaves out glHpInt.h, HP cc's fast
# calls, whose thread-local data gcc can't compile for 32-bit
OGLDEFS  = -DED_HAVE_OGL -DHPOGL_SUPPRESS_FAST_API
OGLINC   = -isystem /opt/graphics/OpenGL/include
OGLLIBS  = -L/opt/graphics/OpenGL/lib$(GLSUB) -lGLU -lGL
