#!/usr/bin/env python3
"""Ed25519 (RFC 8032 §5.1) pure-Python reference implementation — TEST SIGNING ONLY (I-SUBTITLE, PH06-I01).

Used by make_packages.py to sign the engineering packages with a FIXTURE key derived from a fixed public seed, so the
real package manager (bb_packages_testtrust, BBF_PKG_TEST_TRUST) can import them in CI. The key id is "test-*": the
production verifier refuses it (trust-policy.md F-04). No key material is stored in Git; this is not a signing
authority and must never sign anything distributed (PH02-DEC-009: production signing authority undecided).

Follows the RFC 8032 reference code (section 6). `selftest()` checks RFC 8032 §7.1 TEST 1 and TEST 3; it is run by
make_packages.py before signing anything. Not constant time (irrelevant for public fixture seeds)."""
import hashlib

p = 2 ** 255 - 19
L = 2 ** 252 + 27742317777372353535851937790883648493
d = -121665 * pow(121666, p - 2, p) % p
I = pow(2, (p - 1) // 4, p)  # sqrt(-1)


def _h(m):
    return hashlib.sha512(m).digest()


def _recover_x(y, sign):
    if y >= p:
        return None
    x2 = (y * y - 1) * pow(d * y * y + 1, p - 2, p)
    if x2 == 0:
        return None if sign else 0
    x = pow(x2, (p + 3) // 8, p)
    if (x * x - x2) % p != 0:
        x = x * I % p
    if (x * x - x2) % p != 0:
        return None
    if (x & 1) != sign:
        x = p - x
    return x


_gy = 4 * pow(5, p - 2, p) % p
_gx = _recover_x(_gy, 0)
G = (_gx, _gy, 1, _gx * _gy % p)


def _add(P, Q):
    A = (P[1] - P[0]) * (Q[1] - Q[0]) % p
    B = (P[1] + P[0]) * (Q[1] + Q[0]) % p
    C = 2 * P[3] * Q[3] * d % p
    D = 2 * P[2] * Q[2] % p
    E, F, Gg, H = B - A, D - C, D + C, B + A
    return (E * F % p, Gg * H % p, F * Gg % p, E * H % p)


def _mul(s, P):
    Q = (0, 1, 1, 0)
    while s > 0:
        if s & 1:
            Q = _add(Q, P)
        P = _add(P, P)
        s >>= 1
    return Q


def _compress(P):
    zinv = pow(P[2], p - 2, p)
    x, y = P[0] * zinv % p, P[1] * zinv % p
    return int.to_bytes(y | ((x & 1) << 255), 32, "little")


def _expand(secret):
    if len(secret) != 32:
        raise ValueError("seed must be 32 bytes")
    h = _h(secret)
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    return a, h[32:]


def public_key(seed: bytes) -> bytes:
    a, _ = _expand(seed)
    return _compress(_mul(a, G))


def sign(seed: bytes, msg: bytes) -> bytes:
    a, prefix = _expand(seed)
    A = _compress(_mul(a, G))
    r = int.from_bytes(_h(prefix + msg), "little") % L
    R = _compress(_mul(r, G))
    k = int.from_bytes(_h(R + A + msg), "little") % L
    s = (r + k * a) % L
    return R + int.to_bytes(s, 32, "little")


def _decompress(b):
    y = int.from_bytes(b, "little")
    sign_ = y >> 255
    y &= (1 << 255) - 1
    x = _recover_x(y, sign_)
    return None if x is None else (x, y, 1, x * y % p)


def _equal(P, Q):
    return (P[0] * Q[2] - Q[0] * P[2]) % p == 0 and (P[1] * Q[2] - Q[1] * P[2]) % p == 0


def verify(public: bytes, msg: bytes, sig: bytes) -> bool:
    if len(public) != 32 or len(sig) != 64:
        return False
    A = _decompress(public)
    R = _decompress(sig[:32])
    if not A or not R:
        return False
    s = int.from_bytes(sig[32:], "little")
    if s >= L:
        return False
    k = int.from_bytes(_h(sig[:32] + public + msg), "little") % L
    return _equal(_mul(s, G), _add(R, _mul(k, A)))


def selftest():
    # RFC 8032 §7.1 TEST 1 (empty message) and TEST 3 (2-byte message)
    vec = [("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
            "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"),
           ("c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
            "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
            "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a")]
    for sk, pk, m, sg in vec:
        sk, pk, m, sg = (bytes.fromhex(x) for x in (sk, pk, m, sg))
        assert public_key(sk) == pk, "RFC 8032 public key vector"
        assert sign(sk, m) == sg, "RFC 8032 signature vector"
        assert verify(pk, m, sg) and not verify(pk, m + b"x", sg), "RFC 8032 verify vector"
    return True


if __name__ == "__main__":
    print("ed25519_ref RFC 8032 vectors:", "PASS" if selftest() else "FAIL")
