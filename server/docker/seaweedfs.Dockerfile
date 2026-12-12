# S3-compatible private object store for development/test: SeaweedFS 4.57 (Apache-2.0), pinned by SHA-256.
FROM debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e
ARG WEED_SHA256_AMD64=e20d33496bb982551add00186127794731c61933f49d50e3c37ffbc80853cee9
ARG WEED_SHA256_ARM64=3e6782a90b68980b074bff6c335fbd900c29ef0c511331a65f3579170daf04a8
ARG TARGETARCH
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl openssl && rm -rf /var/lib/apt/lists/* \
 && arch=${TARGETARCH:-amd64} && sum=$([ "$arch" = arm64 ] && echo $WEED_SHA256_ARM64 || echo $WEED_SHA256_AMD64) \
 && curl -fsSL -o /tmp/weed.tgz https://github.com/seaweedfs/seaweedfs/releases/download/4.57/linux_${arch}.tar.gz \
 && echo "$sum  /tmp/weed.tgz" | sha256sum -c - && tar -xzf /tmp/weed.tgz -C /usr/local/bin weed && rm /tmp/weed.tgz
COPY server/docker/s3.json /etc/seaweedfs/s3.json
COPY server/docker/seaweedfs-entrypoint.sh /usr/local/bin/seaweedfs-entrypoint.sh
ENTRYPOINT ["/bin/sh", "/usr/local/bin/seaweedfs-entrypoint.sh"]
