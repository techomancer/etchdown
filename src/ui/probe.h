/* probe.h - "etchdown -probe": report what this machine and display offer. */
#ifndef ED_PROBE_H
#define ED_PROBE_H

/* Prints to stdout.  Returns the process exit status. */
int ed_probe(const char *display_name, const char *visual_req);

#endif
