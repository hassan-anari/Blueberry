# CR-C-06 — pin verification needs the caller's registry observation (DEC-011, D11-2 residual)

> **Status (2026-12-09): RESOLVED by PH02-CR-003 r2 (contract v1.3.0, accepted).** Proposal C (`bbf_pin_add_observed`)
> was rejected; proposal D (authoritative installed-version membership + `bbf_pin_add_verified`) was chosen and is
> implemented by C on PR #15 from `707ef64` (see HANDOFF § v1.3.0 final candidate). Legacy `bbf_pin_add` keeps its
> v1.2.0 behaviour and is documented as never proof of installation.

| | |
|---|---|
| Raised by | C-STORAGE, 2026-12-08 |
| Addressed to | A-CORE (owner of `include/bbf/bbf_pkgreg.h` and `include/bbf/bbf_storage_ext.h`); D-PACKAGES informed |
| Contract | v1.2.0 (PH02-CR-002 r2, DEC-011 interface accepted) |
| Kind | Additive request. No existing prototype, struct or status changes |
| Status | OPEN. Storage implements everything the accepted contract can express (see HANDOFF § v1.2.0) |

## The guarantee the contract cannot express

`bbf_pkgreg.h` says that a pin committed after R2 "sees the fence set by R1". That holds only while the fence still
exists. The review (CR002_R2_REVIEW § DEC-011) requires that an absent fence is never taken as proof that a version is
installed.

Storage closes the window that lies inside `bbf_pin_add`. It reads a fence epoch before the pin commit and again after it
(`<incarnation>:<last fence event>`, append-only history). Any removal activity, or a restore of `packages.db`, between
P0 and P2 releases the pin and returns `BBF_E_STATE`. The test hook proves this for three interleavings: fence set,
fence already retired at P2, and registry restored.

It cannot close the window **before** P0. The caller (B or D) reads the registry and sees version V installed. A
complete removal (R1 to R4) then runs and retires the fence. Then `bbf_pin_add` starts: there is no fence and the epoch
does not change across P0 to P2, so the pin is verified for a version that no longer exists.

`bbf_pin_add` has no parameter that names the registry state the caller acted on. Storage never interprets the
document, so it cannot tell "never fenced" from "fenced, removed and retired".

## Reproducible case (in tree)

`tests/storage/test_storage_pkgreg.c`, block "CR-C-06 reproducible case", prints:

```
OBSERVED CR-C-06 residual: pin of a fully removed version -> BBF_OK (expected after CR-C-06: BBF_E_STATE)
```

Steps:
1. Commit `{doc: V inactive, fence_set(V)}`.
2. Commit `{doc without V, fence_clear(V)}`. This is R1 plus R3/R4 compressed; the files are gone.
3. Call `bbf_pin_add(..., V)`: it returns `BBF_OK`.

This is reported as an observation, not counted as a pass.

## Requested additive interface (proposal)

```c
/* bbf_storage_ext.h, v1.3.0 (additive): bbf_pin_add with the registry revision at which the caller saw `version`
 * installed (bbf_pkgreg_get rev). Refused with BBF_E_STATE (pin released, nothing kept) when the version is fenced now,
 * or when ANY fence for (package_id, version) was set or cleared by a registry commit with rev > observed_rev, or when
 * packages.db was restored after observed_rev. observed_rev 0 = unknown: refused when the version has any fence history. */
BBF_API int bbf_pin_add_observed(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id,
                                 const char *package_id, const char *version, int64_t observed_rev,
                                 char out_pin_id[37], bbf_error *err);
```

Storage already records the document rev of every fence event (`pkgreg_fence_event.rev`) and keeps `rev` monotonic
across restore (restore sets rev above both histories). So the implementation is a single comparison inside P2, with no
schema change. Once this exists, `bbf_pin_add` stays as it is (the epoch check), and D/B should move to the observed
variant.

## Interim obligation (until CR-C-06 is accepted), D-owned

After `bbf_pin_add` returns `BBF_OK`, the caller re-reads the registry (`bbf_pkgreg_get`). It confirms that V is still
installed and that `bbf_pkgreg_fenced(V) == 0`. If not, it releases the pin (`bbf_pin_release`). Pins created before this
check, and pins left by a crash, are reported by `bbf_pin_list_json` (`state`, `fenced`). They are counted by
`bbf_store_package_referenced` and are never collected silently (D11-9).

## Related documentation request

`bbf_pin_list_json` now carries three additive keys: `state` ("verified" | "unverified" | "restored" | "released"),
`fenced` (true | false | null) and `released_reason`. They implement D11-9 and D11-6. A is asked to document them in
`bbf_storage_ext.h` (A-owned) with this CR. The existing keys and their meaning are unchanged.
