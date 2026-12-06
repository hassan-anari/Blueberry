# Package Lifecycle Report — Phase 01R-E

Implementation: `src/core/bbf_pkg.c`, `bbf_archive.c`, `bbf_net.c`; manifest format: PACKAGE_MANIFEST_SPECIFICATION.md. The package manager was **not redesigned** in remediation pass 3; it was re-validated. Results per platform and revision are in GATE_REGISTER.md (Windows CI is authoritative).

## 1. Lifecycle
`catalogue fetch (signed, serial-checked, cached) → plan (dependency order) → download (.part, HTTP Range resume) → verify (SHA-256 per file, Ed25519 manifest) → extract to staging (safe ZIP) → commit (packages.db transaction) → move to <id>/<version>/ → active`. Update installs side by side; rollback re-activates the previous version; removal reports impact and is refused for loaded or required packages. Pinned versions (content item → template version) are never removed or replaced.

## 2. Test coverage (synthetic suite, real files and real HTTP on loopback)
| Test | What is proven |
|---|---|
| T01 | SemVer 2.0 comparison + constraints (12 comparisons, 11 constraints) |
| T02 | SHA-256 and Ed25519 RFC 8032 vectors (Monocypher 4.0.2) |
| T03 | manifest/archive path policy incl. UNC (`\\server\share`), device (`\\?\`, `\\.\`), drive, traversal, reserved names, ADS |
| T04 | signed catalogue, dependency resolution, transactional install, native module package (echo DLL) installs and provides `echo@1` |
| T05 | 21 rejection cases, each with its exact code, none active, staging empty: bad signature, untrusted signer, **content key signing native code**, payload hash, core API, wrong OS, exe/entry in data, file outside inventory, ZIP traversal/absolute/drive/symlink/dup-case/bomb/reserved/ADS/PE-in-data, cycle, missing and incompatible dependency |
| T06 | interrupted download resumed with HTTP Range (partial 20,000 bytes reused) |
| T07 | cancellation during download leaves nothing active |
| T08 | side-by-side update, pins, rollback, removal impact; loaded package removal refused |
| T09 | process terminated at download-mid / extracted / staged / moved / committed: last-known-good kept, partial installs never active, staging empty, install succeeds afterwards (controlled termination, not power loss) |
| T10 | offline import, cached catalogue, catalogue replay protection (older serial rejected) |
| T19 | template packages: install, pinning, missing pinned version, renderer negotiation, static preview |
| T24 | plain HTTP only to loopback; HTTPS only through a registered production transport (none in the prototype) |
| Ed25519 interop (CI step) | `bbf_pack`/Monocypher signatures verify with OpenSSL and OpenSSL signatures verify with the host; tampered data rejected both ways (`scripts/ed25519_interop.sh`) |
| E02 / E09 (real) | real module packages (media, ASR, engine, model, Director, template, assets) installed in dependency order from the controlled source; FFmpeg runtime removal refused while Media is loaded/required; Director package removed and reinstalled without touching user data |
| Extracted Lab (CI, pass 3) | catalogue usable from the extracted ZIP; model package fails cleanly while its blobs are absent, nothing partial active; `fetch_models.ps1` import then install succeeds |

## 3. Trust model (development)
Two development keys generated at fixture time (never committed): `bb-dev-root-1` (may sign native, model, data, asset, placeholder, catalogue) and `bb-dev-content-1` (model, data, asset only). The host trusts only keys from its built-in store plus `<exe>/trust/dev-trust.json` (public keys only) in development builds. Production key custody, rotation and revocation are OPEN (GATE_REGISTER G-PKG-PROD).

## 4. DLL search policy
`SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)` at process start; module DLLs loaded by absolute path with `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS`; shared runtimes via `AddDllDirectory` from the manifest's `native_search_dirs`; entry DLL re-hashed immediately before loading. DLL closure checked in CI (`dll_closure.py`: imports are Windows system DLLs or staged package DLLs).

## 5. Network boundary
The prototype HTTP client speaks plain `http://` to loopback only (fixture source). Production transport: an authenticated HTTPS implementation (WinHTTP, system certificate store, certificate pinning for the catalogue host, signed catalogue still verified end-to-end) registered behind `bbf_transport`; not built in this phase (T24 proves non-loopback plain HTTP is refused).

## 6. Open
Delta updates, garbage collection of unpinned old versions, disk-space preflight, production signing infrastructure, revocation lists, real CDN behaviour (timeouts, proxies, captive portals).
