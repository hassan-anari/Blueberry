"""Minimal RFC 8032 Ed25519 (pure Python reference arithmetic) for CI TEST signatures and their verification only.
Not constant-time; never used with production keys (production signing authority is undecided, PH02-DEC-009)."""
import hashlib

p = 2 ** 255 - 19
L = 2 ** 252 + 27742317777372353535851937790883648493
d = (-121665 * pow(121666, p - 2, p)) % p
I = pow(2, (p - 1) // 4, p)


def _H(m):
    return hashlib.sha512(m).digest()


def _xrecover(y):
    xx = (y * y - 1) * pow(d * y * y + 1, p - 2, p)
    x = pow(xx, (p + 3) // 8, p)
    if (x * x - xx) % p != 0:
        x = (x * I) % p
    if x % 2 != 0:
        x = p - x
    return x


By = (4 * pow(5, p - 2, p)) % p
B = (_xrecover(By), By, 1, (_xrecover(By) * By) % p)


def _add(P, Q):
    x1, y1, z1, t1 = P
    x2, y2, z2, t2 = Q
    a = (y1 - x1) * (y2 - x2) % p
    b = (y1 + x1) * (y2 + x2) % p
    c = t1 * 2 * d * t2 % p
    dd = z1 * 2 * z2 % p
    e, f, g, h = b - a, dd - c, dd + c, b + a
    return (e * f % p, g * h % p, f * g % p, e * h % p)


def _mul(s, P):
    Q = (0, 1, 1, 0)
    while s > 0:
        if s & 1:
            Q = _add(Q, P)
        P = _add(P, P)
        s >>= 1
    return Q


def _enc(P):
    x, y, z, _ = P
    zi = pow(z, p - 2, p)
    x, y = x * zi % p, y * zi % p
    return int.to_bytes(y | ((x & 1) << 255), 32, "little")


def _dec(b):
    y = int.from_bytes(b, "little")
    sign = y >> 255
    y &= (1 << 255) - 1
    x = _xrecover(y)
    if (x & 1) != sign:
        x = p - x
    return (x, y, 1, x * y % p)


def keypair_from_seed(seed):
    h = _H(seed)
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    return (a, h[32:]), _enc(_mul(a, B))


def sign(sk, pk, msg):
    a, prefix = sk
    r = int.from_bytes(_H(prefix + msg), "little") % L
    R = _enc(_mul(r, B))
    k = int.from_bytes(_H(R + pk + msg), "little") % L
    S = (r + k * a) % L
    return R + int.to_bytes(S, 32, "little")


def verify(pk, msg, sig):
    if len(sig) != 64:
        return False
    R, S = sig[:32], int.from_bytes(sig[32:], "little")
    if S >= L:
        return False
    k = int.from_bytes(_H(R + pk + msg), "little") % L
    A = _dec(pk)
    lhs = _enc(_mul(S, B))
    rhs = _enc(_add(_dec(R), _mul(k, A)))
    return lhs == rhs


if __name__ == "__main__":   # RFC 8032 test vector 1
    sk, pk = keypair_from_seed(bytes.fromhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60"))
    assert pk.hex() == "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", pk.hex()
    s = sign(sk, pk, b"")
    assert s.hex().startswith("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"), s.hex()
    assert verify(pk, b"", s) and not verify(pk, b"x", s)
    print("ed25519 RFC 8032 vector 1 OK")
