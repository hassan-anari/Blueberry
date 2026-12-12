import sys,re
nc=sys.argv[1]
E='src/storage/bb_stg_emit.c'; S='src/storage/bb_stg_sync.c'; O='src/storage/bb_stg_outbox.c'
def sub(p,a,b):
    s=open(p).read(); assert a in s,(p,a); open(p,'w').write(s.replace(a,b,1))
if nc=='NC1':  # evidence: trust this handle's session, ignore durable invalidation / supersession
    sub(E,'''    else if (!strcmp(c.state, "invalidated")) r = "invalidated";
    else if (strcmp(c.origin, s->emit_origin) || c.read_ms != s->emit_read_ms || strcmp(c.version, s->emit_version)) r = "superseded";''',
'''    else if (0) r = "invalidated";''')
    sub(E,'''    else if (strcmp(c.state, "bound") || !c.account[0] || !c.tenant[0]) r = "unbound";''','''    else if (0) r = "unbound";''')
    sub(E,'''        else out = bb_stg_emit_version_ge(c.version, since)''','''        else out = bb_stg_emit_version_ge(s->emit_version, since)''')
if nc=='NC2':  # prepare failure swallowed at both claim sites
    sub(S,'''    if ((rc = bb_stg_emit_prepare(s, err))) { bb_stg_wend(s, rc, err); return NULL; }''','''    (void)bb_stg_emit_prepare(s, err); if (err) memset(err, 0, sizeof *err); bb_stg_exec(s->db, "CREATE TEMP TABLE IF NOT EXISTS bb_emit_held2(op_id)");''')
    sub(S,'''    BB_STG_EMIT_NOT_HELD("o")
    " ORDER BY o.seq LIMIT 1";''','''    " ORDER BY o.seq LIMIT 1";''')
    sub(O,'''    if ((rc = bb_stg_emit_prepare(s, err))) return bb_stg_wend(s, rc, err);''','''    (void)bb_stg_emit_prepare(s, err); if (err) memset(err, 0, sizeof *err);''')
    sub(O,'''        BB_STG_EMIT_NOT_HELD("o")
        " ORDER BY''','''        " ORDER BY''')
if nc=='NC3':  # ownership-marker classification not materialised at claim time
    sub(E,'''        else if (k->marker_prefix)
            rc = bb_stg_step_done''','''        else if (0)
            rc = bb_stg_step_done''')
if nc=='NC4':  # no propagation (same-entity order / structural dependants)
    sub(E,'''        while (!rc) {''','''        while (0) {''')
