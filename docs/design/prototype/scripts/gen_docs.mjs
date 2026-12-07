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
const REG = JSON.parse(fs.readFileSync(path.join(DESIGN, 'APPROVAL_REGISTER.json'), 'utf8'));
const LAYOUTS = path.join(DESIGN, 'layouts');
const st = (id) => REG.surfaces[id]?.status;
const PEND = 'corrected_pending_owner_rereview';
const sub = (s) => ({ shared_surface: 'shared/', external_surface: 'external/' }[surf[s.id]?.kind] || '');
const VARS = ['en-light', 'fa-dark', 'fa-light'];
const productScreens = screens.filter((s) => !s.id.startsWith('LIB-'));
// image path relative to docs/design/layouts for a surface + variant, by approval status
const img = (s, v = 'en-dark') => {
  const status = st(s.id); const k = surf[s.id]?.kind;
  if (status === PEND) return v === 'en-dark' ? `drafts/${s.id}-${s.slug}.png` : v.endsWith('-min') ? `drafts/min-size/${v.replace('-min', '')}/${s.id}-${s.slug}.png` : `drafts/variants/${v}/${s.id}-${s.slug}.png`;
  if (k === 'external_surface') return `deferred/external/${s.id}-${s.slug}.png`;
  return v === 'en-dark' ? `${sub(s)}${s.id}-${s.slug}.png` : `variants/${v}/${sub(s)}${s.id}-${s.slug}.png`;
};
const exists = (rel) => fs.existsSync(path.join(LAYOUTS, rel));
const varLinks = (s, pre = '') => VARS.filter((v) => exists(img(s, v))).map((v) => `[${v}](${pre}${img(s, v)})`).join(' · ') || '—';
const desktop = productScreens.filter((s) => surf[s.id].kind === 'desktop');
const shared = productScreens.filter((s) => surf[s.id].kind === 'shared_surface');
const external = productScreens.filter((s) => surf[s.id].kind === 'external_surface');
const pngCount = (d) => { let n = 0; const w = (x) => fs.readdirSync(x, { withFileTypes: true }).forEach((e) => (e.isDirectory() ? w(path.join(x, e.name)) : e.name.endsWith('.png') && n++)); if (fs.existsSync(d)) w(d); return n; };
const GH = 'https://github.com/hassan-anari/Blueberry/blob/docs/product-layout/docs/design/layouts/';
const STATUS = { owner_approved: 'Owner-approved', corrected_pending_owner_rereview: '**Corrected — pending owner re-review**', visually_acceptable_deferred: 'Visually acceptable — deferred' };

// ---------- approved gallery (layouts/README.md) ----------
const approvedDesk = desktop.filter((s) => st(s.id) === 'owner_approved');
const rr = (id) => (REG.surfaces[id]?.targeted_rereview ? ` · fix awaiting targeted re-review: [after](drafts/regression-fixes/${sub({ id })}${productScreens.find((x) => x.id === id).id}-${productScreens.find((x) => x.id === id).slug}.png)` : '');
const approvedMd = `# Blueberry layouts — owner-approved gallery

Owner review of Batches 00–10 against baseline \`${REG.reviewed_baseline.slice(0, 7)}\` (2026-12-07). Register: [APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json) · [APPROVAL_REGISTER.md](../specifications/APPROVAL_REGISTER.md).

| Set | Count | Location |
|---|---|---|
| Owner-approved desktop layouts | ${approvedDesk.length} | this folder |
| Owner-approved shared overlay families | ${shared.filter((s) => st(s.id) === 'owner_approved').length} | [shared/](shared/) |
| Owner-approved component libraries (Dark, Light) | 2 | [components/](components/) |
| Approved validation variants (EN Light, FA Dark, FA Light) | ${productScreens.filter((s) => s.validate && st(s.id) === 'owner_approved').length} screens | [variants/](variants/) |
| **Corrected layouts pending owner re-review** | ${desktop.filter((s) => st(s.id) === PEND).length} | [drafts/](drafts/README.md) |
| Visually acceptable external surfaces (deferred) | ${external.length} | [deferred/](deferred/README.md) |
| Historical pilots (superseded) and the rejected SOC-03 render | 4 | [history/](history/) |

Approved images are kept byte-identical to the reviewed baseline. Where the QA pass fixed a defect in an approved screen, the corrected render sits in [drafts/regression-fixes/](drafts/README.md#targeted-re-review-of-fixes-to-approved-screens) and the approved file here is unchanged until the owner accepts the fix.

## Desktop layouts (${approvedDesk.length})

| ID | Screen | Route | Primary (EN Dark) | Variants |
|---|---|---|---|---|
${inv.surfaces.filter((x) => x.kind === 'desktop').map((x) => { const s = desktop.find((d) => d.id === x.id); if (st(x.id) === PEND) return `| ${x.id} | ${s.name} | \`${x.route}\` | ${STATUS[PEND]} → [drafts](${img(s)}) | — |`; return `| ${x.id} | ${s.name} | \`${x.route}\` | [PNG](${img(s)})${rr(x.id)} | ${varLinks(s)} |`; }).join('\n')}

