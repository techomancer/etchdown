# config/aixgl.mk - OpenGL faces (src/render/r_ogl.c) with IBM's OpenGL
# and GLU, after config/aix3.mk, aix4.mk or aix53.mk: "make aix3gl",
# "make aix4gl", "make aix53gl".  The X server needs the GLX extension
# (-x GLX; AIX 3: also -x abx -x mbx).  On by itself only where the
# board draws: -gl forces it (AIX 3's soft OpenGL: -visual of its
# 8-bit TrueColor visual).
OGLDEFS  = -DED_HAVE_OGL
OGLLIBS  = -lGLU -lGL
