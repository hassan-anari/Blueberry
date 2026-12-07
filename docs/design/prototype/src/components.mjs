// Blueberry design prototype — shared component library (string templates).
// Every screen is composed from these functions; styles live in base.css and read semantic tokens only.
// Prototype technology only. Production UI is native C99 + CUI; see specifications/COMPONENT_SPECIFICATIONS.md.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
export const ROOT = path.resolve(HERE, '..');
const ICON_DIR = path.join(ROOT, 'assets', 'icons');
export const identity = JSON.parse(fs.readFileSync(path.join(ROOT, 'identity.json'), 'utf8'));

// ---------- render context (set per variant by build.mjs) ----------
export const ctx = { lang: 'en', theme: 'dark', dir: 'ltr', compact: false, missingIcons: new Set() };
export function setCtx(lang, theme, compact = false) { ctx.lang = lang; ctx.theme = theme; ctx.dir = lang === 'fa' ? 'rtl' : 'ltr'; ctx.compact = compact; }
/** Pick a value for the minimum-size (1280 × 800, collapsed sidebar) layout. */
export const C = (normal, compact) => (ctx.compact ? compact : normal);
/** Localized string: T('English', 'فارسی'). Falls back to English when no Persian string is supplied. */
export const T = (en, fa) => (ctx.lang === 'fa' && fa ? fa : en);
const FA_DIGITS = '۰۱۲۳۴۵۶۷۸۹';
/** Localized digits for display numbers (Persian digits in FA). Pass already formatted strings. */
export const N = (v) => (ctx.lang === 'fa' ? String(v).replace(/[0-9]/g, (d) => FA_DIGITS[d]).replace(/\./g, '٫').replace(/,/g, '٬') : String(v));
export const brandName = () => identity.display.name[ctx.lang] || identity.display.name.en;
export const asset = (p) => `../../${p}`; // html lives in out/<variant>/
export const fx = (name) => asset(`assets/fixtures/${name}.jpg`);

// ---------- icons (Lucide, vendored SVG subset) ----------
const iconCache = new Map();
const FLIP = new Set(['chevron-right', 'chevron-left', 'arrow-right', 'arrow-left', 'chevrons-left', 'chevrons-right', 'corner-down-right', 'reply', 'send', 'log-out', 'undo-2', 'redo-2', 'list-indent-increase', 'move-right']);
export function I(name, cls = '') {
  if (!iconCache.has(name)) {
    const f = path.join(ICON_DIR, `${name}.svg`);
    if (!fs.existsSync(f)) { ctx.missingIcons.add(name); iconCache.set(name, null); }
    else {
      const raw = fs.readFileSync(f, 'utf8');
      const inner = raw.replace(/<!--[\s\S]*?-->/g, '').replace(/^[\s\S]*?<svg[^>]*>/, '').replace(/<\/svg>\s*$/, '').trim();
      iconCache.set(name, inner);
    }
  }
  const inner = iconCache.get(name);
  if (inner == null) return `<svg class="i ${cls}" viewBox="0 0 24 24"><rect x="3" y="3" width="18" height="18" fill="none" stroke="currentColor"/></svg>`;
  return `<svg class="i ${cls} ${FLIP.has(name) ? 'flip' : ''}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round">${inner}</svg>`;
}

