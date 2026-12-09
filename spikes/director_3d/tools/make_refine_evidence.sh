#!/bin/sh
# Controlled A0 / A1 / B0 / B1 renders (identical layout, transforms, camera framing, resolution; no editor overlays).
# usage: make_refine_evidence.sh <stage_dir> <gpu_backend_lib|-> <packs_dir> <out_dir>
set -e
S=$1; G=$2; PK=$3; O=$4
# native Windows tools do not translate MSYS paths inside a comma list: pass Windows-style (C:/...) paths
if command -v cygpath > /dev/null 2>&1; then PK=$(cygpath -m "$PK"); O=$(cygpath -m "$O"); fi
M="$PK/bb.materials.core/1.0.0,$PK/bb.assets.interior/1.0.0"
mkdir -p "$O"; cd "$S"
# both packs must be active, otherwise A1/B1 would silently lack the curated model substitution
./d3dtool --materials=$M pack-refs fixtures/asset_gallery/asset_gallery.json > "$O/packs_check.txt" 2>&1 || { cat "$O/packs_check.txt"; echo "packs not active: $M"; exit 1; }
for L in owner_01_home_office owner_02_coffee_shop owner_03_clothing_boutique; do
  P=locations/$L.plan.json; SH=$(./d3dtool validate $P >/dev/null 2>&1; echo 0)
  mkdir -p "$O/A0" "$O/A1" "$O/B0" "$O/B1"
  for v in persp iso; do
    ./d3dtool --quality --clean overview $P "$O/A0/${L}_$v.png" $v 1280 720 0 > /dev/null
    ./d3dtool --quality --clean --materials=$M overview $P "$O/A1/${L}_$v.png" $v 1280 720 0 > /dev/null 2>&1
  done
  ./d3dtool --quality --no-guides render $P 0 0 "$O/A0/${L}_shot.png" 960 > /dev/null
  ./d3dtool --quality --no-guides --materials=$M render $P 0 0 "$O/A1/${L}_shot.png" 960 > /dev/null 2>&1
  if [ "$G" != "-" ]; then
    ./d3dgpu views "$G" $P "$O/_b0_$L" > "$O/B0/${L}_log.txt" 2>&1 || true
    ./d3dgpu views "$G" $P "$O/_b1_$L" --materials=$M > "$O/B1/${L}_log.txt" 2>&1 || true
    for v in persp iso shot; do
      [ -f "$O/_b0_$L/gpu_$v.png" ] && cp "$O/_b0_$L/gpu_$v.png" "$O/B0/${L}_$v.png"
      [ -f "$O/_b1_$L/gpu_$v.png" ] && cp "$O/_b1_$L/gpu_$v.png" "$O/B1/${L}_$v.png"
    done
    rm -rf "$O/_b0_$L" "$O/_b1_$L"
  fi
done
# curated-model gallery (EVALUATION scene, not an owner location): every model of bb.assets.interior via pack: references
mkdir -p "$O/gallery"
./d3dtool --quality --clean --materials=$M overview fixtures/asset_gallery/asset_gallery.json "$O/gallery/gallery_A1_cpu_persp.png" persp 1280 720 0 > /dev/null 2>&1
./d3dtool --quality --clean --materials=$M overview fixtures/asset_gallery/asset_gallery.json "$O/gallery/gallery_A1_cpu_iso.png" iso 1280 720 0 > /dev/null 2>&1
if [ "$G" != "-" ]; then
  ./d3dgpu views "$G" fixtures/asset_gallery/asset_gallery.json "$O/_gal" --materials=$M > "$O/gallery/gallery_B1_log.txt" 2>&1 || true
  for v in persp iso; do [ -f "$O/_gal/gpu_$v.png" ] && cp "$O/_gal/gpu_$v.png" "$O/gallery/gallery_B1_gpu_$v.png"; done
  rm -rf "$O/_gal"
fi
