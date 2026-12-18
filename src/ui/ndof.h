/*
 * ndof.h - 6DOF devices: a Spaceball, SpaceMouse, SpaceNavigator or
 * SpacePilot, read one of four ways:
 *
 *   spacenavd  the free daemon's socket (Linux, the BSDs, IRIX ports);
 *              $SPNAV_SOCKET, else /var/run/spnav.sock
 *   magellan   the Magellan X11 protocol: spacenavd's X mode and
 *              3Dconnexion's old X drivers send ClientMessages
 *   xinput     an X Input extension device: IRIX's own (Xsgi makes
 *              "magellan" or "spaceball" from /dev/input/...)
 *   evdev      Linux: the device's /dev/input/event file, without a
 *              daemon (the user must be able to read it)
 *
 * Motion comes in Blender's view axes, so that what Blender does with a
 * value etchdown does too: x right, y up, z toward the user; rotations
 * about those axes, right-handed.  1.0 is 350 device units, about a
 * full push on 3Dconnexion devices (GHOST_NDOFManager.cc).
 * Buttons come by Blender's names for them, from its tables of each
 * device's raw button numbers; unknown devices have buttons 1 to 12.
 */
#ifndef ED_NDOF_H
#define ED_NDOF_H

#include <X11/Intrinsic.h>

enum {
    ED_NDOF_OFF, ED_NDOF_AUTO, ED_NDOF_SPNAV, ED_NDOF_MAGELLAN,
    ED_NDOF_XINPUT, ED_NDOF_EVDEV, ED_NDOF_NWAYS
};

/* Blender's button names (GHOST_NDOF_ButtonT), those its tables use */
enum {
    ED_NB_NONE, ED_NB_MENU, ED_NB_FIT, ED_NB_TOP, ED_NB_LEFT, ED_NB_RIGHT,
    ED_NB_FRONT, ED_NB_BOTTOM, ED_NB_BACK, ED_NB_ROLL_CW, ED_NB_ROLL_CCW,
    ED_NB_ISO1, ED_NB_ISO2,
    ED_NB_1, ED_NB_2, ED_NB_3, ED_NB_4, ED_NB_5, ED_NB_6, ED_NB_7,
    ED_NB_8, ED_NB_9, ED_NB_10, ED_NB_11, ED_NB_12,
    ED_NB_ESC, ED_NB_ALT, ED_NB_SHIFT, ED_NB_CTRL, ED_NB_ROTATE,
    ED_NB_PANZOOM, ED_NB_DOMINANT, ED_NB_PLUS, ED_NB_MINUS, ED_NB_COUNT
};

/* the resource words for the ways: "off", "auto", "spacenavd", ... */
extern const char *const ed_ndof_words[ED_NDOF_NWAYS];

/* A way's number from its word (auto if unknown); 1 if this build has
   it. */
int ed_ndof_way(const char *word);
int ed_ndof_built(int way);

typedef void (*ed_ndof_motion_fn)(void *ctx, const double t[3],
                                  const double r[3]);
/* nb: ED_NB_*; raw: the device's own number, from 0 */
typedef void (*ed_ndof_button_fn)(void *ctx, int nb, int raw, int press);

typedef struct ed_ndof ed_ndof;

/* Open a device the way asked (auto: spacenavd, then on IRIX an X
   Input device, then the Magellan protocol, then on Linux evdev).
   path: spacenavd's socket, an X Input device's name or an event file;
   NULL or "" for the usual ones.  shell gets Magellan ClientMessages,
   view X Input events.  NULL if there is no device. */
ed_ndof *ed_ndof_open(XtAppContext app, Display *dpy, Window shell,
                      Window view, int way, const char *path,
                      ed_ndof_motion_fn motion, ed_ndof_button_fn button,
                      void *ctx, int verbose);
void ed_ndof_close(ed_ndof *n);

/* An X event for the device (Magellan, X Input): 1 if it took it. */
int ed_ndof_xevent(ed_ndof *n, XEvent *ev);

/* "3Dconnexion SpacePilot, through spacenavd" */
const char *ed_ndof_name(const ed_ndof *n);

#endif
