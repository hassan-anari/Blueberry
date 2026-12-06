#!/usr/bin/env bash
# Ed25519 interoperability check (QA only): signatures made by bbf_pack (Monocypher 4.0.2 crypto_ed25519_*, RFC 8032
# Ed25519, pure, no prehash, message = exact file bytes) must verify with an independent implementation (OpenSSL
# pkeyutl), and a signature made by OpenSSL must verify with bbf_pack. Also checks a one-byte tamper is rejected.
#   ed25519_interop.sh <bbf_pack> <fixtures_dir>
set -euo pipefail
hex2bin() { python -c 'import sys,binascii;sys.stdout.buffer.write(binascii.unhexlify(sys.stdin.read().strip()))' 2>/dev/null || python3 -c 'import sys,binascii;sys.stdout.buffer.write(binascii.unhexlify(sys.stdin.read().strip()))'; }
bin2hex() { python -c 'import sys,binascii;print(binascii.hexlify(sys.stdin.buffer.read()).decode())' 2>/dev/null || python3 -c 'import sys,binascii;print(binascii.hexlify(sys.stdin.buffer.read()).decode())'; }
PACK=$1; FX=$2; T=$(mktemp -d)
pub_der() { printf '302a300506032b6570032100%s' "$1" | hex2bin > "$2"; }   # SubjectPublicKeyInfo for a raw Ed25519 key
ROOTPUB=$("$PACK" pub "$FX/keys/dev-root.seed")
pub_der "$ROOTPUB" "$T/pub.der"
n=0; ok=0
for f in "$FX/repo/catalog.json" $(ls "$FX"/repo/pkgs/*.manifest.json | head -5); do
  kid=$(sed -n 's/.*"key_id":"\([^"]*\)".*/\1/p' "$f.sig")
  [ "$kid" = bb-dev-root-1 ] || continue
  sed -n 's/.*"sig":"\([0-9a-f]*\)".*/\1/p' "$f.sig" | hex2bin > "$T/sig.bin"
  n=$((n+1))
  if openssl pkeyutl -verify -pubin -inkey "$T/pub.der" -keyform DER -rawin -in "$f" -sigfile "$T/sig.bin" >/dev/null 2>&1; then ok=$((ok+1)); echo "openssl verifies bbf_pack signature: $(basename "$f")"; else echo "FAIL openssl rejected $(basename "$f")"; fi
done
# tamper
cp "$FX/repo/catalog.json" "$T/tampered.json"; printf ' ' >> "$T/tampered.json"
sed -n 's/.*"sig":"\([0-9a-f]*\)".*/\1/p' "$FX/repo/catalog.json.sig" | hex2bin > "$T/sig.bin"
if openssl pkeyutl -verify -pubin -inkey "$T/pub.der" -keyform DER -rawin -in "$T/tampered.json" -sigfile "$T/sig.bin" >/dev/null 2>&1; then TAMPER=accepted; else TAMPER=rejected; fi
echo "tampered catalogue with original signature: openssl $TAMPER"
# reverse direction: OpenSSL key + signature verified by bbf_pack
openssl genpkey -algorithm ed25519 -out "$T/k.pem" 2>/dev/null
OPUB=$(openssl pkey -in "$T/k.pem" -pubout -outform DER | tail -c 32 | bin2hex)
echo "hello blueberry" > "$T/m.txt"
openssl pkeyutl -sign -inkey "$T/k.pem" -rawin -in "$T/m.txt" -out "$T/m.sig"
printf '{"key_id":"openssl","alg":"ed25519","sig":"%s"}' "$(bin2hex < "$T/m.sig")" > "$T/m.txt.sig"
REV=$("$PACK" verify "$OPUB" "$T/m.txt")
echo "bbf_pack verifies OpenSSL signature: $REV"
echo "{\"openssl\":\"$(openssl version | tr -d '"')\",\"bbf_signed_checked\":$n,\"openssl_verified\":$ok,\"tamper\":\"$TAMPER\",\"reverse\":\"$REV\"}"
rm -rf "$T"
[ "$n" -gt 0 ] && [ "$ok" = "$n" ] && [ "$TAMPER" = rejected ] && [ "$REV" = OK ]
