/* D-PACKAGES test fixtures: test-time Ed25519 keys, signed manifests/catalogues, ZIP builder, loopback transport.
 * Test keys are generated from fixed seeds at test time (no key material in Git) and are named "test-*", so the
 * production verifier refuses them (F-04). Never linked into a shipped binary. */
#ifndef BB_PKG_FIXTURE_H
#define BB_PKG_FIXTURE_H
#include "pkg_internal.h"
#include <stdio.h>

typedef struct fx_key { char id[64]; char pub[65]; uint8_t secret[64]; } fx_key;
void fx_key_make(fx_key *k, const char *id, uint8_t seed_byte);
/* signature envelope JSON (owned) over domain||"\n"||data */
char *fx_sign(const fx_key *k, const char *domain, const void *data, size_t n);
char *fx_sign2(const fx_key *a, const fx_key *b, const char *domain, const void *data, size_t n);

typedef struct fx_entry { const char *name; const void *data; size_t len; } fx_entry;
/* writes a deflated ZIP; returns BBF_OK */
int fx_zip(const char *path, const fx_entry *e, int n);
int fx_write(const char *path, const void *d, size_t n);
int fx_write_str(const char *path, const char *s);
char *fx_read(const char *path, size_t *n);

/* temp root unique per process */
void fx_root(char *out, size_t cap, const char *tag);

/* builds <dir>/<id>-<ver>.zip, <id>-<ver>.manifest.json (+ .sig) from the given files.
 * extra_json is spliced into the manifest object (e.g. "\"dependencies\":[...]," ) and may be "".
 * Writes the manifest's sha256 into msha (65). Returns BBF_OK. */
int fx_package(const char *dir, const fx_key *k, const char *id, const char *ver, const char *kind, const char *extra_json,
               const fx_entry *files, int nfiles, char msha[65]);
/* the catalogue line for a package built by fx_package (deps_json e.g. "[{\"id\":\"a\",\"version\":\"^1.0.0\"}]") */
int fx_catalog_entry(char *out, size_t cap, const char *dir, const char *id, const char *ver, const char *kind,
                     const char *deps_json, const char *platforms_json);
/* writes <dir>/catalog.json + .sig */
int fx_catalog(const char *dir, const fx_key *k, int64_t serial, int64_t expires_ms, const char *entries_csv, const char *extra);

/* loopback fixture transport: http://127.0.0.1/<rel> served from a directory */
typedef struct fx_transport {
    bbf_transport t;
    char dir[700];
    int requests, downloads;
    int fail_mode;          /* 0 none, 1 network down, 2 interrupt next download once (half written), 3 rate limited */
    int corrupt_download;   /* flip a byte in downloaded archives */
    int cancel_after_download;
    volatile int *cancel_flag;
} fx_transport;
void fx_transport_init(fx_transport *ft, const char *dir);
#define FX_URL "http://127.0.0.1/repo"

/* opens <root>/packages and binds storage roots <root>/{user,backups,temp} (bbf_pkg_bind_storage, REQ D-09) */
bbf_pkgmgr *fx_open(const char *root, bbf_error *e);
int fx_bind(bbf_pkgmgr *pm, const char *root, bbf_error *e);
/* N-12: an engine.manifest.json body (blueberry.engine_manifest.v1) for module <id>@<ver>; provides_json is the
 * provides array, requires_json the requires array; core_api 1..1, module_abi 1. Returns out. */
char *fx_engine_manifest(char *out, size_t cap, const char *id, const char *ver, const char *provides_json, const char *requires_json);
#define FX_ECHO_PROVIDES "[{\"id\":\"echo@1\",\"table_abi\":1,\"table_min_size\":24,\"features\":[\"cancel\"],\"operations\":[\"echo\"]}]"
#endif
