// Generate draft galleries, screen interaction specifications and the requirement traceability register
// from the screen definitions + SCREEN_INVENTORY.json + FEATURE_INVENTORY.json.  usage: node scripts/gen_docs.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { setCtx } from '../src/components.mjs';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const DESIGN = path.resolve(ROOT, '..');
const SPECS = path.join(DESIGN, 'specifications');
fs.mkdirSync(SPECS, { recursive: true });
const inv = JSON.parse(fs.readFileSync(path.join(DESIGN, 'SCREEN_INVENTORY.json'), 'utf8'));
const feats = Object.fromEntries(JSON.parse(fs.readFileSync(path.join(DESIGN, '..', 'freeze', 'FEATURE_INVENTORY.json'), 'utf8')).features.map((f) => [f.id, f]));
const surf = Object.fromEntries(inv.surfaces.map((s) => [s.id, s]));
setCtx('en', 'dark');
const files = fs.readdirSync(path.join(ROOT, 'src', 'screens')).filter((f) => f.endsWith('.mjs')).sort();
const screens = [];
for (const f of files) for (const s of (await import(path.join(ROOT, 'src', 'screens', f))).default) screens.push(s);
const REG = JSON.parse(fs.readFileSync(path.join(DESIGN, 'APPROVAL_REGISTER.json'), 'utf8'));
const LAYOUTS = path.join(DESIGN, 'layouts');
const st = (id) => REG.surfaces[id]?.status;
const sub = (s) => ({ shared_surface: 'shared/', external_surface: 'external/' }[surf[s.id]?.kind] || '');
const VARS = ['en-light', 'fa-dark', 'fa-light'];
const productScreens = screens.filter((s) => !s.id.startsWith('LIB-'));
// canonical image path relative to docs/design/layouts for a surface + variant (all surfaces approved since 2026-12-08)
const img = (s, v = 'en-dark') => {
  const k = surf[s.id]?.kind;
  if (k === 'external_surface') return `deferred/external/${s.id}-${s.slug}.png`;
  if (v.endsWith('-min')) return `min-size/${v.replace('-min', '')}/${sub(s)}${s.id}-${s.slug}.png`;
  return v === 'en-dark' ? `${sub(s)}${s.id}-${s.slug}.png` : `variants/${v}/${sub(s)}${s.id}-${s.slug}.png`;
};
const exists = (rel) => fs.existsSync(path.join(LAYOUTS, rel));
const varLinks = (s, pre = '') => [...VARS, 'en-dark-min', 'fa-dark-min'].filter((v) => exists(img(s, v))).map((v) => `[${v.endsWith('-min') ? `min ${v.replace('-min', '')}` : v}](${pre}${img(s, v)})`).join(' · ') || '—';
const desktop = productScreens.filter((s) => surf[s.id].kind === 'desktop');
const shared = productScreens.filter((s) => surf[s.id].kind === 'shared_surface');
const external = productScreens.filter((s) => surf[s.id].kind === 'external_surface');
const pngCount = (d) => { let n = 0; const w = (x) => fs.readdirSync(x, { withFileTypes: true }).forEach((e) => (e.isDirectory() ? w(path.join(x, e.name)) : e.name.endsWith('.png') && n++)); if (fs.existsSync(d)) w(d); return n; };
const STATUS = { owner_approved: 'Owner-approved', visually_acceptable_deferred: 'Visually acceptable — deferred' };
const histCount = pngCount(path.join(LAYOUTS, 'history'));
const canonCount = pngCount(LAYOUTS) - histCount;
const rc = (id) => (REG.surfaces[id]?.regression_correction ? ` · regression correction: ${REG.surfaces[id].regression_correction}` : '');
const promoted = desktop.filter((s) => REG.surfaces[s.id]?.history);

// ---------- canonical gallery (layouts/README.md) ----------
const approvedMd = `# Blueberry layouts — canonical owner-approved gallery (design frozen)

Final owner approval 2026-12-08 (${REG.final_owner_approval.split(' — ')[0]}); first owner review 2026-12-07 against \`${REG.reviewed_baseline.slice(0, 7)}\`. Register: [APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json) · [APPROVAL_REGISTER.md](../specifications/APPROVAL_REGISTER.md). Every canonical PNG here is a render of the canonical editable source in [../prototype/](../prototype/README.md). Design approval is not implementation acceptance.

| Set | Count | Location |
|---|---|---|
| Owner-approved desktop archetypes | ${desktop.filter((s) => st(s.id) === 'owner_approved').length} | this folder |
| Owner-approved shared overlay families | ${shared.filter((s) => st(s.id) === 'owner_approved').length} | [shared/](shared/) |
| Owner-approved component library references (Dark, Light) | 2 | [components/](components/) |
| Visually accepted external surfaces (development deferred) | ${external.length} | [deferred/](deferred/README.md) |
| **Base design references** | **${desktop.length + shared.length + 2 + external.length}** | |
| Validation variants (EN Light, FA Dark, FA Light) | ${productScreens.filter((s) => s.validate).length} surfaces | [variants/](variants/) |
| Minimum-size renders (1280 × 800, collapsed sidebar; EN Dark, FA Dark) | ${productScreens.filter((s) => s.compact).length} screens | [min-size/](min-size/) |
| Historical references (not canonical) | ${histCount} PNG | [history/](history/) |

Canonical PNG files (excluding history): ${canonCount}. Total PNG files under layouts/: ${pngCount(LAYOUTS)}.

## Desktop layouts (${desktop.length})

| ID | Screen | Route | Primary (EN Dark) | Variants and minimum size |
|---|---|---|---|---|
${inv.surfaces.filter((x) => x.kind === 'desktop').map((x) => { const s = desktop.find((d) => d.id === x.id); return `| ${x.id} | ${s.name} | \`${x.route}\` | [PNG](${img(s)})${rc(x.id)} | ${varLinks(s)} |`; }).join('\n')}

