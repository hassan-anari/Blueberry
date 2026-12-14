#!/usr/bin/env python3
"""TMP-09 (ACCEPTANCE_MATRIX, CR-002 I01): static import check for engine modules.

A signed engine module must not import the process-wide library-loading or search-path APIs: the host alone maps
runtime libraries under a lease (RUNTIME_TRUST, OD-2). This checker reads the binary's own import tables (PE import
directory on Windows, undefined dynamic symbols on ELF) without any external tool and fails when a forbidden symbol is
imported, unless an owner exception names it (--allow SYMBOL, recorded with the OD that grants it).

Forbidden: LoadLibraryA/W, LoadLibraryExA/W, LoadPackagedLibrary, AddDllDirectory, SetDllDirectoryA/W,
SetDefaultDllDirectories, dlopen, dlmopen.

Usage: check_engine_imports.py [--allow SYM]... [--expect-flagged] <binary>...
Exit 0 when every binary is clean (or, with --expect-flagged, when every binary IS flagged: the self-test that the
checker sees a real import). Prints one line per binary: engine_imports=<clean|flagged> <file> [symbols]."""
import struct, sys

FORBIDDEN = {"LoadLibraryA", "LoadLibraryW", "LoadLibraryExA", "LoadLibraryExW", "LoadPackagedLibrary", "AddDllDirectory",
             "SetDllDirectoryA", "SetDllDirectoryW", "SetDefaultDllDirectories", "dlopen", "dlmopen"}


def pe_imports(b):
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    if b[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE image")
    nsec, = struct.unpack_from("<H", b, pe + 6)
    optsz, = struct.unpack_from("<H", b, pe + 20)
    opt = pe + 24
    magic, = struct.unpack_from("<H", b, opt)
    dd = opt + (112 if magic == 0x20B else 96)
    imp_rva, _ = struct.unpack_from("<II", b, dd + 8)
    secs = []
    for i in range(nsec):
        s = opt + optsz + 40 * i
        vsz, va, rsz, raw = struct.unpack_from("<IIII", b, s + 8)
        secs.append((va, max(vsz, rsz), raw))
    def off(rva):
        for va, sz, raw in secs:
            if va <= rva < va + sz:
                return rva - va + raw
        raise ValueError("rva outside sections")
    def cstr(o):
        return b[o:b.index(b"\0", o)].decode("latin-1")
    out = set()
    if not imp_rva:
        return out
    d = off(imp_rva)
    while True:
        oft, _, _, name, ft = struct.unpack_from("<IIIII", b, d)
        if not (oft or name or ft):
            break
        t = off(oft or ft)
        step, flag = (8, 1 << 63) if magic == 0x20B else (4, 1 << 31)
        while True:
            v = struct.unpack_from("<Q" if step == 8 else "<I", b, t)[0]
            if not v:
                break
            if not v & flag:
                out.add(cstr(off(v & 0x7FFFFFFF) + 2))
            t += step
        d += 20
    return out


def elf_imports(b):
    if b[:4] != b"\x7fELF":
        raise ValueError("not an ELF image")
    is64, le = b[4] == 2, b[5] == 1
    e = "<" if le else ">"
    if is64:
        shoff, = struct.unpack_from(e + "Q", b, 0x28)
        shentsize, shnum = struct.unpack_from(e + "HH", b, 0x3A)
    else:
        shoff, = struct.unpack_from(e + "I", b, 0x20)
        shentsize, shnum = struct.unpack_from(e + "HH", b, 0x2E)
    secs = []
    for i in range(shnum):
        s = shoff + i * shentsize
        if is64:
            _, typ, _, _, o, sz, link, _, _, ent = struct.unpack_from(e + "IIQQQQIIQQ", b, s)
        else:
            _, typ, _, _, o, sz, link, _, _, ent = struct.unpack_from(e + "IIIIIIIIII", b, s)
        secs.append((typ, o, sz, link, ent))
    out = set()
    for typ, o, sz, link, ent in secs:
        if typ != 11:   # SHT_DYNSYM
            continue
        stro = secs[link][1]
        for k in range(sz // ent):
            p = o + k * ent
            if is64:
                nm, _, _, shndx = struct.unpack_from(e + "IBBH", b, p)
            else:
                nm, _, _, _, _, shndx = struct.unpack_from(e + "IIIBBH", b, p)
            if shndx == 0 and nm:
                out.add(b[stro + nm:b.index(b"\0", stro + nm)].decode("latin-1").split("@")[0])
    return out


def main(argv):
    allow, expect_flagged, files = set(), False, []
    it = iter(argv)
    for a in it:
        if a == "--allow":
            allow.add(next(it))
        elif a == "--expect-flagged":
            expect_flagged = True
        else:
            files.append(a)
    if not files:
        print(__doc__)
        return 2
    rc = 0
    for f in files:
        b = open(f, "rb").read()
        imps = pe_imports(b) if b[:2] == b"MZ" else elf_imports(b)
        hit = sorted((imps & FORBIDDEN) - allow)
        print("engine_imports=%s %s%s" % ("flagged" if hit else "clean", f, (" " + ",".join(hit)) if hit else ""))
        if bool(hit) != expect_flagged:
            rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
