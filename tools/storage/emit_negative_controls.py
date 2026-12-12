#!/usr/bin/env python3
"""BB-SYNC-I02 maintained negative controls of the canonical emission boundary (bb_stg_emit.h).

Each control applies ONE source mutation of src/storage, rebuilds the two maintained suites, runs them and restores the
source. A control is DETECTED when the suite that guards it fails. NC1..NC4 are the BB-SYNC-QA01 controls
(qa/bb-sync-qa01-canonical-emission @ 755c7c68, negative_controls.py) unchanged; NC-X1 is the QA01-C1 control.

Usage: python3 tools/storage/emit_negative_controls.py <build_dir> [NC1 NC2 NC3 NC4 NCX1]
"""
import os, subprocess, sys

E = 'src/storage/bb_stg_emit.c'; S = 'src/storage/bb_stg_sync.c'; O = 'src/storage/bb_stg_outbox.c'
MUT = {
    'NC1': [  # evidence: trust this handle's session, ignore durable invalidation / supersession / binding
        (E, '''    else if (!strcmp(c.state, "invalidated")) r = "invalidated";
    else if (strcmp(c.origin, s->emit_origin) || c.read_ms != s->emit_read_ms || strcmp(c.version, s->emit_version)) r = "superseded";''',
            '''    else if (0) r = "invalidated";'''),
        (E, '''    else if (strcmp(c.state, "bound") || !c.account[0] || !c.tenant[0]) r = "unbound";''', '''    else if (0) r = "unbound";'''),
        (E, '''        else out = bb_stg_emit_version_ge(c.version, since)''', '''        else out = bb_stg_emit_version_ge(s->emit_version, since)'''),
    ],
    'NC2': [  # prepare failure swallowed and the not-held predicate dropped at both claim sites
        (S, '''    if ((rc = bb_stg_emit_prepare(s, err))) { bb_stg_wend(s, rc, err); return NULL; }''',
            '''    (void)bb_stg_emit_prepare(s, err); if (err) memset(err, 0, sizeof *err); bb_stg_exec(s->db, "CREATE TEMP TABLE IF NOT EXISTS bb_emit_held2(op_id)");'''),
        (S, '''    BB_STG_EMIT_NOT_HELD("o")
    " ORDER BY o.seq LIMIT 1";''', '''    " ORDER BY o.seq LIMIT 1";'''),
        (O, '''    if ((rc = bb_stg_emit_prepare(s, err))) return bb_stg_wend(s, rc, err);''',
            '''    (void)bb_stg_emit_prepare(s, err); if (err) memset(err, 0, sizeof *err);'''),
        (O, '''        BB_STG_EMIT_NOT_HELD("o")
        " ORDER BY''', '''        " ORDER BY'''),
    ],
    'NC3': [  # ownership-marker classification not materialised at claim time
        (E, '''        else if (k->marker_prefix)
            rc = bb_stg_step_done''', '''        else if (0)
            rc = bb_stg_step_done'''),
    ],
    'NC4': [  # no propagation (same-entity order / structural dependants)
        (E, '''        while (!rc) {''', '''        while (0) {'''),
    ],
    'NCX1': [  # QA01-C1: the ops of entities held pending the user's ownership decision are not seeded
        (E, '''        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT OR IGNORE INTO temp.bb_emit_held SELECT o.op_id, '" BB_EMIT_UNRESOLVED "', p.cls FROM pending_operation o"''',
            '''        if (0) rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT OR IGNORE INTO temp.bb_emit_held SELECT o.op_id, '" BB_EMIT_UNRESOLVED "', p.cls FROM pending_operation o"'''),
    ],
}
GUARD = {'NC1': 'test_storage_emit_conc', 'NC2': 'test_storage_emit_conc', 'NC3': 'test_storage_emit_conc',
         'NC4': 'test_storage_emit_conc', 'NCX1': 'test_storage_emit_hold'}


def main():
    build = sys.argv[1]
    which = sys.argv[2:] or list(MUT)
    saved = {}
    results = {}
    for nc in which:
        try:
            for path, a, b in MUT[nc]:
                if path not in saved:
                    saved[path] = open(path).read()
                cur = open(path).read()
                assert a in cur, (nc, path, a[:60])
                open(path, 'w').write(cur.replace(a, b, 1))
            t = GUARD[nc]
            subprocess.run(['ninja', '-C', build, t], check=True, capture_output=True)
            p = subprocess.run([os.path.join(build, 'tests', 'storage', t)], capture_output=True, text=True, timeout=600)
            last = [l for l in p.stdout.splitlines() if l.startswith(('PASS', 'FAIL'))][-1:] or ['(no summary)']
            results[nc] = (p.returncode != 0, t, last[0])
            with open(os.path.join(build, f'negctl_{nc}.log'), 'w') as f:
                f.write(p.stdout)
        finally:
            for path, text in saved.items():
                open(path, 'w').write(text)
            saved.clear()
    subprocess.run(['ninja', '-C', build, 'test_storage_emit_conc', 'test_storage_emit_hold'], check=True, capture_output=True)
    ok = True
    for nc, (det, t, last) in results.items():
        print(f'{nc}: {"DETECTED" if det else "NOT DETECTED"} by {t}: {last}')
        ok &= det
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
