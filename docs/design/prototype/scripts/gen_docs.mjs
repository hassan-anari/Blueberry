// Generate draft galleries, screen interaction specifications and the requirement traceability register
// from the screen definitions + SCREEN_INVENTORY.json + FEATURE_INVENTORY.json.  usage: node scripts/gen_docs.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { setCtx } from '../src/components.mjs';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const DESIGN = path.resolve(ROOT, '..');
const DRAFTS = path.join(DESIGN, 'layouts', 'drafts');
const SPECS = path.join(DESIGN, 'specifications');
fs.mkdirSync(SPECS, { recursive: true });
const inv = JSON.parse(fs.readFileSync(path.join(DESIGN, 'SCREEN_INVENTORY.json'), 'utf8'));
const feats = Object.fromEntries(JSON.parse(fs.readFileSync(path.join(DESIGN, '..', 'freeze', 'FEATURE_INVENTORY.json'), 'utf8')).features.map((f) => [f.id, f]));
const surf = Object.fromEntries(inv.surfaces.map((s) => [s.id, s]));
setCtx('en', 'dark');
const files = fs.readdirSync(path.join(ROOT, 'src', 'screens')).filter((f) => f.endsWith('.mjs')).sort();
const screens = [];
for (const f of files) for (const s of (await import(path.join(ROOT, 'src', 'screens', f))).default) screens.push(s);
const APPROVED = { 'HOME-01': 'HOME-01-Overview.png', 'DIR-03': 'DIR-03-Director-Scene-Editor.png', 'SUB-02': 'SUB-02-Subtitle-Studio.png' };
const BATCH = { '02': 'Access & Brand', '03': 'Planning', '04': 'Discovery & AI', '05': 'Director & Media', '06': 'Subtitle & Publishing', '07': 'Automation, Inbox & Analytics', '08': 'Settings', '09': 'Shared overlay families', '10': 'External web / operator surfaces' };
const sub = (s) => ({ shared_surface: 'shared/', external_surface: 'external/' }[surf[s.id]?.kind] || '');
const png = (s, v = 'en-dark') => (v === 'en-dark' ? `${sub(s)}${s.id}-${s.slug}.png` : `variants/${v}/${sub(s)}${s.id}-${s.slug}.png`);
const exists = (rel) => fs.existsSync(path.join(DRAFTS, rel));
const VARS = ['en-light', 'fa-dark', 'fa-light'];
const productScreens = screens.filter((s) => !s.id.startsWith('LIB-'));

