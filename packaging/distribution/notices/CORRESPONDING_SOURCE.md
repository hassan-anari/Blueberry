# Corresponding source manifest (DRAFT — PH09-PKG-I01)

Prepared from the pins of the accepted package identities. Nothing here has been archived, uploaded or published.
Building the archives is a **preparation step for the private archive (DUR-3 #98)**; hosting the source for recipients
is an owner decision (`docs/development/phase09/package-distribution/OWNER_DECISIONS.md`, D-SRC).

## 1. `runtime.ffmpeg-min` 8.1.4-bb.4 (LGPL-2.1-or-later as a whole library set)

The DLLs are FFmpeg n8.1.4 plus statically included libraries. The corresponding source is all of the following.

| Component | Repository | Tag | Commit | Licence |
|---|---|---|---|---|
| FFmpeg | https://github.com/FFmpeg/FFmpeg.git | n8.1.4 | b591b1fc0f69af869a2462963b96ef8aeeb456b6 | LGPL-2.1-or-later |
| zlib | https://github.com/madler/zlib.git | v1.3.1 | 51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf | Zlib |
| FreeType | https://github.com/freetype/freetype.git | VER-2-14-3 | 0a0221a1347e2f1e07c395263540026e9a0aa7c7 | FTL |
| GNU FriBidi | https://github.com/fribidi/fribidi.git | v1.0.16 | 68162babff4f39c4e2dc164a5e825af93bda9983 | LGPL-2.1-or-later |
| HarfBuzz | https://github.com/harfbuzz/harfbuzz.git | 11.5.1 | 7497c4147469fd4102a7229222586ad5c743c5a1 | MIT |
| libass | https://github.com/libass/libass.git | 0.17.4 | bbb3c7f1570a4a021e52683f3fbdf74fe492ae84 | ISC |
| dav1d | https://github.com/videolan/dav1d.git | 1.5.3 | b546257f770768b2c88258c533da38b91a06f737 | BSD-2-Clause |
| nv-codec-headers | https://github.com/FFmpeg/nv-codec-headers.git | n12.2.72.0 | c69278340ab1d5559c7d7bf0edf615dc33ddbba7 | MIT |
| AMF headers | https://github.com/GPUOpen-LibrariesAndSDKs/AMF.git | v1.5.0 | afed28d37aca1938da2eedc50599bb3535a987ec | MIT |
| libvpl | https://github.com/intel/libvpl.git | v2.15.0 | c45b5d786bf7cdabbe49ff1bab78693ad78feb78 | MIT |
| Build scripts | https://github.com/hassan-anari/Blueberry | — | 63c67513b0228d5a85bdbc7ff26d5acf16feb55e (`engines/media/ffmpeg/build_ffmpeg.sh`, `deps.lock`) | — |
| Re-issue script | https://github.com/hassan-anari/Blueberry | — | cc34052a5c1b6e07d7f718be12a8f1acde5d6732 (`integrations/media_asr/packaging/reissue_media.py`) | — |
| Configure flags | inside the package: `licenses/CONFIGURE_FLAGS.txt` | — | — | — |

Source = `engines/media/ffmpeg/deps.lock` at the baseline (byte-identical to PR #4 `0aa0039`). Toolchain: MSYS2 UCRT64 per
`tools/ci/msys2-ucrt64.lock` (GCC runtime is under the GCC Runtime Library Exception; no source obligation for it).

## 2. `module.asr` 1.1.0 (GPL-3.0-or-later as a whole)

| Component | Location | Revision |
|---|---|---|
| Blueberry ASR module + build | https://github.com/hassan-anari/Blueberry `engines/asr/` (incl. `Cargo.toml`, `Cargo.lock`, `packaging/`) | 3ed2ee578afb430edf7382e5d774ff523a6a0c23 |
| tinyasr (unmodified, sparse fetch) | https://github.com/dkaraush/tinyasr | 70dc7786290e6481693242ab9f296b6e446576e1 |
| Statically linked crates | crates.io, exact versions from `engines/asr/Cargo.lock` @ 3ed2ee57 | `cargo vendor --locked` output |
| Rust standard library | rustc 1.100.1 (MIT OR Apache-2.0) | toolchain pin in the ASR workflow |

## 3. `bb.subtitle` 1.1.0 — FriBidi (LGPL-2.1-or-later), for the archive only
FriBidi v1.0.16 `68162babff4f39c4e2dc164a5e825af93bda9983` + Blueberry `engines/subtitle/` @ `5a83c716fcfbb142a3f01d8df75b3754bb35872c`
(`deps/build_textdeps.sh`, `deps/deps.lock`). Providing source does **not** satisfy LGPL §6 relinking for this static build (RS-5).

## 4. Deterministic archive procedure (to run only inside the approved private archive workflow)

    git clone --filter=blob:none <repo> src && git -C src checkout --detach <commit>
    test "$(git -C src rev-parse HEAD)" = "<commit>"               # fail closed on mismatch
    git -C src archive --format=tar --prefix=<name>-<tag>/ <commit> | gzip -n -9 > <name>-<tag>-<commit12>.tar.gz
    sha256sum <name>-<tag>-<commit12>.tar.gz >> SOURCE-SHA256SUMS.txt
    # Rust crates for module.asr (at 3ed2ee57, engines/asr):
    cargo vendor --locked --versioned-dirs vendor && tar --sort=name --mtime=@0 --owner=0 --group=0 -cf - vendor | gzip -n -9 > module.asr-1.1.0-crates.tar.gz

Record each archive's SHA-256 next to the binary identity it corresponds to. These archives contain no model weights.