## Shared overlay families (11, not counted as desktop archetypes)

| ID | Overlay | Primary | Variants |
|---|---|---|---|
${shared.map((s) => `| ${s.id} | ${s.name} | [PNG](${img(s)})${rc(s.id)} | ${varLinks(s)} |`).join('\n')}

## Component libraries

[Dark](components/LIB-01-Component-Library-Dark.png) · [Light](components/LIB-01-Component-Library-Light.png) — [COMPONENT_SPECIFICATIONS.md](../specifications/COMPONENT_SPECIFICATIONS.md)

## Promoted at closure (2026-12-08)

The four corrected layouts were promoted from the former \`drafts/\` gallery with their EN/FA × Dark/Light and minimum-size renders: ${promoted.map((s) => `[${s.id}](${img(s)}) \`${surf[s.id].route}\``).join(' · ')}. The eight approved regression corrections (${Object.entries(REG.surfaces).filter(([, v]) => v.regression_correction).map(([id]) => id).join(', ')}) replaced their earlier canonical renders; the superseded revisions remain reachable in Git history at \`7951d224c60dd881fac8fc494a982c06d414992e\`. See [drafts/README.md](drafts/README.md) for the old → new path map.

## History (not canonical)

- [history/pilot-2026-12-07/](history/pilot-2026-12-07/) — the three original pilot images (HOME-01, DIR-03, SUB-02), byte-identical to their original blobs; historical visual-direction references, superseded by the canonical layouts above.
- [history/rejected/SOC-03-Post-Composer-5b59797.png](history/rejected/SOC-03-Post-Composer-5b59797.png) — the rejected render, kept as defect evidence ([SOC03_ROOT_CAUSE.md](../specifications/SOC03_ROOT_CAUSE.md)).
`;
fs.writeFileSync(path.join(LAYOUTS, 'README.md'), approvedMd);

// ---------- closed drafts gallery (layouts/drafts/README.md): path map only ----------
fs.mkdirSync(path.join(LAYOUTS, 'drafts'), { recursive: true });
const moved = [];
for (const s of promoted) for (const v of ['en-dark', ...VARS, 'en-dark-min', 'fa-dark-min']) { const to = img(s, v); const from = v === 'en-dark' ? `${s.id}-${s.slug}.png` : v.endsWith('-min') ? `min-size/${v.replace('-min', '')}/${s.id}-${s.slug}.png` : `variants/${v}/${s.id}-${s.slug}.png`; if (exists(to)) moved.push(`| \`drafts/${from}\` | [${to}](../${to}) |`); }
for (const [id] of Object.entries(REG.surfaces).filter(([, v]) => v.regression_correction)) { const s = productScreens.find((x) => x.id === id); for (const v of ['en-dark', ...VARS]) { const to = img(s, v); if (exists(to) && (v === 'en-dark' || ['AUTO-02', 'PLAN-01', 'SET-01'].includes(id) && (id === 'PLAN-01' || v === 'en-light'))) moved.push(`| \`drafts/regression-fixes/${to}\` | [${to}](../${to}) |`); } }
fs.writeFileSync(path.join(LAYOUTS, 'drafts', 'README.md'), `# Drafts — closed

> The draft and re-review galleries were closed on 2026-12-08, when the owner approved the four corrected layouts and the eight regression corrections. Nothing here is current; the canonical gallery is [../README.md](../README.md).

Every former draft file was promoted to its canonical path (Git history keeps the earlier bytes at \`7951d224c60dd881fac8fc494a982c06d414992e\`):

| Former path (7951d22) | Canonical path |
|---|---|
${moved.join('\n')}
`);

fs.writeFileSync(path.join(LAYOUTS, 'deferred', 'README.md'), `# Deferred external surfaces

Visually acceptable to the owner (2026-12-07; confirmed 2026-12-08); implementation and further website development are deferred. Not part of the 46 desktop archetypes. Their documented requirements stay in SCREEN_INVENTORY.json.

| ID | Surface | Image |
|---|---|---|
${external.map((s) => `| ${s.id} | ${s.name} | [PNG](${img(s).replace('deferred/', '')}) |`).join('\n')}
`);

