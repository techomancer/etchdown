#!/bin/sh
# drive.sh - run every eddrive script in tests/drive; stop at a failure.
n=0
for f in tests/drive/*.eds; do
    if ./eddrive -q $f; then
        n=`expr $n + 1`
    else
        echo "drive: $f failed"
        exit 1
    fi
done
echo "drive: $n scripts passed"