// ---------- primitives ----------
const cx = (...a) => a.filter(Boolean).join(' ');
export const btn = (label, o = {}) => `<span class="${cx('btn', o.kind, o.size, o.state, !label && 'icon', o.cls)}" ${o.title ? `title="${o.title}"` : ''}>${o.icon ? I(o.icon, o.size === 'xs' ? 'xs' : 's') : ''}${label ? `<span>${label}</span>` : ''}${o.after ? I(o.after, 'xs') : ''}</span>`;
export const iconBtn = (icon, o = {}) => `<span class="${cx('iconbtn', o.b && 'b', o.cls)}">${I(icon, o.size || '')}${o.pip ? '<i class="pip"></i>' : ''}${o.cnt ? `<i class="cnt">${N(o.cnt)}</i>` : ''}</span>`;
export const input = (value, o = {}) => `<span class="${cx('input', o.size, o.state, !value && 'ph', o.cls)}" style="${o.w ? `width:${o.w}px;` : ''}${o.style || ''}">${o.icon ? I(o.icon, 's') : ''}<span dir="${o.ltr ? 'ltr' : 'auto'}" class="grow ellipsis ${o.ltr ? 'ltr' : ''} ${o.phText ? 'ph' : ''}">${value || o.ph || ''}</span>${o.after || ''}</span>`;
export const select = (value, o = {}) => `<span class="${cx('select', o.size, o.state, o.cls)}" style="${o.w ? `width:${o.w}px;` : ''}${o.style || ''}">${o.icon ? I(o.icon, 's') : ''}${o.lead || ''}<span class="v">${value}</span>${I('chevron-down', 'xs')}</span>`;
export const field = (label, control, o = {}) => `<div class="${cx('field', o.cls)}" style="${o.style || ''}"><span class="label">${label}${o.req ? ' <span class="acc">*</span>' : ''}</span>${control}${o.help ? `<span class="help ${o.err ? 'err' : ''}">${o.help}</span>` : ''}</div>`;
export const textarea = (text, o = {}) => `<div dir="auto" class="textarea ${o.cls || ''}" style="${o.h ? `height:${o.h}px;` : ''}${o.style || ''}">${text}</div>`;
export const toggle = (on, o = {}) => `<span class="${cx('toggle', on && 'on', o.state)}"></span>`;
export const check = (on, o = {}) => `<span class="${cx('check', on === true && 'on', on === 'mixed' && 'mixed')}">${on === true ? I('check', 'xs') : on === 'mixed' ? I('minus', 'xs') : ''}</span>`;
export const radio = (on) => `<span class="${cx('radio', on && 'on')}"></span>`;
export const slider = (pct) => `<span class="slider"><i style="width:${pct}%"></i><b style="inset-inline-start:${pct}%"></b></span>`;
export const tabs = (items, o = {}) => `<span class="tabs ${o.cls || ''}">${items.map((t) => `<span class="${cx('tab', t.active && 'active', t.disabled && 'disabled')}">${t.icon ? I(t.icon, 's') : ''}${t.label}${t.tag ? `<span class="badge dis" style="height:18px;font-size:10.5px">${t.tag}</span>` : ''}</span>`).join('')}</span>`;
export const utabs = (items, o = {}) => `<div class="utabs ${o.cls || ''}" style="${o.style || ''}">${items.map((t) => `<span class="${cx('utab', t.active && 'active')}">${t.icon ? I(t.icon, 's') : ''}${t.label}${t.c != null ? `<span class="c">${N(t.c)}</span>` : ''}</span>`).join('')}</div>`;
export const chip = (label, o = {}) => `<span class="${cx('chip', o.on && 'on', o.size, o.dis && 'dis', o.cls)}">${o.icon ? I(o.icon, 'xs') : ''}${label}${o.x ? I('x', 'xs') : ''}${o.dd ? I('chevron-down', 'xs') : ''}</span>`;
export const badge = (label, kind = '', o = {}) => `<span class="${cx('badge', kind, o.cls)}">${o.icon ? I(o.icon, 'xs') : ''}${o.dot ? `<i class="dot ${kind}"></i>` : ''}${label}</span>`;
export const dot = (kind = '') => `<i class="dot ${kind}"></i>`;
export const avatar = (initials, o = {}) => `<span class="avatar ${o.size || ''}" style="${o.style || ''}">${o.img ? `<img src="${o.img}">` : initials}</span>`;
export const progress = (pct, o = {}) => `<span class="${cx('prog', o.kind, o.lg && 'lg')}" style="${o.w ? `flex:none;width:${o.w}px` : ''}"><i style="width:${pct}%"></i></span>`;
export const spinner = () => `<span class="spinner"></span>`;
export const kbd = (k) => `<span class="kbd">${k}</span>`;
export const banner = (kind, icon, html, o = {}) => `<div class="banner bn-${kind} ${o.cls || ''}" style="${o.style || ''}">${I(icon, 's')}<div class="grow">${html}</div>${o.action || ''}</div>`;
export const thumb = (img, o = {}) => `<span class="${cx('thumb', o.missing && 'missing', o.cls)}" style="width:${o.w || 120}px;height:${o.h || 68}px;${o.style || ''}">${img ? `<img src="${fx(img)}">` : '<span class="ph-img" style="position:absolute;inset:0"></span>'}${o.dur ? `<span class="dur">${o.dur}</span>` : ''}${o.ov ? `<span class="ov">${o.ov}</span>` : ''}${o.center ? `<span class="center">${o.center}</span>` : ''}</span>`;
export const panel = (title, body, o = {}) => `<section class="${cx('panel', o.cls)}" style="${o.style || ''}">${title != null ? `<div class="ph-row">${o.icon ? I(o.icon, 's') : ''}<h3>${title}</h3>${o.sub ? `<span class="muted fs13">${o.sub}</span>` : ''}<span class="more">${o.more || ''}</span></div>` : ''}<div class="pb ${o.bcls || ''}" style="${o.bstyle || ''}">${body}</div></section>`;
export const viewAll = (label) => `<span class="link">${label || T('View all', 'مشاهده همه')}${I('arrow-right', 'xs')}</span>`;
export const sectionTitle = (t, o = {}) => `<div class="row between" style="${o.style || ''}"><span class="sect-title">${t}</span>${o.more || ''}</div>`;
export const kv = (pairs, o = {}) => `<div class="kv" style="${o.cols ? `grid-template-columns:${o.cols};` : ''}${o.style || ''}">${pairs.map(([k, v]) => `<span>${k}</span><span dir="auto">${v}</span>`).join('')}</div>`;
export const wave = (n = 120, seed = 7, o = {}) => { let s = seed; const r = () => ((s = (s * 9301 + 49297) % 233280) / 233280); return `<div class="wave" style="${o.style || ''}">${Array.from({ length: n }, (_, i) => `<i style="height:${Math.round(18 + 70 * Math.abs(Math.sin(i / 5 + seed)) * (0.35 + r() * 0.65))}%"></i>`).join('')}</div>`; };
export const spark = (pts, o = {}) => { const w = o.w || 80, h = o.h || 28; const mx = Math.max(...pts), mn = Math.min(...pts); const d = pts.map((p, i) => `${(i / (pts.length - 1)) * w},${h - ((p - mn) / (mx - mn || 1)) * (h - 4) - 2}`).join(' '); return `<svg width="${w}" height="${h}" viewBox="0 0 ${w} ${h}" style="flex:none"><polyline points="${d}" fill="none" stroke="var(--textSecondary)" stroke-width="1.5"/></svg>`; };
export const tooltip = (t) => `<span class="tooltip">${t}</span>`;
export const empty = (icon, title, text, action = '', o = {}) => `<div class="empty" style="${o.style || ''}">${I(icon, 'xl')}<div class="w6" style="color:var(--text)">${title}</div><div class="fs13" style="max-width:340px">${text}</div>${action}</div>`;
export const menu = (items, o = {}) => `<div class="menu" style="${o.style || ''}">${items.map((m) => (m === '-' ? '<div class="hr" style="margin:4px 0"></div>' : `<div class="${cx('mi', m.hl && 'hl', m.dis && 'dis', m.danger && 'danger')}">${m.icon ? I(m.icon, 's') : ''}<span>${m.label}</span>${m.k ? `<span class="k">${m.k}</span>` : ''}</div>`)).join('')}</div>`;
export const fixtureTag = () => `<div class="fixture">${T('Design fixture data · Owner-approved design reference — not production UI', 'داده‌های نمونهٔ طراحی · مرجع طراحی تأییدشده — نه رابط محصول')}</div>`;