// ---------- galleries ----------
const banner = '> **Status: DRAFT PROPOSALS — not owner-approved.** Only the owner can approve visual designs. Owner-approved references stay in [../README.md](../README.md). All sample content is fictional **design fixture data**.\n';
const batchMd = (b) => {
  const list = productScreens.filter((s) => s.batch === b);
  return `# Batch ${b} — ${BATCH[b]} (draft gallery)\n\n${banner}\n[← All drafts](README.md)\n\n${list.map((s) => `- [${s.id} — ${s.name}](#${s.id.toLowerCase()})`).join('\n')}\n\n${list.map((s) => `## ${s.id}\n\n**${s.name}** · route \`${surf[s.id].route}\` · ${surf[s.id].features.length} mapped requirements · [spec](../../specifications/SCREEN_SPECIFICATIONS.md#${s.id.toLowerCase()})\n\n![${s.id} ${s.name}](${png(s)})\n${s.validate ? `\nValidation variants: ${VARS.map((v) => `[${v}](${png(s, v)})`).join(' · ')}\n` : ''}`).join('\n')}`;
};
for (const b of Object.keys(BATCH)) fs.writeFileSync(path.join(DRAFTS, `BATCH-${b}.md`), batchMd(b));
const desktop = productScreens.filter((s) => surf[s.id].kind === 'desktop');
const shared = productScreens.filter((s) => surf[s.id].kind === 'shared_surface');
const external = productScreens.filter((s) => surf[s.id].kind === 'external_surface');
const allPng = [];
const walk = (d) => fs.readdirSync(d, { withFileTypes: true }).forEach((e) => (e.isDirectory() ? walk(path.join(d, e.name)) : e.name.endsWith('.png') && allPng.push(path.relative(DRAFTS, path.join(d, e.name)))));
walk(DRAFTS);
const validated = productScreens.filter((s) => s.validate);
const index = `# Proposed layout gallery (drafts)

${banner}
| Set | Count | Location |
|---|---|---|
| Owner-approved desktop references (unchanged) | 3 | [../README.md](../README.md) — ${Object.keys(APPROVED).join(', ')} |
| **New desktop archetype drafts** | ${desktop.length} | this folder |
| Shared overlay family drafts | ${shared.length} | [shared/](shared/) |
| External web / operator surface drafts | ${external.length} | [external/](external/) |
| Validation variants (EN Light, FA Dark, FA Light) | ${validated.length} screens × 3 | [variants/](variants/) |
| Component library state sheets | 2 | [components/](components/) |
| **PNG files in drafts/** | ${allPng.length} | — |

Desktop coverage: 3 approved + ${desktop.length} drafts = ${3 + desktop.length} of ${inv.counts.desktop} archetypes. Primary review set: English Dark, 1600 × 1000 px.

## Batch galleries

${Object.entries(BATCH).map(([b, n]) => `- [Batch ${b} — ${n}](BATCH-${b}.md)`).join('\n')}

## All desktop archetypes

| ID | Screen | Status | Primary (EN Dark) | Variants |
|---|---|---|---|---|
${inv.surfaces.filter((s) => s.kind === 'desktop').map((s) => { const d = desktop.find((x) => x.id === s.id); if (APPROVED[s.id]) return `| ${s.id} | ${s.title} | Owner-approved reference | [PNG](../${APPROVED[s.id]}) | — |`; return `| ${s.id} | ${d.name} | Draft proposal | [PNG](${png(d)}) | ${d.validate ? VARS.map((v) => `[${v}](${png(d, v)})`).join(' · ') : '—'} |`; }).join('\n')}

## Shared overlay families (not counted as desktop archetypes)

| ID | Overlay | Primary | Variants |
|---|---|---|---|
${shared.map((s) => `| ${s.id} | ${s.name} | [PNG](${png(s)}) | ${s.validate ? VARS.map((v) => `[${v}](${png(s, v)})`).join(' · ') : '—'} |`).join('\n')}

## External web / operator surfaces (separate workstream)

| ID | Surface | Primary |
|---|---|---|
${external.map((s) => `| ${s.id} | ${s.name} | [PNG](${png(s)}) |`).join('\n')}

## Component library

- [Dark](components/LIB-01-Component-Library-Dark.png) · [Light](components/LIB-01-Component-Library-Light.png) — see [COMPONENT_SPECIFICATIONS.md](../../specifications/COMPONENT_SPECIFICATIONS.md)

Regenerate: \`cd docs/design/prototype && node build.mjs && python3 scripts/render.py && node scripts/gen_docs.mjs\`.
`;
fs.writeFileSync(path.join(DRAFTS, 'README.md'), index);

// ---------- screen interaction specifications ----------
const specMd = `# Screen interaction specifications (draft)

Generated from the editable screen definitions in \`prototype/src/screens/*.mjs\` and the official mapping in \`SCREEN_INVENTORY.json\`. Drafts are proposals, not owner-approved. Shared navigation: persistent sidebar (collapsible to a 68 px icon rail), top bar with page title or editor breadcrumb, global search (OV-02), Job Center (OV-03), notifications, help and account; contextual Agent dock (OV-01) on the trailing edge. Minimum supported window: 1280 × 720 logical px (sidebar collapses automatically below 1440 px for editor screens). All metrics are logical px at 100 % scaling; layouts are validated at 1600 × 1000 and must scale to 200 % DPI without layout changes beyond the documented collapses.

${productScreens.map((s) => { const i = surf[s.id]; const sp = s.spec || {}; return `## ${s.id}

**${s.name}** — ${i.kind.replace('_', ' ')} · route \`${i.route}\` · batch ${s.batch} · [image](../layouts/drafts/${png(s)})${s.validate ? ' · validated in EN/FA × Dark/Light' : ''}

- **Primary workflow:** ${sp.workflow || '—'}
- **Contextual actions:** ${(sp.actions || []).join('; ') || '—'}
- **States designed or specified:** ${(sp.states || []).join('; ') || '—'}
- **Minimum-size behaviour:** ${sp.minSize || '—'}
- **Mapped requirements (${i.features.length}):** ${i.features.map((f) => `${f}${feats[f] ? ` ${feats[f].title}` : ''}${feats[f] && feats[f].version !== 'V1' ? ` (${feats[f].version})` : ''}`).join('; ')}
`; }).join('\n')}`;
fs.writeFileSync(path.join(SPECS, 'SCREEN_SPECIFICATIONS.md'), specMd);

// ---------- traceability register ----------
const rows = inv.coverage.map((c) => {
  const f = feats[c.feature_id] || {};
  const refs = c.surface_ids.map((id) => { if (APPROVED[id]) return { id, status: 'approved', image: `docs/design/layouts/${APPROVED[id]}` }; const s = productScreens.find((x) => x.id === id); if (s && exists(png(s))) return { id, status: 'draft', image: `docs/design/layouts/drafts/${png(s)}` }; return { id, status: surf[id] ? surf[id].kind : 'unknown', image: null }; });
  return { feature_id: c.feature_id, title: f.title, version: c.version, surfaces: refs, visual: refs.some((r) => r.image) };
});
fs.writeFileSync(path.join(SPECS, 'TRACEABILITY.json'), JSON.stringify({ generated_from: ['SCREEN_INVENTORY.json', 'freeze/FEATURE_INVENTORY.json'], status: 'DRAFT', total: rows.length, with_visual: rows.filter((r) => r.visual).length, rows }, null, 1));
const v1 = rows.filter((r) => r.version === 'V1');
const tm = `# Design-to-requirement traceability register (draft)

