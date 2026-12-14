#!/usr/bin/env python3
"""PH04-AG-DRAFT-PERSIST permanent negative controls (owner: L-AGENT-UI).

Each mutant removes exactly one recovery mechanism from the source tree; test_agent_recovery must then FAIL. The tree
is restored byte for byte after every mutant, and the unmutated suite must pass at the end. Exit 0 only when every
mutant builds and fails and the restored suite passes.

usage: recovery_negctl.py --build <configured build dir of this tree> [--src <tree>] [--out <log dir>] [--only N1,N2]
"""
import argparse, os, subprocess, sys

# name -> (file, exact text removed, replacement). The text must occur exactly once.
M = {
    # ---- I01 mechanisms
    "N1-no-write-ahead": ("src/ui/agent/bb_agent.c",
        """    a->send_posted = 1;   /* PH04-AG-DRAFT-PERSIST: durable as "not confirmed" before it can reach the server */
    if (durable(a, 1) != BBF_OK) {""",
        """    a->send_posted = 1;   /* NEGCTL N1: no write-ahead before the POST */
    if (0) {"""),
    "N2-import-ignores-account": ("src/ui/agent/bb_agent.c",
        """    if (strcmp(acc, account_id)) { bj_free(d); return BBF_E_FORBIDDEN; }   /* another account's state: never restored */""",
        """    /* NEGCTL N2: the account named in the state is not checked */"""),
    "N3-store-ignores-outside-change": ("src/ui/agent/bb_agent_recovery.c",
        """        if (disk_rev != o->rev) return BBF_E_CONFLICT;""",
        """        disk_rev = disk_rev < 0 ? 0 : disk_rev;   /* NEGCTL N3: a file changed outside the protocol is overwritten */"""),
    "N4-records-restored-as-drafts": ("src/ui/agent/bb_agent.c",
        """        if (unsent_add_at(a, account_id, ws, br, cv, cid, tx, state) != 0) { st->rejected++; continue; }""",
        """        { bb_ag_draft *nd = draft_at(a, account_id, ws, br, cv, 1); if (nd && !nd->text[0]) scpy(nd->text, sizeof nd->text, tx); }   /* NEGCTL N4 */"""),
    "N5-export-all-accounts": ("src/ui/agent/bb_agent.c",
        """        if (strcmp(d->acc, account_id) || (!d->text[0] && !with_held)) continue;""",
        """        if (!d->text[0] && !with_held) continue;   /* NEGCTL N5: every account's drafts */"""),
    "N6-create-identity-not-restored": ("src/ui/agent/bb_agent.c",
        """        if (have) { st->kept++; continue; }   /* one identity per origin: the one this process holds stays */""",
        """        if (have || 1) { st->kept++; continue; }   /* NEGCTL N6: create identities are not restored */"""),
    "N7-corrupt-file-deleted": ("src/ui/agent/bb_agent_recovery.c",
        """        set_aside(path);   /* kept beside, never deleted; the account starts with nothing restored */""",
        """        bbf_remove(path);   /* NEGCTL N7: corrupt file deleted */"""),
    # ---- I02 B-1 single writer (P1, P2, P3, >16 accounts)
    "P1P3-no-ownership-lock": ("src/ui/agent/bb_agent_recovery.c",
        """    rc = bbf_file_lock_acquire(p, 0, &l, &e);   /* exclusive, never waits: another owner -> BBF_E_BUSY */
    if (rc != BBF_OK) return rc;""",
        """    rc = bbf_file_lock_acquire(p, 1, &l, &e);   /* NEGCTL P1P3: shared lock: every window "owns" the account */
    if (rc != BBF_OK) return rc;"""),
    "P1P3-merge-on-reactivation": ("src/ui/agent/bb_agent_recsess.c",
        """    if (!st || st->loaded) return;
    open_store(s);""",
        """    if (!st) return;   /* NEGCTL: the file is read (additively merged) again on every activation */
    if (st->loaded && s->store) { char *j2 = NULL; size_t n2 = 0; bb_agrec_status z2; if (bb_agrec_load(s->store, acc, &j2, &n2, &z2) == BBF_OK && j2) { s->loading = 1; bb_agent_recovery_import(s->m, acc, j2, n2, NULL); s->loading = 0; } free(j2); return; }
    open_store(s);"""),
    "P-many-accounts-evicted": ("src/ui/agent/bb_agent_recovery.c",
        """    if (own_find(s, h)) return BBF_OK;""",
        """    if (own_find(s, h)) return BBF_OK;
    if (s->nown == 16) { bbf_file_unlock(s->own[0].lock); memmove(&s->own[0], &s->own[1], 15 * sizeof s->own[0]); s->nown--; }   /* NEGCTL: 16-entry cache */"""),
    # ---- I02 B-2 failed write-ahead (P4, P5)
    "P4P5-hook-status-ignored": ("src/ui/agent/bb_agent.c",
        """    return a->dur_fn ? a->dur_fn(a->dur_user, urgent) : BBF_OK;""",
        """    if (a->dur_fn) a->dur_fn(a->dur_user, urgent);   /* NEGCTL P4P5: the write-ahead result is ignored */
    return BBF_OK;"""),
    "P4P5-edit-not-gated": ("src/ui/agent/bb_agent.c",
        """        if (durable(a, 1) != BBF_OK) {   /* I02 B-2: not durable -> never POSTed; the editor keeps the text */""",
        """        if (durable(a, 1) != BBF_OK && 0) {   /* NEGCTL: edit POSTs without a durable record */"""),
    "P4P5-create-not-gated": ("src/ui/agent/bb_agent.c",
        """            if (durable(a, 1) != BBF_OK) {
                a->inflight_mut = 0;
                echo_restore(a);""",
        """            if (durable(a, 1) != BBF_OK && 0) {   /* NEGCTL: create POSTs without a durable identity */
                a->inflight_mut = 0;
                echo_restore(a);"""),
    # ---- I03 B-3 (QA02 R1 / R2)
    "B3-retry-reimports-changed-file": ("src/ui/agent/bb_agent_recsess.c",
        """        if (st->init && s->store && bb_agrec_owns(s->store, acc)) {""",
        """        if (0 && st->init && s->store && bb_agrec_owns(s->store, acc)) {   /* NEGCTL B3: Retry re-imports the replaced file */"""),
    "P4P5-session-silent-success": ("src/ui/agent/bb_agent_recsess.c",
        """    if (!st->loaded || !s->store) return BBF_E_UNAVAILABLE;""",
        """    if (!st->loaded || !s->store) return BBF_OK;   /* NEGCTL: unavailable recovery reported as written */"""),
}


