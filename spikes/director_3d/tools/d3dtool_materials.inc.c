/* d3dtool materials-test — material/asset pack tests (Phase 01R-B final pass, Fix A).
 * Reconstructed from the committed material system (the previous agent's local 10-test source was never pushed and is
 * not reproduced here). Included by d3dtool.c (shares result()).
 *
 *   d3dtool materials-test <packs_root> <locations_dir> <out_dir>
 *     packs_root = folder that holds bb.materials.core/1.0.0 and bb.assets.interior/1.0.0
 * Writes <out_dir>/materials_test.json and temporary pack copies under <out_dir>/tmp_packs. */

/* copy a pack (pack.json + every file it lists) so a test can tamper with the copy */
static int mt_copy_pack(const char *src, const char *dst, const char *skip_rel, const char *replace_json_from, const char *replace_json_to) {
    char p[900], q[900]; size_t n; char *pj; bj_doc d; bj_limits L; const bj_node *files, *f; int i;
    bb3d_join(p, sizeof p, src, "pack.json");
    if (!(pj = bb3d_read_file(p, &n, 1u << 20))) return -1;
    bj_default_limits(&L); memset(&d, 0, sizeof d);
    if (bj_parse(&d, pj, n, &L)) { free(pj); bj_free(&d); return -1; }
    files = bj_get(&d, bj_root(&d), "files");
    for (i = 0; files && (f = bj_child(&d, files, i)) != NULL; i++) {
        const bj_node *pn = bj_get(&d, f, "path"); char *buf, dirp[900]; size_t bn;
        if (!pn || pn->type != BJ_STR) continue;
        if (skip_rel && !strcmp(pn->str, skip_rel)) continue;
        bb3d_join(p, sizeof p, src, pn->str); bb3d_join(q, sizeof q, dst, pn->str);
        bb3d_dirname(dirp, sizeof dirp, q); bb3d_mkdirs(dirp);
        if (!(buf = bb3d_read_file(p, &bn, 64u << 20))) continue;
        bb3d_write_file(q, buf, bn); free(buf);
    }
    bj_free(&d);
    bb3d_mkdirs(dst);
    if (replace_json_from) {   /* textual edit of pack.json (e.g. version / schema), hashes of listed files stay valid */
        char *hit = strstr(pj, replace_json_from), *out;
        if (hit) {
            size_t a = (size_t)(hit - pj), fl = strlen(replace_json_from), tl = strlen(replace_json_to);
            out = (char *)malloc(n - fl + tl + 1);
            memcpy(out, pj, a); memcpy(out + a, replace_json_to, tl); memcpy(out + a + tl, hit + fl, n - a - fl); out[n - fl + tl] = 0;
            free(pj); pj = out; n = n - fl + tl;
        }
    }
    bb3d_join(q, sizeof q, dst, "pack.json"); bb3d_write_file(q, pj, n); free(pj);
    return 0;
}
static uint64_t mt_render_hash(bb3d_scene *s, const bb3d_matlib *lib, const char *base_dir, int W, int H, int *magenta) {
    bb3d_world *w = bb3d_world_create(); bb3d_frame f; bb3d_render_opts o; uint64_t h; float ext = s->room.width > s->room.depth ? s->room.width : s->room.depth; int i;
    memset(&f, 0, sizeof f); bb3d_world_set_base_dir(w, base_dir); if (lib) bb3d_world_set_materials(w, lib);
    bb3d_world_sync(w, s, 0, 0, NULL);
    memset(&o, 0, sizeof o); bb3d_view_orbit(&o.view, v3make(0, 0.3f, 0.9f), 28, 30, ext * 1.25f, 50, (float)W / H);
    o.flags = BB3D_DRAW_FIXTURES | BB3D_DRAW_SHADOWS; o.shot = 0; o.exclude_camera = -1;
    bb3d_frame_alloc(&f, W, H); bb3d_render(w, s, &o, &f); h = bb3d_frame_hash(&f);
    if (magenta) { *magenta = 0; for (i = 0; i < W * H; i++) { const uint8_t *px = f.rgba + (size_t)i * 4; if (px[0] > 150 && px[1] < 60 && px[2] > 150) (*magenta)++; } }
    bb3d_frame_free(&f); bb3d_world_destroy(w); return h;
}
static int cmd_materials_test(const char *root, const char *locdir, const char *out) {
    char core[700], interior[700], tmp[700], p[900], err[256], jp[800]; bb3d_matlib *lib = NULL, *full = NULL, *x; int i, ok;
    snprintf(core, sizeof core, "%s/bb.materials.core/1.0.0", root); snprintf(interior, sizeof interior, "%s/bb.assets.interior/1.0.0", root);
    snprintf(tmp, sizeof tmp, "%s/tmp_packs", out); bb3d_mkdirs(tmp);
    snprintf(jp, sizeof jp, "%s/materials_test.json", out);
    g_json = fopen(jp, "wb"); if (g_json) fputs("{\"kind\":\"blueberry.director3d.materials-test\",\"results\":[", g_json);

    /* 1 pack parsing + integrity */
    lib = bb3d_matlib_load(core, err, sizeof err);
    result("mat_pack_parse", lib && lib->n == 16 && lib->npacks == 1 && !strcmp(lib->id, "bb.materials.core") && !strcmp(lib->version, "1.0.0") && lib->hash_mismatches == 0 ? 1 : 0,
           "%s: %d materials, packs=%d, hash_mismatches=%d %s", lib ? lib->packs[0] : "-", lib ? lib->n : 0, lib ? lib->npacks : 0, lib ? lib->hash_mismatches : -1, lib ? "" : err);
    /* 2 texture loading */
    { int bad = 0, maxpx = 0; if (lib) for (i = 0; i < lib->ntex; i++) { if (lib->tex[i].w < 4 || lib->tex[i].h < 4 || lib->tex[i].w > BB3D_TEX_MAX_PX || lib->tex[i].h > BB3D_TEX_MAX_PX) bad++; if (lib->tex[i].w > maxpx) maxpx = lib->tex[i].w; }
      result("mat_texture_load", lib && lib->ntex > 0 && !bad && lib->missing_textures == 0 ? 1 : 0, "%d detail textures decoded, max %d px, %.2f MB decoded, missing=%d, out-of-range=%d",
             lib ? lib->ntex : 0, maxpx, lib ? lib->texture_bytes / 1048576.0 : 0, lib ? lib->missing_textures : -1, bad); }
    /* 3 missing texture fallback: copy without one texture -> pack loads, that material degrades to flat colour */
    {   const char *victim = NULL; int vi = -1; char dst[800];
        for (i = 0; lib && i < lib->n; i++) if (lib->m[i].tex >= 0) { vi = i; victim = strstr(lib->m[i].tex_path, "textures/"); break; }
        snprintf(dst, sizeof dst, "%s/missing_tex", tmp);
        ok = 0;
        if (victim && mt_copy_pack(core, dst, victim, NULL, NULL) == 0 && (x = bb3d_matlib_load(dst, err, sizeof err)) != NULL) {
            int idx = bb3d_matlib_find(x, lib->m[vi].id);
            ok = x->missing_textures == 1 && idx && x->m[idx - 1].tex < 0 && x->m[idx - 1].tex_path[0] == 0 && x->n == lib->n;
            result("mat_missing_texture_fallback", ok, "removed %s: pack still loads (%d materials), missing_textures=%d, %s -> flat colour", victim, x->n, x->missing_textures, lib->m[vi].id);
            bb3d_matlib_free(x);
        } else result("mat_missing_texture_fallback", 0, "could not prepare/load copy: %s", err);
    }
    /* 4 invalid package rejection */
    {   char d1[800], d2[800], d3[800], d4[800]; bb3d_matlib *a, *b, *c, *e; char e1[256] = "", e2[256] = "", e3[256] = "", e4[256] = "";
        snprintf(d1, sizeof d1, "%s/bad_schema", tmp); mt_copy_pack(core, d1, NULL, "blueberry.director.asset-pack/1", "blueberry.director.asset-pack/9");
        snprintf(d2, sizeof d2, "%s/tampered", tmp); mt_copy_pack(core, d2, NULL, NULL, NULL);
        bb3d_join(p, sizeof p, d2, "materials.json"); { size_t n; char *t = bb3d_read_file(p, &n, 1u << 20); if (t) { t[n / 2] = t[n / 2] == ' ' ? '\t' : ' '; bb3d_write_file(p, t, n); free(t); } }
        snprintf(d3, sizeof d3, "%s/malformed", tmp); bb3d_mkdirs(d3); bb3d_join(p, sizeof p, d3, "pack.json"); bb3d_write_file(p, "{\"schema\": \"blueberry.director.asset-pack/1\", \"id\": ", 52);
        snprintf(d4, sizeof d4, "%s/unsafe_id", tmp); mt_copy_pack(core, d4, NULL, "\"id\": \"bb.materials.core\"", "\"id\": \"../../evil\"");
        a = bb3d_matlib_load(d1, e1, sizeof e1); b = bb3d_matlib_load(d2, e2, sizeof e2); c = bb3d_matlib_load(d3, e3, sizeof e3); e = bb3d_matlib_load(d4, e4, sizeof e4);
        result("mat_invalid_pack_rejected", !a && !b && !c && !e, "schema: %s | tampered materials.json: %s | malformed JSON: %s | unsafe id: %s", a ? "ACCEPTED" : e1, b ? "ACCEPTED" : e2, c ? "ACCEPTED" : e3, e ? "ACCEPTED" : e4);
        bb3d_matlib_free(a); bb3d_matlib_free(b); bb3d_matlib_free(c); bb3d_matlib_free(e);
    }
    /* 5 version resolution: dependency order, exact versions, duplicate + conflicting versions refused */
    {   char e1[256] = "", e2[256] = "", e3[256] = "", why[160] = "", d5[800]; bb3d_matlib *alone; const char *r1, *r2; int dup, conflict;
        alone = bb3d_matlib_load(interior, e1, sizeof e1);                       /* needs bb.materials.core@1.0.0 first */
        full = bb3d_matlib_load(core, err, sizeof err);
        ok = full && bb3d_matlib_add_pack(full, interior, err, sizeof err) == 0;
        dup = full ? bb3d_matlib_add_pack(full, core, e2, sizeof e2) : 0;
        snprintf(d5, sizeof d5, "%s/interior_1_1_0", tmp); mt_copy_pack(interior, d5, NULL, "\"version\": \"1.0.0\",\n \"kind\"", "\"version\": \"1.1.0\",\n \"kind\"");
        conflict = full ? bb3d_matlib_add_pack(full, d5, e3, sizeof e3) : 0;
        r1 = bb3d_matlib_resolve_ref(full, "pack:sofa_two_seat@1.0.0", NULL, 0);
        r2 = bb3d_matlib_resolve_ref(full, "pack:sofa_two_seat@2.0.0", why, sizeof why);
        result("mat_version_resolution", !alone && ok && dup && conflict && r1 && !r2 && full->npacks == 2 ? 1 : 0,
               "dependency-less load refused (%s); core+interior active=%d; duplicate refused (%s); 1.1.0 over 1.0.0 refused (%s); pack:sofa_two_seat@1.0.0 %s; @2.0.0 -> %s",
               alone ? "ACCEPTED" : e1, full ? full->npacks : 0, dup ? e2 : "ACCEPTED", conflict ? e3 : "ACCEPTED", r1 ? "resolved" : "UNRESOLVED", r2 ? "RESOLVED" : why);
        bb3d_matlib_free(alone);
    }
    /* 6 UV mapping: box projection in metres / tile, follows instance scale, independent of position */
    {   bb3d_mesh m; float uv1[6], uv2[6], tile[2] = { 0.5f, 0.5f }, gray[3] = { 0.5f, 0.5f, 0.5f }; int t, top = -1; float span1 = 0, span2 = 0;
        bb3d_mesh_init(&m); bb3d_box(&m, m4identity(), v3make(0, 0, 0.5f), v3make(1, 1, 1), gray);
        for (t = 0; t < m.nt && top < 0; t++) { v3 a = m.v[m.idx[t * 3]], b = m.v[m.idx[t * 3 + 1]], c = m.v[m.idx[t * 3 + 2]]; v3 n = v3cross(v3sub(b, a), v3sub(c, a)); if (fabsf(n.z) > fabsf(n.x) && fabsf(n.z) > fabsf(n.y)) top = t; }
        if (top >= 0) { bb3d_tri_box_uv(&m, top, v3make(1, 1, 1), tile, uv1); bb3d_tri_box_uv(&m, top, v3make(2, 2, 1), tile, uv2);
            for (i = 0; i < 3; i++) { float du = fabsf(uv1[i * 2] - uv1[((i + 1) % 3) * 2]); if (du > span1) span1 = du; du = fabsf(uv2[i * 2] - uv2[((i + 1) % 3) * 2]); if (du > span2) span2 = du; } }
        result("mat_uv_mapping", top >= 0 && fabsf(span1 - 2.0f) < 1e-3f && fabsf(span2 - 4.0f) < 1e-3f, "1 m face / 0.5 m tile = %.3f repeats (expect 2), x2 instance scale = %.3f (expect 4)", span1, span2);
        bb3d_mesh_free(&m);
    }
    /* 7 material binding: asset parts + room surfaces get pack materials */
    {   bb3d_mesh m, fl, wl; float col[3] = { 0.55f, 0.36f, 0.22f }, fc[3] = { 0.6f, 0.5f, 0.4f }, wc[3] = { 0.9f, 0.9f, 0.88f }, gray[3]; int t, bound = 0, fb = 0, wb = 0; const char *asset = NULL;
        for (i = 0; full && i < full->nb; i++) if (full->b[i].primary) { asset = full->b[i].asset; break; }
        bb3d_mesh_init(&m); bb3d_mesh_init(&fl); bb3d_mesh_init(&wl);
        if (asset && bb3d_asset_build(asset, &m, col) == 0) { bb3d_matlib_bind_asset(full, asset, col, &m); for (t = 0; m.tmat && t < m.nt; t++) bound += m.tmat[t] > 0; }
        memcpy(gray, fc, sizeof gray); bb3d_box(&fl, m4identity(), v3make(0, 0, 0), v3make(4, 4, 0.02f), gray);
        memcpy(gray, wc, sizeof gray); bb3d_box(&wl, m4identity(), v3make(0, 2, 1.4f), v3make(4, 0.1f, 2.8f), gray);
        bb3d_matlib_bind_room(full, "oak parquet", "painted plaster", fc, wc, &fl, &wl);
        for (t = 0; fl.tmat && t < fl.nt; t++) fb += fl.tmat[t] > 0;
        for (t = 0; wl.tmat && t < wl.nt; t++) wb += wl.tmat[t] > 0;
        result("mat_binding", asset && bound > 0 && fb == fl.nt && wb == wl.nt, "asset %s: %d/%d triangles bound; floor %d/%d; wall %d/%d", asset ? asset : "-", bound, m.nt, fb, fl.nt, wb, wl.nt);
        bb3d_mesh_free(&m); bb3d_mesh_free(&fl); bb3d_mesh_free(&wl);
    }
    /* 8 asset lookup: catalog of the 12 curated models, every model imports with UVs/normals at its recorded size */
    {   int good = 0, nuv = 0, nn = 0; double worst = 0; char worst_id[64] = "";
        bj_doc ad; bj_limits L; size_t n; char *t; bb3d_join(p, sizeof p, interior, "ASSETS.json"); t = bb3d_read_file(p, &n, 1u << 20); bj_default_limits(&L); memset(&ad, 0, sizeof ad);
        if (t && !bj_parse(&ad, t, n, &L)) {
            for (i = 0; full && i < full->ncatalog; i++) {
                bb3d_mesh m; char e[160]; v3 lo, hi; const bj_node *list = bj_get(&ad, bj_root(&ad), "assets"), *it; int k; double dim[3] = { 0, 0, 0 };
                for (k = 0; list && (it = bj_child(&ad, list, k)) != NULL; k++) { const bj_node *idn = bj_get(&ad, it, "id"), *dm = bj_get(&ad, it, "dimensions_m");
                    if (idn && idn->type == BJ_STR && !strcmp(idn->str, full->catalog[i].id) && dm && dm->count == 3) { dim[0] = bj_child(&ad, dm, 0)->num; dim[1] = bj_child(&ad, dm, 1)->num; dim[2] = bj_child(&ad, dm, 2)->num; } }
                bb3d_mesh_init(&m);
                if (bb3d_glb_import_ex(full->catalog[i].file, &m, BB3D_IMPORT_MAX_TRIS, full, e, sizeof e) == 0 && m.nt > 0) {
                    double dx, dy, dz, rel;
                    bb3d_mesh_bounds(&m, &lo, &hi); dx = hi.x - lo.x; dy = hi.y - lo.y; dz = hi.z - lo.z;     /* Z-up: (x, -z, y) of glTF */
                    rel = fmax(fabs(dx - dim[0]) / fmax(dim[0], 1e-3), fmax(fabs(dy - dim[2]) / fmax(dim[2], 1e-3), fabs(dz - dim[1]) / fmax(dim[1], 1e-3)));
                    if (rel > worst) { worst = rel; snprintf(worst_id, sizeof worst_id, "%s", full->catalog[i].id); }
                    if (rel < 0.02) good++;
                    nuv += m.uv != NULL; nn += m.n != NULL;
                }
                bb3d_mesh_free(&m);
            }
        }
        if (t) free(t); bj_free(&ad);
        result("mat_asset_lookup", full && full->ncatalog == 12 && good == 12 && nuv == 12 && nn == 12 && bb3d_matlib_model_for(full, "plant") != NULL,
               "catalog %d models; %d import at recorded size (worst %.2f%% %s); UVs %d, normals %d; plant override %s",
               full ? full->ncatalog : 0, good, worst * 100, worst_id, nuv, nn, bb3d_matlib_model_for(full, "plant") ? "present" : "MISSING");
    }
    /* 9 + 10 CPU rendering with materials, and A0 compatibility (no pack = byte-identical to the flat baseline) */
    {   bb3d_scene *s = scene_alloc(); bb3d_errors e; uint64_t h0, h0b, h1, h1b, hback; char base[700];
        snprintf(p, sizeof p, "%s/owner_01_home_office.plan.json", locdir); bb3d_dirname(base, sizeof base, p);
        if (bb3d_scene_load(s, p, &e) == 0) {
            h0 = mt_render_hash(s, NULL, base, 480, 270, NULL); h1 = mt_render_hash(s, full, base, 480, 270, NULL);
            h1b = mt_render_hash(s, full, base, 480, 270, NULL); h0b = mt_render_hash(s, NULL, base, 480, 270, NULL);
            {   bb3d_world *w = bb3d_world_create(); bb3d_frame f; bb3d_render_opts o; float ext = s->room.width > s->room.depth ? s->room.width : s->room.depth;
                memset(&f, 0, sizeof f); bb3d_world_set_base_dir(w, base); bb3d_world_set_materials(w, full); bb3d_world_sync(w, s, 0, 0, NULL);
                bb3d_world_set_materials(w, NULL); bb3d_world_sync(w, s, 0, 0, NULL);   /* materials off again in the same world */
                memset(&o, 0, sizeof o); bb3d_view_orbit(&o.view, v3make(0, 0.3f, 0.9f), 28, 30, ext * 1.25f, 50, 480.0f / 270);
                o.flags = BB3D_DRAW_FIXTURES | BB3D_DRAW_SHADOWS; o.shot = 0; o.exclude_camera = -1;
                bb3d_frame_alloc(&f, 480, 270); bb3d_render(w, s, &o, &f); hback = bb3d_frame_hash(&f); bb3d_frame_free(&f); bb3d_world_destroy(w); }
            result("mat_cpu_render", h1 != h0 && h1 == h1b, "Home Office 480x270: materials %016llx (repeat %016llx, deterministic) differs from flat %016llx", (unsigned long long)h1, (unsigned long long)h1b, (unsigned long long)h0);
            result("mat_a0_compatibility", h0 == h0b && hback == h0, "no pack %016llx == repeat %016llx == materials on->off in one world %016llx", (unsigned long long)h0, (unsigned long long)h0b, (unsigned long long)hback);
        } else { result("mat_cpu_render", 0, "cannot load %s", p); result("mat_a0_compatibility", 0, "cannot load %s", p); }
        free(s);
    }
    /* 11 versioned pack references in a scene: save/reopen keeps them; installed -> model, missing -> visible placeholder */
    {   bb3d_scene *s = scene_alloc(), *s2 = scene_alloc(); bb3d_errors e; char sp[800], base[700]; int mag_on = -1, mag_off = -1, kept = 0;
        snprintf(p, sizeof p, "%s/../fixtures/asset_gallery/asset_gallery.json", locdir); bb3d_dirname(base, sizeof base, p);
        if (bb3d_scene_load(s, p, &e) == 0) {
            snprintf(sp, sizeof sp, "%s/asset_gallery_saved.json", out); bb3d_scene_save(s, sp);
            if (bb3d_scene_load(s2, sp, &e) == 0) { kept = 1; for (i = 0; i < s->n_objects; i++) if (strcmp(s->objects[i].asset, s2->objects[i].asset)) kept = 0; }
            mt_render_hash(s2, full, base, 480, 270, &mag_on); mt_render_hash(s2, lib, base, 480, 270, &mag_off);
            result("mat_pack_ref_scene", kept && mag_on == 0 && mag_off > 50, "%d objects, pack refs preserved on save/reopen=%d; magenta px with interior pack=%d, with core only (pack missing)=%d",
                   s->n_objects, kept, mag_on, mag_off);
        } else result("mat_pack_ref_scene", 0, "cannot load %s: %s", p, e.n ? e.msg[0] : "?");
        free(s); free(s2);
    }
    /* 12 malformed / hostile inputs: bad references rejected by validation, oversized texture refused */
    {   static const char *BAD[] = { "pack:sofa_two_seat", "pack:Sofa@1.0.0", "pack:sofa@1.0", "pack:sofa@1..0", "pack:../x@1.0.0", "pack:sofa@1.0.0.0", "pack:@1.0.0", NULL };
        int rej = 0, nb = 0; char dst[800]; bb3d_matlib *big; char e5[256] = ""; int big_ok = 0;
        for (i = 0; BAD[i]; i++, nb++) rej += bb3d_pack_ref_parse(BAD[i], NULL, 64, NULL, 32) != 0;
        /* a 2048x2048 texture (above BB3D_TEX_MAX_PX) with a valid hash must be refused by the decoder, not loaded */
        snprintf(dst, sizeof dst, "%s/oversized", tmp);
        if (lib && mt_copy_pack(core, dst, NULL, NULL, NULL) == 0) {
            int vi = -1; for (i = 0; i < lib->n; i++) if (lib->m[i].tex >= 0) { vi = i; break; }
            if (vi >= 0) {
                const char *rel = strstr(lib->m[vi].tex_path, "textures/"); char *pj; size_t n; char hex[65], oldhex[65], fp[900];
                bb3d_frame f; memset(&f, 0, sizeof f); bb3d_frame_alloc(&f, 2048, 2048); memset(f.rgba, 180, (size_t)2048 * 2048 * 4);
                bb3d_join(fp, sizeof fp, dst, rel); bb3d_sha256_file(fp, oldhex);
                { char png[900]; snprintf(png, sizeof png, "%s.tmp.png", fp); bb3d_png_write(png, &f); { size_t bn; char *b = bb3d_read_file(png, &bn, 64u << 20); if (b) { bb3d_write_file(fp, b, bn); free(b); } } remove(png); }
                bb3d_frame_free(&f); bb3d_sha256_file(fp, hex);
                bb3d_join(p, sizeof p, dst, "pack.json");
                if ((pj = bb3d_read_file(p, &n, 1u << 20)) != NULL) { char *h = strstr(pj, oldhex); if (h) memcpy(h, hex, 64); bb3d_write_file(p, pj, n); free(pj); }
                big = bb3d_matlib_load(dst, e5, sizeof e5);
                big_ok = big && big->missing_textures == 1;
                bb3d_matlib_free(big);
            }
        }
        result("mat_malformed_inputs", rej == nb && big_ok, "%d/%d malformed pack references rejected; 2048 px texture (hash-valid) refused, material degraded=%d", rej, nb, big_ok);
    }
    bb3d_matlib_free(lib); bb3d_matlib_free(full);
    if (g_json) { fprintf(g_json, "],\"pass\":%d,\"fail\":%d,\"not_run\":%d}\n", g_pass, g_fail, g_notrun); fclose(g_json); g_json = NULL; }
    printf("SUMMARY materials pass=%d fail=%d not_run=%d\n", g_pass, g_fail, g_notrun);
    return g_fail ? 1 : 0;
}

