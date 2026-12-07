// Batch 03 — Planning (PLAN-01..05)
import { T, N, I, btn, iconBtn, input, select, field, textarea, toggle, check, radio, slider, tabs, utabs, chip, badge, dot, avatar, progress, banner, thumb, panel, viewAll, kv, table, insp, frow, shell, fx, planNav, toJalali, JMONTHS, menu, tooltip, spinner } from '../components.mjs';

const pillarChip = (k) => ({ n: T('Nature spots', 'مکان‌های بکر'), p: T('Prep & safety', 'آماده‌سازی'), c: T('Culture & food', 'فرهنگ و غذا'), b: T('Behind the tour', 'پشت صحنه') }[k]);
const kcard = (img, title, o = {}) => `<div class="kcard ${o.cls || ''}">
  ${img ? `<div class="thumb" style="width:100%;height:${o.h || 84}px">${`<img src="${fx(img)}">`}${o.dur ? `<span class="dur">${o.dur}</span>` : ''}${o.fmt ? `<span class="ov">${I(o.fmt === 'carousel' ? 'gallery-vertical-end' : 'clapperboard', 'xs')}${o.fmt === 'carousel' ? T('Carousel', 'کاروسل') : T('Reel', 'ریل')}</span>` : ''}</div>` : ''}
  <div class="t">${title}</div>
  <div class="m"><span class="row g4">${dot(o.pk || '')}${pillarChip(o.pillar || 'n')}</span><span class="grow"></span>${o.who ? avatar(o.who, { size: 'xs' }) : ''}</div>
  ${o.prog != null ? `<div class="m">${progress(o.prog, { kind: o.prog === 100 ? 'ok' : '' })}<span class="num">${N(o.chk || '')}</span></div>` : ''}
  <div class="m">${o.film ? `<span class="row g4">${I('video', 'xs')}${o.film}</span>` : ''}${o.pub ? `<span class="row g4">${I('send', 'xs')}${o.pub}</span>` : ''}</div>
  ${o.block ? `<div class="row g6 fs12 warn">${I('triangle-alert', 'xs')}${o.block}</div>` : ''}
</div>`;
const kcol = (title, count, cards, o = {}) => `<div class="kcol"><div class="kcol-h">${o.icon ? I(o.icon, 's faint') : ''}${title}<span class="c">${N(count)}</span><span class="more">${o.lock ? I('lock', 'xs') : ''}${I('plus', 's')}${I('ellipsis', 's')}</span></div><div class="kcol-b">${cards}</div></div>`;

const PLAN01 = {
  id: 'PLAN-01', slug: 'Content-Board', name: 'Content Board', batch: '03', validate: true,
  spec: {
    workflow: 'See every content item by stage; drag to the next valid stage. Transitions that miss prerequisites (approved script, checklist, approval) are refused with the reason. Cards open PLAN-04 with the same content ID.',
    actions: ['Drag card between stages', 'Filter by pillar / assignee / format / due', 'Quick add idea', 'Stage settings (labels, optional steps)', 'Archive / show archived'],
    states: ['Invalid drop target with reason', 'Blocked card', 'Dependent draft needs review (upstream changed)', 'Empty column', 'Offline: board editable, sync pending badge'],
    minSize: 'Columns keep 210 px; below 1360 px the board scrolls horizontally; sidebar may collapse to icons.',
  },
  render: () => shell({ nav: 'board', title: T('Content board', 'بورد محتوا'), sub: T('December 2026 plan · 21 items · 3 need attention', 'برنامهٔ آذر ۱۴۰۵ · ۲۱ مورد · ۳ نیازمند توجه'), searchW: 300,
    actions: `${btn(T('Stage settings', 'تنظیم مراحل'), { icon: 'sliders-horizontal', kind: 'ghost' })}${btn(T('New content', 'محتوای جدید'), { icon: 'plus', kind: 'primary' })}`,
    subnav: `${planNav('board')}<span class="grow"></span>${input('', { icon: 'search', ph: T('Filter cards', 'فیلتر کارت‌ها'), w: 200, size: 'sm', phText: true })}${chip(T('Pillar: all', 'ستون: همه'), { dd: true })}${chip(T('Assignee', 'مسئول'), { dd: true })}${chip(T('Due this week', 'سررسید این هفته'), { on: true, x: true })}${chip(T('Archived', 'بایگانی'), { icon: 'archive' })}`,
    body: `<div class="kb fill" style="grid-template-columns:repeat(6,1fr)">
      ${kcol(T('Ideas', 'ایده‌ها'), 5, `${kcard(null, T('Best tea houses on the Chalus road', 'بهترین چایخانه‌های جادهٔ چالوس'), { pillar: 'c', pk: 'info', who: 'HA' })}${kcard(null, T('5 mistakes on your first desert night', '۵ اشتباه در اولین شب کویر'), { pillar: 'p', pk: 'warn' })}${kcard('coast', T('Qeshm: is it worth it in winter?', 'قشم در زمستان ارزش دارد؟'), { pillar: 'n', pk: 'ok', h: 70, fmt: 'reel' })}<div class="row g6 fs13 muted" style="padding:4px 2px">${I('plus', 's')}${T('Quick add idea', 'افزودن سریع ایده')}</div>`)}
      ${kcol(T('Scripting', 'فیلمنامه'), 4, `${kcard('forest-cabin', T('Forest Walk: silence of the Hyrcanian', 'پیاده‌روی جنگل: سکوت هیرکانی'), { pillar: 'n', pk: 'ok', who: 'HA', prog: 60, chk: '3/5', film: T('Thu 10', 'پنج ۲۰'), pub: T('Mon 14', 'دوش ۲۴'), fmt: 'reel', dur: '0:45' })}${kcard(null, T('What to pack for a 2-day tour', 'چه چیزی برای تور ۲ روزه ببریم'), { pillar: 'p', pk: 'warn', who: 'NY', prog: 20, chk: '1/5', block: T('Upstream changed: series intro r3', 'تغییر بالادستی: معرفی سری r3') , cls: 'blocked' })}`)}
      ${kcol(T('Filming', 'فیلمبرداری'), 3, `${kcard('bazaar-arch', T('Bazaar Story: Tajrish at noon', 'قصهٔ بازار: تجریش ظهر'), { pillar: 'c', pk: 'info', who: 'SK', prog: 100, chk: '6/6', film: T('Today', 'امروز'), pub: T('Thu 10', 'پنج ۲۰'), fmt: 'reel', dur: '0:38' })}
        <div class="kdrop">${I('circle-x', 'xs')}${T('Can’t move here: script not approved', 'انتقال ممکن نیست: فیلمنامه تأیید نشده')}</div>
        ${kcard('desert-road', T('Desert Road at dusk', 'جادهٔ کویر در غروب'), { pillar: 'n', pk: 'ok', who: 'RM', prog: 50, chk: '3/6', film: T('Sat 12', 'شنبه ۲۲'), fmt: 'reel' })}`)}
      ${kcol(T('Editing', 'تدوین'), 4, `${kcard('hiker-sunset', T('Travel Promo: the journey', 'تبلیغ سفر: مسیر'), { pillar: 'b', pk: '', who: 'SK', prog: 75, chk: '3/4', pub: T('Wed 9', 'چهار ۱۹'), fmt: 'reel', dur: '0:28', cls: 'sel' })}${kcard('cooking', T('Zereshk polo with a guide’s mom', 'زرشک‌پلو با مادر راهنما'), { pillar: 'c', pk: 'info', who: 'NY', prog: 40, chk: '2/5', pub: T('Sat 12', 'شنبه ۲۲'), fmt: 'carousel' })}`, { icon: 'captions' })}
      ${kcol(T('Approval', 'تأیید'), 2, `${kcard('balloon', T('Shorts: balloon morning', 'کوتاه: صبح بالن'), { pillar: 'n', pk: 'ok', who: 'SK', prog: 100, chk: '4/4', pub: T('Sun 13', 'یک ۲۳'), fmt: 'reel', dur: '0:15', block: T('Waiting for reviewer · r5', 'منتظر بازبین · r5') })}`, { lock: true, icon: 'badge-check' })}
      ${kcol(T('Scheduled', 'زمان‌بندی‌شده'), 3, `${kcard('city-dusk', T('Tehran rooftops before the tour', 'بام‌های تهران پیش از تور'), { pillar: 'b', who: 'HA', pub: T('Tue 8 · 19:30', 'سه ۱۸ · ۱۹:۳۰'), fmt: 'reel', dur: '0:32' })}${kcard('tea-flatlay', T('Saffron tea ritual', 'آیین چای زعفران'), { pillar: 'c', pk: 'info', who: 'NY', pub: T('Wed 9 · 12:00', 'چهار ۱۹ · ۱۲:۰۰'), fmt: 'carousel' })}`, { icon: 'calendar-clock' })}
    </div>
    <div class="row g12" style="position:fixed;bottom:22px;inset-inline-start:252px;inset-inline-end:0;justify-content:center;pointer-events:none"><div class="toast" style="pointer-events:auto">${I('triangle-alert', 's warn')}<span>${T('“Desert Road” can’t enter Filming yet — missing: approved script, location permission.', '«جادهٔ کویر» هنوز نمی‌تواند وارد فیلمبرداری شود — کمبود: فیلمنامهٔ تأییدشده، مجوز مکان.')}</span>${btn(T('Open checklist', 'باز کردن چک‌لیست'), { size: 'xs' })}</div></div>`,
  }),
};

