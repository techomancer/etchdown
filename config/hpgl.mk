# config/hpgl.mk - OpenGL faces (src/render/r_ogl.c) with HP's OpenGL
# 1.1 in /opt/graphics/OpenGL (64-bit libraries), after
# config/hpux11.mk: "make hpux11gl".  The binary then needs libGL to
# start.
OGLDEFS  = -DED_HAVE_OGL
OGLINC   = -isystem /opt/graphics/OpenGL/include
OGLLIBS  = -L/opt/graphics/OpenGL/lib/pa20_64 -lGLU -lGL