// ---------- approval register (markdown) ----------
fs.writeFileSync(path.join(SPECS, 'APPROVAL_REGISTER.md'), `# Owner approval register

Source of truth: [../APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json). First owner review: \`${REG.reviewed_baseline}\`, ${REG.owner_review}. Final: ${REG.final_owner_approval}

${REG.rules.map((r) => `- ${r}`).join('\n')}

| Count | |
|---|---|
| Owner-approved desktop layouts | ${REG.counts.owner_approved_desktop} |
| Owner-approved shared overlay families | ${REG.counts.owner_approved_overlays} |
| Owner-approved component library references | ${REG.counts.owner_approved_component_libraries} |
| Visually acceptable external surfaces, deferred | ${REG.counts.deferred_external} |
| **Base design references** | ${REG.counts.base_design_references} |
| Approved regression corrections (promoted) | ${REG.counts.approved_regression_corrections} |

| Surface | Status | Note |
|---|---|---|
${Object.entries(REG.surfaces).map(([id, v]) => `| ${id} | ${STATUS[v.status] || v.status} | ${[v.approved_on ? `approved ${v.approved_on}` : '', v.history, v.note, v.regression_correction ? `regression correction approved ${v.correction_approved_on}: ${v.regression_correction}` : ''].filter(Boolean).join(' · ')} |`).join('\n')}
`);

// ---------- screen interaction specifications ----------
const specMd = `# Screen interaction specifications

Generated from the editable screen definitions in \`prototype/src/screens/*.mjs\` and the official mapping in \`SCREEN_INVENTORY.json\`. Status per screen follows APPROVAL_REGISTER.json (design frozen 2026-12-08; design approval is not implementation acceptance). Shared navigation: persistent sidebar (collapsible to a 68 px icon rail), top bar with page title or editor breadcrumb, global search (OV-02), Job Center (OV-03), notifications, help and account; contextual Agent dock (OV-01) on the trailing edge. Minimum supported window: 1280 × 720 logical px (sidebar collapses automatically below 1440 px for editor screens). All metrics are logical px at 100 % scaling; layouts are validated at 1600 × 1000 and must scale to 200 % DPI without layout changes beyond the documented collapses.

${productScreens.map((s) => { const i = surf[s.id]; const sp = s.spec || {}; return `## ${s.id}

**${s.name}** — ${i.kind.replace('_', ' ')} · route \`${i.route || '—'}\` · status: ${STATUS[st(s.id)] || '—'} · [image](../layouts/${img(s)})${s.validate ? ' · rendered in EN/FA × Dark/Light' : ''}${s.compact ? ` · [minimum-size render](../layouts/${img(s, 'en-dark-min')})` : ''}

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
  const refs = c.surface_ids.map((id) => { const s = productScreens.find((x) => x.id === id); if (s && exists(img(s))) return { id, status: { owner_approved: 'approved', visually_acceptable_deferred: 'deferred' }[st(id)] || 'draft', image: `docs/design/layouts/${img(s)}` }; return { id, status: surf[id] ? surf[id].kind : 'unknown', image: null }; });
  return { feature_id: c.feature_id, title: f.title, version: c.version, surfaces: refs, visual: refs.some((r) => r.image) };
});
fs.writeFileSync(path.join(SPECS, 'TRACEABILITY.json'), JSON.stringify({ generated_from: ['SCREEN_INVENTORY.json', 'freeze/FEATURE_INVENTORY.json'], status: 'FINAL_DESIGN_CLOSURE_2026-12-08', total: rows.length, with_visual: rows.filter((r) => r.visual).length, rows }, null, 1));
const v1 = rows.filter((r) => r.version === 'V1');
const tm = `# Design-to-requirement traceability register

Generated by \`prototype/scripts/gen_docs.mjs\`. Every requirement in the frozen feature inventory is listed with the screen IDs it maps to (from \`SCREEN_INVENTORY.json\`) and the visual reference that covers it. *approved* = owner-approved layout; *deferred* = visually acceptable external surface, implementation deferred; *cross_cutting / disabled_placeholder / deferred* = intentionally not a screen.

- Requirements: **${rows.length}** (V1 ${v1.length}, deferred/other ${rows.length - v1.length})
- With at least one visual reference: **${rows.filter((r) => r.visual).length}**; V1 with visual: **${v1.filter((r) => r.visual).length} / ${v1.length}**
- V1 requirements without a visual (cross-cutting only): ${v1.filter((r) => !r.visual).map((r) => r.feature_id).join(', ') || 'none'}

| Requirement | Title | Ver. | Surfaces (status) |
|---|---|---|---|
${rows.map((r) => `| ${r.feature_id} | ${r.title || ''} | ${r.version} | ${r.surfaces.map((x) => (x.image ? `[${x.id}](../${x.image.replace('docs/design/', '')}) (${x.status})` : `${x.id} (${x.status})`)).join(', ')} |`).join('\n')}
`;
fs.writeFileSync(path.join(SPECS, 'TRACEABILITY.md'), tm);
console.log(`gallery: ${desktop.length} desktop, ${shared.length} shared, ${external.length} external, ${pngCount(LAYOUTS)} png; traceability ${rows.filter((r) => r.visual).length}/${rows.length} visual`);
