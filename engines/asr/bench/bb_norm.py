"""Persian normalisation + WER/CER (dev/benchmark tooling only; mirrors src/bb_text.c exactly, CI cross-checks).

Normalisation "norm" (applied identically to reference and hypothesis):
  1. Arabic ي ى ك ة -> Persian ی ی ک ه   2. drop diacritics U+064B-065F, U+0670, tatweel U+0640
  3. ZWNJ U+200C, tab, CR, LF -> space; other zero-width / bidi controls removed
  4. Persian / Arabic-Indic digits -> ASCII; Arabic thousands separator U+066C removed
  5. punctuation -> space   6. ASCII lower-case, whitespace collapsed
"norm+itn" additionally rewrites spoken Persian cardinals to ASCII digits (bb_text.c itn()).
"raw" = whitespace tokenisation of the untouched strings.
"""
import re

_PUNCT_U = {0x060C, 0x061B, 0x061F, 0x00AB, 0x00BB, 0x2026, 0x066B, 0x066C, 0x066A, 0x2013, 0x2014, 0x201C, 0x201D,
            0x2018, 0x2019, 0x06D4, 0x00A0}
_DROP = {0x200B, 0x200D, 0x200E, 0x200F, 0xFEFF} | set(range(0x202A, 0x202F)) | set(range(0x2066, 0x206A))


def _is_punct(c):
    if c < 0x80:
        ch = chr(c)
        return not (ch.isascii() and (ch.isdigit() or ('a' <= ch <= 'z') or ('A' <= ch <= 'Z') or ch == ' '))
    return c in _PUNCT_U


def norm_base(s):
    out = []
    space = True
    for ch in s:
        c = ord(ch)
        if c in (0x064A, 0x0649):
            c = 0x06CC
        elif c == 0x0643:
            c = 0x06A9
        elif c == 0x0629:
            c = 0x0647
        if 0x064B <= c <= 0x065F or c in (0x0670, 0x0640):
            continue
        if c in (0x200C, 9, 10, 13):
            c = 32
        elif c in _DROP:
            continue
        if 0x06F0 <= c <= 0x06F9:
            c = 48 + c - 0x06F0
        elif 0x0660 <= c <= 0x0669:
            c = 48 + c - 0x0660
        if c == 0x066C:
            continue
        if _is_punct(c):
            c = 32
        if 65 <= c <= 90:
            c += 32
        if c == 32:
            if not space:
                out.append(' ')
                space = True
            continue
        out.append(chr(c))
        space = False
    r = ''.join(out)
    return r[:-1] if r.endswith(' ') else r


_U = {"صفر": 0, "یک": 1, "دو": 2, "سه": 3, "چهار": 4, "پنج": 5, "شش": 6, "شیش": 6, "هفت": 7, "هشت": 8, "نه": 9,
      "ده": 10, "یازده": 11, "دوازده": 12, "سیزده": 13, "چهارده": 14, "پانزده": 15, "پونزده": 15, "شانزده": 16,
      "شونزده": 16, "هفده": 17, "هیفده": 17, "هجده": 18, "هیجده": 18, "نوزده": 19, "بیست": 20, "سی": 30, "چهل": 40,
      "پنجاه": 50, "شصت": 60, "هفتاد": 70, "هشتاد": 80, "نود": 90, "صد": 100, "یکصد": 100, "دویست": 200, "سیصد": 300,
      "چهارصد": 400, "پانصد": 500, "پونصد": 500, "ششصد": 600, "شیشصد": 600, "هفتصد": 700, "هشتصد": 800, "نهصد": 900}
_S = {"هزار": 1000, "میلیون": 1000000, "میلیارد": 1000000000}


def itn(s):
    ws = s.split()
    out, i = [], 0
    isnum = lambda w: w in _U or w in _S
    while i < len(ws):
        if isnum(ws[i]):
            total = cur = 0
            j = i
            while j < len(ws):
                w = ws[j]
                if isnum(w):
                    if w in _S:
                        total += (cur if cur else 1) * _S[w]
                        cur = 0
                    else:
                        cur += _U[w]
                    j += 1
                elif w == "و" and j + 1 < len(ws) and isnum(ws[j + 1]):
                    j += 1
                else:
                    break
            out.append(str(total + cur))
            i = j
        else:
            out.append(ws[i])
            i += 1
    return ' '.join(out)


def norm(s, use_itn=True):
    b = norm_base(s)
    return itn(b) if use_itn else b


