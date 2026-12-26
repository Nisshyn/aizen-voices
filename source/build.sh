#!/bin/sh
# needs mingw-w64 and Opus 1.5.2 built as libopus.a for both
cd "$(dirname "$0")"; O=${OPUS:-/tmp/opus}
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -shared -s -static -Wl,--no-insert-timestamp -I$O/include -o gmsv_fhvoice_win64.dll fhvoice.c $O/bw/libopus.a
i686-w64-mingw32-gcc -O2 -Wall -Wextra -msse2 -mfpmath=sse -mstackrealign -shared -s -static -Wl,--kill-at -Wl,--no-insert-timestamp -I$O/include -o gmsv_fhvoice_win32.dll fhvoice.c $O/bw32/libopus.a