// ---------- PLAN-02 Calendar ----------
function monthGrid() {
  // December 2026 (Gregorian) — week starts Monday in EN, Saturday in FA
  const fa = T('en', 'fa') === 'fa';
  // Gregorian mode: December 2026. Jalali mode (FA): Azar 1405 = 22 Nov – 21 Dec 2026.
  const first = fa ? new Date(Date.UTC(2026, 10, 22)) : new Date(Date.UTC(2026, 11, 1));
  const startDow = fa ? 6 : 1; // 6 = Saturday, 1 = Monday
  const offset = (first.getUTCDay() - startDow + 7) % 7;
  const days = [];
  for (let i = 0; i < 35; i++) { const d = new Date(first.getTime() + (i - offset) * 864e5); days.push(d); }
  const dowNames = fa ? ['شنبه', 'یکشنبه', 'دوشنبه', 'سه‌شنبه', 'چهارشنبه', 'پنجشنبه', 'جمعه'] : ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'];
  const ev = {
    '2026-12-08': [['pub', 'city-dusk', T('Tehran rooftops · 19:30', 'بام‌های تهران · ۱۹:۳۰')]],
    '2026-12-09': [['pub', 'tea-flatlay', T('Saffron tea ritual', 'آیین چای زعفران')], ['pub', 'hiker-sunset', T('Travel Promo', 'تبلیغ سفر')]],
    '2026-11-28': [['pub', 'forest-cabin', T('Autumn forest', 'جنگل پاییزی')]], '2026-12-02': [['pub', 'cafe', T('Tehran cafés', 'کافه‌های تهران')]], '2026-12-04': [['film', '', T('Film: Travel Promo', 'فیلم: تبلیغ سفر')]],
    '2026-12-07': [['film', '', T('Film: Bazaar Story', 'فیلم: قصهٔ بازار')], ['edit', '', T('Edit due: Travel Promo', 'تدوین: تبلیغ سفر')]],
    '2026-12-10': [['film', '', T('Batch: Forest weekend', 'گروهی: آخر هفتهٔ جنگل')], ['appr', '', T('Approve: Bazaar Story', 'تأیید: قصهٔ بازار')]],
    '2026-12-12': [['film', '', T('Film: Desert Road', 'فیلم: جادهٔ کویر')], ['pub', 'cooking', T('Zereshk polo', 'زرشک‌پلو')]],
    '2026-12-13': [['pub', 'balloon', T('Balloon morning', 'صبح بالن')]],
    '2026-12-14': [['pub', 'forest-cabin', T('Forest Walk', 'پیاده‌روی جنگل')]],
    '2026-12-16': [['edit', '', T('Edit due: Desert Road', 'تدوین: جادهٔ کویر')]],
    '2026-12-17': [['pub', 'bazaar-arch', T('Bazaar Story', 'قصهٔ بازار')]],
    '2026-12-19': [['pub', 'desert-road', T('Desert Road', 'جادهٔ کویر')]],
    '2026-12-21': [['occ', '', T('Yalda Night', 'شب یلدا')], ['pub', 'tea-flatlay', T('Yalda tea table', 'میز چای یلدا')]],
    '2026-12-23': [['film', '', T('Film: Pack list', 'فیلم: فهرست وسایل')]],
    '2026-12-26': [['pub', '', T('Pack for 2 days', 'وسایل ۲ روزه')]],
    '2026-12-31': [['pub', 'coast', T('Qeshm in winter?', 'قشم در زمستان؟')]],
    '2027-01-01': [['occ', '', T('New Year (Gregorian)', 'سال نو میلادی')]],
  };
  const blocked = new Set(['2026-12-28', '2026-12-29', '2026-12-30']);
  const cells = days.map((d) => {
    const key = d.toISOString().slice(0, 10); const [jy, jm, jd] = toJalali(d.getUTCFullYear(), d.getUTCMonth() + 1, d.getUTCDate());
    const out = fa ? jm !== 9 : d.getUTCMonth() !== 11; const today = key === '2026-12-07';
    const primary = fa ? N(jd) : String(d.getUTCDate()); const secondary = fa ? `${d.getUTCDate()}${d.getUTCDate() === 1 ? (d.getUTCMonth() === 11 ? ' Dec' : ' Jan') : ''}` : `${jd} ${['Far', 'Ord', 'Kho', 'Tir', 'Mor', 'Sha', 'Meh', 'Aba', 'Aza', 'Dey', 'Bah', 'Esf'][jm - 1]}`;
    const evs = (ev[key] || []).map(([k, img, t]) => `<div class="ev ${k}">${img ? `<img src="${fx(img)}">` : I(k === 'film' ? 'video' : k === 'edit' ? 'scissors' : k === 'appr' ? 'badge-check' : k === 'occ' ? 'star' : 'send', 'xs')}<span>${t}</span></div>`).join('');
    return `<div class="cell ${out ? 'out' : ''} ${today ? 'today' : ''} ${blocked.has(key) ? 'blocked' : ''}"><div class="dn"><b>${primary}</b><small class="${fa ? 'ltr' : ''}">${secondary}</small></div>${blocked.has(key) ? `<div class="fs12 faint row g4">${I('ban', 'xs')}${T('Blocked', 'مسدود')}</div>` : ''}${evs}</div>`;
  }).join('');
  return `<div class="cal" style="grid-template-rows:auto repeat(5,1fr)">${dowNames.map((n) => `<div class="dow">${n}</div>`).join('')}${cells}</div>`;
}
const PLAN02 = {
  id: 'PLAN-02', slug: 'Calendar', name: 'Calendar', batch: '03', validate: true,
  spec: {
    workflow: 'Month/week/list views over the same content records. Separate production (film, edit, approval) and publication dates; drag to move with dependency warnings. Jalali or Gregorian primary with the other as secondary; publication times stored as UTC instant + IANA zone.',
    actions: ['Switch Month / Week / List', 'Toggle Jalali ⇄ Gregorian primary', 'Show/hide occasions and date types', 'Drag event (warns about dependencies)', 'Block dates'],
    states: ['Blocked day', 'Cadence deviation warning', 'Occasion with source metadata', 'Publication status: queued / processing / sent / failed / unknown', 'DST/zone conflict note'],
    minSize: 'Month cells keep 120 × 96 px; below that the view switches to week or list automatically.',
  },
  render: () => shell({ nav: 'calendar', title: T('Calendar', 'تقویم'), sub: T('December 2026 · Azar–Dey 1405 · Asia/Tehran (UTC+03:30)', 'آذر ۱۴۰۵ · Nov–Dec 2026 · وقت تهران (UTC+03:30)'), searchW: 280,
    actions: btn(T('Schedule content', 'زمان‌بندی محتوا'), { icon: 'plus', kind: 'primary' }),
    subnav: `${planNav('calendar')}<span class="grow"></span>${tabs([{ label: T('Month', 'ماه'), active: true }, { label: T('Week', 'هفته') }, { label: T('List', 'فهرست') }])}${tabs([{ label: T('Gregorian', 'میلادی'), active: T(true, false) }, { label: T('Jalali', 'شمسی'), active: T(false, true) }])}<span class="row g4">${btn('', { icon: 'chevron-left', size: 'sm', kind: 'ghost' })}${btn(T('Today', 'امروز'), { size: 'sm' })}${btn('', { icon: 'chevron-right', size: 'sm', kind: 'ghost' })}</span>`,
    body: `<div style="display:grid;grid-template-columns:1fr 320px;gap:14px" class="fill"><div class="panel" style="overflow:hidden">${monthGrid()}</div>
      <aside class="col g12" style="min-height:0">
        ${panel(T('Mon 7 Dec · 16 Azar', 'دوشنبه ۱۶ آذر · 7 Dec'), `<div class="col g10" style="gap:10px">${[['film', 'video', T('Film · Bazaar Story', 'فیلم · قصهٔ بازار'), T('10:00–13:00 · Tajrish bazaar · Sara K.', '۱۰ تا ۱۳ · بازار تجریش')], ['edit', 'scissors', T('Edit due · Travel Promo', 'تدوین · تبلیغ سفر'), T('blocks publication Wed 9', 'پیش‌نیاز انتشار چهارشنبه')]].map(([k, ic, t, d]) => `<div class="ev ${k}" style="white-space:normal;padding:8px 10px;align-items:flex-start">${I(ic, 's')}<div><div class="w6 fs13">${t}</div><div class="fs12 muted">${d}</div></div></div>`).join('')}</div>`)}
        ${panel(T('Show', 'نمایش'), `<div class="col g8 fs13">${[['pub', T('Publication', 'انتشار'), 12], ['film', T('Filming', 'فیلمبرداری'), 5], ['edit', T('Editing deadlines', 'مهلت تدوین'), 3], ['appr', T('Approvals', 'تأییدها'), 2], ['occ', T('Occasions (official + custom)', 'مناسبت‌ها'), 2]].map(([k, n, c]) => `<div class="row g8">${check(true)}<span style="width:10px;height:10px;border-radius:3px;flex:none;${k === 'occ' ? 'border:1px dashed var(--textMuted)' : `background:var(--${{ pub: 'accent', film: 'info', edit: 'success', appr: 'warning' }[k]})`}"></span><span class="grow">${n}</span><span class="faint num">${N(c)}</span></div>`).join('')}</div>`)}
        ${panel(T('Cadence check', 'بررسی تناوب'), `<div class="col g8 fs13"><div class="row">${I('circle-check', 's ok')}<span class="grow">${T('4 Reels / week target', 'هدف ۴ ریل در هفته')}</span><span class="num ltr">${N('4 · 4 · 3 · 2')}</span></div><div class="row">${I('triangle-alert', 's warn')}<span class="grow">${T('Week of 28 Dec below target (blocked days)', 'هفتهٔ ۷ دی کمتر از هدف (روزهای مسدود)')}</span></div>${btn(T('Ask Agent to rebalance (proposal)', 'پیشنهاد متعادل‌سازی از دستیار'), { size: 'sm', icon: 'sparkles' })}</div>`)}
        ${banner('info', 'globe', T('Times shown in Asia/Tehran. Publication instants are stored in UTC; Iran observes no DST in 2026.', 'زمان‌ها به وقت تهران؛ لحظهٔ انتشار به UTC ذخیره می‌شود.'))}
      </aside></div>`,
  }),
};