/* d3dtool [--packs-file=F | --materials=D,...] pack-refs SCENE: list every versioned pack reference and whether the active
 * packs resolve it (exact version). Exit 0 = all resolved (or none), 3 = at least one unresolved (scene still renders
 * with visible placeholders), 1 = scene invalid. */
static int cmd_pack_refs(const char *path) {
    bb3d_scene *s = scene_alloc(); int i, n = 0, bad = 0;
    if (load_or_report(s, path)) { free(s); return 1; }
    printf("packs active: %d", g_matlib ? g_matlib->npacks : 0);
    for (i = 0; g_matlib && i < g_matlib->npacks; i++) printf("%s%s", i ? ", " : " (", g_matlib->packs[i]);
    printf("%s\n", g_matlib && g_matlib->npacks ? ")" : "");
    for (i = 0; i < s->n_objects; i++) {
        const char *ref = s->objects[i].asset; char why[200]; const char *f;
        if (strncmp(ref, "pack:", 5)) continue;
        n++; f = bb3d_matlib_resolve_ref(g_matlib, ref, why, sizeof why);
        if (f) printf("REF %-28s %-40s RESOLVED %s\n", s->objects[i].id, ref, f);
        else { printf("REF %-28s %-40s UNRESOLVED %s (placeholder)\n", s->objects[i].id, ref, why); bad++; }
    }
    printf("RESULT pack_refs %s %d references, %d unresolved\n", bad ? "UNRESOLVED" : "OK", n, bad);
    free(s); return bad ? 3 : 0;
}
