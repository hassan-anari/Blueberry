// Build editable HTML mockups for every screen × variant from shared components and tokens.
// usage: node build.mjs [--only ID,ID] [--variants en-dark,en-light,fa-dark,fa-light]
import fs from 'node:fs';
import path from 'node:path';
import { ctx, setCtx, ROOT } from './src/components.mjs';

const args = Object.fromEntries(process.argv.slice(2).reduce((a, v, i, arr) => (v.startsWith('--') ? [...a, [v.slice(2), arr[i + 1] && !arr[i + 1].startsWith('--') ? arr[i + 1] : true]] : a), []));
const tokens = JSON.parse(fs.readFileSync(path.join(ROOT, '..', 'DESIGN_TOKENS.json'), 'utf8'));
const inventory = JSON.parse(fs.readFileSync(path.join(ROOT, '..', 'SCREEN_INVENTORY.json'), 'utf8'));
const surfaceById = Object.fromEntries(inventory.surfaces.map((s) => [s.id, s]));

const cssVars = (t) => Object.entries(t).map(([k, v]) => `--${k}:${v};`).join('');
const cvVars = Object.entries(tokens.canvas.roles).map(([k, v]) => `--cv-${k}:${v};`).join('');
// Theme roles, then the theme-independent canvas palette; app components drawn on a canvas (.canvas, .cv-scope) keep the dark roles in Light mode.
const themeCss = `html{${cssVars(tokens.themes.dark)}color-scheme:dark}html.light{${cssVars(tokens.themes.light)}color-scheme:light}html{${cvVars}}html .cv-scope,html.light .cv-scope,html.light .canvas{${cssVars(tokens.themes.dark)}color-scheme:dark}`;
fs.mkdirSync(path.join(ROOT, 'out'), { recursive: true });
fs.writeFileSync(path.join(ROOT, 'out', 'tokens.css'), `/* generated from DESIGN_TOKENS.json ${tokens.revision} — do not edit */\n${themeCss}\n`);

export async function loadScreens() {
  const dir = path.join(ROOT, 'src', 'screens');
  const files = fs.readdirSync(dir).filter((f) => f.endsWith('.mjs')).sort();
  const all = [];
  for (const f of files) { const m = await import(path.join(dir, f)); all.push(...m.default.map((s) => ({ ...s, file: f }))); }
  return all;
}

const VARIANTS = (args.variants || 'en-dark,en-light,fa-dark,fa-light').split(',');
const COMPACT = ['en-dark-min', 'fa-dark-min']; // 1280 × 800 minimum-size renders for screens flagged `compact: true`
const only = args.only ? new Set(args.only.split(',')) : null;
const screens = await loadScreens();
const manifest = [];
for (const s of screens) {
  if (only && !only.has(s.id)) continue;
  const inv = s.id.startsWith('LIB-') ? { kind: 'library' } : surfaceById[s.id];
  if (!inv) throw new Error(`Unknown screen ID ${s.id} (not in SCREEN_INVENTORY.json)`);
  for (const v of [...VARIANTS, ...(s.compact && !args.variants ? COMPACT : [])]) {
    const [lang, theme, min] = v.split('-');
    if (!min && s.variants ? !s.variants.includes(v) : v !== 'en-dark' && !s.validate && !args['all-variants']) continue; // primary review = en-dark; others for the validation set
    setCtx(lang, theme, !!min);
    const body = s.render();
    const html = `<!doctype html><html lang="${lang}" dir="${ctx.dir}" class="${theme}" style="${min ? '--vw:1280px;--vh:800px' : ''}"><head><meta charset="utf-8"><title>${s.id} ${s.name}</title>
<link rel="stylesheet" href="../tokens.css"><link rel="stylesheet" href="../../src/base.css"></head><body>${body}</body></html>`;
    const outDir = path.join(ROOT, 'out', v);
    fs.mkdirSync(outDir, { recursive: true });
    fs.writeFileSync(path.join(outDir, `${s.id}-${s.slug}.html`), html);
    manifest.push({ id: s.id, slug: s.slug, variant: v, w: min ? 1280 : 1600, h: min ? 800 : 1000, html: `out/${v}/${s.id}-${s.slug}.html`, kind: inv.kind, validate: !!s.validate });
  }
}
fs.writeFileSync(path.join(ROOT, 'out', 'manifest.json'), JSON.stringify(manifest, null, 1));
// Icons: every icon used by a screen and every entry of the vendored subset (scripts/icons.txt) must exist in assets/icons.
const listed = fs.readFileSync(path.join(ROOT, 'scripts', 'icons.txt'), 'utf8').split(/\s+/).filter(Boolean);
const unvendored = listed.filter((n) => !fs.existsSync(path.join(ROOT, 'assets', 'icons', `${n}.svg`)));
if (ctx.missingIcons.size || unvendored.length) { console.error('MISSING ICONS:', [...ctx.missingIcons, ...unvendored].join(' ')); process.exitCode = 1; }
console.log(`built ${manifest.length} html files`);