/** Inspector section */
export const insp = (title, body, o = {}) => `<div class="insp-sec" style="${o.style || ''}"><div class="insp-h"><span class="row g8">${o.icon ? I(o.icon, 's') : ''}${title}</span>${o.right || I(o.collapsed ? 'chevron-down' : 'chevron-up', 's')}</div>${o.collapsed ? '' : body}</div>`;
export const frow = (label, control, o = {}) => `<div class="frow" style="${o.cols ? `grid-template-columns:${o.cols}` : ''}"><span>${label}</span><span class="row g6">${control}</span></div>`;

/** Simple data table */
export const table = (cols, rows, o = {}) => `<table class="tbl ${o.cls || ''}" style="${o.style || ''}"><thead><tr>${cols.map((c) => `<th style="${c.w ? `width:${c.w}px;` : ''}${c.al ? `text-align:${c.al}` : ''}">${c.label ?? c}</th>`).join('')}</tr></thead><tbody>${rows.map((r) => `<tr class="${r.sel ? 'sel' : ''}">${(r.cells || r).map((c, i) => `<td style="${cols[i] && cols[i].al ? `text-align:${cols[i].al}` : ''}">${c}</td>`).join('')}</tr>`).join('')}</tbody></table>`;

// ---------- navigation model (single source for the sidebar) ----------
export const NAV = () => [
  { id: 'home', icon: 'house', label: T('Overview', 'نمای کلی') },
  { id: 'agent', icon: 'sparkles', label: T('AI Agent', 'دستیار هوشمند') },
  { id: 'brand', icon: 'tag', label: T('Brand', 'برند') },
  { id: 'discovery', icon: 'compass', label: T('Discovery', 'کشف') },
  { id: 'board', icon: 'columns-2', label: T('Content Board', 'بورد محتوا') },
  { id: 'calendar', icon: 'calendar', label: T('Calendar', 'تقویم') },
  { id: 'director', icon: 'clapperboard', label: T('Director Studio', 'استودیو کارگردان') },
  { id: 'media', icon: 'image', label: T('Media Library', 'کتابخانه رسانه') },
  { id: 'subtitles', icon: 'captions', label: T('Subtitle Studio', 'استودیو زیرنویس') },
  { id: 'editor', icon: 'film', label: T('Video Editor', 'ویرایشگر ویدیو'), disabled: true, tag: 'V2' },
  { id: 'publish', icon: 'send', label: T('Publishing', 'انتشار') },
  { id: 'automation', icon: 'workflow', label: T('Automation', 'اتوماسیون') },
  { id: 'inbox', icon: 'mail', label: T('Inbox', 'صندوق پیام'), badge: 3 },
  { id: 'analytics', icon: 'chart-column', label: T('Analytics', 'تحلیل') },
  '-',
  { id: 'templates', icon: 'layers', label: T('Templates', 'قالب‌ها') },
  { id: 'packages', icon: 'package', label: T('Packages', 'بسته‌ها') },
  { id: 'settings', icon: 'settings', label: T('Settings', 'تنظیمات') },
];

