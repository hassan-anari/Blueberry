#!/usr/bin/env bash
# PH03-CR002-QA01 bounded N-12 comparison runner (protocol: PROTOCOL.md in this directory, fixed before any run).
# usage: run_n12_compare.sh <baseline_exe> <candidate_exe> <K> <outdir> <stratum> [cpu_list for taskset]
# Runs K ABBA-ordered pairs once each; never repeats, discards or replaces a run. Writes <outdir>/<stratum>/runs.csv + logs.
set -u
B="$1"; C="$2"; K="$3"; S="$5"; OUT="$4/$5"; CPUS="${6:-}"
mkdir -p "$OUT"
echo "stratum,run,pair,arm,exit,wall_s,ok,busy,refused,bad,ready_while_other_active,pkg_ops,safety_ok,live_ok,harness,failed_checks" > "$OUT/runs.csv"
n=0
field() { echo "$2" | sed -nE "s/.*(^|[ |:])$1=(-?[0-9]+).*/\2/p" | head -1; }
one() {  # arm exe pair
  local arm="$1" exe="$2" pair="$3" log t0 t1 rc line host ok busy ref bad mism ops safety live harness fails pfx=""
  n=$((n+1)); log="$OUT/run$(printf %02d $n)_$arm.log"
  [ -n "$CPUS" ] && pfx="taskset -c $CPUS"
  t0=$(date +%s.%N)
  ( cd "$(dirname "$exe")" && $pfx timeout 300 "$exe" ) > "$log" 2>&1; rc=$?
  t1=$(date +%s.%N)
  line=$(grep -m1 "^N12-C host:" "$log" || true)
  host=${line%%|*}
  ok=$(field ok "$host"); busy=$(field busy "$host"); ref=$(field refused "$host"); bad=$(field bad "$host")
  mism=$(field ready_while_other_active "$host"); ops=$(field ops "${line#*|}")
  harness=OK
  [ -z "$line" ] && harness=NO-MARKER
  if [ $rc -eq 124 ]; then harness=TIMEOUT; elif [ $rc -gt 128 ] || [ $rc -eq 3221225477 ] || [ $rc -eq 5 -a -z "$line" ]; then harness=CRASH; fi
  if [ -z "$line" ]; then safety=NA; live=NA
  else
    if [ "${bad:-x}" = 0 ] && [ "${mism:-x}" = 0 ]; then safety=1; else safety=0; fi
    if [ "${ok:-0}" -gt 0 ]; then live=1; else live=0; fi
  fi
  fails=$(grep -oE "QA-FAIL [^ ]+ .*" "$log" | sed "s/QA-FAIL //" | sed "s/.*qa_e03_n12.c:/L/" | tr '\n' ';' | tr ',' ' ' | head -c 300)
  printf "%s,%d,%d,%s,%d,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n" "$S" $n "$pair" "$arm" $rc "$(awk -v a="$t0" -v b="$t1" 'BEGIN{printf "%.2f", b-a}')" \
    "${ok:-}" "${busy:-}" "${ref:-}" "${bad:-}" "${mism:-}" "${ops:-}" "$safety" "$live" "$harness" "$fails" >> "$OUT/runs.csv"
}
for p in $(seq 1 "$K"); do
  if [ $((p % 2)) -eq 1 ]; then one B "$B" $p; one C "$C" $p; else one C "$C" $p; one B "$B" $p; fi
done
cat "$OUT/runs.csv"