def run(cmd, cwd=None, timeout=900):
    return subprocess.run(cmd, cwd=cwd, shell=True, capture_output=True, text=True, timeout=timeout)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default=os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")))
    ap.add_argument("--build", required=True)
    ap.add_argument("--out", default="negctl-out")
    ap.add_argument("--only", default="")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    exe = os.path.join(a.build, "tests", "ui", "agent", "test_agent_recovery")
    only = set(x for x in a.only.split(",") if x)
    ok = True
    rows = []
    for name, (rel, old, new) in M.items():
        if only and not any(name.startswith(o) for o in only):
            continue
        path = os.path.join(a.src, rel)
        orig = open(path, encoding="utf-8").read()
        if orig.count(old) != 1:
            rows.append((name, "ANCHOR-MISSING", "")); ok = False; continue
        try:
            open(path, "w", encoding="utf-8").write(orig.replace(old, new))
            b = run(f"cmake --build {a.build} --target test_agent_recovery")
            if b.returncode:
                rows.append((name, "BUILD-FAILED", (b.stdout + b.stderr)[-400:].replace("\n", " "))); ok = False
                continue
            r = run(f"./test_agent_recovery", cwd=os.path.dirname(exe), timeout=600)
            out = r.stdout + r.stderr
            fails = [l for l in out.splitlines() if "CHECK failed" in l]
            with open(os.path.join(a.out, name + ".log"), "w", encoding="utf-8") as f:
                f.write(f"mutant {name}: {rel}\n--- removed ---\n{old}\n--- added ---\n{new}\n--- run (rc={r.returncode}) ---\n{out}")
            if r.returncode == 0:
                rows.append((name, "NOT-DETECTED", out.strip().splitlines()[-1] if out.strip() else "")); ok = False
            else:
                rows.append((name, f"DETECTED rc={r.returncode} failed_checks={len(fails)}", fails[0].split("/")[-1] if fails else ""))
        finally:
            open(path, "w", encoding="utf-8").write(orig)
    b = run(f"cmake --build {a.build} --target test_agent_recovery")
    r = run(f"./test_agent_recovery", cwd=os.path.dirname(exe), timeout=600)
    last = (r.stdout + r.stderr).strip().splitlines()[-1] if (r.stdout + r.stderr).strip() else ""
    rows.append(("restored", "PASS" if b.returncode == 0 and r.returncode == 0 else "FAIL", last))
    ok = ok and b.returncode == 0 and r.returncode == 0
    with open(os.path.join(a.out, "summary.txt"), "w", encoding="utf-8") as f:
        for row in rows:
            line = "NEGCTL %-34s %s %s" % row
            print(line)
            f.write(line + "\n")
    print("NEGCTL RESULT", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
