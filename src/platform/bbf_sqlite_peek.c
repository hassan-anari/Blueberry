/* Read-only, SQLite-free inspection of an SQLite database file set (PH03 A03, R5/R6). Owner: A-CORE.
 *
 * Reads the main file's header and page 1, and replays the WAL exactly as SQLite's recovery would decide which frames
 * are committed: valid header (magic 0x377f0682/3, version 3007000, power-of-two page size, header checksum), then
 * frames whose salts equal the header's and whose cumulative checksum matches, up to the LAST COMMIT frame (database
 * size field != 0). Frames after the last valid commit (a torn tail, an open transaction) are ignored like SQLite does.
 * The most recent committed copy of page 1 wins over the main file's page 1.
 *
 * Nothing is opened for writing, locked, created, truncated or deleted; files are opened read-only with the bounded,
 * link-refusing bbf__file_open_observer (read-only; on Windows it shares read+write but never delete, so a live SQLite
 * connection is neither refused nor reopened read-only - see bbf_file.c); sizes come from the path without a handle. No SQLite connection is ever made, so no WAL recovery, checkpoint or
 * -shm creation can happen. Bounded: page 1 <= 64 KiB, WAL <= BBF_SQLITE_PEEK_WAL_MAX bytes (larger -> AMBIGUOUS). */
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "bbf_platform_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static uint32_t be32(const unsigned char *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

/* SQLite WAL checksum (wal.c walChecksumBytes): big-endian words when the magic's low bit is 1, else little-endian */
static void wal_cksum(int big, const unsigned char *b, size_t n, uint32_t *s0, uint32_t *s1) {
    uint32_t a = *s0, c = *s1;
    size_t i;
    for (i = 0; i + 8 <= n; i += 8) {
        uint32_t x0, x1;
        if (big) { x0 = be32(b + i); x1 = be32(b + i + 4); }
        else {
            x0 = (uint32_t)b[i] | ((uint32_t)b[i + 1] << 8) | ((uint32_t)b[i + 2] << 16) | ((uint32_t)b[i + 3] << 24);
            x1 = (uint32_t)b[i + 4] | ((uint32_t)b[i + 5] << 8) | ((uint32_t)b[i + 6] << 16) | ((uint32_t)b[i + 7] << 24);
        }
        a += x0 + c;
        c += x1 + a;
    }
    *s0 = a;
    *s1 = c;
}

static int read_all(bbf_file *f, unsigned char *b, size_t n, bbf_error *e) {
    size_t total = 0, got = 0;
    int rc;
    while (total < n) {
        if ((rc = bbf_file_read(f, b + total, n - total, &got, e)) != BBF_OK) return rc;
        if (!got) return BBF_E_FORMAT;   /* short */
        total += got;
    }
    return BBF_OK;
}

static int companion(const char *db, const char *suffix, char *out, size_t cap) {
    int n = snprintf(out, cap, "%s%s", db, suffix);
    return n > 0 && (size_t)n < cap ? BBF_OK : BBF_E_ARG;
}

/* size of a file by path, without opening it (A04: no handle, so no sharing interaction with live peers); -1 when
 * absent, -2 when it cannot be inspected or is not a regular file */
static int64_t file_size(const char *p) {
    uint64_t s = 0;
    int rc = bbf__path_size(p, &s);
    return rc == 1 ? (int64_t)s : rc == 0 ? -1 : -2;
}