// ---------- PLAN-03 Plan builder / review ----------
const prow = (o) => `<div class="li" style="gap:10px">${check(o.on)}${thumb(o.img, { w: 64, h: 40 })}<div class="grow" style="min-width:0"><div class="row g8"><span class="w6 fs13 ellipsis" style="flex:none;max-width:200px">${o.t}</span>${o.state}<span class="fs12 faint ellipsis" style="white-space:nowrap;min-width:0">${pillarChip(o.p)}</span></div><div class="fs12 muted ellipsis">${o.d}</div></div><span class="fs12 muted" style="width:96px;flex:none">${o.date}</span>${iconBtn('ellipsis-vertical', { size: 's' })}</div>`;
const PLAN03 = {
  id: 'PLAN-03', slug: 'Plan-Builder-Review', name: 'Plan Builder / Review', batch: '03',
  spec: {
    workflow: 'Set horizon, goals and publishing days → Agent or template generates dated proposals → review diff against the current plan (new / changed / conflict / unchanged) → accept selected items atomically. Approved content is never replaced silently; the prior plan revision is preserved.',
    actions: ['Change horizon (week / 30 days / custom)', 'Generate / regenerate proposals', 'Select & accept subset', 'Edit proposal inline', 'Instantiate from plan template', 'Compare with prior revision'],
    states: ['Conflict with blocked date or crew availability', 'Pillar mix deviation', 'Agent unavailable → template / manual planning', 'Generation in progress with cancel'],
    minSize: 'Parameter column collapses into a header sheet below 1300 px.',
  },
  render: () => shell({ nav: 'calendar', title: T('Plan builder', 'برنامه‌ساز'), sub: T('Proposal p6 for 9 Dec 2026 – 7 Jan 2027 · compared with approved plan r4', 'پیشنهاد p6 · مقایسه با برنامهٔ تأییدشدهٔ r4'), searchW: 260,
    actions: `${btn(T('Compare revisions', 'مقایسهٔ نسخه‌ها'), { icon: 'git-compare', kind: 'ghost' })}${btn(T('Regenerate', 'تولید دوباره'), { icon: 'refresh-cw' })}`,
    subnav: planNav('plan'),
    body: `<div style="display:grid;grid-template-columns:300px 1fr 330px;gap:14px" class="fill">
      <aside class="insp">${insp(T('Horizon', 'بازه'), `${tabs([{ label: T('Week', 'هفته') }, { label: T('30 days', '۳۰ روز'), active: true }, { label: T('Custom', 'سفارشی') }])}<div class="row g8">${input('9 Dec 2026', { icon: 'calendar', size: 'sm', cls: 'grow' })}${input('7 Jan 2027', { size: 'sm', cls: 'grow' })}</div>`)}
        ${insp(T('Goals (ranked)', 'اهداف'), `<div class="col g6 fs13">${[T('Fill spring forest tours', 'تکمیل تورهای بهاری'), T('Grow engaged followers', 'رشد دنبال‌کننده'), T('Build trust as guides', 'اعتمادسازی')].map((g, i) => `<div class="row g8"><span class="badge out" style="width:22px;justify-content:center">${N(i + 1)}</span>${g}</div>`).join('')}</div>`)}
        ${insp(T('Publishing days', 'روزهای انتشار'), `<div class="row g4">${['M', 'T', 'W', 'T', 'F', 'S', 'S'].map((d, i) => chip(d, { size: 'sm', on: [0, 2, 3, 5].includes(i) })).join('')}</div>${frow(T('Volume', 'حجم'), T('16 posts · 12 Reels, 4 carousels', '۱۶ پست'))}${frow(T('Template', 'قالب'), select(T('Monthly travel mix v2', 'ترکیب ماهانهٔ سفر'), { size: 'sm', cls: 'grow' }))}`)}
        ${insp(T('Respect', 'رعایت'), `<div class="col g8 fs13">${[[T('Blocked dates & holidays', 'روزهای مسدود'), true], [T('Crew & equipment availability', 'دسترسی گروه و تجهیزات'), true], [T('Keep approved items unchanged', 'حفظ موارد تأییدشده'), true], [T('Group shoots into batches', 'گروه‌بندی فیلمبرداری'), true]].map(([t, on]) => `<div class="row">${check(on)}<span>${t}</span></div>`).join('')}</div>`)}
      </aside>
      <div class="panel" style="min-height:0;overflow:hidden"><div class="ph-row"><h3 style="white-space:nowrap">${T('Proposed changes', 'تغییرات پیشنهادی')}</h3><span class="row g6">${badge(T('7 new', '۷ جدید'), 'acc')}${badge(T('3 changed', '۳ تغییر'), 'info')}${badge(T('2 conflicts', '۲ تعارض'), 'warn')}${badge(T('6 unchanged', '۶ بدون تغییر'), 'out')}</span><span class="more">${check('mixed')}<span class="fs13 muted" style="white-space:nowrap">${T('9 selected', '۹ انتخاب')}</span></span></div>
        <div class="pb col g4" style="overflow:hidden">
          <div class="sect-title">${T('Week 1 · 9–15 Dec', 'هفتهٔ اول')}</div><div class="list">
          ${prow({ on: true, img: 'tea-flatlay', t: T('Saffron tea ritual', 'آیین چای زعفران'), state: badge(T('Unchanged · approved', 'تأییدشده'), 'out', { icon: 'lock' }), d: T('Carousel · hook: “The 3-minute ritual before every tour”', 'کاروسل'), date: T('Wed 9 · 12:00', 'چهار ۱۹'), p: 'c' })}
          ${prow({ on: true, img: 'forest-cabin', t: T('Forest Walk', 'پیاده‌روی جنگل'), state: badge(T('Changed: moved Sun → Mon', 'تغییر: یکشنبه ← دوشنبه'), 'info'), d: T('Reel 45 s · reason: crew available Thu, edit needs 2 days', 'ریل ۴۵ ثانیه'), date: T('Mon 14 · 19:30', 'دوش ۲۴'), p: 'n' })}
          ${prow({ on: true, img: 'home-studio', t: T('Gear check in 60 seconds', 'چک وسایل در ۶۰ ثانیه'), state: badge(T('New', 'جدید'), 'acc'), d: T('Reel 60 s · pillar gap: Prep & safety −6%', 'ریل ۶۰ ثانیه'), date: T('Sat 12 · 18:00', 'شنبه ۲۲'), p: 'p' })}
          </div><div class="sect-title" style="margin-top:6px">${T('Week 2 · 16–22 Dec', 'هفتهٔ دوم')}</div><div class="list">
          ${prow({ on: true, img: 'tea-flatlay', t: T('Yalda tea table', 'میز چای یلدا'), state: badge(T('New · occasion', 'جدید · مناسبت'), 'acc'), d: T('Carousel · occasion: Yalda Night (official calendar)', 'کاروسل · شب یلدا'), date: T('Mon 21 · 17:00', 'دوش ۳۰'), p: 'c' })}
          ${prow({ on: false, img: 'coast', t: T('Qeshm in winter?', 'قشم در زمستان؟'), state: badge(T('Conflict: Reza blocked 28–30', 'تعارض: رضا مسدود'), 'warn', { icon: 'triangle-alert' }), d: T('Requires drone operator · suggest moving to 2 Jan', 'نیاز به اپراتور پهپاد'), date: T('Tue 29', 'سه ۸ دی'), p: 'n' })}
          ${prow({ on: true, img: 'desert-road', t: T('Desert Road at dusk', 'جادهٔ کویر'), state: badge(T('Changed: series part 2', 'تغییر: قسمت ۲'), 'info'), d: T('Linked to “Desert night” series · depends on part 1', 'وابسته به قسمت اول'), date: T('Sat 19 · 18:00', 'شنبه ۲۹'), p: 'n' })}
          </div><div class="sect-title" style="margin-top:6px">${T('Week 3 · 23–29 Dec', 'هفتهٔ سوم')}</div><div class="list">
          ${prow({ on: true, img: 'home-studio', t: T('What to pack for 2 days', 'وسایل ۲ روزه'), state: badge(T('Unchanged · approved', 'تأییدشده'), 'out', { icon: 'lock' }), d: T('Reel 40 s · batch: Studio inserts', 'ریل ۴۰ ثانیه'), date: T('Sat 26 · 18:00', 'شنبه ۵ دی'), p: 'p' })}
          ${prow({ on: true, img: 'city-dusk', t: T('Night bus to the Kavir', 'اتوبوس شب به کویر'), state: badge(T('New', 'جدید'), 'acc'), d: T('Reel 30 s · from template “Behind the tour”', 'ریل ۳۰ ثانیه'), date: T('Wed 23 · 19:30', 'چهار ۳ دی'), p: 'b' })}
          ${prow({ on: false, img: 'cafe', t: T('Tehran cafés for planners', 'کافه‌های تهران'), state: badge(T('Conflict: cadence > 5/week', 'تعارض: بیش از ۵ در هفته'), 'warn', { icon: 'triangle-alert' }), d: T('Over weekly frequency · suggest dropping or moving', 'بیش از تناوب'), date: T('Thu 24', 'پنج ۴ دی'), p: 'c' })}
          </div></div></div>
      <aside class="col g12" style="min-height:0">
        ${panel(T('Pillar mix', 'ترکیب ستون‌ها'), `<div class="col g10" style="gap:10px">${[['n', 38, 40], ['p', 25, 25], ['c', 25, 20], ['b', 12, 15]].map(([k, a, t]) => `<div class="col g4"><div class="row fs13"><span class="grow">${pillarChip(k)}</span><span class="num muted">${N(a)}% / ${N(t)}%</span></div><div style="position:relative">${progress(a * 2)}<span style="position:absolute;top:-3px;bottom:-3px;width:2px;background:var(--text);inset-inline-start:${t * 2}%"></span></div></div>`).join('')}<div class="fs12 muted">${T('Bar = proposed · tick = target. Culture +5% above target.', 'نوار = پیشنهاد · خط = هدف.')}</div></div>`)}
        ${panel(T('Why these changes', 'چرا این تغییرات'), `<div class="col g8 fs13" style="line-height:1.5"><div class="row g8" style="align-items:flex-start">${I('sparkles', 's acc')}<span>${T('Prep & safety is under-represented and drives your “trust” goal. Two batch sessions cut filming days from 6 to 3.', 'آماده‌سازی کمتر از هدف است؛ دو جلسهٔ گروهی روزهای فیلمبرداری را از ۶ به ۳ می‌رساند.')} <span class="cite">1</span> <span class="cite">2</span></span></div><div class="fs12 faint">${T('Sources: brand goals r9, availability, Nov review. Assumption: Thu crew availability holds.', 'منابع: اهداف برند، دسترسی، بازبینی آبان.')}</div></div>`)}
        <div class="panel" style="margin-top:auto"><div class="pb col g10" style="padding:14px 16px;gap:10px"><div class="fs13">${T('Accepting creates plan <b>r5</b>. r4 is preserved and can be restored.', 'پذیرش نسخهٔ r5 را می‌سازد؛ r4 حفظ می‌شود.')}</div><div class="row g8">${btn(T('Reject rest', 'رد بقیه'), { kind: 'ghost', size: 'sm' })}<span class="grow"></span>${btn(T('Accept 9 changes', 'پذیرش ۹ تغییر'), { kind: 'primary' })}</div></div></div>
      </aside></div>`,
  }),
};

