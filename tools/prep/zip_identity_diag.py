#!/usr/bin/env python3
"""PRV-R09-D01 — digest-only identity diagnostic for the ASR package archive (no content is printed, nothing is written).

    zip_identity_diag.py [--fixture]          rebuild the fixture ASR archive with THIS interpreter and print its identity
    zip_identity_diag.py --archive FILE       print the identity of an existing archive

Prints: interpreter, zlib compile/runtime version (and zlib-ng when present), the archive SHA-256 and size, then for
every member in archive order: name, create_system, create/extract version, flag bits, compress type, date_time,
external_attr, CRC-32, sizes and the SHA-256 of the raw compressed member bytes. Two runs are compared line by line:
the first differing field names the layer (interpreter zipfile metadata, member order, or the deflate stream).
"""
import argparse, hashlib, io, os, platform, struct, sys, zipfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))


def identity(arch):
    out = [f"python {sys.version.split()[0]} {platform.system()} {platform.machine()} impl={sys.implementation.name}",
           f"zlib compile={zlib.ZLIB_VERSION} runtime={getattr(zlib, 'ZLIB_RUNTIME_VERSION', '?')} "
           f"zlib-ng={getattr(zlib, 'ZLIBNG_VERSION', 'no')}",
           f"archive sha256={hashlib.sha256(arch).hexdigest()} bytes={len(arch)}"]
    z = zipfile.ZipFile(io.BytesIO(arch))
    for i in z.infolist():
        o = i.header_offset
        n, e = struct.unpack("<HH", arch[o + 26:o + 30])
        raw = arch[o + 30 + n + e:o + 30 + n + e + i.compress_size]
        out.append(f"member {i.filename} sys={i.create_system} cv={i.create_version} ev={i.extract_version} "
                   f"flags={i.flag_bits:#06x} ct={i.compress_type} dt={i.date_time} ea={i.external_attr:#010x} "
                   f"crc={i.CRC:08x} csize={i.compress_size} usize={i.file_size} raw_sha256={hashlib.sha256(raw).hexdigest()}")
    return out


def fixture_archive():
    import tempfile
    sys.path.insert(0, os.path.join(ROOT, "engines", "asr", "packaging"))
    sys.path.insert(0, HERE)
    import make_packages as mp  # noqa: E402
    import gen_prep_recipes as g  # noqa: E402
    with tempfile.TemporaryDirectory() as d:
        return g.fixture_asr_archive(mp, d, g.FIXTURE_PROBE_BASE_URL)[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--archive")
    ap.add_argument("--fixture", action="store_true")
    a = ap.parse_args()
    arch = open(a.archive, "rb").read() if a.archive else fixture_archive()
    print("\n".join(identity(arch)))


if __name__ == "__main__":
    main()
