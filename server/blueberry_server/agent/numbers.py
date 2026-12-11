"""PH04-AB-M1-R01 R3 (QA-M1-F04): the number domain of Agent action and proposal documents.

The server canonicaliser (`contract.canonical`) writes Python integers exactly; RFC 8785, which the desktop implements
(`bb_ag_jcs`), writes every number as an IEEE-754 double. The two agree on every integer with |v| <= 2^53 - 1 and on
every non-integer number, and disagree beyond. Instead of changing the shared canonicaliser (which the sync domain also
uses), the Agent paths that bind a digest to model-supplied values (local-action args / inputs, proposal op data)
admit integers only inside the safe range and REFUSE anything else before a digest is computed. Booleans are not
numbers here. Non-finite numbers are already refused by the canonicaliser."""
from __future__ import annotations

import math

SAFE_INT_MAX = 2 ** 53 - 1


def unsafe_number(value, pointer: str = "") -> str | None:
    """JSON pointer of the first number outside the admitted domain, or None."""
    if isinstance(value, bool) or value is None or isinstance(value, str):
        return None
    if isinstance(value, int):
        return (pointer or "/") if abs(value) > SAFE_INT_MAX else None
    if isinstance(value, float):
        return (pointer or "/") if not math.isfinite(value) else None
    if isinstance(value, list):
        for i, v in enumerate(value):
            p = unsafe_number(v, f"{pointer}/{i}")
            if p:
                return p
        return None
    if isinstance(value, dict):
        for k, v in value.items():
            p = unsafe_number(v, f"{pointer}/{str(k).replace('~', '~0').replace('/', '~1')}")
            if p:
                return p
        return None
    return None