// ---------- PLAN-04 Content detail ----------
const stage = (label, icon, st) => `<div class="col g6" style="flex:1;align-items:center;text-align:center"><span style="width:34px;height:34px;border-radius:50%;display:grid;place-items:center;border:1px solid var(--line);${st === 'done' ? 'background:var(--ok-bg);color:var(--success);border-color:transparent' : st === 'now' ? 'border-color:var(--accent);color:var(--accent)' : 'color:var(--textMuted)'}">${I(st === 'done' ? 'check' : icon, 's')}</span><span class="fs12 ${st === 'todo' ? 'faint' : st === 'dis' ? 'faint' : ''}">${label}</span></div>`;
const PLAN04 = {
  id: 'PLAN-04', slug: 'Content-Detail', name: 'Content Detail', batch: '03',
  spec: {
    workflow: 'One page per canonical content ID: brief, workflow stage, tasks/dependencies, revisions, files and publication/metrics links. Each stage opens its module (Director, Subtitles, Publish) on the same ID — never a duplicated project.',
    actions: ['Open in Director / Subtitle Studio / Composer', 'Edit brief (creates revision)', 'Compare / restore revision', 'Register externally edited master', 'Relink missing file', 'Export project bundle', 'Archive'],
    states: ['Missing media file', 'Upstream series change needs review', 'Gated transition blocked by checklist', 'Video Editor (V2) disabled placeholder', 'Read-only for Contributor'],
    minSize: 'Activity column becomes a tab below 1300 px.',
  },
  render: () => shell({ nav: 'board', crumb: [T('Content', 'محتوا'), T('Travel Promo: the journey', 'تبلیغ سفر: مسیر')], editor: true, searchW: 240,
    actions: `${badge('CNT-0142', 'out', { cls: 'ltr' })}${btn(T('Share for review', 'ارسال برای بازبینی'), { icon: 'badge-check', kind: 'ghost' })}${btn(T('Open Subtitle Studio', 'باز کردن استودیو زیرنویس'), { icon: 'captions', kind: 'primary' })}`,
    body: `<div class="panel" style="flex:none"><div class="pb row g20" style="padding:14px 16px;gap:20px">${thumb('hiker-sunset', { w: 180, h: 102, dur: '0:28' })}<div class="col g6" style="width:330px"><div class="w6 fs18">${T('Travel Promo: the journey', 'تبلیغ سفر: مسیر')}</div><div class="row g6 wrap">${badge(T('Editing', 'تدوین'), 'info')}${badge(T('Behind the tour', 'پشت صحنه'), 'out')}${badge(T('Reel · 9:16', 'ریل · ۹:۱۶'), 'out')}</div><div class="fs12 muted">${T('Film 5 Dec · edit due 7 Dec · publish Wed 9 Dec 19:30', 'فیلم ۱۴ آذر · تدوین ۱۶ آذر · انتشار ۱۸ آذر')}</div></div>
      <div class="row grow" style="align-items:flex-start">${stage(T('Brief', 'بریف'), 'file-text', 'done')}${stage(T('Script', 'فیلمنامه'), 'notebook-pen', 'done')}${stage(T('Director', 'کارگردان'), 'clapperboard', 'done')}${stage(T('Filming', 'فیلمبرداری'), 'video', 'done')}${stage(T('Media', 'رسانه'), 'image', 'done')}${stage(T('Subtitles', 'زیرنویس'), 'captions', 'now')}${stage(T('Approval', 'تأیید'), 'badge-check', 'todo')}${stage(T('Publish', 'انتشار'), 'send', 'todo')}${stage(T('Insights', 'تحلیل'), 'chart-column', 'todo')}</div></div></div>
    <div style="display:grid;grid-template-columns:1fr 1fr 360px;gap:14px" class="fill">
      <div class="col g12" style="min-height:0">
        ${panel(T('Brief', 'بریف'), kv([[T('Topic', 'موضوع'), T('A hike that changes perspective — our tour from the guide’s view', 'پیاده‌روی‌ای که نگاه را عوض می‌کند')], [T('Goal', 'هدف'), T('Fill spring forest tours', 'تکمیل تورهای بهاری')], [T('Audience', 'مخاطب'), T('Weekend escaper', 'فراری آخر هفته')], [T('Hook', 'قلاب'), '«جاده جایی تموم می‌شه که سفر شروع می‌شه»'], [T('Format', 'قالب'), T('Reel 28 s, voice-over + subtitles', 'ریل ۲۸ ثانیه')], [T('CTA', 'فراخوان'), T('DM “tour” for spring dates', 'پیام «تور»')], [T('Reference', 'مرجع'), `<span class="row g4">${I('link', 'xs')}${T('REF-031 · saved from Discovery', 'REF-031')}</span>`]], { cols: '90px 1fr' }), { more: btn(T('Edit', 'ویرایش'), { size: 'sm', kind: 'ghost' }) })}
        ${panel(T('Revisions', 'نسخه‌ها'), `<div class="list">${[['Script', 'v3', T('approved · Hassan', 'تأییدشده'), 'ok'], ['Subtitle', 'r14', T('draft · 3 unsynced', 'پیش‌نویس'), 'acc'], ['Scene', 's6', T('approved', 'تأییدشده'), 'ok'], ['Brief', 'b2', T('approved', 'تأییدشده'), 'ok']].map(([k, r, s, b]) => `<div class="li"><span class="fs13 w5" style="width:70px">${k}</span><span class="ltr faint fs13">${r}</span><span class="grow fs12 muted">${s}</span>${badge(b === 'ok' ? T('Approved', 'تأییدشده') : T('Draft', 'پیش‌نویس'), b)}${btn(T('Compare', 'مقایسه'), { size: 'xs', kind: 'ghost' })}</div>`).join('')}</div>`, { cls: 'fill' })}
      </div>
      <div class="col g12" style="min-height:0">
        ${panel(T('Checklist & dependencies', 'چک‌لیست و وابستگی‌ها'), `<div class="col g8 fs13">${[[true, T('Script approved', 'فیلمنامه تأیید شد')], [true, T('All 5 scenes have a selected take', 'همهٔ ۵ صحنه برداشت انتخاب‌شده دارند')], [true, T('Final edit registered (external)', 'تدوین نهایی ثبت شد (خارجی)')], [false, T('Subtitles reviewed', 'زیرنویس بازبینی شود')], [false, T('Reviewer approval for publish', 'تأیید بازبین برای انتشار')]].map(([on, t]) => `<div class="row">${check(on)}<span class="${on ? 'muted' : ''}">${t}</span></div>`).join('')}<div class="hr"></div><div class="row g8">${I('git-branch', 's faint')}<span class="grow">${T('Series “Behind the tour” · part 2 of 4', 'سری «پشت صحنه» · قسمت ۲ از ۴')}</span>${I('chevron-right', 'xs')}</div></div>`)}
        ${panel(T('Files', 'فایل‌ها'), `<div class="list">${[['file-video', 'travel-promo_final_v2.mp4', T('External edit · 1080×1920 · 0:28 · registered r2', 'تدوین خارجی · ثبت r2'), ''], ['file-video', 'A001_C014.MP4', T('Take 3 · scene 02', 'برداشت ۳ · صحنهٔ ۲'), ''], ['file-audio', 'vo_take2.wav', T('Missing — moved or renamed', 'گم‌شده — جابه‌جا یا تغییر نام'), 'miss']].map(([ic, n, d, st]) => `<div class="li">${I(ic, 's faint')}<div class="grow"><div class="ltr fs13 w5" style="text-align:start">${n}</div><div class="fs12 ${st ? 'warn' : 'muted'}">${d}</div></div>${st ? btn(T('Relink', 'پیوند دوباره'), { size: 'xs' }) : I('ellipsis-vertical', 's faint')}</div>`).join('')}</div>
          <div class="row g8" style="margin-top:8px">${btn(T('Register external edit', 'ثبت تدوین خارجی'), { size: 'sm', icon: 'file-up' })}${btn(T('Video Editor', 'ویرایشگر ویدیو'), { size: 'sm', state: 'disabled', icon: 'film' })}${badge(T('V2 — not available', 'نسخهٔ ۲ — در دسترس نیست'), 'dis')}</div>`, { cls: 'fill' })}
      </div>
      <aside class="panel"><div class="ph-row"><h3>${T('Activity', 'فعالیت')}</h3><span class="more">${btn(T('Export bundle', 'خروجی بسته'), { size: 'xs', kind: 'ghost', icon: 'download' })}</span></div><div class="pb list">${[['SK', T('moved to Editing', 'به تدوین منتقل کرد'), T('reason: final edit registered', 'دلیل: ثبت تدوین نهایی'), '2 h'], ['HA', T('approved script v3', 'فیلمنامهٔ v3 را تأیید کرد'), 'digest 9c1e…', T('yesterday', 'دیروز')], ['AI', T('Agent proposed 2 B-roll inserts', 'دستیار ۲ نمای تکمیلی پیشنهاد داد'), T('accepted 1, rejected 1', '۱ پذیرفته، ۱ رد'), '4 Dec'], ['SK', T('attached 14 takes to scenes', '۱۴ برداشت را پیوست کرد'), T('scene 05 still missing', 'صحنهٔ ۵ هنوز کم است'), '5 Dec'], ['HA', T('created from reference REF-031', 'از مرجع REF-031 ایجاد شد'), '', '1 Dec']].map(([a, t, d, w]) => `<div class="li" style="align-items:flex-start">${a === 'AI' ? `<span class="agent-ic" style="width:26px;height:26px">${I('sparkles', 'xs')}</span>` : avatar(a, { size: 'sm' })}<div class="grow"><div class="fs13">${t}</div>${d ? `<div class="fs12 muted">${d}</div>` : ''}</div><span class="fs12 faint">${w}</span></div>`).join('')}</div>
        <div class="pb" style="margin-top:auto;border-top:1px solid var(--line);padding-top:12px"><div class="sect-title" style="margin-bottom:6px">${T('Publication', 'انتشار')}</div><div class="row fs13 g8">${I('instagram', 's')}<span class="grow">@kooch.travel · ${T('not scheduled', 'زمان‌بندی نشده')}</span>${badge(T('Insights after publish', 'تحلیل پس از انتشار'), 'dis')}</div></div></aside>
    </div>`,
  }),
};

