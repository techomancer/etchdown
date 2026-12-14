/*
 * xmcompat.h - the Motif 1.2 string names the UI uses, for Motif 1.1
 * (IRIX 4).  Include it after <Xm/Xm.h>; ui/app.h does.
 */
#ifndef ED_XMCOMPAT_H
#define ED_XMCOMPAT_H

#if XmVersion < 1002
#define XmFONTLIST_DEFAULT_TAG  XmSTRING_DEFAULT_CHARSET
#define XmStringCreateLocalized(s) \
    XmStringCreate((s), XmSTRING_DEFAULT_CHARSET)
#endif

#endif
