#!/bin/sh
# builds blobattack.prg and blobattack.d64 with Oscar64 (https://github.com/drmortalwombat/oscar64)
# set OSCAR64 to the compiler if it is not on the PATH
OSCAR64=${OSCAR64:-oscar64}
cd "$(dirname "$0")/src" || exit 1
"$OSCAR64" -n -O2 -o=../blobattack.prg -d64=../blobattack.d64 blobattack.c
