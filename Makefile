# EtchDown top-level Makefile.
#
#   make hpux9      build on HP-UX 9 with gcc
#   make hpux9pex   the same, with PEX 5.1 faces (needs the PEX5 files)
#   make hpux9phigs the same, with HP-PHIGS 3.0 faces
#   make hpux10     HP-UX 10.20 and 11.x, gcc
#   make hpux10pex  the same, with PEX 5.1 faces
#   make hpux10gl   the same, with OpenGL faces (HP's /opt/graphics/OpenGL)
#   make hpux10phigs  the same, with HP-PHIGS faces (/opt/graphics/phigs)
#   make hpux11     HP-UX 11.x, 64-bit gcc (hppa64)
#   make hpux11gl   the same, with OpenGL faces (HP's /opt/graphics/OpenGL)
#   make aix3       AIX 3.2, gcc 2.x
#   make aix3gl     the same, with OpenGL faces
#   make aix3igl    the same, with IBM GL 3.2 faces
#   make aix4       AIX 4.x and 5.x, gcc
#   make aix4gl     the same, with OpenGL faces
#   make aix4igl    the same, with IBM GL 3.2 faces
#   make aix53      AIX 5.3, 6.1, 7.x, gcc 4.6 or later
#   make aix53gl    the same, with OpenGL faces
#   make irix3      IRIX 3.3, gcc: no X11 there, so the tests only
#   make irix4      IRIX 4.0.x, SGI cc, Motif 1.1
#   make irix4gl    the same, with IRIS GL faces
#   make irix5      IRIX 5.x, SGI cc
#   make irix5gl    the same, with IRIS GL faces
#   make irix6      IRIX 6.x, MIPSpro cc
#   make irix6gl    the same, with OpenGL faces
#   make irix6dist  irix6gl, then its inst package,
#                   etchdown-irix-6.5-<v>.tardist
#   make osf1       OSF/1, Digital UNIX, Tru64 (Alpha), DEC cc
#   make sunos4     SunOS 4.1, gcc, X11R6.3 and LessTif (config/sunos4.mk)
#   make solaris2   Solaris 7 and later (SPARC), gcc, CDE Motif
#   make solaris2gl the same, with OpenGL faces
#   make linux      build on the Linux dev host
#   make darwin     macOS dev host: no X, only edtest, edfuzz, eddrive
#   make test       build and run the unit tests (after a platform build)
#   make clean
#
# Portable make only (ARCHITECTURE section 13): suffix rules, explicit
# object lists, no GNU extensions.  A platform target glues
# config/<platform>.mk in front of config/rules.mk into build.mk and runs
# make on that, so not even "include" is needed.

SHELL = /bin/sh

all:
	@echo "usage: make <platform>"
	@echo "       platforms: hpux9 hpux9pex hpux9phigs hpux10 hpux10pex"
	@echo "                  hpux10gl hpux10phigs hpux11 hpux11gl"
	@echo "                  aix3 aix3gl aix3igl aix4 aix4gl aix4igl"
	@echo "                  aix53 aix53gl"
	@echo "                  irix4 irix4gl irix5 irix5gl"
	@echo "                  irix6 irix6gl irix6dist"
	@echo "                  sunos4 solaris2 solaris2gl"
	@echo "                  osf1 irix3 linux darwin"
	@echo "       make test          (after a platform build)"
	@echo "       make clean"

hpux9 hpux10 hpux11 aix3 aix4 aix53 irix4 irix5 irix6 osf1 sunos4 \
    solaris2 linux:
	cat config/$@.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

hpux9pex hpux10pex:
	cat config/`basename $@ pex`.mk config/pex.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

hpux10gl hpux11gl:
	cat config/`basename $@ gl`.mk config/hpgl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

hpux9phigs:
	cat config/hpux9.mk config/phigs9.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

hpux10phigs:
	cat config/hpux10.mk config/phigs.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

irix6gl:
	cat config/irix6.mk config/irixgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

irix6dist: irix6gl
	sh irix/dist.sh

irix4gl irix5gl:
	cat config/`basename $@ gl`.mk config/irisgl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

aix3gl aix4gl aix53gl:
	cat config/`basename $@ gl`.mk config/aixgl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

solaris2gl:
	cat config/solaris2.mk config/solgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

aix3igl aix4igl:
	cat config/`basename $@ igl`.mk config/aixigl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

irix3 darwin:
	cat config/$@.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk headless

test:
	@if [ ! -f build.mk ]; then echo "build a platform first: make hpux9"; exit 1; fi
	$(MAKE) -f build.mk test

clean:
	$(MAKE) -f config/rules.mk clean
	rm -f build.mk etchdown-*.tardist
