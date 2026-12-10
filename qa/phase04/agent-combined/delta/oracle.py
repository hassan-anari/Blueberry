# PH04-AB-QA04 (E-QA): compare BB-CUI-008 visual order (qa_bidi_oracle pieces) against python-bidi (independent UAX #9).
import json, sys, unicodedata
from bidi import get_display
MIRROR = {'(':')',')':'(','[':']',']':'[','{':'}','}':'{','<':'>','>':'<','«':'»','»':'«'}
LRI, PDI = '\u2066', '\u2069'
cases = [l.rstrip('\n').split('\t',1) for l in open('cases.tsv', encoding='utf-8')]
def first_strong(txt):
    for ch in txt:
        bd = unicodedata.bidirectional(ch)
        if bd == 'L': return 'L'
        if bd in ('R','AL'): return 'R'
    return None
def run(path, ui):
    bad = 0; rows = []
    for rec in map(json.loads, open(path)):
        w, text = cases[rec['case']]; b = text.encode('utf-8')
        P = [dict(off=p[0], ln=p[1], line=p[2], lvl=p[3], x=p[4], w=p[5]) for p in rec['pieces'] if p[0] >= 0]
        def ptxt(p): return b[p['off']:p['off']+p['ln']].decode('utf-8', 'replace')
        def kind(p):
            pre = b[:p['off']].decode('utf-8','replace')
            if pre.endswith('`'): return 'code'
            t = ptxt(p)
            if t.startswith('http') and not pre.endswith('('): return 'auto'
            return 'text'
        # paragraph direction: first strong outside code/autolinks, in logical order; else the UI direction
        para = None
        for p in sorted(P, key=lambda p: p['off']):
            if kind(p) == 'text':
                para = first_strong(ptxt(p))
                if para: break
        para = para or ('R' if ui == 'fa' else 'L')
        # coverage: every visible byte once
        cov = [0]*len(b)
        for p in P:
            for i in range(p['off'], p['off']+p['ln']): cov[i] += 1
        dup = [i for i,c in enumerate(cov) if c > 1]
        issues = []
        if dup: issues.append(f'bytes placed twice {dup[:5]}')
        lines = sorted(set(p['line'] for p in P))
        for L in lines:
            lp = [p for p in P if p['line'] == L]
            vis = sorted(lp, key=lambda p: p['x'])
            cui_vis = ''
            for p in vis:
                t = ptxt(p)
                if p['lvl'] % 2: t = ''.join(reversed(t))
                cui_vis += t
            log = ''; prev = None
            for p in sorted(lp, key=lambda p: p['off']):
                if prev is not None and b[prev:p['off']].strip(b'*_`[]') != b[prev:p['off']] or (prev is not None and b' ' in b[prev:p['off']]):
                    log += ' '
                t = ptxt(p)
                log += (LRI + t + PDI) if kind(p) != 'text' else t
                prev = p['off'] + p['ln']
            ref = get_display(log, base_dir=para)
            ref = ref.replace(LRI,'').replace(PDI,'')
            a = cui_vis.replace(' ',''); r = ref.replace(' ','')
            # alignment: start edge
            left = min(p['x'] for p in lp); right = max(p['x']+p['w'] for p in lp)
            width = float(w)
            align_ok = (right >= width - 2.5) if para == 'R' else (left <= 2.5)
            # overlap
            ov = any(p is not q and p['w']>0.5 and q['w']>0.5 and p['x'] < q['x']+q['w']-0.5 and q['x'] < p['x']+p['w']-0.5 for p in lp for q in lp)
            ok = (a == r) and align_ok and not ov
            if not ok:
                bad += 1
                issues.append(f'line {L}: order={"ok" if a==r else "DIFF"} align={"ok" if align_ok else "BAD"} overlap={ov}\n      cui={a}\n      ref={r}')
        rows.append((rec['case'], w, para, len(lines), issues))
    return bad, rows
tot = 0
for path, ui in (('pieces_en.jsonl','en'), ('pieces_fa.jsonl','fa')):
    bad, rows = run(path, ui)
    tot += bad
    for c, w, para, nl, issues in rows:
        print(f'{ui} case {c:2d} w={w:>4} para={para} lines={nl} {"PASS" if not issues else "ISSUES"}')
        for i in issues: print('    ' + i)
print('total line issues', tot)
