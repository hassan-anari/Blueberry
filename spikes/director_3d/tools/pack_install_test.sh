#!/bin/bash
# Post-build asset-pack installation test (Phase 01R-B final pass, assignment §12). No rebuild, executables unchanged.
# usage: pack_install_test.sh <built_stage_dir> <pack_source_root> <out_dir>
#   pack_source_root holds bb.assets.interior/1.0.0 (the pack to install after the build)
# Exit 0 = every step passed. Writes <out_dir>/pack_install_test.txt (RESULT lines) and the renders.
set -u
STAGE=$1; SRC=$(cd "$2" && pwd); OUT=$3
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd); LOG="$OUT/pack_install_test.txt"; : > "$LOG"
T="$OUT/lab_copy"; rm -rf "$T"; cp -r "$STAGE" "$T"
EXT=""; [ -f "$T/d3dtool.exe" ] && EXT=".exe"
MODS="d3dtool$EXT d3dgpu$EXT"; for m in director_lab.exe director_3d.dll libdirector_3d.so; do [ -f "$T/$m" ] && MODS="$MODS $m"; done
fail=0
res() { echo "RESULT $1 $2 ${3:-}" | tee -a "$LOG"; [ "$2" = PASS ] || fail=1; }
hashes() { (cd "$T" && sha256sum $MODS); }
cd "$T"
SCENE=fixtures/asset_gallery/asset_gallery.json
hashes > "$OUT/hashes_before.txt"; cat "$OUT/hashes_before.txt" >> "$LOG"

# 1-3: baseline resources only (core material pack)
./d3dtool$EXT --packs-file=packs/INSTALLED pack-refs $SCENE > "$OUT/refs_baseline.txt" 2>&1; rc=$?
[ $rc -eq 3 ] && grep -q "12 references, 12 unresolved" "$OUT/refs_baseline.txt" && res baseline_unresolved PASS "exit $rc, 12/12 unresolved before install" || res baseline_unresolved FAIL "exit $rc"
./d3dtool$EXT --packs-file=packs/INSTALLED overview $SCENE "$OUT/gallery_before_install.png" persp 1280 720 > /dev/null 2>&1; rc=$?
[ $rc -eq 0 ] && res render_without_pack PASS "placeholders rendered, exit 0" || res render_without_pack FAIL "exit $rc"

# 4: install = copy the pack folder + one line in packs/INSTALLED (dependency bb.materials.core@1.0.0 is listed first)
mkdir -p packs/bb.assets.interior && cp -r "$SRC/bb.assets.interior/1.0.0" packs/bb.assets.interior/1.0.0
echo "packs/bb.assets.interior/1.0.0" >> packs/INSTALLED

# 5-6: refresh resolution (a new process / reopening Director re-reads packs/INSTALLED) and render with the new pack
./d3dtool$EXT --packs-file=packs/INSTALLED pack-refs $SCENE > "$OUT/refs_installed.txt" 2>&1; rc=$?
[ $rc -eq 0 ] && grep -q "12 references, 0 unresolved" "$OUT/refs_installed.txt" && res installed_resolved PASS "exit 0, 12/12 resolved to bb.assets.interior@1.0.0" || res installed_resolved FAIL "exit $rc"
./d3dtool$EXT --packs-file=packs/INSTALLED overview $SCENE "$OUT/gallery_after_install.png" persp 1280 720 > /dev/null 2>&1; rc=$?
[ $rc -eq 0 ] && [ -s "$OUT/gallery_after_install.png" ] && res render_with_pack PASS "exit 0" || res render_with_pack FAIL "exit $rc"

# 7-8: save + reopen keeps the exact versioned references
./d3dtool$EXT reframe $SCENE "$OUT/gallery_saved.json" > /dev/null 2>&1
a=$(grep -o '"pack:[a-z0-9_-]*@[0-9.]*"' $SCENE | sort); b=$(grep -o '"pack:[a-z0-9_-]*@[0-9.]*"' "$OUT/gallery_saved.json" | sort)
./d3dtool$EXT --packs-file=packs/INSTALLED pack-refs "$OUT/gallery_saved.json" > "$OUT/refs_saved.txt" 2>&1; rc=$?
[ -n "$a" ] && [ "$a" = "$b" ] && [ $rc -eq 0 ] && res save_reopen_versions PASS "$(echo "$a" | wc -l) exact pack:<model>@<version> references preserved and resolved" || res save_reopen_versions FAIL "exit $rc"

# 9: optional pack missing again -> graceful (placeholders, explicit reason, exit 3, render still works)
grep -v "bb.assets.interior" packs/INSTALLED > packs/INSTALLED.tmp && mv packs/INSTALLED.tmp packs/INSTALLED
./d3dtool$EXT --packs-file=packs/INSTALLED pack-refs "$OUT/gallery_saved.json" > "$OUT/refs_missing.txt" 2>&1; rc=$?
./d3dtool$EXT --packs-file=packs/INSTALLED overview "$OUT/gallery_saved.json" "$OUT/gallery_pack_missing.png" persp 1280 720 > /dev/null 2>&1; rc2=$?
[ $rc -eq 3 ] && [ $rc2 -eq 0 ] && res missing_pack_graceful PASS "pack-refs exit 3 with reasons, render exit 0 (placeholders)" || res missing_pack_graceful FAIL "pack-refs $rc render $rc2"
# a pack listed before its dependency is refused with a reason, the base pack keeps working
printf 'packs/bb.assets.interior/1.0.0\npacks/bb.materials.core/1.0.0\n' > packs/INSTALLED.order
./d3dtool$EXT --packs-file=packs/INSTALLED.order pack-refs $SCENE > "$OUT/refs_bad_order.txt" 2>&1; rc=$?
grep -q "needs bb.materials.core@1.0.0" "$OUT/refs_bad_order.txt" && [ $rc -eq 3 ] && res dependency_order_refused PASS "reason logged, exit 3" || res dependency_order_refused FAIL "exit $rc"
rm -f packs/INSTALLED.order

# 10: executables / modules unchanged
hashes > "$OUT/hashes_after.txt"
[ "$(cat "$OUT/hashes_before.txt")" = "$(cat "$OUT/hashes_after.txt")" ] && res binaries_unchanged PASS "$(echo $MODS | wc -w) files, SHA-256 identical" || res binaries_unchanged FAIL "hash changed"
cd - > /dev/null; rm -rf "$T"
echo "SUMMARY pack_install $([ $fail -eq 0 ] && echo PASS || echo FAIL)" | tee -a "$LOG"
exit $fail
