"""PH06-I-QA01 (QA-owned): independent RFC 8785 JSON Canonicalization Scheme + SHA-256.

Written from RFC 8785 (sections 3.2.2-3.2.4), not from the engine or tools/contracts/contractlib.py:
  * objects: members sorted by the UTF-16 code units of their names, no whitespace;
  * strings: '"' and '\\' escaped, U+0008/0009/000A/000C/000D as \\b \\t \\n \\f \\r, other C0 as \\u00xx (lowercase hex),
    everything else (including non-ASCII) as literal UTF-8;
  * numbers: ECMAScript Number.prototype.toString (shortest round-trip digits; integral values without exponent below 1e21).
"""
import hashlib
import json
import math


def _num(x):
    if isinstance(x, bool):
        raise TypeError("bool is not a number")
    if isinstance(x, int):
        if abs(x) > 2 ** 53:
            raise ValueError("integer outside the IEEE-754 exact range")
        x = float(x)
    if not math.isfinite(x):
        raise ValueError("non-finite number")
    if x == 0:
        return "0"
    r = repr(x)  # Python repr = shortest round-trip digits
    sign = "-" if x < 0 else ""
    if r[0] == "-":
        r = r[1:]
    if "e" in r or "E" in r:
        mant, exp = r.lower().split("e")
        exp = int(exp)
    else:
        mant, exp = r, 0
    if "." in mant:
        ip, fp = mant.split(".")
    else:
        ip, fp = mant, ""
    digits = (ip + fp).lstrip("0")
    # decimal exponent n such that value = 0.d1d2... * 10^n
    lead_zeros = len(ip + fp) - len((ip + fp).lstrip("0"))
    n = len(ip) + exp - lead_zeros
    digits = digits.rstrip("0")
    k = len(digits)
    if k <= n <= 21:
        s = digits + "0" * (n - k)
    elif 0 < n <= 21:
        s = digits[:n] + "." + digits[n:]
    elif -6 < n <= 0:
        s = "0." + "0" * (-n) + digits
    else:
        e = n - 1
        s = digits[0] + ("." + digits[1:] if k > 1 else "") + "e" + ("+" if e >= 0 else "-") + str(abs(e))
    return sign + s


_ESC = {'"': '\\"', "\\": "\\\\", "\b": "\\b", "\t": "\\t", "\n": "\\n", "\f": "\\f", "\r": "\\r"}


def _str(s):
    out = ['"']
    for ch in s:
        if ch in _ESC:
            out.append(_ESC[ch])
        elif ord(ch) < 0x20:
            out.append("\\u%04x" % ord(ch))
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def _u16(k):
    return k.encode("utf-16-be")


def canonical(v):
    if v is None:
        return "null"
    if v is True:
        return "true"
    if v is False:
        return "false"
    if isinstance(v, (int, float)):
        return _num(v)
    if isinstance(v, str):
        return _str(v)
    if isinstance(v, list):
        return "[" + ",".join(canonical(x) for x in v) + "]"
    if isinstance(v, dict):
        return "{" + ",".join(_str(k) + ":" + canonical(v[k]) for k in sorted(v, key=_u16)) + "}"
    raise TypeError(type(v))


def jcs_sha256(v):
    return hashlib.sha256(canonical(v).encode("utf-8")).hexdigest()


def _selftest():
    # RFC 8785 Appendix B number samples + string/ordering samples
    vec = {0.0: "0", -0.0: "0", 1e21: "1e+21", 1e20: "100000000000000000000", 1e-7: "1e-7", 0.000001: "0.000001",
           123.456: "123.456", 9007199254740991.0: "9007199254740991", 5e-324: "5e-324", 1.7976931348623157e308: "1.7976931348623157e+308",
           -1.5: "-1.5", 333333333.3333333: "333333333.3333333", 0.1: "0.1", 2.5e-5: "0.000025"}
    for x, s in vec.items():
        assert _num(x) == s, (x, _num(x), s)
    assert canonical({"b": 1, "a": [True, None, "\u20ac\n"], "\u00e9": 2, "\U0001f600": 3, "\ufb33": 4}) == \
        '{"a":[true,null,"\u20ac\\n"],"b":1,"\u00e9":2,"\U0001f600":3,"\ufb33":4}'
    assert json.loads(canonical({"x": "\u0001"})) == {"x": "\u0001"}
    return True


if __name__ == "__main__":
    print("qa_jcs selftest", _selftest())