## Shared overlay families (11, not counted as desktop archetypes)

| ID | Overlay | Primary | Variants |
|---|---|---|---|
${shared.map((s) => `| ${s.id} | ${s.name} | [PNG](${img(s)})${rr(s.id)} | ${varLinks(s)} |`).join('\n')}

## Component libraries

[Dark](components/LIB-01-Component-Library-Dark.png) · [Light](components/LIB-01-Component-Library-Light.png) — [COMPONENT_SPECIFICATIONS.md](../specifications/COMPONENT_SPECIFICATIONS.md)

## History

- [history/pilot-2026-12-07/](history/pilot-2026-12-07/) — the three original pilot images (HOME-01, DIR-03, SUB-02), byte-identical to their original blobs; historical visual-direction references, superseded by the corrected proposals in drafts/.
- [history/rejected/SOC-03-Post-Composer-5b59797.png](history/rejected/SOC-03-Post-Composer-5b59797.png) — the rejected render, kept as root-cause evidence ([SOC03_ROOT_CAUSE.md](../specifications/SOC03_ROOT_CAUSE.md)).

PNG files under layouts/: ${pngCount(LAYOUTS)}.
`;
fs.writeFileSync(path.join(LAYOUTS, 'README.md'), approvedMd);

// ---------- corrected review gallery (layouts/drafts/README.md) ----------
const corrected = desktop.filter((s) => st(s.id) === PEND);
const WHAT = {
  'HOME-01': 'Rebuilt as the workspace dashboard in the canonical shell: continue-working cards open the module where work stopped (same content ID), attention list for blockers, this-week strip, pipeline, plan progress, 7-day results with denominators, Agent suggestions, jobs/sync. Every actionable element has a documented destination (NAVIGATION_ROUTING.md).',
  'DIR-03': 'Rebuilt as a native Director Studio tab (Script · Scene editor · Shot list · Teleprompter · Locations) with scene switcher, approximate editable 3D viewport (CPU idle, GPU optional), hierarchy, asset library with missing pack, 9:16 portrait preview from Camera A, transforms/FOV inspector, planned path (no animation), revisions s6/s7 and storyboard link.',
  'SUB-02': 'Rebuilt in the Subtitle module tabs: Persian transcript with word timing, low-confidence and script-deviation marks, emphasis and timing locks; synced 9:16 preview; style inspector with contextual template strip (drawer, no route change); optional semantic model install; single-source bounded trim; cue/word/audio timeline (LTR); Export → SUB-04 with exact revision.',
  'SOC-03': 'Repaired rejected screen: bounded 9:16 preview (aspect-ratio, max-height), fixed cover strip, caption editor with hashtag chips and CTA select, AI suggestion, first comment, account/time, readiness, approval, manual fallback, history; Schedule disabled until approval.',
};
const draftsMd = `# Corrected layouts — owner re-review gallery

> **Status: corrected proposals pending owner re-review — NOT owner-approved.** Approved work is in [../README.md](../README.md).

