# Native 1.6.0 + transcript contract — exact independent QA pins (BB-PRODUCT-ADMISSION03)

Owner decision on Issue #79 (comment 7616874958), item 4: narrowly scoped independent QA pin updates for the accepted
Native 1.6.0 (and Agent 1.1.0) contract deltas; exact reviewed file identities and operations; no blanket exemption or
disabled gate. This file is the review record of the pin values in `server/qa_validation/tests/test_qa_contract_compat.py`
on this branch. It is not a names-only allowlist: every listed path is checked by SHA-256 of its bytes.

## 1. Pinned identities (16 files = the 16 candidate `contracts/` files of ADMISSION02, transcript values revised)

| Dict | Path | SHA-256 | git blob | Kind |
|---|---|---|---|---|
| NATIVE_1_6_0 | `contracts/v1/fixtures/native/index.json` | `3a84f189b5cf7f2afbf36b904f868cbb623847fc4c0d61186e36dac8154da0d2` | `11de4e87fcde` | amends CR-002 `3abb7c28…` |
| NATIVE_1_6_0 | `contracts/v1/fixtures/native/manifest-director-view-a1-no-feature-invalid.json` | `454d7c367122416b8ace37db8b3a790f03e458fb16eb24df0c5ce85880d55605` | `75dc1761d424` | new |
| NATIVE_1_6_0 | `contracts/v1/fixtures/native/manifest-director-view-a1.json` | `ccf863134395f3b21fcfa68a8be35d4cecc596484c0b2161c90c0967edbe1888` | `cebdcaedd10f` | new |
| NATIVE_1_6_0 | `contracts/v1/fixtures/native/manifest-director-view-base.json` | `b9f792c695f8e4daf360bc04cc9f7683c186b8039cabe5ba25314f5f4454b935` | `bb75066e460e` | new |
| NATIVE_1_6_0 | `contracts/v1/fixtures/native/manifest-director-view-feature-base-size-invalid.json` | `d7749e086f121747312cf95f4d2525be2bcfadce66f9e62fdcae2119f0f4bc73` | `cdf3bb6a5197` | new |
| NATIVE_1_6_0 | `contracts/v1/fixtures/native/manifest-director-view-without-director-invalid.json` | `7a7798dda9faf6e2d776e8ee680674d94403e04e03317c8e0e2b8ef2af8d7571` | `011ad9082ed7` | new |
| NATIVE_1_6_0 | `contracts/v1/native/bbf_content_policy.h` | `65ca28c52b79c63440734a27f579d2e9d7d83fa7cf2c0e7ba45f78ac8c997cc7` | `233c5e1c4f15` | new |
| NATIVE_1_6_0 | `contracts/v1/native/bbf_director_view_v1.h` | `a6536a2b8284cdf768941c24ab04985f3b26dba87c3a399f7531d1fd8dcf1841` | `6238fb3e07f4` | new |
| NATIVE_1_6_0 | `contracts/v1/native/bbf_storage_revision.h` | `2f65cb9b29b2fc63d2db988869fc32377f8cabb8b2e4d004f2b722a4816bdaa6` | `90e7c2c58070` | new |
| NATIVE_1_6_0 | `contracts/v1/schemas/domain.v1.json` | `c9ac8dc9700e8171799c0571440fac492910c7221b14aadf8aa1b115c433b967` | `0fefdb0eea2c` | amends P-1/P-2 (name-pinned) — description text only |
| NATIVE_1_6_0 | `contracts/v1/schemas/native/operations.v1.json` | `c03363d3809fe2d7fdb5e0b527d80aa217d06ec1a8282b64828e2f2d0655f201` | `76711fcf90fe` | amends CR-002 `0bdcb27a…` |
| TRANSCRIPT_1_0 | `contracts/v1/fixtures/transcript/cases.json` | `d3ff88d083566048f863e7b9d2e697abc51712216726d1196785b5eae98b24c6` | `80e3799e9aed` | new |
| TRANSCRIPT_1_0 | `contracts/v1/fixtures/transcript/jcs.json` | `cde3d504c661c99ce7e01423316ea861cca2eff20afc04ed1ef0fff444e83e9c` | `65ef312e1eac` | new |
| TRANSCRIPT_1_0 | `contracts/v1/fixtures/transcript/projects.json` | `653d41a38db5e87661ecdf1fedb6c5b27d692ce29f636edc8f8ae79d10b0a724` | `e8cf01c9ec49` | new |
| TRANSCRIPT_1_0 | `contracts/v1/fixtures/transcript/store.json` | `7ca14c1651e7a4c9e4f6bd1adabb44a4dfff764b0935bbb0d6fe049eacf71b3c` | `e7c5fffd46a8` | new |
| TRANSCRIPT_1_0 | `contracts/v1/schemas/native/subtitle_project.v1.json` | `1f6ad809d2afdc3728d0156ea3085f204900560ec0030ca1d1b7a69e61ef19b9` | `3d6ebbdac690` | new |

Operations: `NATIVE_OPERATIONS_1_6_0` pins the native engine operation table exactly (one table added,
`director_view@1`, no operations; `operations.v1.json` x-contract 1.2.0); the HTTP operation set is unchanged by this
delta (`test_new_operation_is_additive`, 60 operations).

Changed against ADMISSION02 (`0f2baeff`): the four transcript files `cases.json`, `projects.json`, `store.json`,
`subtitle_project.v1.json` (B-1 closure, commitment, R13/R14, P1-P3). The 11 native files are byte-identical to the
independently accepted native 1.6.0 candidate (`ae315eb9`); `jcs.json` is unchanged.

## 2. How the values were obtained and re-checked

1. Computed with `sha256sum` / `git hash-object` from the working tree of the executable commit (§3 of `HANDOFF.md`).
2. The same three-way agreement is required at run time: the F-owned server-ci pin
   (`docs/development/phase03/agents/F-BACKEND/CONTRACT_DELTA_P1_P2.sha256`, rewritten with `contract_delta.py --write`),
   the QA dicts, and the bytes of the tree (`test_delta_is_exactly_the_pinned_files` also runs `contract_delta.py`).
3. After the push the values were re-computed independently from the GitHub contents API (raw bytes of the pushed
   commit, not the local checkout); the result is recorded in `HANDOFF.md` §5.
4. Review by QA of these exact values (and of the operation table) is the remaining independent act; nothing here
   claims it.