Generated by \`prototype/scripts/gen_docs.mjs\`. Every requirement in the frozen feature inventory is listed with the screen IDs it maps to (from \`SCREEN_INVENTORY.json\`) and the visual reference that covers it. *approved* = owner-approved reference; *draft* = new proposal in \`layouts/drafts/\`; *cross_cutting / disabled_placeholder / deferred* = intentionally not a screen.

- Requirements: **${rows.length}** (V1 ${v1.length}, deferred/other ${rows.length - v1.length})
- With at least one visual reference: **${rows.filter((r) => r.visual).length}**; V1 with visual: **${v1.filter((r) => r.visual).length} / ${v1.length}**
- V1 requirements without a visual (cross-cutting only): ${v1.filter((r) => !r.visual).map((r) => r.feature_id).join(', ') || 'none'}

| Requirement | Title | Ver. | Surfaces (status) |
|---|---|---|---|
${rows.map((r) => `| ${r.feature_id} | ${r.title || ''} | ${r.version} | ${r.surfaces.map((x) => (x.image ? `[${x.id}](../${x.image.replace('docs/design/', '')}) (${x.status})` : `${x.id} (${x.status})`)).join(', ')} |`).join('\n')}
`;
fs.writeFileSync(path.join(SPECS, 'TRACEABILITY.md'), tm);
console.log(`gallery: ${desktop.length} desktop, ${shared.length} shared, ${external.length} external, ${allPng.length} png; traceability ${rows.filter((r) => r.visual).length}/${rows.length} visual`);
