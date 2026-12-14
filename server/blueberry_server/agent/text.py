"""Persian text utilities (reused from the Phase 01C prototype, PR #3 @ 520adf1, spikes/intelligence/blueberry_intel/persian.py).

Used for search normalisation, deterministic titles, token estimates and the Persian evaluation checker.

Feature links: BB-AUTO-005 (normalization), BB-DIR-003 (speaking duration),
BB-AGT-015 (Persian evaluation checks).
"""
from __future__ import annotations

import re
import unicodedata

ZWNJ = "\u200c"
ARABIC_TO_PERSIAN = str.maketrans({
    "\u0643": "\u06a9",  # Arabic kaf -> Persian keheh
    "\u064a": "\u06cc",  # Arabic yeh -> Farsi yeh
    "\u0649": "\u06cc",  # alef maksura -> Farsi yeh
    "\u0629": "\u0647",  # teh marbuta -> heh (normalization for matching only)
})
PERSIAN_DIGITS = "۰۱۲۳۴۵۶۷۸۹"
ARABIC_INDIC_DIGITS = "٠١٢٣٤٥٦٧٨٩"
_TO_LATIN_DIGITS = str.maketrans(PERSIAN_DIGITS + ARABIC_INDIC_DIGITS, "0123456789" * 2)
_TO_PERSIAN_DIGITS = str.maketrans("0123456789", PERSIAN_DIGITS)
_DIACRITICS = re.compile("[\u064b-\u065f\u0670]")
_PERSIAN_LETTER = re.compile("[\u0600-\u06ff\ufb50-\ufdff\ufe70-\ufeff]")
_LATIN_LETTER = re.compile("[A-Za-z]")
_WORD = re.compile(r"[\w\u200c]+", re.UNICODE)


def normalize_for_match(text: str) -> str:
    """Normalization for matching/search only. Never use to rewrite stored originals."""
    t = unicodedata.normalize("NFC", text)
    t = t.translate(ARABIC_TO_PERSIAN).translate(_TO_LATIN_DIGITS)
    t = _DIACRITICS.sub("", t)
    t = t.replace("\u0640", "")  # tatweel
    t = t.replace(ZWNJ, " ")
    t = re.sub(r"\s+", " ", t).strip().lower()
    return t


def to_persian_digits(text: str) -> str:
    return text.translate(_TO_PERSIAN_DIGITS)


def persian_ratio(text: str) -> float:
    """Share of letters that are Perso-Arabic (0..1). Latin brand names lower it slightly."""
    p = len(_PERSIAN_LETTER.findall(text))
    l = len(_LATIN_LETTER.findall(text))
    return p / (p + l) if (p + l) else 0.0


def has_arabic_variant_letters(text: str) -> bool:
    return any(ch in text for ch in ("\u0643", "\u064a"))


def word_count(text: str) -> int:
    # ZWNJ-joined compounds (e.g. می‌شود) count as one word.
    return len(_WORD.findall(text))


def estimate_speaking_seconds(text: str, words_per_minute: float = 130.0) -> float:
    """Estimate only (BB-DIR-003). Default pace is an assumption; calibrate per creator."""
    if words_per_minute <= 0:
        raise ValueError("words_per_minute must be positive")
    return round(word_count(text) * 60.0 / words_per_minute, 1)


def estimate_tokens(text: str) -> int:
    """Rough, provider-independent token estimate used for budgeting before a call.

    Persian typically tokenizes worse than English on BPE vocabularies; we use
    ~2.5 chars/token for Perso-Arabic text and ~4 chars/token for Latin text.
    This is a planning heuristic, NOT a measured tokenizer count.
    """
    p = len(_PERSIAN_LETTER.findall(text))
    other = len(text) - p
    return max(1, int(round(p / 2.5 + other / 4.0)))


def title_from(text: str, max_chars: int = 60) -> str | None:
    """Deterministic local title (no model call): first non-empty line, whitespace collapsed, cut at a word boundary.
    Returns None when nothing usable remains (the caller uses the localized fallback)."""
    for line in (text or "").splitlines():
        t = re.sub(r"[\s\u200c]+", lambda m: "\u200c" if m.group(0) == "\u200c" else " ", line).strip(" #*>-`_")
        t = "".join(ch for ch in t if ch.isprintable() or ch in "\u200c\u200d")
        if not t.strip():
            continue
        if len(t) <= max_chars:
            return t.strip()
        cut = t[:max_chars]
        sp = cut.rfind(" ")
        return (cut[:sp] if sp >= max_chars // 2 else cut).strip() + "…"
    return None


FALLBACK_TITLE = {"fa": "گفت‌وگوی جدید", "en": "New conversation"}
