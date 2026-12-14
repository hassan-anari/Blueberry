# Minimal FFmpeg runtime — provenance

`build_ffmpeg.sh` and `deps.lock` are byte-identical copies of PR #4
`spikes/native_media/ffmpeg/{build_ffmpeg.sh,deps.lock}` at `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a` (the owner-frozen
minimal LGPL-2.1-or-later FFmpeg n8.1.4 foundation, DD-005 / F04). They are kept unchanged so the shared runtime is the
same six-DLL build the owner trialled; comments inside still name the PR #4 paths. Any change to either file is a
dependency change (new runtime package version) and changes the CI cache key.