// ---------- PLAN-05 Batch filming ----------
const shotRow = (n, img, desc, content, st, o = {}) => `<div class="li" style="gap:10px"><span class="ltr faint fs12" style="width:30px">${n}</span>${thumb(img, { w: 72, h: 42 })}<div class="grow"><div class="fs13 w5">${desc}</div><div class="fs12 muted">${content}</div></div>${o.takes ? `<span class="fs12 muted">${o.takes}</span>` : ''}${st}</div>`;
const PLAN05 = {
  id: 'PLAN-05', slug: 'Batch-Filming', name: 'Batch Filming', batch: '03',
  spec: {
    workflow: 'Group shots from several contents into filming sessions by location, setup, equipment and crew. On the day: work through setups, mark takes and attach footage back to each content/scene.',
    actions: ['Create session from selected contents', 'Reorder setups', 'Mark take (good / selected / redo)', 'Attach footage (OV-06)', 'Print/export call sheet', 'Resolve equipment/crew conflict'],
    states: ['Crew or equipment conflict', 'Missing location permission', 'Scene without selected take', 'Session completed with missing scenes'],
    minSize: 'Session list collapses to a dropdown below 1300 px.',
  },
  render: () => shell({ nav: 'calendar', title: T('Batch filming', 'فیلمبرداری گروهی'), sub: T('3 upcoming sessions · saves an estimated 3 filming days this month', '۳ جلسهٔ پیش‌رو · صرفه‌جویی حدود ۳ روز'), searchW: 260,
    actions: `${btn(T('Call sheet', 'برگهٔ فراخوان'), { icon: 'file-down', kind: 'ghost' })}${btn(T('New session', 'جلسهٔ جدید'), { icon: 'plus', kind: 'primary' })}`, subnav: planNav('batch'),
    body: `<div style="display:grid;grid-template-columns:300px 1fr 340px;gap:14px" class="fill">
      <div class="col g10" style="min-height:0">${[
        ['forest-cabin', T('Forest weekend', 'آخر هفتهٔ جنگل'), T('Thu 10 Dec · 07:00–13:00', 'پنجشنبه ۲۰ آذر'), T('3 contents · 11 shots · est. 4 h 20', '۳ محتوا · ۱۱ نما'), true, ''],
        ['desert-road', T('Kavir dusk', 'غروب کویر'), T('Sat 12 Dec · 15:30–19:00', 'شنبه ۲۲ آذر'), T('2 contents · 7 shots · est. 2 h 40', '۲ محتوا · ۷ نما'), false, badge(T('Drone conflict', 'تعارض پهپاد'), 'warn')],
        ['home-studio', T('Studio inserts', 'نماهای استودیو'), T('Wed 23 Dec · 16:00–18:00', 'چهارشنبه ۳ دی'), T('4 contents · 9 shots · est. 1 h 50', '۴ محتوا · ۹ نما'), false, ''],
      ].map(([img, n, d, m, sel, b]) => `<div class="panel" style="${sel ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft)' : ''};overflow:hidden"><div class="thumb" style="width:100%;height:92px;border-radius:0"><img src="${fx(img)}"></div><div class="pb col g4" style="padding:10px 12px"><div class="row"><span class="w6 grow">${n}</span>${b}</div><div class="fs12 muted">${d}</div><div class="fs12 faint">${m}</div></div></div>`).join('')}</div>
      <div class="panel" style="min-height:0;overflow:hidden"><div class="ph-row"><h3>${T('Forest weekend · shot order by setup', 'آخر هفتهٔ جنگل · ترتیب نما بر اساس چیدمان')}</h3><span class="more">${badge(T('Session in 3 days', '۳ روز دیگر'), 'out')}</span></div>
        <div class="pb col g10" style="gap:10px;overflow:hidden">
          <div class="row g8"><span class="badge acc">${T('Setup A', 'چیدمان A')}</span><span class="fs13 w5 grow">${T('East trail, wide · tripod, 16 mm, natural light', 'مسیر شرقی، واید · سه‌پایه')}</span><span class="fs12 muted">${T('07:00 · golden hour', '۰۷:۰۰ · ساعت طلایی')}</span></div>
          <div class="list">${shotRow('A1', 'forest-cabin', T('Establishing: fog through the trees', 'معرفی: مه میان درختان'), T('Forest Walk · scene 01', 'پیاده‌روی جنگل · صحنهٔ ۱'), badge(T('Selected take 2', 'برداشت ۲ انتخاب'), 'ok', { icon: 'circle-check' }), { takes: T('3 takes', '۳ برداشت') })}
          ${shotRow('A2', 'hiker-sunset', T('Host walks into frame, looks back', 'ورود مجری به کادر'), T('Travel Promo pt.3 · scene 02', 'تبلیغ سفر ۳ · صحنهٔ ۲'), badge(T('Redo', 'تکرار'), 'warn'), { takes: T('2 takes', '۲ برداشت') })}
          ${shotRow('A3', 'forest-cabin', T('Cabin detail, slow push-in', 'جزئیات کلبه، حرکت آرام'), T('Forest Walk · scene 03', 'پیاده‌روی جنگل · صحنهٔ ۳'), badge(T('Not shot', 'گرفته نشده'), 'out'))}</div>
          <div class="row g8"><span class="badge out">${T('Setup B', 'چیدمان B')}</span><span class="fs13 w5 grow">${T('Cabin porch, talking head · lav mic, softbox (battery)', 'ایوان کلبه، گفتگو · میکروفون یقه‌ای')}</span><span class="fs12 muted">${T('09:30', '۰۹:۳۰')}</span></div>
          <div class="list">${shotRow('B1', 'home-studio', T('“What to pack” — 6 tips to camera', '«چه ببریم» — ۶ نکته'), T('Pack for 2 days · scenes 01–04', 'وسایل ۲ روزه · صحنه‌های ۱ تا ۴'), badge(T('Not shot', 'گرفته نشده'), 'out'))}
          ${shotRow('B2', 'cooking', T('Guide’s mom stirring the pot', 'مادر راهنما در حال پخت'), T('Zereshk polo · scene 02', 'زرشک‌پلو · صحنهٔ ۲'), badge(T('Permission pending', 'مجوز در انتظار'), 'warn', { icon: 'triangle-alert' }))}</div>
          <div class="row g8"><span class="badge out">${T('Setup C', 'چیدمان C')}</span><span class="fs13 w5 grow">${T('Ridge, gimbal walk · iPhone 13 B-cam', 'خط‌الرأس، گیمبال')}</span><span class="fs12 muted">${T('11:00', '۱۱:۰۰')}</span></div>
          <div class="list">${shotRow('C1', 'hiker-sunset', T('Walking the ridge, gimbal follow', 'راه رفتن روی خط‌الرأس'), T('Travel Promo pt.3 · scene 04', 'تبلیغ سفر ۳ · صحنهٔ ۴'), badge(T('Not shot', 'گرفته نشده'), 'out'))}
          ${shotRow('C2', 'forest-cabin', T('B-roll: boots on wet leaves', 'نمای تکمیلی: کفش روی برگ خیس'), T('Forest Walk · insert', 'پیاده‌روی جنگل · درج'), badge(T('Optional B-roll', 'نمای تکمیلی اختیاری'), 'out'))}</div>
          <div class="fs12 faint">${T('2 more shots · grouping by setup saves 2 equipment changes', '۲ نمای دیگر · ۲ تغییر تجهیزات کمتر')}</div>
        </div></div>
      <aside class="insp">${insp(T('Checklist', 'چک‌لیست'), `<div class="col g8 fs13">${[[true, T('Sony ZV-E10 + 16 mm, 3 batteries', 'دوربین + لنز، ۳ باتری')], [true, T('Rode Wireless GO II (charged)', 'میکروفون بی‌سیم')], [false, T('Softbox — needs power at cabin?', 'سافت‌باکس — برق کلبه؟')], [true, T('Forest park entry permit', 'مجوز ورود پارک')], [false, T('Consent: guide’s family filming', 'رضایت فیلمبرداری خانوادهٔ راهنما')]].map(([on, t]) => `<div class="row">${check(on)}<span class="${on ? 'muted' : ''}">${t}</span></div>`).join('')}</div>`)}
        ${insp(T('Crew & equipment', 'گروه و تجهیزات'), `<div class="col g8 fs13"><div class="row g8">${avatar('HA', { size: 'xs' })}<span class="grow">Hassan · ${T('host', 'مجری')}</span>${badge(T('OK', 'آماده'), 'ok')}</div><div class="row g8">${avatar('SK', { size: 'xs' })}<span class="grow">Sara · ${T('camera', 'دوربین')}</span>${badge(T('OK', 'آماده'), 'ok')}</div><div class="row g8">${I('sun', 'xs')}<span class="grow">${T('Ring light', 'رینگ‌لایت')}</span>${badge(T('In repair', 'در تعمیر'), 'err')}</div></div>`)}
        ${insp(T('Estimate', 'برآورد'), `${frow(T('Duration', 'مدت'), T('4 h 20 incl. 3 moves', '۴ ساعت و ۲۰ دقیقه'))}${frow(T('Sunrise', 'طلوع'), T('06:52 (estimate)', '۰۶:۵۲ (تخمینی)'))}${frow(T('Travel', 'سفر'), T('2 h 10 each way', '۲ ساعت و ۱۰ دقیقه'))}<div class="fs12 faint">${T('Light and weather are not guaranteed; verify on site.', 'نور و هوا تضمین‌شده نیست؛ در محل بررسی شود.')}</div>`)}
        <div class="insp-sec" style="margin-top:auto">${btn(T('Start session mode', 'شروع حالت جلسه'), { kind: 'primary', icon: 'play' })}</div>
      </aside></div>`,
  }),
};

export default [PLAN01, PLAN02, PLAN03, PLAN04, PLAN05];
