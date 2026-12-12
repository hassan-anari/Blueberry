#!/usr/bin/env python3
"""PH04-AG-DRAFT-PERSIST negative controls: each mutant removes one mechanism; test_agent_recovery must fail."""
import subprocess, sys, os
WT = "/workspace/work/negwt"
B = "/workspace/work/build-neg"
LOG = "/workspace/work/negctl"
os.makedirs(LOG, exist_ok=True)

M = {
 "N1-no-write-ahead": ("src/ui/agent/bb_agent.c",
   """    a->send_posted = 1;   /* PH04-AG-DRAFT-PERSIST: durable as "not confirmed" before it can reach the server */
    durable(a, 1);""",
   """    a->send_posted = 1;   /* NEGCTL N1: no write-ahead before the POST */"""),
 "N2-import-ignores-account": ("src/ui/agent/bb_agent.c",
   """    if (strcmp(acc, account_id)) { bj_free(d); return BBF_E_FORBIDDEN; }   /* another account's state: never restored */""",
   """    /* NEGCTL N2: the account named in the state is not checked */"""),
 "N3-store-ignores-revision": ("src/ui/agent/bb_agent_recovery.c",
   """        if (*slot < 0 ? disk_rev != 0 : disk_rev != *slot) {""",
   """        if (0) {   /* NEGCTL N3: stale writers overwrite */"""),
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
}

def sh(c):
    return subprocess.run(c, shell=True, capture_output=True, text=True)

for name, (f, old, new) in M.items():
    p = os.path.join(WT, f)
    sh(f"git -C {WT} checkout -- .")
    s = open(p).read()
    assert s.count(old) == 1, name
    open(p, "w").write(s.replace(old, new))
    b = sh(f"cmake --build {B} --target test_agent_recovery")
    if b.returncode:
        print(name, "BUILD FAILED", b.stdout[-800:]); continue
    r = sh(f"cd {B}/tests/ui/agent && timeout 170 ./test_agent_recovery")
    out = r.stdout + r.stderr
    open(f"{LOG}/{name}.log", "w").write(f"mutant {name}: {f}\n--- removed ---\n{old}\n--- added ---\n{new}\n--- run (rc={r.returncode}) ---\n{out}")
    print(name, "rc=", r.returncode, out.strip().splitlines()[-1] if out.strip() else "")
sh(f"git -C {WT} checkout -- .")
r = sh(f"cmake --build {B} --target test_agent_recovery && cd {B}/tests/ui/agent && ./test_agent_recovery")
print("restored:", (r.stdout + r.stderr).strip().splitlines()[-1])
