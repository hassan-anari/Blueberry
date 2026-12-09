#!/usr/bin/env bash
# Blueberry minimal FFmpeg (ADR-A04): pinned sources, LGPL, shared FFmpeg DLLs with every
# third-party dependency linked statically into them (no extra DLLs to ship or version).
#
#   build_ffmpeg.sh PREFIX [WORKDIR]
#
# Native: MSYS2 UCRT64 shell on Windows (what CI uses).
# Cross:  CROSS=x86_64-w64-mingw32 on Linux with mingw-w64 (sandbox validation only).
# Needs: git, gcc/g++, make, nasm, meson, ninja, cmake, pkg-config (pkgconf).
#
# The enabled component list is derived from spikes/native_media/src (see
# docs/phase01/agent-a/remediation/MINIMAL_FFMPEG_BUILD.md). Changing anything here changes
# the configuration hash used as the CI cache key (the workflow hashes this file + deps.lock).
set -euo pipefail

PREFIX=$(mkdir -p "$1" && cd "$1" && pwd)
WORK=${2:-$PWD/_ffbuild}
mkdir -p "$WORK"; WORK=$(cd "$WORK" && pwd)
if command -v cygpath >/dev/null 2>&1; then   # MSYS2: native tools (meson, pkgconf, gcc) want C:/... paths
  PREFIX=$(cygpath -m "$PREFIX"); WORK=$(cygpath -m "$WORK")
fi
HERE=$(cd "$(dirname "$0")" && pwd)
LOCK="$HERE/deps.lock"
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
CROSS=${CROSS:-}

export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig"
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
export CFLAGS="-O2 -I$PREFIX/include"
export CXXFLAGS="-O2 -I$PREFIX/include"
export LDFLAGS="-L$PREFIX/lib"

log() { printf '\n==== %s\n' "$*"; }

fetch() {   # name -> $WORK/src/name at the pinned commit
  local name=$1 line url tag commit
  line=$(grep "^$name|" "$LOCK")
  url=$(cut -d'|' -f2 <<<"$line"); tag=$(cut -d'|' -f3 <<<"$line"); commit=$(cut -d'|' -f4 <<<"$line")
  local dst="$WORK/src/$name"
  if [ ! -d "$dst/.git" ]; then
    mkdir -p "$WORK/src"
    if [ "$name" = amf ]; then   # headers only: sparse, blobless
      git clone -q --depth 1 --branch "$tag" --filter=blob:none --sparse "$url" "$dst"
      git -C "$dst" sparse-checkout set amf/public/include
    else
      git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" "$url" "$dst"
    fi
  fi
  local got; got=$(git -C "$dst" rev-parse HEAD)
  if [ "$got" != "$commit" ]; then echo "PIN MISMATCH $name: $got != $commit" >&2; exit 1; fi
  echo "$name $tag $commit" >> "$PREFIX/share/blueberry/SOURCES.txt"
}

MESON_CROSS=()
CMAKE_CROSS=()
if [ -n "$CROSS" ]; then
  cat > "$WORK/cross.ini" <<EOF
