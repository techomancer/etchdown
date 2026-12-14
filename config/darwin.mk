# config/darwin.mk - macOS dev host, no X: "make darwin" builds only the
# headless programs (edtest, edfuzz, eddrive).  Not a target platform.

PLATFORM = darwin
CC       = cc
DEFS     = -DOC_DARWIN
OPT      = -O2 -g -ffp-contract=off
WARN     = -std=c89 -pedantic -Wall -Wextra -Wdeclaration-after-statement
XINC     =
XLIBDIR  =
XLIBS    =
SYSLIBS  = -lm
LDFLAGS  =