Four desktop layouts, each in English Dark (primary), English Light, Persian Dark and Persian Light at 1600 × 1000, plus minimum-size renders (1280 × 800, collapsed 68 px sidebar) in English Dark and Persian Dark. Built from the same editable source and tokens as the approved screens (\`docs/design/prototype/\`).

| ID | Screen | Route | EN Dark | EN Light | FA Dark | FA Light | Min-size EN | Min-size FA |
|---|---|---|---|---|---|---|---|---|
${corrected.map((s) => `| ${s.id} | ${s.name} | \`${surf[s.id].route}\` | [PNG](${img(s).replace('drafts/', '')}) | [PNG](${img(s, 'en-light').replace('drafts/', '')}) | [PNG](${img(s, 'fa-dark').replace('drafts/', '')}) | [PNG](${img(s, 'fa-light').replace('drafts/', '')}) | [PNG](${img(s, 'en-dark-min').replace('drafts/', '')}) | [PNG](${img(s, 'fa-dark-min').replace('drafts/', '')}) |`).join('\n')}

${corrected.map((s) => `## ${s.id} — ${s.name}

![${s.id} EN Dark](${img(s).replace('drafts/', '')})

${WHAT[s.id]}

Superseded reference: ${s.id === 'SOC-03' ? '[rejected render](../history/rejected/SOC-03-Post-Composer-5b59797.png) · [root cause](../../specifications/SOC03_ROOT_CAUSE.md)' : `[2026-12-07 pilot](../history/pilot-2026-12-07/${s.id}-${s.slug}.png)`} · Spec: [SCREEN_SPECIFICATIONS.md#${s.id.toLowerCase()}](../../specifications/SCREEN_SPECIFICATIONS.md#${s.id.toLowerCase()}) · Routing: [NAVIGATION_ROUTING.md](../../navigation/NAVIGATION_ROUTING.md)
`).join('\n')}
## Targeted re-review of fixes to approved screens

The regression pass found and fixed layout defects in shared CSS that also touched approved screens. Approved images are unchanged; the corrected renders are here for the owner to accept or reject. Details: [VISUAL_QA_REPORT.md](../../specifications/VISUAL_QA_REPORT.md).

| Screen | Defect fixed | Approved (before) | Corrected (after) |
|---|---|---|---|
${Object.entries(REG.surfaces).filter(([, v]) => v.targeted_rereview).map(([id, v]) => { const s = productScreens.find((x) => x.id === id); const r = img(s); return `| ${id} | ${v.targeted_rereview} | [before](../${r}) | [after](regression-fixes/${r}) |`; }).join('\n')}

Fix-affected variants: ${['en-light/AUTO-02-Rule-Flow-Builder', 'en-light/PLAN-01-Content-Board', 'en-light/SET-01-General-Appearance', 'fa-dark/PLAN-01-Content-Board', 'fa-light/PLAN-01-Content-Board'].map((p) => `[${p}](regression-fixes/variants/${p}.png)`).join(' · ')}

PNG files under drafts/: ${pngCount(path.join(LAYOUTS, 'drafts'))} (16 corrected variants + 8 min-size + ${pngCount(path.join(LAYOUTS, 'drafts', 'regression-fixes'))} regression-fix renders).
`;
fs.writeFileSync(path.join(LAYOUTS, 'drafts', 'README.md'), draftsMd);

fs.writeFileSync(path.join(LAYOUTS, 'deferred', 'README.md'), `# Deferred external surfaces

Visually acceptable to the owner (2026-12-07); implementation and further website development are deferred. Not part of the 46 desktop archetypes.

| ID | Surface | Image |
|---|---|---|
${external.map((s) => `| ${s.id} | ${s.name} | [PNG](${img(s).replace('deferred/', '')}) |`).join('\n')}
`);

// ---------- approval register (markdown) ----------
fs.writeFileSync(path.join(SPECS, 'APPROVAL_REGISTER.md'), `# Owner approval register

Source of truth: [../APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json). Reviewed baseline \`${REG.reviewed_baseline}\`; ${REG.owner_review}.

${REG.rules.map((r) => `- ${r}`).join('\n')}

| Count | |
|---|---|
| Owner-approved desktop layouts | ${REG.counts.owner_approved_desktop} |
| Owner-approved shared overlay families | ${REG.counts.owner_approved_overlays} |
| Owner-approved component library references | ${REG.counts.owner_approved_component_libraries} |
| Corrected desktop layouts pending owner re-review | ${REG.counts.corrected_pending} |
| Visually acceptable external surfaces, deferred | ${REG.counts.deferred_external} |
| Approved surfaces with a QA fix awaiting targeted re-review | ${REG.counts.approved_with_targeted_rereview} |

| Surface | Status | Note |
|---|---|---|
${Object.entries(REG.surfaces).map(([id, v]) => `| ${id} | ${STATUS[v.status] || v.status} | ${[v.note, v.targeted_rereview ? `targeted re-review: ${v.targeted_rereview}` : ''].filter(Boolean).join(' · ')} |`).join('\n')}
`);

