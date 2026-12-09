#!/usr/bin/env bash
# Newer Director revision through the unchanged module ABI (Phase 01R-E). QA/CI only.
#   director_newer_check.sh <newer_director_src (spikes/director_3d tree)> <build_dir> <work_dir>
# A: frozen baseline: PR #6 @ 1bb1044 engine + adapter as staged by the main build (full check)
# B: frozen adapter (bb3d_api v1) + newer engine dropped into the same package dir: the adapter must refuse it cleanly
# C: the SAME adapter source recompiled against the newer engine headers + newer engine: full check
#    (host, module ABI v1 and director.scene@1 unchanged; only the package-internal adapter is rebuilt)
# Director source is never modified. Output: one JSON line per case + a verdict line.
set -uo pipefail
NEW=$(cd "$1" && pwd); B=$(cd "$2" && pwd); W=$3
UF=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$W"; W=$(cd "$W" && pwd)
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) SO=.dll; ENG=director_3d.dll; EXE=.exe; PLAT="-lpsapi -lbcrypt";; *) SO=.so; ENG=libdirector_3d.so; EXE=; PLAT="-ldl -lpthread -lm";; esac
CHK=$B/stage/devtools/bbf_director_check$EXE
SCENE=$UF/_inputs/pr6_director_3d/scenes/01_talking_head.json
THIRD=${BBF_THIRD_INCLUDE:-$B/_deps_dl/include}
NEWREV=$(cat "$NEW/.commit" 2>/dev/null || echo unknown)
grep -m1 "define BB3D_API_VERSION" "$NEW/include/director_3d_api.h" | sed 's/^/newer engine: /'
grep -m1 "define BB3D_API_VERSION" "$UF/_inputs/pr6_director_3d/include/director_3d_api.h" | sed 's/^/frozen engine: /'

# newer engine, compiled unchanged from its revision (same flags as the main build)
mkdir -p "$W/eng"
gcc -std=c99 -O2 -shared -fvisibility=hidden -I"$NEW/src/core" -I"$THIRD" -DBB3D_BUILD_INFO="\"pr6-${NEWREV:0:7} via phase01r-e\"" \
  $( [ "$SO" = .so ] && echo -fPIC -D_POSIX_C_SOURCE=200809L ) \
  "$NEW/src/module/director_3d_module.c" "$NEW"/src/core/*.c -o "$W/eng/$ENG" -static-libgcc -lm $( [ "$SO" = .dll ] && echo -lpsapi ) || { echo '{"case":"build_newer_engine","ok":false}'; exit 1; }

# A: frozen baseline
rm -rf "$W/A" && mkdir -p "$W/A" && cp "$B/stage/module-binaries/bbf_director$SO" "$B/stage/module-binaries/$ENG" "$W/A/"
"$CHK" "$W/A" "$SCENE" "$W/out_A" frozen_1bb1044; A=$?

# B: frozen adapter + newer engine -> must be refused (exit 1 at step load, no crash)
rm -rf "$W/B" && mkdir -p "$W/B" && cp "$B/stage/module-binaries/bbf_director$SO" "$W/B/" && cp "$W/eng/$ENG" "$W/B/"
OUTB=$("$CHK" "$W/B" "$SCENE" "$W/out_B" frozen_adapter_newer_engine); RB=$?
echo "$OUTB"
BOK=0; if [ $RB = 1 ] && echo "$OUTB" | grep -q '"step":"load"' && echo "$OUTB" | grep -q 'another version'; then BOK=1; fi

# C: adapter source (unchanged) rebuilt against the newer headers
rm -rf "$W/C" && mkdir -p "$W/C" && cp "$W/eng/$ENG" "$W/C/"
gcc -std=c99 -O2 -shared -fvisibility=hidden -I"$UF/include" -I"$NEW/include" -I"$NEW/src/core" $( [ "$SO" = .so ] && echo -fPIC ) \
  "$UF/src/modules/director/bbf_director_module.c" "$B/libbbf_platform.a" -o "$W/C/bbf_director$SO" -static-libgcc $PLAT \
  && { "$CHK" "$W/C" "$SCENE" "$W/out_C" rebuilt_adapter_newer_engine; C=$?; } || { echo '{"case":"C","ok":false,"step":"adapter_build"}'; C=1; }

echo "{\"verdict\":{\"A_frozen_baseline\":$([ $A = 0 ] && echo true || echo false),\"B_frozen_adapter_refuses_newer_engine\":$([ $BOK = 1 ] && echo true || echo false),\"C_rebuilt_adapter_works_with_newer_engine\":$([ $C = 0 ] && echo true || echo false),\"newer_rev\":\"$NEWREV\"}}"
[ $A = 0 ] && [ $BOK = 1 ] && [ $C = 0 ]
