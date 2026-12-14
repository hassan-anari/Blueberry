#!/bin/sh
# Generates a development-only self-signed certificate (shared through the /tls volume) and serves S3 over TLS,
# because the contract requires https storage origins. Not a production configuration.
set -eu
mkdir -p /tls /data
if [ ! -f /tls/cert.pem ]; then
  openssl req -x509 -newkey rsa:2048 -nodes -keyout /tls/key.pem -out /tls/cert.pem -days 3650 -subj "/CN=objects" \
    -addext "subjectAltName=DNS:objects,DNS:localhost,IP:127.0.0.1" >/dev/null 2>&1
  chmod 644 /tls/cert.pem /tls/key.pem
fi
exec weed server -dir=/data -ip=127.0.0.1 -ip.bind=0.0.0.0 -master.port=19333 -volume.port=18080 -filer.port=18888 \
  -s3 -s3.port=18333 -s3.config=/etc/seaweedfs/s3.json -s3.cert.file=/tls/cert.pem -s3.key.file=/tls/key.pem \
  -volume.max=50 -master.volumeSizeLimitMB=64 -master.telemetry=false
