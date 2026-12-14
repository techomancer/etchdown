/*
 * stlin.h - STL import (ARCHITECTURE 9.2): binary or ASCII, read into
 * plain triangles.  No X.
 */
#ifndef ED_STLIN_H
#define ED_STLIN_H

#include <stddef.h>

/* The file's triangles, 9 numbers each (x y z of 3 corners), into *tri
   (allocated: ed_free it).  Corners that are not finite numbers drop
   their triangle.  Returns the count, or -1 with the reason in err. */
long ed_stl_parse(const char *data, size_t len, double **tri, char *err,
                  size_t esz);

#endif
