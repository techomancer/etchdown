#!/bin/sh
# irix/dist.sh - the IRIX inst package,
# etchdown-irix-6.5-<version>.tardist, from the etchdown built here
# ("make irix6dist" runs it after "make irix6gl").  IRIX 6 only: strip,
# tag and gendist are IRIX's.
#
# It installs /usr/bin/etchdown (tagged 0x45544348, "ETCH"), its
# desktop icon (etchdown.ftr, etchdown.fti, made from etchdown.svg) and
# an entry on the Icon Catalog's Applications page.  The inst version is
# ED_VERSION as a number: 0.0.7 is 7, 1.2.3 is 10203.
#
# The files are staged in $TMPDIR (/usr/tmp), not here: strip loses
# the file it rewrites on an NFS mount.
set -e
V=`sed -n 's/^#define ED_VERSION "\(.*\)"$/\1/p' src/port/ed_port.h`
N=`echo $V | awk -F. '{ print $1 * 10000 + $2 * 100 + $3 }'`
T=`pwd`
D=${TMPDIR:-/usr/tmp}/etchdown-dist.$$
trap 'rm -rf $D' 0
rm -rf $D
mkdir -p $D/root/usr/bin $D/root/usr/lib/filetype/local/iconlib $D/out
cp etchdown $D/root/usr/bin/etchdown
strip $D/root/usr/bin/etchdown
/usr/sbin/tag 0x45544348 $D/root/usr/bin/etchdown
cp irix/etchdown.ftr $D/root/usr/lib/filetype/local/etchdown.ftr
cp irix/etchdown.fti $D/root/usr/lib/filetype/local/iconlib/etchdown.fti
sed "s/VERSION/$N/g" irix/etchdown.spec > $D/etchdown.spec
sort -k 5,6 irix/etchdown.idb -o $D/etchdown.idb
/usr/sbin/gendist -sbase $D/root -idb $D/etchdown.idb \
    -spec $D/etchdown.spec -dist $D/out
(cd $D/out && tar cf $T/etchdown-irix-6.5-$V.tardist *)
echo "etchdown-irix-6.5-$V.tardist (inst version $N)"
