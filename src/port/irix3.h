/*
 * irix3.h - IRIX 3.3: the prototypes its headers lack (memmove() is in
 * gcc's libaux332).  config/irix3.mk puts it in front of every file
 * (gcc -include); no other target uses it.
 */
#ifndef ED_IRIX3_H
#define ED_IRIX3_H

#include <stddef.h>

void *memmove(void *d, const void *s, size_t n);
int   fsync(int fd);

#endif