[binaries]
c = '$CROSS-gcc'
cpp = '$CROSS-g++'
ar = '$CROSS-ar'
strip = '$CROSS-strip'
windres = '$CROSS-windres'
pkg-config = 'pkg-config'
nasm = 'nasm'
[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
EOF
  MESON_CROSS=(--cross-file "$WORK/cross.ini")
  CMAKE_CROSS=(-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_C_COMPILER=$CROSS-gcc -DCMAKE_CXX_COMPILER=$CROSS-g++ -DCMAKE_RC_COMPILER=$CROSS-windres)
fi

meson_build() {   # name [meson options...]
  local name=$1; shift
  if [ -f "$PREFIX/share/blueberry/.built-$name" ]; then echo "(cached) $name"; return; fi
  log "$name (meson, static)"
  rm -rf "$WORK/b-$name"
  meson setup "$WORK/b-$name" "$WORK/src/$name" "${MESON_CROSS[@]}" --prefix="$PREFIX" --libdir=lib \
    --buildtype=release --default-library=static -Db_ndebug=true "$@" > "$WORK/meson-$name.log" 2>&1 || { tail -30 "$WORK/meson-$name.log"; exit 1; }
  ninja -C "$WORK/b-$name" -j"$JOBS" > "$WORK/ninja-$name.log" 2>&1 || { tail -40 "$WORK/ninja-$name.log"; exit 1; }
  ninja -C "$WORK/b-$name" install > /dev/null
  touch "$PREFIX/share/blueberry/.built-$name"
}

mkdir -p "$PREFIX/share/blueberry"
: > "$PREFIX/share/blueberry/SOURCES.txt"
for n in zlib freetype fribidi harfbuzz libass dav1d nv-codec-headers amf libvpl ffmpeg; do fetch "$n"; done

# ---- zlib (PNG encoder for golden-frame tests, compressed MOV headers)
log "zlib (static)"
rm -rf "$WORK/b-zlib"; cp -r "$WORK/src/zlib" "$WORK/b-zlib"
( cd "$WORK/b-zlib"
  if [ -n "$CROSS" ]; then make -s -f win32/Makefile.gcc PREFIX=$CROSS- libz.a -j"$JOBS"
  else make -s -f win32/Makefile.gcc libz.a -j"$JOBS"; fi
  mkdir -p "$PREFIX/lib/pkgconfig" "$PREFIX/include"
  cp libz.a "$PREFIX/lib/"; cp zlib.h zconf.h "$PREFIX/include/"
  printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: zlib\nDescription: zlib\nVersion: 1.3.1\nLibs: -L${libdir} -lz\nCflags: -I${includedir}\n' "$PREFIX" > "$PREFIX/lib/pkgconfig/zlib.pc" )

# ---- subtitle stack: FreeType + FriBidi + HarfBuzz + libass (Persian shaping/bidi), no system fonts
meson_build freetype -Dzlib=disabled -Dbzip2=disabled -Dpng=disabled -Dharfbuzz=disabled -Dbrotli=disabled -Dtests=disabled
meson_build fribidi -Ddocs=false -Dbin=false -Dtests=false
meson_build harfbuzz -Dglib=disabled -Dgobject=disabled -Dcairo=disabled -Dchafa=disabled -Dicu=disabled \
  -Dgraphite2=disabled -Dfreetype=enabled -Dgdi=disabled -Ddirectwrite=disabled -Dcoretext=disabled \
  -Dtests=disabled -Ddocs=disabled -Dutilities=disabled -Dintrospection=disabled -Dbenchmark=disabled
# libass: fonts come only from the app's subtitle_fonts/ folder (fontsdir); no fontconfig/DirectWrite scan.
meson_build libass -Dfontconfig=disabled -Ddirectwrite=disabled -Dcoretext=disabled -Dlibunibreak=disabled \
  -Drequire-system-font-provider=false -Dasm=enabled -Dtest=disabled -Dcompare=disabled -Dprofile=disabled -Dfuzz=disabled -Dcheckasm=disabled

# ---- AV1 software decode
meson_build dav1d -Denable_tools=false -Denable_tests=false -Denable_examples=false -Dlogging=false
# CPU H.264 export fallback = Windows Media Foundation software encoder (h264_mf, OS-licensed); a
# source-built OpenH264 is deliberately NOT included (ADR-A05 / DEPENDENCY_LICENSE_INVENTORY §3).

# ---- hardware encoder interfaces (headers / dispatcher only; vendor runtimes come with the GPU driver)
log "nv-codec-headers"
make -s -C "$WORK/src/nv-codec-headers" PREFIX="$PREFIX" install
log "AMF headers"
mkdir -p "$PREFIX/include/AMF"; cp -r "$WORK/src/amf/amf/public/include/." "$PREFIX/include/AMF/"
log "libvpl (static dispatcher)"
# MinGW fix (same as MSYS2's libvpl package): the MSVC<2005 shim redefines wcscpy_s/wcscat_s for any
# non-MSVC compiler (_MSC_VER undefined == 0) and breaks the UCRT headers. Idempotent source edit.
sed -i 's/^#if _MSC_VER < 1400/#if defined(_MSC_VER) \&\& _MSC_VER < 1400/' "$WORK/src/libvpl/libvpl/src/windows/mfx_dispatcher_defs.h"
grep -n "_MSC_VER < 1400" "$WORK/src/libvpl/libvpl/src/windows/mfx_dispatcher_defs.h"
rm -rf "$WORK/b-libvpl"
cmake -S "$WORK/src/libvpl" -B "$WORK/b-libvpl" -G Ninja "${CMAKE_CROSS[@]}" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DBUILD_TOOLS=OFF \
  -DBUILD_EXAMPLES=OFF -DINSTALL_EXAMPLES=OFF -DBUILD_TESTS=OFF -DINSTALL_DEV=ON > "$WORK/cmake-libvpl.log" 2>&1 || { tail -30 "$WORK/cmake-libvpl.log"; exit 1; }
cmake --build "$WORK/b-libvpl" -j"$JOBS" > "$WORK/build-libvpl.log" 2>&1 || { tail -40 "$WORK/build-libvpl.log"; exit 1; }
cmake --install "$WORK/b-libvpl" >/dev/null

# ---- FFmpeg
# Components: derived from the calls in src/media/bb_media.c, the lab and the regression fixtures.
FF_FLAGS=(
  --prefix="$PREFIX" --enable-shared --disable-static --disable-autodetect
  --disable-programs --disable-doc --disable-network --disable-avdevice --disable-debug
  --disable-everything
  # threads / Windows platform APIs (system DLLs only)
  --enable-w32threads --enable-d3d11va --enable-dxva2 --enable-mediafoundation
  # external libraries (all static inside the FFmpeg DLLs)
  --enable-zlib --enable-libass --enable-libfreetype --enable-libfribidi --enable-libharfbuzz
  --enable-libdav1d --enable-ffnvcodec --enable-nvenc --enable-amf --enable-libvpl
  # I/O
  --enable-protocol=file
  --enable-demuxer=mov,matroska,wav
  --enable-muxer=mp4
  # video decoders + parsers
  --enable-decoder=h264,hevc,vp8,vp9,libdav1d
  --enable-parser=h264,hevc,vp8,vp9,av1,aac,mpegaudio,opus,vorbis
  # audio decoders (phone/camera/web audio in MP4/MOV/MKV/WebM/WAV)
  --enable-decoder=aac,aac_latm,mp3float,opus,vorbis,flac,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_f32le,pcm_f64le
  # encoders: H.264 hardware (NVIDIA/AMD/Intel) + Media Foundation (hardware or Microsoft software MFT = CPU fallback), AAC, PNG (golden frames)
  --enable-encoder=h264_nvenc,h264_amf,h264_qsv,h264_mf,aac,png
  # hardware decode (D3D11VA first, DXVA2 for older drivers)
  --enable-hwaccel=h264_d3d11va,h264_d3d11va2,h264_dxva2,hevc_d3d11va,hevc_d3d11va2,hevc_dxva2,vp9_d3d11va,vp9_d3d11va2,vp9_dxva2,av1_d3d11va,av1_d3d11va2,av1_dxva2
  # bitstream filters used by demux/mux/decoders
  --enable-bsf=extract_extradata,aac_adtstoasc,h264_mp4toannexb,hevc_mp4toannexb,vp9_superframe_split,av1_frame_split
  # filters in graph_spec() (preview == export) + auto-inserted conversions
  --enable-filter=format,scale,pad,crop,setsar,transpose,hflip,vflip,ass,null,anull,aformat,aresample
  --pkg-config-flags=--static
  --extra-cflags="-I$PREFIX/include"
  --extra-ldflags="-L$PREFIX/lib -static-libgcc -static"
  --extra-libs="-lstdc++"
)
if [ -n "$CROSS" ]; then FF_FLAGS+=(--enable-cross-compile --cross-prefix="$CROSS-" --target-os=mingw32 --arch=x86_64 --pkg-config=pkg-config); fi

log "FFmpeg configure"
rm -rf "$WORK/b-ffmpeg"; mkdir -p "$WORK/b-ffmpeg"
( cd "$WORK/b-ffmpeg" && "$WORK/src/ffmpeg/configure" "${FF_FLAGS[@]}" > "$PREFIX/share/blueberry/configure_output.txt" 2>&1 ) || {
  tail -40 "$PREFIX/share/blueberry/configure_output.txt"; tail -60 "$WORK/b-ffmpeg/ffbuild/config.log"; exit 1; }
printf '%s\n' "${FF_FLAGS[@]}" | sed "s#$PREFIX#\$PREFIX#g" > "$PREFIX/share/blueberry/CONFIGURE_FLAGS.txt"
log "FFmpeg build"
make -s -C "$WORK/b-ffmpeg" -j"$JOBS"
make -s -C "$WORK/b-ffmpeg" install
# strip the shipped DLLs (symbols are not needed at run time; the import libs keep the exports)
STRIP=${CROSS:+$CROSS-}strip
for d in "$PREFIX"/bin/*.dll; do "$STRIP" --strip-unneeded "$d"; done
cp "$WORK/src/ffmpeg/COPYING.LGPLv2.1" "$PREFIX/share/blueberry/LICENSE-FFmpeg-LGPL-2.1.txt"
for n in freetype:LICENSE.TXT fribidi:COPYING harfbuzz:COPYING libass:COPYING dav1d:COPYING zlib:LICENSE libvpl:LICENSE amf:LICENSE.txt; do
  f="$WORK/src/${n%%:*}/${n#*:}"; [ -f "$f" ] && cp "$f" "$PREFIX/share/blueberry/LICENSE-${n%%:*}.txt" || true
done
sed -n '1,30p' "$WORK/src/nv-codec-headers/include/ffnvcodec/nvEncodeAPI.h" > "$PREFIX/share/blueberry/LICENSE-nv-codec-headers.txt"
ls -la "$PREFIX/bin"
log "done: $PREFIX"
