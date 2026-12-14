/*
 * autosave.h - the autosave file (UX_SPEC 11).  While the model has
 * changes not saved, the app writes it every few minutes, as .etd text,
 * to $HOME/.etchdown/a<pid>.etd.  Two comment lines come first; the
 * second names the model's own file ("# file /home/me/bracket.etd", or
 * "# file " untitled).  Saving the model, a new or opened model, and a
 * normal exit take the file away.  A file whose process is gone is work
 * a crash or kill left: the next start offers it back.
 */
#ifndef ED_AUTOSAVE_H
#define ED_AUTOSAVE_H

#include "doc/model.h"
#include "view/camera.h"

typedef struct {
    char file[1024];        /* the autosave file */
    char path[1024];        /* the model's own file; "" untitled */
    long when;              /* written: seconds since 1970 */
} ed_asfound;

/* $HOME/.etchdown into buf (n bytes), made if missing: 0 no such folder */
int  ed_as_dir(char *buf, size_t n);
/* the file of process pid in dir */
void ed_as_file(const char *dir, long pid, char *buf, size_t n);
/* m as an autosave of path ("" untitled) into file: 0 failed, why in err */
int  ed_as_write(ed_model *m, const ed_camera *cam, const char *path,
                 const char *file, char *err, size_t esz);
/* the newest autosave in dir whose process is gone: 1 found */
int  ed_as_find(const char *dir, ed_asfound *f);

#endif
