Licence texts for toolchain runtime code linked statically into the shipped DLLs (PH06-G02 R6 / QA D6).

runtime.ffmpeg-min: avcodec-62.dll, avutil-60.dll (and the other FFmpeg DLLs) are linked with
  --extra-ldflags="-static-libgcc -static" --extra-libs="-lstdc++" (engines/media/ffmpeg/build_ffmpeg.sh), so they
  contain parts of
    * libstdc++ and libgcc (GCC, MSYS2 UCRT64 toolchain; version in the CI evidence toolchain.txt):
      GPL-3.0 with the GCC Runtime Library Exception 3.1 -> LICENSE-GPL-3.0.txt + LICENSE-GCC-RUNTIME-EXCEPTION-3.1.txt.
      The exception permits distributing the combined work under terms of choice because it is produced by an
      Eligible Compilation Process (unmodified GCC, no GPL-incompatible plug-ins).
    * mingw-w64 winpthreads (static libwinpthread): MIT-style / BSD-style notice, which must be reproduced in the
      distribution -> LICENSE-mingw-w64-winpthreads.txt.
  The mingw-w64 CRT start-up objects and import libraries are under the mingw-w64 public-domain / ZPL-style terms
  (no notice obligation beyond the above).
module.media: bb_media.dll is linked with -static-libgcc -> libgcc parts (GPL-3.0 + GCC Runtime Library Exception).

Provenance of the texts (fetched 2026-12-09, verbatim):
  LICENSE-GCC-RUNTIME-EXCEPTION-3.1.txt  https://github.com/gcc-mirror/gcc/blob/master/COPYING.RUNTIME
      sha256 9d6b43ce4d8de0c878bf16b54d8e7a10d9bd42b75178153e3af6a815bdc90f74
  LICENSE-GPL-3.0.txt                    https://github.com/gcc-mirror/gcc/blob/master/COPYING3
      sha256 8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903
  LICENSE-mingw-w64-winpthreads.txt      https://github.com/mingw-w64/mingw-w64/blob/master/mingw-w64-libraries/winpthreads/COPYING
      sha256 63263614cdd29f2f93cba85e992f041b31f9fc7b4033692f31269489a8a1b177
Engineering inventory only; not a legal release approval.