def align(r, h):
    """Levenshtein with S/D/I counts and the alignment ops (same tie-break as bb_text.c)."""
    n, m = len(r), len(h)
    D = [[0] * (m + 1) for _ in range(n + 1)]
    for i in range(n + 1):
        D[i][0] = i
    for j in range(m + 1):
        D[0][j] = j
    for i in range(1, n + 1):
        ri = r[i - 1]
        Di, Dp = D[i], D[i - 1]
        for j in range(1, m + 1):
            c = Dp[j - 1] + (ri != h[j - 1])
            if Dp[j] + 1 < c:
                c = Dp[j] + 1
            if Di[j - 1] + 1 < c:
                c = Di[j - 1] + 1
            Di[j] = c
    i, j, S, Dl, I = n, m, 0, 0, 0
    ops = []
    while i > 0 or j > 0:
        if i > 0 and j > 0 and D[i][j] == D[i - 1][j - 1] + (r[i - 1] != h[j - 1]):
            ops.append(('C' if r[i - 1] == h[j - 1] else 'S', i - 1, j - 1))
            S += r[i - 1] != h[j - 1]
            i -= 1
            j -= 1
        elif i > 0 and D[i][j] == D[i - 1][j] + 1:
            ops.append(('D', i - 1, None))
            Dl += 1
            i -= 1
        else:
            ops.append(('I', None, j - 1))
            I += 1
            j -= 1
    ops.reverse()
    return {"sub": S, "del": Dl, "ins": I, "ref": n, "hyp": m, "ops": ops}


def wer_counts(ref, hyp):
    a = align(ref.split(), hyp.split())
    a.pop("ops")
    return a


def cer_counts(ref, hyp):
    a = align(list(ref.replace(' ', '')), list(hyp.replace(' ', '')))
    a.pop("ops")
    return a


# ---------------------------------------------------------------- HamBam (romanised transcription) skeleton
# HamBam transcribes in a Latin scheme (â, š, ž, č, x, q, Ɂ ...). Persian script omits short vowels, so both sides
# are reduced to a consonant + long-vowel skeleton; letters with the same sound collapse to one class
# (س ص ث -> s, ز ذ ض ظ -> z, ت ط -> t, ه ح -> h, ق غ -> q, ء ع ئ ؤ أ إ -> glottal dropped).
_FA2SK = {}
for k, v in {"ا": "A", "آ": "A", "أ": "", "إ": "", "ب": "b", "پ": "p", "ت": "t", "ط": "t", "ث": "s", "س": "s",
             "ص": "s", "ج": "j", "چ": "c", "ح": "h", "ه": "h", "خ": "x", "د": "d", "ذ": "z", "ز": "z", "ض": "z",
             "ظ": "z", "ر": "r", "ژ": "Z", "ش": "S", "ع": "", "ء": "", "ئ": "y", "ؤ": "v", "غ": "q", "ق": "q",
             "ف": "f", "ک": "k", "گ": "g", "ل": "l", "م": "m", "ن": "n", "و": "v", "ی": "y"}.items():
    _FA2SK[k] = v


def fa_skeleton(s):
    """Persian script -> skeleton. و and ی are ambiguous (consonant or long vowel): both map to v / y."""
    s = norm_base(s)
    out = []
    for ch in s:
        if ch == ' ':
            out.append(' ')
        elif ch in _FA2SK:
            out.append(_FA2SK[ch])
        elif ch.isdigit() or 'a' <= ch <= 'z':
            out.append(ch)
    return _skel_final(''.join(out))


def _skel_final(s):
    """shared last step: drop h (silent final ه / ambiguous), drop the conjunction (و / va / o -> lone v or empty),
    collapse doubled letters (gemination is written once in Persian script), remove spaces (word-boundary and
    ZWNJ conventions differ between the two scripts)."""
    ws = [w.replace('h', '') for w in s.split()]
    ws = [w for w in ws if w not in ('', 'v')]
    out = ''.join(ws)
    return re.sub(r"(.)\1+", r"\1", out)


def rom_skeleton(s):
    """HamBam Latin transcription -> same skeleton: drop short vowels a e o, â -> A, u -> v, i -> y, digraph classes."""
    s = s.lower()
    s = re.sub(r"[=\-]", "", s)
    s = re.sub(r"[^a-zâšžčɂʔ' ]", " ", s.replace("Ɂ", "ɂ"))
    rep = {"â": "A", "š": "S", "ž": "Z", "č": "c", "ɂ": "", "ʔ": "", "'": "", "u": "v", "i": "y", "a": "", "e": "",
           "o": "", "w": "v"}
    out = ''.join(rep.get(ch, ch) for ch in s)
    return _skel_final(out)




def skeleton_cer_counts(rom_ref, fa_hyp):
    """approximate CER on the shared skeleton (HamBam only; labelled 'skeleton CER' in reports)."""
    a = align(list(rom_skeleton(rom_ref)), list(fa_skeleton(fa_hyp)))
    a.pop("ops")
    return a