export function sidebar(active, o = {}) {
  const items = NAV().map((n) => (n === '-' ? '<div class="sb-sep"></div>' :
    `<div class="${cx('sb-item', n.id === active && 'active', n.disabled && 'disabled')}" title="${n.label}">${I(n.icon, 'l')}<span>${n.label}</span>${n.badge ? `<span class="sb-badge">${N(n.badge)}</span>` : ''}${n.tag ? `<span class="tag">${n.tag}</span>` : ''}</div>`)).join('');
  return `<aside class="sb">
    <div class="sb-logo"><img src="${asset(identity.display.logoDark)}" alt=""><span class="name">${brandName()}</span><span class="coll">${I(o.collapsed ? 'chevrons-right' : 'chevrons-left', 's')}</span></div>
    ${items}
    <div class="sb-ws"><span class="logo"><img src="${fx('desert-road')}"></span><div class="grow"><div class="fs12 muted">${T('Workspace', 'فضای کار')}</div><div class="w6 fs13 ellipsis">${T('Kooch Travel Studio', 'استودیو سفر کوچ')}</div></div>${I('chevrons-up-down', 's')}</div>
  </aside>`;
}

/** Standard top bar: page title (+subtitle) or editor breadcrumb, global search, jobs, notifications, help, account. */
export function topbar(o = {}) {
  const left = o.crumb
    ? `<div class="crumb">${o.crumb[0]}${o.crumb.slice(1).map((c) => `<span class="sep">/</span><span class="ctx">${c}${I('chevron-down', 's')}</span>`).join('')}</div>`
    : `<div><div class="page-title">${o.title}</div>${o.sub ? `<div class="page-sub">${o.sub}</div>` : ''}</div>`;
  const search = o.noSearch ? '' : ctx.compact ? iconBtn('search', { b: true }) : `<div class="search" style="${o.searchW ? `width:${o.searchW}px` : ''}">${I('search', 's')}<span class="ph">${T('Search projects, assets, or anything…', 'جستجوی پروژه، فایل یا هر چیز…')}</span>${kbd('Ctrl K')}</div>`;
  return `<header class="topbar ${o.editor ? 'editor' : ''}">${left}<div class="acts">${o.actions || ''}${search}${iconBtn('list-checks', { cnt: o.jobs })}${iconBtn('bell', { pip: o.pip !== false })}${iconBtn('circle-help')}<span class="row g4" style="margin-inline-start:4px">${avatar('HA')}${I('chevron-down', 'xs')}</span></div></header>`;
}

