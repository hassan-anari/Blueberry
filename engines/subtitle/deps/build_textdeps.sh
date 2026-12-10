#!/usr/bin/env bash
# Static text stack for the subtitle@1 module and its engineering harness (I-SUBTITLE, PH06-I01).
#
#   build_textdeps.sh PREFIX [WORKDIR]
#
# Native: MSYS2 UCRT64 (CI). Pins: deps.lock (recovered from accepted PR #4 / PR #8). Configuration is the PR #8 text
# subset of spikes/subtitle_intelligence/ffmpeg/build_ffmpeg.sh, unchanged: static libraries, no system font provider,
# no glib/icu/graphite. One deviation: libass -Dasm=disabled (nasm is not in the locked toolchain; libass is used only
# by the engineering harness to validate ASS export, never linked into bb_subtitle.dll). The CI cache key hashes this
# file + deps.lock. Writes PREFIX/share/blueberry/SOURCES.txt.
set -euo pipefail
PREFIX=$(mkdir -p "$1" && cd "$1" && pwd)
WORK=${2:-$PWD/_textdeps}
mkdir -p "$WORK"; WORK=$(cd "$WORK" && pwd)
if command -v cygpath >/dev/null 2>&1; then PREFIX=$(cygpath -m "$PREFIX"); WORK=$(cygpath -m "$WORK"); fi
HERE=$(cd "$(dirname "$0")" && pwd)
LOCK="$HERE/deps.lock"
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
export CFLAGS="-O2 -I$PREFIX/include" CXXFLAGS="-O2 -I$PREFIX/include" LDFLAGS="-L$PREFIX/lib"
log() { printf '\n==== %s\n' "$*"; }
fetch() {
  local name=$1 line url tag commit lic dst got
  line=$(grep "^$name|" "$LOCK"); url=$(cut -d'|' -f2 <<<"$line"); tag=$(cut -d'|' -f3 <<<"$line")
  commit=$(cut -d'|' -f4 <<<"$line"); lic=$(cut -d'|' -f5 <<<"$line"); dst="$WORK/src/$name"
  if [ ! -d "$dst/.git" ]; then mkdir -p "$WORK/src"; git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" "$url" "$dst"; fi
  got=$(git -C "$dst" rev-parse HEAD)
  [ "$got" = "$commit" ] || { echo "PIN MISMATCH $name: $got != $commit" >&2; exit 1; }
  echo "$name|$tag|$commit|$lic" >> "$PREFIX/share/blueberry/SOURCES.txt"
}
meson_build() {
  local name=$1; shift
  if [ -f "$PREFIX/share/blueberry/.built-$name" ]; then echo "(cached) $name"; return; fi
  log "$name (meson, static)"; rm -rf "$WORK/b-$name"
  meson setup "$WORK/b-$name" "$WORK/src/$name" --prefix="$PREFIX" --libdir=lib --buildtype=release \
    --default-library=static -Db_ndebug=true "$@" > "$WORK/meson-$name.log" 2>&1 || { tail -30 "$WORK/meson-$name.log"; exit 1; }
  ninja -C "$WORK/b-$name" -j"$JOBS" > "$WORK/ninja-$name.log" 2>&1 || { tail -40 "$WORK/ninja-$name.log"; exit 1; }
  ninja -C "$WORK/b-$name" install > /dev/null
  touch "$PREFIX/share/blueberry/.built-$name"
}
mkdir -p "$PREFIX/share/blueberry" "$PREFIX/share/licenses"
: > "$PREFIX/share/blueberry/SOURCES.txt"
for n in zlib freetype fribidi harfbuzz libass; do fetch "$n"; done

log "zlib (static)"
if [ ! -f "$PREFIX/share/blueberry/.built-zlib" ]; then
  rm -rf "$WORK/b-zlib"; cp -r "$WORK/src/zlib" "$WORK/b-zlib"
  ( cd "$WORK/b-zlib"; make -s -f win32/Makefile.gcc libz.a -j"$JOBS"
    mkdir -p "$PREFIX/lib/pkgconfig" "$PREFIX/include"; cp libz.a "$PREFIX/lib/"; cp zlib.h zconf.h "$PREFIX/include/"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: zlib\nDescription: zlib\nVersion: 1.3.1\nLibs: -L${libdir} -lz\nCflags: -I${includedir}\n' "$PREFIX" > "$PREFIX/lib/pkgconfig/zlib.pc" )
  touch "$PREFIX/share/blueberry/.built-zlib"
fi
meson_build freetype -Dzlib=disabled -Dbzip2=disabled -Dpng=disabled -Dharfbuzz=disabled -Dbrotli=disabled -Dtests=disabled
meson_build fribidi -Ddocs=false -Dbin=false -Dtests=false
meson_build harfbuzz -Dglib=disabled -Dgobject=disabled -Dcairo=disabled -Dchafa=disabled -Dicu=disabled \
  -Dgraphite2=disabled -Dfreetype=enabled -Dgdi=disabled -Ddirectwrite=disabled -Dcoretext=disabled \
  -Dtests=disabled -Ddocs=disabled -Dutilities=disabled -Dintrospection=disabled -Dbenchmark=disabled
meson_build libass -Dfontconfig=disabled -Ddirectwrite=disabled -Dcoretext=disabled -Dlibunibreak=disabled \
  -Drequire-system-font-provider=false -Dasm=disabled -Dtest=disabled -Dcompare=disabled -Dprofile=disabled -Dfuzz=disabled -Dcheckasm=disabled

# license texts for the notices bundle (packaging/make_packages.py copies them)
cp "$WORK/src/zlib/LICENSE" "$PREFIX/share/licenses/zlib.txt"
cp "$WORK/src/freetype/LICENSE.TXT" "$PREFIX/share/licenses/freetype-LICENSE.txt"
cp "$WORK/src/freetype/docs/FTL.TXT" "$PREFIX/share/licenses/freetype-FTL.txt"
cp "$WORK/src/fribidi/COPYING" "$PREFIX/share/licenses/fribidi-COPYING-LGPL-2.1.txt"
cp "$WORK/src/harfbuzz/COPYING" "$PREFIX/share/licenses/harfbuzz-COPYING.txt"
cp "$WORK/src/libass/COPYING" "$PREFIX/share/licenses/libass-COPYING.txt"
cat "$PREFIX/share/blueberry/SOURCES.txt"