int bbf_sqlite_peek(const char *db_path, unsigned char *page1, size_t cap, size_t *page1_len, bbf_sqlite_peek_info *info,
                    bbf_error *err) {
    char wal[1100], shm[1100], jnl[1100];
    unsigned char hdr[100], wh[32], fh[24];
    unsigned char *frame = NULL, *pend = NULL;
    bbf_file *f = NULL;
    bbf_error e;
    int rc;
    if (page1_len) *page1_len = 0;
    if (!db_path || !info || !page1 || cap < 512) return bbf_err(err, BBF_E_ARG, "sqlite_peek", "bad arguments");
    memset(info, 0, sizeof *info);
    if (companion(db_path, "-wal", wal, sizeof wal) || companion(db_path, "-shm", shm, sizeof shm) ||
        companion(db_path, "-journal", jnl, sizeof jnl))
        return bbf_err(err, BBF_E_ARG, "sqlite_peek", "path too long");
    info->db_bytes = file_size(db_path);
    info->wal_bytes = file_size(wal);
    info->shm_bytes = file_size(shm);
    info->journal_bytes = file_size(jnl);
    if (info->db_bytes == -2 || info->wal_bytes == -2 || info->shm_bytes == -2 || info->journal_bytes == -2)
        return bbf_err(err, BBF_E_IO, "sqlite_peek", "a registry file cannot be opened for reading");

    /* ---- main file */
    if (info->db_bytes > 0) {
        size_t want;
        if ((rc = bbf__file_open_observer(db_path, &f, &e)) != BBF_OK) return bbf_err(err, rc, "sqlite_peek", "%s", e.message);
        if (info->db_bytes < 100 || read_all(f, hdr, 100, &e) != BBF_OK || memcmp(hdr, "SQLite format 3", 16) != 0) {
            info->main_state = BBF_SQLITE_MAIN_NOT_SQLITE;
            bbf_file_close(f);
            goto wal_part;
        }
        info->page_size = ((uint32_t)hdr[16] << 8) | hdr[17];
        if (info->page_size == 1) info->page_size = 65536;
        if (info->page_size < 512 || (info->page_size & (info->page_size - 1))) { info->main_state = BBF_SQLITE_MAIN_BAD_HEADER; bbf_file_close(f); goto wal_part; }
        info->main_user_version = be32(hdr + 60);
        info->user_version = info->main_user_version;
        info->main_state = ((uint64_t)info->db_bytes % info->page_size) ? BBF_SQLITE_MAIN_TRUNCATED : BBF_SQLITE_MAIN_OK;
        want = info->page_size < cap ? info->page_size : cap;
        if (want > (uint64_t)info->db_bytes) want = (size_t)info->db_bytes;
        memcpy(page1, hdr, 100);
        if (want > 100 && read_all(f, page1 + 100, want - 100, &e) != BBF_OK) want = 100;
        if (page1_len) *page1_len = want;
        bbf_file_close(f);
        f = NULL;
    } else if (info->db_bytes == 0) {
        info->main_state = BBF_SQLITE_MAIN_EMPTY;
    } else {
        info->main_state = BBF_SQLITE_MAIN_ABSENT;
    }

wal_part:
    if (info->wal_bytes <= 0) { info->wal_state = info->wal_bytes == 0 ? BBF_SQLITE_WAL_EMPTY : BBF_SQLITE_WAL_NONE; goto done; }
    if (info->wal_bytes > (int64_t)BBF_SQLITE_PEEK_WAL_MAX) { info->wal_state = BBF_SQLITE_WAL_AMBIGUOUS; goto done; }
    if ((rc = bbf__file_open_observer(wal, &f, &e)) != BBF_OK) return bbf_err(err, rc, "sqlite_peek", "%s", e.message);
    {
        uint32_t magic, ver, psz, salt1, salt2, s0 = 0, s1 = 0, frames = 0, commits = 0, lastcommit_db = 0;
        int big, pend_has = 0;
        uint64_t off = 32;
        if (info->wal_bytes < 32 || read_all(f, wh, 32, &e) != BBF_OK) { info->wal_state = BBF_SQLITE_WAL_INVALID; goto wal_done; }
        magic = be32(wh);
        ver = be32(wh + 4);
        psz = be32(wh + 8);
        if ((magic != 0x377f0682u && magic != 0x377f0683u) || ver != 3007000u || psz < 512 || psz > 65536 || (psz & (psz - 1))) {
            info->wal_state = BBF_SQLITE_WAL_INVALID;
            goto wal_done;
        }
        big = (int)(magic & 1u);
        wal_cksum(big, wh, 24, &s0, &s1);
        if (s0 != be32(wh + 24) || s1 != be32(wh + 28)) { info->wal_state = BBF_SQLITE_WAL_INVALID; goto wal_done; }
        if (info->page_size && info->page_size != psz && info->main_state == BBF_SQLITE_MAIN_OK) { info->wal_state = BBF_SQLITE_WAL_AMBIGUOUS; goto wal_done; }
        info->wal_page_size = psz;
        salt1 = be32(wh + 16);
        salt2 = be32(wh + 20);
        frame = (unsigned char *)malloc(psz);
        pend = (unsigned char *)malloc(psz);
        if (!frame || !pend) { info->wal_state = BBF_SQLITE_WAL_AMBIGUOUS; goto wal_done; }
        while (off + 24 + psz <= (uint64_t)info->wal_bytes) {
            uint32_t pgno, dbsz, t0 = s0, t1 = s1;
            if (read_all(f, fh, 24, &e) != BBF_OK || read_all(f, frame, psz, &e) != BBF_OK) break;
            pgno = be32(fh);
            dbsz = be32(fh + 4);
            if (pgno == 0 || be32(fh + 8) != salt1 || be32(fh + 12) != salt2) break;
            wal_cksum(big, fh, 8, &t0, &t1);
            wal_cksum(big, frame, psz, &t0, &t1);
            if (t0 != be32(fh + 16) || t1 != be32(fh + 20)) break;
            s0 = t0; s1 = t1;
            frames++;
            off += 24 + psz;
            if (pgno == 1) { memcpy(pend, frame, psz); pend_has = 1; }
            if (dbsz) {   /* commit frame: everything up to here is committed */
                commits++;
                lastcommit_db = dbsz;
                if (pend_has) {
                    size_t want = psz < cap ? psz : cap;
                    memcpy(page1, pend, want);
                    if (page1_len) *page1_len = want;
                    info->page1_from_wal = 1;
                    pend_has = 0;
                }
            }
        }
        info->wal_frames = frames;
        info->wal_commits = commits;
        info->wal_db_pages = lastcommit_db;
        info->wal_state = commits ? BBF_SQLITE_WAL_COMMITTED : BBF_SQLITE_WAL_NO_COMMIT;
        if (info->page1_from_wal) {
            info->page_size = psz;
            if (!memcmp(page1, "SQLite format 3", 16)) info->user_version = be32(page1 + 60);
            else info->wal_state = BBF_SQLITE_WAL_AMBIGUOUS;   /* a committed page 1 that is not a database header */
        }
    }
wal_done:
    bbf_file_close(f);
done:
    free(frame);
    free(pend);
    bbf_err_clear(err);
    return BBF_OK;
}