/** The application shell used by every desktop archetype. */
export function shell(o) {
  const collapsed = o.collapsed || ctx.compact;
  return `<div class="app ${collapsed ? 'collapsed' : ''}">${sidebar(o.nav, { ...o, collapsed })}<main class="main">${topbar(o)}${o.subnav ? `<div class="subnav">${o.subnav}</div>` : ''}<div class="content ${o.editor ? 'editor' : ''}" style="${o.cstyle || ''}">${o.body}</div></main></div>${o.overlay || ''}${fixtureTag()}`;
}

/** Planning module secondary navigation (Board / Calendar / Plan / Batches) */
export const planNav = (active) => tabs([
  { label: T('Board', 'بورد'), icon: 'columns-3', active: active === 'board' },
  { label: T('Calendar', 'تقویم'), icon: 'calendar-days', active: active === 'calendar' },
  { label: T('Plan builder', 'برنامه‌ساز'), icon: 'list-todo', active: active === 'plan' },
  { label: T('Batch filming', 'فیلمبرداری گروهی'), icon: 'clapperboard', active: active === 'batch' },
]);

/** Agent dock (OV-01) — contextual, collapsible, mirrors to leading edge in RTL */
export function agentDock(o = {}) {
  return `<aside class="panel" style="width:${o.w || 340}px;flex:none;${o.style || ''}">
    <div class="ph-row"><span class="agent-ic">${I('sparkles', 's')}</span><h3>${T('Agent', 'دستیار')}</h3><span class="more"><span class="badge out">${o.scope || T('Context: this screen', 'زمینه: همین صفحه')}</span>${iconBtn('panel-right-close', { size: 's' })}</span></div>
    <div class="pb col g12" style="flex:1;overflow:hidden">${o.body || ''}</div>
    <div style="padding:0 14px 14px"><div class="composer"><span class="faint fs13">${T('Ask about this content…', 'دربارهٔ این محتوا بپرسید…')}</span><div class="row between"><span class="row g6">${chip(T('Brand memory on', 'حافظهٔ برند فعال'), { size: 'sm', icon: 'brain' })}</span>${btn('', { icon: 'arrow-up', kind: 'primary', size: 'sm' })}</div></div></div>
  </aside>`;
}

// ---------- Jalali (Solar Hijri) conversion for calendar fixtures ----------
export function toJalali(gy, gm, gd) {
  const g_d_m = [0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334];
  const gy2 = gm > 2 ? gy + 1 : gy;
  let days = 355666 + 365 * gy + Math.floor((gy2 + 3) / 4) - Math.floor((gy2 + 99) / 100) + Math.floor((gy2 + 399) / 400) + gd + g_d_m[gm - 1];
  let jy = -1595 + 33 * Math.floor(days / 12053); days %= 12053;
  jy += 4 * Math.floor(days / 1461); days %= 1461;
  if (days > 365) { jy += Math.floor((days - 1) / 365); days = (days - 1) % 365; }
  const jm = days < 186 ? 1 + Math.floor(days / 31) : 7 + Math.floor((days - 186) / 30);
  const jd = 1 + (days < 186 ? days % 31 : (days - 186) % 30);
  return [jy, jm, jd];
}
export const JMONTHS = ['فروردین', 'اردیبهشت', 'خرداد', 'تیر', 'مرداد', 'شهریور', 'مهر', 'آبان', 'آذر', 'دی', 'بهمن', 'اسفند'];
export const JMONTHS_EN = ['Farvardin', 'Ordibehesht', 'Khordad', 'Tir', 'Mordad', 'Shahrivar', 'Mehr', 'Aban', 'Azar', 'Dey', 'Bahman', 'Esfand'];