// ---------- screen interaction specifications ----------
const specMd = `# Screen interaction specifications

Generated from the editable screen definitions in \`prototype/src/screens/*.mjs\` and the official mapping in \`SCREEN_INVENTORY.json\`. Status per screen follows APPROVAL_REGISTER.json; corrected screens are not owner-approved until re-review. Shared navigation: persistent sidebar (collapsible to a 68 px icon rail), top bar with page title or editor breadcrumb, global search (OV-02), Job Center (OV-03), notifications, help and account; contextual Agent dock (OV-01) on the trailing edge. Minimum supported window: 1280 × 720 logical px (sidebar collapses automatically below 1440 px for editor screens). All metrics are logical px at 100 % scaling; layouts are validated at 1600 × 1000 and must scale to 200 % DPI without layout changes beyond the documented collapses.

${productScreens.map((s) => { const i = surf[s.id]; const sp = s.spec || {}; return `## ${s.id}

**${s.name}** — ${i.kind.replace('_', ' ')} · route \`${i.route || '—'}\` · status: ${STATUS[st(s.id)] || '—'} · [image](../layouts/${img(s)})${s.validate ? ' · rendered in EN/FA × Dark/Light' : ''}${s.compact ? ' · minimum-size render' : ''}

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
  const refs = c.surface_ids.map((id) => { const s = productScreens.find((x) => x.id === id); if (s && exists(img(s))) return { id, status: { owner_approved: 'approved', corrected_pending_owner_rereview: 'pending', visually_acceptable_deferred: 'deferred' }[st(id)] || 'draft', image: `docs/design/layouts/${img(s)}` }; return { id, status: surf[id] ? surf[id].kind : 'unknown', image: null }; });
  return { feature_id: c.feature_id, title: f.title, version: c.version, surfaces: refs, visual: refs.some((r) => r.image) };
});
fs.writeFileSync(path.join(SPECS, 'TRACEABILITY.json'), JSON.stringify({ generated_from: ['SCREEN_INVENTORY.json', 'freeze/FEATURE_INVENTORY.json'], status: 'RECONCILED_AFTER_OWNER_REVIEW', total: rows.length, with_visual: rows.filter((r) => r.visual).length, rows }, null, 1));
const v1 = rows.filter((r) => r.version === 'V1');
const tm = `# Design-to-requirement traceability register

Generated by \`prototype/scripts/gen_docs.mjs\`. Every requirement in the frozen feature inventory is listed with the screen IDs it maps to (from \`SCREEN_INVENTORY.json\`) and the visual reference that covers it. *approved* = owner-approved layout; *pending* = corrected layout awaiting owner re-review (\`layouts/drafts/\`); *deferred* = visually acceptable external surface, implementation deferred; *cross_cutting / disabled_placeholder / deferred* = intentionally not a screen.

- Requirements: **${rows.length}** (V1 ${v1.length}, deferred/other ${rows.length - v1.length})
- With at least one visual reference: **${rows.filter((r) => r.visual).length}**; V1 with visual: **${v1.filter((r) => r.visual).length} / ${v1.length}**
- V1 requirements without a visual (cross-cutting only): ${v1.filter((r) => !r.visual).map((r) => r.feature_id).join(', ') || 'none'}

| Requirement | Title | Ver. | Surfaces (status) |
|---|---|---|---|
${rows.map((r) => `| ${r.feature_id} | ${r.title || ''} | ${r.version} | ${r.surfaces.map((x) => (x.image ? `[${x.id}](../${x.image.replace('docs/design/', '')}) (${x.status})` : `${x.id} (${x.status})`)).join(', ')} |`).join('\n')}
`;
fs.writeFileSync(path.join(SPECS, 'TRACEABILITY.md'), tm);
console.log(`gallery: ${desktop.length} desktop, ${shared.length} shared, ${external.length} external, ${pngCount(LAYOUTS)} png; traceability ${rows.filter((r) => r.visual).length}/${rows.length} visual`);
