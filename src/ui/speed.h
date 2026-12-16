/*
 * speed.h - which of the drivers in this binary (OpenGL, PHIGS, PEX)
 * draws faces faster here than the CPU, if any.  Each draws some frames
 * of a house in a process of its own (some 3D libraries end the process
 * when they fail), once for each display; $HOME/.etchdown/speed keeps
 * the answer.
 */
#ifndef ED_SPEED_H
#define ED_SPEED_H

#include "ui/app.h"

/* For the drivers in ED_HW_AUTO: the fastest stays, the others go to
   ED_HW_OFF.  With no answer (no test could run) all stay.  again: also
   when there is an answer from before. */
void ed_speed_pick(ed_app *a, int again);

/* A test process, "etchdown -speedchild cpu|gl|phigs|pex": draws, and
   prints its result for ed_speed_pick.  Returns the exit status. */
int  ed_speed_child(const char *display, const char *what);

#endif
