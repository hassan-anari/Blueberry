// Batch 05 — Director & Media (DIR-01, DIR-02, DIR-04, DIR-05, MEDIA-01, MEDIA-02)
import { T, N, I, btn, iconBtn, input, select, field, textarea, toggle, check, radio, slider, tabs, utabs, chip, badge, dot, avatar, progress, banner, thumb, panel, viewAll, kv, table, insp, frow, shell, fx, agentDock, wave, spinner, menu } from '../components.mjs';

// Director module navigation — continuity with the approved DIR-03 Scene Editor
export const dirNav = (a) => tabs([
  { label: T('Script', 'فیلمنامه'), icon: 'notebook-pen', active: a === 'script' },
  { label: T('Scene editor', 'ویرایشگر صحنه'), icon: 'cuboid', active: a === 'scene' },
  { label: T('Shot list', 'فهرست نما'), icon: 'list-ordered', active: a === 'shots' },
  { label: T('Teleprompter', 'تله‌پرامپتر'), icon: 'monitor-play', active: a === 'tele' },
  { label: T('Locations', 'مکان‌ها'), icon: 'map-pin', active: a === 'loc' },
]);
const dirCrumb = () => [T('Director Studio', 'استودیو کارگردان'), T('Project: Travel Promo', 'پروژه: تبلیغ سفر')];

/** Lightweight top-down setup diagram (approximate, illustrative; mirrors the editable scene data, not a render). */
export function setupDiagram(o = {}) {
  const w = o.w || 200, h = o.h || 120; const cam = o.cam || [40, 95]; const act = o.act || [120, 50]; const light = o.light || [165, 92];
  const ang = Math.atan2(act[1] - cam[1], act[0] - cam[0]); const f = 0.32; const L = 120;
  const p1 = [cam[0] + L * Math.cos(ang - f), cam[1] + L * Math.sin(ang - f)], p2 = [cam[0] + L * Math.cos(ang + f), cam[1] + L * Math.sin(ang + f)];
  return `<svg viewBox="0 0 ${w} ${h}" width="100%" height="${o.ph || h}" style="display:block;direction:ltr">
    <rect x="6" y="6" width="${w - 12}" height="${h - 12}" rx="6" fill="none" stroke="var(--border)" stroke-dasharray="4 4"/>
    <path d="M${cam[0]} ${cam[1]} L${p1[0]} ${p1[1]} L${p2[0]} ${p2[1]} Z" fill="color-mix(in srgb, var(--accent) 14%, transparent)" stroke="none"/>
    ${o.path ? `<path d="M${cam[0]} ${cam[1]} Q ${cam[0] + 30} ${cam[1] - 45} ${cam[0] + 55} ${cam[1] - 40}" fill="none" stroke="var(--accent)" stroke-width="1.4" stroke-dasharray="3 3" marker-end="url(#ah)"/><defs><marker id="ah" viewBox="0 0 6 6" refX="5" refY="3" markerWidth="6" markerHeight="6" orient="auto"><path d="M0 0 L6 3 L0 6 Z" fill="var(--accent)"/></marker></defs>` : ''}
    <rect x="${cam[0] - 7}" y="${cam[1] - 5}" width="14" height="10" rx="2" fill="var(--text)" transform="rotate(${(ang * 180) / Math.PI} ${cam[0]} ${cam[1]})"/>
    <circle cx="${act[0]}" cy="${act[1]}" r="8" fill="var(--info)"/><circle cx="${act[0]}" cy="${act[1] - 13}" r="0" />
    <circle cx="${light[0]}" cy="${light[1]}" r="6" fill="none" stroke="var(--warning)" stroke-width="2"/><path d="M${light[0] - 9} ${light[1]} h-5 M${light[0] + 9} ${light[1]} h5 M${light[0]} ${light[1] - 9} v-5" stroke="var(--warning)" stroke-width="1.5"/>
    ${o.label ? `<text x="12" y="${h - 12}" font-size="9" fill="var(--textMuted)" font-family="Inter">${o.label}</text>` : ''}
  </svg>`;
}

// ---------- DIR-01 Script ----------
const scn = (n, title, dur, purpose, o = {}) => `<div class="li" style="gap:10px;${o.sel ? 'background:var(--sel);margin:0 -8px;padding-inline:8px;border-radius:8px' : ''}"><span class="badge out" style="width:28px;justify-content:center">${N(n)}</span><div class="grow"><div class="w6 fs13">${title}</div><div class="fs12 muted">${purpose}</div></div><span class="num fs13 ${o.warn ? 'warn' : 'muted'}">${N(dur)}</span></div>`;
const DIR01 = {
  id: 'DIR-01', slug: 'Director-Project-Script', name: 'Director Project / Script', batch: '05',
  spec: {
    workflow: 'Write or generate the Persian/English script within approved facts and target duration; break it into timed scenes; compare variants; approve a version that drives scenes, shot list and teleprompter. Contextual Agent dock proposes edits as diffs.',
    actions: ['Generate / rewrite angle / shorten (Agent proposal)', 'Compare & restore versions', 'Calibrate speaking pace', 'Split into scenes', 'Approve script version', 'Open scene in editor'],
    states: ['Duration over target warning', 'Unknown fact flagged (not in brand memory)', 'Unsaved changes / autosaved', 'Agent unavailable → manual editing', 'Approved version locked; edits create new version'],
    minSize: 'Agent dock collapses to an icon tab below 1440 px; scene list becomes a dropdown below 1200 px.',
  },
  render: () => shell({ nav: 'director', crumb: dirCrumb(), editor: true, searchW: 200,
    actions: `${badge(T('Autosaved', 'ذخیرهٔ خودکار'), 'out', { icon: 'circle-check' })}${btn('', { icon: 'undo-2', kind: 'ghost', size: 'sm' })}${btn('', { icon: 'redo-2', kind: 'ghost', size: 'sm' })}${btn(T('Approve v4', 'تأیید v4'), { kind: 'primary', icon: 'badge-check' })}`,
    body: `<div class="row">${dirNav('script')}<span class="grow"></span>${select(T('Version v4 (draft) · compare with v3 approved', 'نسخهٔ v4 (پیش‌نویس) · مقایسه با v3'), { size: 'sm', icon: 'git-compare', w: 330 })}</div>
    <div style="display:grid;grid-template-columns:290px 1fr 340px;gap:14px" class="fill">
      <aside class="panel"><div class="ph-row"><h3>${T('Scenes', 'صحنه‌ها')}</h3><span class="more">${btn('', { icon: 'plus', size: 'sm', kind: 'ghost' })}</span></div><div class="pb list">
        ${scn(1, T('Hook on the trail', 'قلاب روی مسیر'), '0:04', T('Stop the scroll', 'توقف اسکرول'))}${scn(2, T('Walking into the fog', 'ورود به مه'), '0:09', T('Mood · B-roll', 'حال‌وهوا'), { sel: true })}${scn(3, T('Why we guide slowly', 'چرا آرام راهنمایی می‌کنیم'), '0:12', T('Trust', 'اعتماد'), { warn: true })}${scn(4, T('Group at the ridge', 'گروه روی خط‌الرأس'), '0:08', T('Social proof', 'اثبات اجتماعی'))}${scn(5, T('CTA: DM “tour”', 'فراخوان: پیام «تور»'), '0:05', T('Convert', 'تبدیل'))}
        </div><div class="pb col g8" style="margin-top:auto;border-top:1px solid var(--line);padding-top:12px"><div class="row fs13"><span class="grow muted">${T('Scenes total', 'جمع صحنه‌ها')}</span><span class="num warn w6">${N('0:38')}</span><span class="faint">/ ${N('0:30')}</span></div>${progress(100, { kind: 'warn' })}<div class="fs12 warn">${T('8 s over target — scene 3 is longest', '۸ ثانیه بیش از هدف — صحنهٔ ۳ طولانی‌ترین')}</div></div></aside>
      <section class="panel" style="min-height:0"><div class="ph-row" style="border-bottom:1px solid var(--line);padding-bottom:12px">${tabs([{ label: T('Persian', 'فارسی'), active: true }, { label: T('English', 'انگلیسی') }])}<span class="more fs13 muted">${T('92 words · est. 0:38 at your pace (2.4 w/s)', '۹۲ واژه · تخمین ۰:۳۸ با سرعت شما')} ${btn(T('Calibrate', 'کالیبره'), { size: 'xs', kind: 'ghost', icon: 'timer' })}</span></div>
        <div class="pb col g14" dir="rtl" style="gap:16px;padding:18px 26px;font-size:16px;line-height:2">
          <div><div class="fs12 muted" style="font-family:Vazirmatn">${T('Scene 1 · Hook', 'صحنهٔ ۱ · قلاب')}</div><div>جاده جایی تموم می‌شه که سفر شروع می‌شه.</div></div>
          <div style="padding:6px 12px;border-inline-start:2px solid var(--accent);background:var(--sel);border-radius:6px"><div class="fs12 muted">${T('Scene 2 · Walking into the fog', 'صحنهٔ ۲ · ورود به مه')}</div><div>صبح زود راه می‌افتیم؛ مه هنوز روی درخت‌هاست و هیچ‌کس عجله ندارد. <span style="color:var(--textMuted)">[نمای تکمیلی: کفش روی برگ خیس]</span></div></div>
          <div><div class="fs12 muted">${T('Scene 3 · Why we guide slowly', 'صحنهٔ ۳ · چرا آرام')}</div><div>ما گروه را کوچک نگه می‌داریم، <span style="text-decoration:underline wavy var(--warning);text-underline-offset:5px">بیشتر از ده سال</span> است که این مسیر را می‌شناسیم و هر توقف یک دلیل دارد.</div><div class="row g6 fs12 warn" dir="${T('ltr', 'rtl')}" style="font-size:12px;line-height:1.4">${I('triangle-alert', 'xs')}${T('Fact not in brand memory — approved memory says 9 years.', 'این واقعیت در حافظهٔ برند نیست — حافظه می‌گوید ۹ سال.')}</div></div>
          <div><div class="fs12 muted">${T('Scene 4 · Group at the ridge', 'صحنهٔ ۴ · گروه روی خط‌الرأس')}</div><div>وقتی بالا می‌رسیم، همه برای یک لحظه ساکت می‌شوند.</div></div>
          <div><div class="fs12 muted">${T('Scene 5 · CTA', 'صحنهٔ ۵ · فراخوان')}</div><div>برای تاریخ‌های بهار، کلمهٔ «تور» را دایرکت کن.</div></div>
        </div>
        <div class="pb row g8" style="margin-top:auto;border-top:1px solid var(--line);padding-top:12px">${btn(T('Filming prep', 'آماده‌سازی فیلمبرداری'), { size: 'sm', icon: 'clipboard-list' })}<span class="fs12 muted">${T('5 scenes · 2 locations · B-roll 3 · checklist 8 items', '۵ صحنه · ۲ مکان · ۳ نمای تکمیلی')}</span><span class="grow"></span>${btn(T('Open scene 2 in editor', 'باز کردن صحنهٔ ۲ در ویرایشگر'), { size: 'sm', icon: 'cuboid' })}</div></section>
      ${agentDock({ scope: T('Script v4', 'فیلمنامه v4'), body: `
        <div class="msg"><span class="agent-ic">${I('sparkles', 's')}</span><div class="bubble fs13">${T('Scene 3 is 12 s and pushes you 8 s over target. I can shorten it while keeping the approved facts.', 'صحنهٔ ۳ دوازده ثانیه است؛ می‌توانم با حفظ واقعیت‌های تأییدشده کوتاهش کنم.')}</div></div>
        <div class="panel" style="border-color:var(--accentSoft)"><div class="pb col g8" style="padding:12px"><div class="row g6 fs13 w6">${I('git-compare', 's acc')}${T('Proposed edit · scene 3', 'ویرایش پیشنهادی · صحنهٔ ۳')}</div>
          <div class="fs13" dir="rtl" style="line-height:1.8"><span style="text-decoration:line-through;color:var(--error)">ما گروه را کوچک نگه می‌داریم، بیشتر از ده سال است که این مسیر را می‌شناسیم و هر توقف یک دلیل دارد.</span><br><span style="color:var(--success)">گروه‌های کوچک، راهنمای نُه‌ساله، و هر توقف یک دلیل.</span></div>
          <div class="fs12 muted">${T('−7 s · fixes the 9-year fact', '−۷ ثانیه · اصلاح واقعیت ۹ سال')} <span class="cite">1</span></div>
          <div class="row g6">${btn(T('Reject', 'رد'), { size: 'xs', kind: 'ghost' })}<span class="grow"></span>${btn(T('Apply as v5', 'اعمال به‌عنوان v5'), { size: 'xs', kind: 'primary' })}</div></div></div>
        <div class="toolrun">${I('circle-check', 's ok')}${T('Checked 4 claims against brand memory', 'بررسی ۴ ادعا با حافظهٔ برند')}</div>` })}
    </div>`,
  }),
};

// ---------- DIR-02 Location library ----------
const loc = (img, name, type, avail, meas, o = {}) => `<div class="panel" style="overflow:hidden;${o.sel ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft)' : ''}"><div class="thumb" style="width:100%;height:150px;border-radius:0"><img src="${fx(img)}"><span class="ov">${I(type === 'in' ? 'house' : 'trees', 'xs')}${type === 'in' ? T('Indoor', 'داخلی') : T('Outdoor', 'خارجی')}</span></div><div class="pb col g6" style="padding:10px 12px 12px"><div class="row"><span class="w6 grow">${name}</span>${avail}</div><div class="row g6 fs12 muted">${meas}</div></div></div>`;
const DIR02 = {
  id: 'DIR-02', slug: 'Location-Library', name: 'Location Library', batch: '05',
  spec: {
    workflow: 'Collect filming locations from consented photos and owner measurements; review the visual assessment (features, uncertainties, missing measurements); pick a feasible location for a scene and open it as an approximate room in the Scene Editor.',
    actions: ['Add location (OV-06 consent)', 'Enter measurements', 'Request assessment', 'Mark availability', 'Use in scene (approximate)', 'Compare candidates for a scene'],
    states: ['Photos without consent cannot be analysed', 'Measurements missing → dimensions shown as unknown', 'Assessment uncertain', 'Location unavailable on date', 'Offline: library viewable, assessment queued'],
    minSize: 'Grid 3 → 2 columns; inspector becomes a drawer below 1300 px.',
  },
  render: () => shell({ nav: 'director', crumb: dirCrumb(), editor: true, searchW: 200,
    actions: btn(T('Add location', 'افزودن مکان'), { icon: 'plus', kind: 'primary' }),
    body: `<div class="row">${dirNav('loc')}<span class="grow"></span>${chip(T('Suitable for scene 2', 'مناسب صحنهٔ ۲'), { on: true, x: true })}${chip(T('Indoor + outdoor', 'داخلی و خارجی'), { dd: true })}${chip(T('Available Thu 10 Dec', 'در دسترس پنجشنبه'), { dd: true })}</div>
    <div style="display:grid;grid-template-columns:1fr 400px;gap:14px" class="fill"><div class="col g12" style="min-height:0">
      <div style="display:grid;grid-template-columns:repeat(3,1fr);gap:12px">
        ${loc('forest-cabin', T('Elimestan forest cabin', 'کلبهٔ جنگل الیمستان'), 'out', badge(T('Recommended', 'پیشنهادی'), 'acc'), `${I('ruler', 'xs')}${T('Porch measured · trail unmeasured', 'ایوان اندازه‌گیری‌شده')}`, { sel: true })}
        ${loc('home-studio', T('Home studio', 'استودیوی خانگی'), 'in', badge(T('Available', 'در دسترس'), 'ok'), `${I('ruler', 'xs')}${T('3.8 × 4.2 m · owner measured', '۳٫۸ × ۴٫۲ متر')}`)}
        ${loc('cafe', T('Café Rooz, Tajrish', 'کافه روز، تجریش'), 'in', badge(T('Permission pending', 'مجوز در انتظار'), 'warn'), `${I('ruler', 'xs')}${T('No measurements', 'بدون اندازه')}`)}
        ${loc('desert-road', T('Kavir road pull-out', 'حاشیهٔ جادهٔ کویر'), 'out', badge(T('Sat only', 'فقط شنبه'), 'out'), `${I('ruler', 'xs')}${T('Open area · n/a', 'فضای باز')}`)}
        ${loc('bazaar-arch', T('Tajrish bazaar corridor', 'راهروی بازار تجریش'), 'in', badge(T('Crowded noon', 'شلوغ ظهر'), 'warn'), `${I('ruler', 'xs')}${T('Width ≈ unknown', 'عرض نامعلوم')}`)}
        ${loc('coast', T('Qeshm cliffs', 'صخره‌های قشم'), 'out', badge(T('Unavailable Dec', 'ناموجود آذر'), 'dis'), `${I('camera', 'xs')}${T('2 photos · consent ✓', '۲ عکس · رضایت ✓')}`)}
      </div>
      ${banner('info', 'info', T('Assessments describe what is visible in your photos. They never invent dimensions or guarantee lighting; Scene Editor rooms built from photos are approximate.', 'ارزیابی فقط آنچه در عکس دیده می‌شود را توصیف می‌کند؛ ابعاد ساخته نمی‌شود و نور تضمین نمی‌شود.'))}
      ${panel(T('Compare candidates for scene 2 · “Walking into the fog”', 'مقایسهٔ گزینه‌ها برای صحنهٔ ۲'), table([T('Location', 'مکان'), T('Travel', 'سفر'), T('Available', 'دسترس'), T('Crew', 'گروه'), T('Budget', 'بودجه'), T('Unknowns', 'نامعلوم'), ''], [
        { sel: true, cells: [`<span class="row g8">${thumb('forest-cabin', { w: 40, h: 28 })}${T('Elimestan forest cabin', 'کلبهٔ جنگل الیمستان')}</span>`, T('2 h 10', '۲ ساعت و ۱۰'), I('circle-check', 's ok'), I('circle-check', 's ok'), T('Entry fee only', 'فقط ورودیه'), T('Trail width, power', 'عرض مسیر، برق'), badge(T('Best fit', 'بهترین'), 'acc')] },
        [`<span class="row g8">${thumb('home-studio', { w: 40, h: 28 })}${T('Home studio', 'استودیوی خانگی')}</span>`, T('0 h', '۰'), I('circle-check', 's ok'), I('circle-check', 's ok'), T('None', 'هیچ'), '—', badge(T('No fog / trail', 'بدون مه و مسیر'), 'warn')],
        [`<span class="row g8">${thumb('desert-road', { w: 40, h: 28 })}${T('Kavir road pull-out', 'حاشیهٔ جادهٔ کویر')}</span>`, T('3 h 40', '۳ ساعت و ۴۰'), I('circle-x', 's err'), I('circle-check', 's ok'), T('Fuel + 1 day', 'سوخت + ۱ روز'), T('Wind', 'باد'), badge(T('Over travel limit', 'فراتر از سقف سفر'), 'err')],
      ]), { cls: 'fill', more: badge(T('Agent recommendation · sources: budget, resources, approved candidates', 'پیشنهاد دستیار'), 'out', { icon: 'sparkles' }) })}
    </div>
    <aside class="insp"><div style="display:grid;grid-template-columns:2fr 1fr;gap:6px;padding:12px">${thumb('forest-cabin', { w: '100%', h: 150, style: 'width:100%' })}<div class="col g6" style="gap:6px">${thumb('forest-cabin', { h: 72, style: 'width:100%' })}${thumb('hiker-sunset', { h: 72, style: 'width:100%' })}</div></div>
      <div class="insp-sec" style="border-top:0;padding-top:0"><div class="w6 fs16">${T('Elimestan forest cabin', 'کلبهٔ جنگل الیمستان')}</div><div class="fs12 muted">${T('5 photos · consent recorded 1 Dec 2026 · owner: Reza Moradi', '۵ عکس · رضایت ۱۰ آذر ۱۴۰۵')}</div></div>
      ${insp(T('Visual assessment', 'ارزیابی بصری'), `<div class="col g6 fs13">${[['eye', T('Covered porch, wooden rail, ~3 steps', 'ایوان سرپوشیده، نردهٔ چوبی، حدود ۳ پله')], ['eye', T('Dense canopy; diffuse light in morning photos', 'پوشش متراکم؛ نور پخش در عکس‌های صبح')], ['circle-help', T('Uncertain: power outlet on porch', 'نامطمئن: پریز برق روی ایوان')], ['ruler', T('Missing: trail width, porch depth', 'کمبود: عرض مسیر، عمق ایوان')]].map(([ic, t]) => `<div class="row g8" style="align-items:flex-start">${I(ic, 'xs faint')}<span>${t}</span></div>`).join('')}</div>`)}
      ${insp(T('Measurements', 'اندازه‌ها'), `${frow(T('Porch width', 'عرض ایوان'), `${input('2.6', { size: 'sm', w: 70 })}<span class="muted">m · ${T('owner', 'مالک')}</span>`)}${frow(T('Porch depth', 'عمق ایوان'), `${input('', { size: 'sm', w: 70, ph: '—', phText: true })}<span class="faint">${T('unknown', 'نامعلوم')}</span>`)}${frow(T('Ceiling', 'سقف'), `${input('2.4', { size: 'sm', w: 70 })}<span class="muted">m</span>`)}`)}
      ${insp(T('Fit for scene 2', 'تناسب برای صحنهٔ ۲'), `<div class="col g6 fs13"><div class="row">${I('circle-check', 's ok')}<span class="grow">${T('Within 2 h 10 travel limit', 'در محدودیت ۲ ساعت و ۱۰ دقیقه سفر')}</span></div><div class="row">${I('circle-check', 's ok')}<span class="grow">${T('Crew available Thu', 'گروه پنجشنبه در دسترس')}</span></div><div class="row">${I('triangle-alert', 's warn')}<span class="grow">${T('Softbox needs power — verify', 'سافت‌باکس برق می‌خواهد — بررسی شود')}</span></div></div>`)}
      <div class="insp-sec" style="margin-top:auto"><div class="row g8">${btn(T('Edit', 'ویرایش'), { kind: 'ghost' })}<span class="grow"></span>${btn(T('Use in scene editor', 'استفاده در ویرایشگر صحنه'), { kind: 'primary', icon: 'cuboid' })}</div></div>
    </aside></div>`,
  }),
};

// ---------- DIR-04 Shot list / storyboard ----------
const sb = (n, img, title, shot, o = {}) => `<div class="panel" style="overflow:hidden;${o.sel ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft)' : ''}">
  <div style="display:grid;grid-template-columns:1fr 1fr;height:120px">${thumb(img, { w: '100%', h: 120, style: 'width:100%;border-radius:0' })}<div style="background:var(--background);border-inline-start:1px solid var(--line)">${setupDiagram({ ph: 120, cam: o.cam, act: o.act, light: o.light, path: o.path })}</div></div>
  <div class="pb col g6" style="padding:10px 12px 12px"><div class="row g8"><span class="badge out ltr">${n}</span><span class="w6 fs13 grow ellipsis">${title}</span>${o.st || ''}</div>
  <div class="row g6 wrap">${shot.map((x) => chip(x, { size: 'sm' })).join('')}</div>
  <div class="fs12 muted clamp2">${o.dir}</div></div></div>`;
const DIR04 = {
  id: 'DIR-04', slug: 'Shot-List-Storyboard', name: 'Shot List / Storyboard', batch: '05', validate: true,
  spec: {
    workflow: 'Review every shot per scene as a storyboard (reference still + top-down setup from the editable scene) or a table; give practical camera, audio and light directions; group by setup; export a printable shot sheet or stills; attach takes after filming.',
    actions: ['Toggle Storyboard / Table', 'Edit shot (framing, angle, movement, audio, props)', 'Add B-roll insert', 'Group by setup', 'Export text / printable HTML / stills', 'Attach take & select best'],
    states: ['Shot proposal from Agent pending', 'Scene revision changed after approval → needs review', 'Missing take', 'Lighting guidance marked illustrative', 'Export in progress'],
    minSize: 'Storyboard 3 → 2 columns; inspector becomes a drawer below 1340 px.',
  },
  render: () => shell({ nav: 'director', crumb: dirCrumb(), editor: true, searchW: 200,
    actions: `${btn(T('Export shot sheet', 'خروجی برگهٔ نما'), { icon: 'file-down' })}${btn(T('Approve shot list', 'تأیید فهرست نما'), { kind: 'primary', icon: 'badge-check' })}`,
    body: `<div class="row">${dirNav('shots')}<span class="grow"></span>${tabs([{ label: T('Storyboard', 'استوری‌بورد'), icon: 'layout-grid', active: true }, { label: T('Table', 'جدول'), icon: 'table-2' }])}${chip(T('Group by setup', 'گروه‌بندی بر اساس چیدمان'), { on: true })}${badge(T('Script v3 · scene rev s6', 'فیلمنامه v3 · صحنه s6'), 'out')}</div>
    <div style="display:grid;grid-template-columns:1fr 360px;gap:14px" class="fill"><div class="col g12" style="min-height:0"><div style="display:grid;grid-template-columns:repeat(3,1fr);gap:12px;align-content:start">
      ${sb('1A', 'hiker-sunset', T('Hook on the trail', 'قلاب روی مسیر'), [T('Wide', 'واید'), T('Low angle', 'زاویهٔ پایین'), T('Static', 'ثابت')], { dir: T('Tripod at knee height, host enters from frame right, text overlay space at top.', 'سه‌پایه در ارتفاع زانو، ورود مجری از راست.'), st: badge(T('Take 2 ✓', 'برداشت ۲ ✓'), 'ok') })}
      ${sb('2A', 'forest-cabin', T('Walking into the fog', 'ورود به مه'), [T('Medium', 'متوسط'), T('Eye level', 'هم‌سطح چشم'), T('Push-in', 'حرکت رو به جلو')], { sel: true, path: true, cam: [36, 100], act: [130, 44], dir: T('Slow gimbal push-in along the trail, 2 m behind host. Planned path shown; no animation.', 'حرکت آرام گیمبال پشت مجری؛ مسیر برنامه‌ریزی‌شده.'), st: badge(T('Not shot', 'گرفته نشده'), 'out') })}
      ${sb('2B', 'forest-cabin', T('Insert: boots on wet leaves', 'درج: کفش روی برگ خیس'), [T('Close-up', 'نمای نزدیک'), T('High angle', 'زاویهٔ بالا'), 'B-roll'], { cam: [60, 30], act: [110, 80], light: [170, 30], dir: T('iPhone B-cam, 60 fps, 4 s. Optional insert suggested by Agent.', 'دوربین دوم، ۶۰ فریم.'), st: badge(T('Proposed', 'پیشنهادی'), 'acc') })}
      ${sb('3A', 'home-studio', T('Why we guide slowly', 'چرا آرام راهنمایی می‌کنیم'), [T('Medium close', 'متوسط نزدیک'), T('Eye level', 'هم‌سطح چشم'), T('Static', 'ثابت')], { cam: [50, 90], act: [140, 55], light: [100, 25], dir: T('Talking head on porch, lav mic, softbox 45° key (illustrative).', 'گفتگو روی ایوان، میکروفون یقه‌ای.'), st: badge(T('Needs review', 'نیازمند بررسی'), 'warn') })}
      ${sb('4A', 'balloon', T('Group at the ridge', 'گروه روی خط‌الرأس'), [T('Extreme wide', 'خیلی واید'), T('Drone', 'پهپاد')], { cam: [30, 30], act: [150, 90], dir: T('Licensed drone operator only. Check wind on site; no guarantee of conditions.', 'فقط اپراتور مجوزدار؛ باد بررسی شود.'), st: badge(T('Operator blocked', 'اپراتور مسدود'), 'err') })}
      ${sb('5A', 'creator-talk', T('CTA to camera', 'فراخوان رو به دوربین'), [T('Medium', 'متوسط'), T('Eye level', 'هم‌سطح چشم'), T('Static', 'ثابت')], { cam: [50, 95], act: [150, 50], light: [110, 100], dir: T('Leave lower third clear for subtitles and Instagram UI safe area.', 'پایین کادر برای زیرنویس خالی بماند.'), st: badge(T('Take 1 ✓', 'برداشت ۱ ✓'), 'ok') })}
    </div>
    ${panel(T('Setups & filming order', 'چیدمان‌ها و ترتیب فیلمبرداری'), table([T('Setup', 'چیدمان'), T('Shots', 'نماها'), T('Location', 'مکان'), T('Equipment', 'تجهیزات'), T('Est.', 'برآورد'), T('Status', 'وضعیت')], [
      [badge('A', 'acc'), '<span class="ltr">1A · 2A · 2B</span>', T('East trail', 'مسیر شرقی'), T('ZV-E10 + gimbal, iPhone B-cam', 'دوربین + گیمبال، آیفون'), '<span class="num">1 h 10</span>', badge(T('1 of 3 shot', '۱ از ۳'), 'out')],
      [badge('B', 'out'), '<span class="ltr">3A · 5A</span>', T('Cabin porch', 'ایوان کلبه'), T('Tripod, lav mic, softbox', 'سه‌پایه، میکروفون، سافت‌باکس'), '<span class="num">0 h 50</span>', badge(T('Power unverified', 'برق نامعلوم'), 'warn')],
      [badge('C', 'out'), '<span class="ltr">4A</span>', T('Ridge', 'خط‌الرأس'), T('Drone (licensed operator)', 'پهپاد (اپراتور مجوزدار)'), '<span class="num">0 h 40</span>', badge(T('Operator blocked', 'اپراتور مسدود'), 'err')],
    ]), { more: `<span class="row g12 fs12 muted"><span class="row g4"><span style="width:10px;height:7px;background:var(--text);border-radius:2px"></span>${T('Camera', 'دوربین')}</span><span class="row g4"><span class="dot info"></span>${T('Talent', 'بازیگر')}</span><span class="row g4"><span style="width:9px;height:9px;border:2px solid var(--warning);border-radius:50%"></span>${T('Light', 'نور')}</span><span class="row g4"><span style="width:14px;border-top:1.5px dashed var(--accent)"></span>${T('Planned path', 'مسیر برنامه‌ریزی')}</span></span>`, cls: 'fill' })}
    </div>
    <aside class="insp"><div class="insp-sec"><div class="row g8"><span class="badge out ltr">2A</span><span class="w6 fs16 grow">${T('Walking into the fog', 'ورود به مه')}</span>${iconBtn('ellipsis')}</div><div class="fs12 muted">${T('Scene 2 · 0:09 · Elimestan forest cabin · setup A', 'صحنهٔ ۲ · ۰:۰۹ · کلبهٔ جنگل')}</div></div>
      ${insp(T('Camera', 'دوربین'), `${frow(T('Framing', 'کادر'), select(T('Medium shot', 'نمای متوسط'), { size: 'sm', cls: 'grow' }))}${frow(T('Angle', 'زاویه'), select(T('Eye level', 'هم‌سطح چشم'), { size: 'sm', cls: 'grow' }))}${frow(T('Movement', 'حرکت'), select(T('Push-in · 2 m', 'رو به جلو · ۲ متر'), { size: 'sm', cls: 'grow' }))}${frow(T('Lens / FOV', 'لنز / زاویه دید'), '<span class="ltr">16 mm · 84°</span>')}${frow(T('Equipment', 'تجهیزات'), T('ZV-E10 on gimbal', 'دوربین روی گیمبال'))}`)}
      ${insp(T('Audio & light', 'صدا و نور'), `${frow(T('Audio', 'صدا'), T('Ambient only · no dialogue', 'فقط صدای محیط'))}${frow(T('Light', 'نور'), T('Natural, diffuse (from photos)', 'طبیعی، پخش'))}<div class="row g6 fs12 faint">${I('info', 'xs')}${T('Lighting notes are illustrative, not calibrated photometry.', 'یادداشت نور نمایشی است، نه اندازه‌گیری دقیق.')}</div>`)}
      ${insp(T('Takes', 'برداشت‌ها'), `<div class="empty" style="padding:14px">${I('file-video', 'l')}<span class="fs13">${T('No footage attached yet', 'هنوز فیلمی پیوست نشده')}</span>${btn(T('Attach take', 'پیوست برداشت'), { size: 'sm', icon: 'paperclip' })}</div>`)}
      <div class="insp-sec" style="margin-top:auto"><div class="row g8">${btn(T('Export stills', 'خروجی تصاویر'), { size: 'sm', icon: 'image' })}<span class="grow"></span>${btn(T('Open in scene editor', 'باز کردن در ویرایشگر'), { size: 'sm', icon: 'cuboid' })}</div></div>
    </aside></div>`,
  }),
};

// ---------- DIR-05 Teleprompter ----------
const DIR05 = {
  id: 'DIR-05', slug: 'Teleprompter', name: 'Teleprompter', batch: '05',
  spec: {
    workflow: 'Focused full-window reading of the approved script on a second display or laptop. Control scroll speed, font size, mirror mode and pause; jump between scenes and return to the shot list. No camera capture.',
    actions: ['Play / pause (Space)', 'Speed −/+ (↑ ↓)', 'Font size', 'Mirror horizontally', 'Previous / next scene', 'Exit to shot list (Esc)'],
    states: ['Script not approved → shows latest approved version with notice', 'Paused', 'Mirror on', 'Window below 1024 px: controls collapse to a bottom bar'],
    minSize: 'Works from 1024 × 640; text column max 960 px; controls auto-hide after 3 s of playback.',
  },
  render: () => `<div style="height:1000px;background:var(--canvas);color:#F2F0EA;display:flex;flex-direction:column">
    <header class="row g12" style="height:60px;padding:0 24px;border-bottom:1px solid #2A2A27">${btn(T('Exit', 'خروج'), { icon: 'arrow-left', kind: 'ghost', cls: 'tp' })}<span class="w6 fs16">${T('Teleprompter', 'تله‌پرامپتر')}</span><span class="fs13" style="color:#B7B3A8">${T('Travel Promo · script v3 (approved) · scene 3 of 5', 'تبلیغ سفر · فیلمنامهٔ v3 · صحنهٔ ۳ از ۵')}</span><span class="grow"></span>${badge(T('Approved version', 'نسخهٔ تأییدشده'), 'ok', { icon: 'badge-check' })}<span class="fs13" style="color:#B7B3A8">${T('Elapsed', 'سپری‌شده')} <span class="num">0:14</span> / <span class="num">0:38</span></span></header>
    <div style="flex:1;position:relative;overflow:hidden;display:flex;justify-content:center">
      <div style="position:absolute;top:0;left:0;right:0;height:180px;background:linear-gradient(var(--canvas),transparent);z-index:2"></div>
      <div style="position:absolute;bottom:0;left:0;right:0;height:220px;background:linear-gradient(transparent,var(--canvas));z-index:2"></div>
      <div style="position:absolute;top:396px;left:0;right:0;height:176px;border-top:1px solid #3A3934;border-bottom:1px solid #3A3934;background:rgba(201,195,163,.06)"></div>
      <div style="position:absolute;top:468px;inset-inline-start:120px;color:#C9C3A3">${I('play', 'l')}</div>
      <div dir="rtl" style="width:960px;font-family:Vazirmatn;font-size:46px;line-height:1.9;font-weight:500;padding-top:96px;text-align:right">
        <div style="color:#5E5C55">صبح زود راه می‌افتیم؛ مه هنوز روی درخت‌هاست</div>
        <div style="color:#7D7A71">و هیچ‌کس عجله ندارد.</div>
        <div style="color:#8A877D;font-size:18px;font-weight:400;margin:10px 0">— ${T('Scene 3 · Why we guide slowly', 'صحنهٔ ۳ · چرا آرام')} —</div>
        <div style="color:#F2F0EA">گروه‌های کوچک، راهنمای نُه‌ساله،</div>
        <div style="color:#CFCBC0">و هر توقف یک دلیل دارد.</div>
        <div style="color:#9E9A90">وقتی بالا می‌رسیم، همه برای یک لحظه</div>
        <div style="color:#8A877D">ساکت می‌شوند.</div>
      </div>
    </div>
    <footer style="padding:14px 24px 20px;border-top:1px solid #2A2A27;display:flex;align-items:center;gap:18px;background:#161615">
      <span class="row g6">${btn('', { icon: 'skip-back', cls: 'tp' })}${btn(T('Pause', 'توقف'), { icon: 'pause', kind: 'primary' })}${btn('', { icon: 'skip-forward', cls: 'tp' })}</span>
      <span class="row g10" style="width:260px;gap:10px"><span class="fs13" style="color:#B7B3A8">${T('Speed', 'سرعت')}</span>${slider(42)}<span class="num fs13">${N('1.0×')}</span></span>
      <span class="row g10" style="width:230px;gap:10px"><span class="fs13" style="color:#B7B3A8">${T('Size', 'اندازه')}</span>${slider(60)}<span class="num fs13">46</span></span>
      <span class="row g8 fs13">${toggle(false)}${T('Mirror', 'آینه‌ای')}</span>
      <span class="grow"></span>
      <span class="row g6">${[1, 2, 3, 4, 5].map((n) => `<span class="btn sm ${n === 3 ? 'quiet' : 'ghost'}" style="width:34px;padding:0;${n === 3 ? 'color:#F2F0EA' : 'color:#8A877D'}">${N(n)}</span>`).join('')}</span>
      ${btn(T('Return to shot 3A', 'بازگشت به نمای 3A'), { icon: 'list-ordered', cls: 'tp' })}
      <span class="fs12" style="color:#8A877D">${T('Space pause · ↑↓ speed · Esc exit', 'فاصله: توقف · ↑↓ سرعت · Esc خروج')}</span>
    </footer>
  </div><style>.tp{background:#1F1F1D;border-color:#34332F;color:#F2F0EA}</style>${''}`,
};

// ---------- MEDIA-01 Media library ----------
const asset = (img, name, meta, o = {}) => `<div class="panel" style="overflow:hidden;${o.sel ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft)' : ''}"><div class="thumb ${o.missing ? 'missing' : ''}" style="width:100%;height:118px;border-radius:0">${img ? `<img src="${fx(img)}">` : o.missing ? '' : `<span class="center" style="color:var(--textMuted)">${o.wave ? `<span style="position:absolute;inset:22px 14px">${wave(60, 5)}</span>` : I(o.icon || 'file-audio', 'xl')}</span>`}${o.dur ? `<span class="dur">${o.dur}</span>` : ''}${o.ov ? `<span class="ov">${o.ov}</span>` : ''}${o.sel ? `<span style="position:absolute;top:6px;inset-inline-end:6px">${''}</span>` : ''}${o.check != null ? `<span style="position:absolute;top:8px;inset-inline-end:8px">${o.check ? `<span class="check on">${I('check', 'xs')}</span>` : ''}</span>` : ''}${o.missing ? `<span class="center"><span class="badge warn">${I('unplug', 'xs')} ${T('Missing file', 'فایل گم‌شده')}</span></span>` : ''}</div>
  <div class="pb col g4" style="padding:9px 11px 11px"><div class="ltr fs13 w5 ellipsis" style="text-align:start">${name}</div><div class="fs12 muted ellipsis">${meta}</div><div class="row g6">${o.tags || ''}</div></div></div>`;
const MEDIA01 = {
  id: 'MEDIA-01', slug: 'Media-Library', name: 'Media Library', batch: '05',
  spec: {
    workflow: 'Browse imported local footage, audio, images and externally edited masters by content, scene, location, date and type; see where each asset is used; relink missing files by identity; manage generated caches without touching originals.',
    actions: ['Import (OV-06)', 'Filter by content ID / location / type / status', 'Select → tag, attach to content, relink, remove (with usage warning)', 'Clear generated cache', 'Open asset detail'],
    states: ['Missing / moved file', 'Unsupported or corrupt format', 'Proxy generating', 'Externally edited master (registered revision)', 'Low disk space before render'],
    minSize: 'Grid 5 → 3 columns; filter rail collapses below 1300 px.',
  },
  render: () => shell({ nav: 'media', title: T('Media library', 'کتابخانهٔ رسانه'), sub: T('Local files stay where they are — originals are never modified', 'فایل‌ها سر جایشان می‌مانند — اصل فایل تغییر نمی‌کند'), searchW: 260,
    actions: btn(T('Import media', 'وارد کردن رسانه'), { icon: 'upload', kind: 'primary' }),
    body: `<div class="row g8">${utabs([{ label: T('All', 'همه'), c: 214, active: true }, { label: T('Video', 'ویدیو'), c: 162 }, { label: T('Audio', 'صدا'), c: 31 }, { label: T('Images', 'تصویر'), c: 17 }, { label: T('Final masters', 'نسخه‌های نهایی'), c: 4 }])}<span class="grow"></span>${chip(T('Content: any', 'محتوا: همه'), { dd: true })}${chip(T('Location', 'مکان'), { dd: true })}${chip(T('Needs attention · 3', 'نیازمند توجه · ۳'), { icon: 'triangle-alert' })}</div>
    <div class="row g10" style="padding:8px 12px;border:1px solid var(--accentSoft);border-radius:10px;background:var(--sel)">${check(true)}<span class="fs13 w6">${T('3 selected', '۳ انتخاب')}</span><span class="vr"></span>${btn(T('Attach to content', 'پیوست به محتوا'), { size: 'sm', kind: 'ghost', icon: 'link-2' })}${btn(T('Tag', 'برچسب'), { size: 'sm', kind: 'ghost', icon: 'tag' })}${btn(T('Generate proxies', 'ساخت پروکسی'), { size: 'sm', kind: 'ghost', icon: 'layers' })}${btn(T('Remove from library', 'حذف از کتابخانه'), { size: 'sm', kind: 'ghost', icon: 'trash-2' })}<span class="grow"></span><span class="fs12 muted">${T('Used in 2 contents — removal shows impact first', 'در ۲ محتوا استفاده شده')}</span></div>
    <div style="display:grid;grid-template-columns:1fr 300px;gap:14px" class="fill"><div style="display:grid;grid-template-columns:repeat(4,1fr);gap:12px;align-content:start">
      ${asset('hiker-sunset', 'A001_C014.MP4', T('3840×2160 · 25p · 0:42 · Travel Promo', '۴K · ۲۵p · تبلیغ سفر'), { dur: '0:42', check: true, sel: true, tags: badge(T('Selected take', 'برداشت انتخابی'), 'ok') + badge('CNT-0142', 'out') })}
      ${asset('forest-cabin', 'A001_C015.MP4', T('3840×2160 · 25p · 0:18 · Forest Walk', '۴K · پیاده‌روی جنگل'), { dur: '0:18', check: true, sel: true, tags: badge(T('Proxy ready', 'پروکسی آماده'), 'out') })}
      ${asset('balloon', 'DJI_0042.MP4', T('2720×1530 · 30p · 0:31 · drone', 'پهپاد · ۰:۳۱'), { dur: '0:31', check: true, sel: true, tags: badge(T('Generating proxy 64%', 'ساخت پروکسی ۶۴٪'), 'info') })}
      ${asset('creator-talk', 'travel-promo_final_v2.mp4', T('1080×1920 · 30p · 0:28 · external edit', 'تدوین خارجی'), { dur: '0:28', ov: `${I('badge-check', 'xs')}${T('Final master r2', 'نسخهٔ نهایی r2')}`, tags: badge(T('Registered', 'ثبت‌شده'), 'ok') })}
      ${asset('bazaar-arch', 'IMG_4410.MOV', T('1920×1080 · VFR · rotated 90°', 'نرخ فریم متغیر · چرخیده'), { dur: '0:22', tags: badge('VFR', 'out') + badge(T('Rotation kept', 'چرخش حفظ'), 'out') })}
      ${asset(null, 'vo_take2.wav', T('Last seen D:\\Kooch\\Audio', 'آخرین مکان D:\\Kooch\\Audio'), { icon: 'file-audio', missing: true, tags: btn(T('Relink…', 'پیوند دوباره…'), { size: 'xs' }) })}
      ${asset('cooking', 'zereshk_overhead.MP4', T('3840×2160 · 50p · 0:09', '۴K · ۵۰p'), { dur: '0:09', tags: badge(T('Unassigned', 'بدون محتوا'), 'dis') })}
      ${asset('tea-flatlay', 'saffron_flatlay.jpg', T('4032×3024 · JPEG · Saffron tea ritual', 'تصویر · آیین چای زعفران'), { ov: `${I('image', 'xs')}${T('Image', 'تصویر')}`, tags: badge(T('Cover candidate', 'کاندید کاور'), 'out') })}
      ${asset(null, 'forest_ambience.wav', T('48 kHz · 2 ch · 1:12 · field recording', 'صدای محیط · ۱:۱۲'), { wave: true, dur: '1:12', tags: badge(T('Forest Walk', 'پیاده‌روی جنگل'), 'out') })}
      ${asset('city-dusk', 'rooftop_timelapse.MP4', T('3840×2160 · 25p · 0:12 · Tehran rooftops', 'تایم‌لپس بام'), { dur: '0:12', tags: badge(T('Published', 'منتشرشده'), 'ok') + badge('CNT-0131', 'out') })}
      ${asset(null, 'clip_export.hevc', T('Unsupported: raw HEVC stream without container', 'پشتیبانی‌نشده: جریان خام HEVC'), { icon: 'file-warning', tags: badge(T('Unsupported format', 'قالب پشتیبانی‌نشده'), 'err') })}
    </div>
    <aside class="col g12"><div class="panel"><div class="ph-row"><h3>${T('Storage', 'فضای ذخیره')}</h3></div><div class="pb col g10" style="gap:10px"><div class="row fs13"><span class="grow muted">${T('Disk D: free', 'فضای آزاد D:')}</span><span class="num">${N('182 GB')}</span></div>${progress(64)}<div class="list">${[[T('Original media (referenced)', 'رسانهٔ اصلی (ارجاعی)'), '96.4 GB', T('not stored by app', 'ذخیره‌شده توسط برنامه نیست')], [T('Proxies', 'پروکسی‌ها'), '6.2 GB', ''], [T('Waveforms & thumbnails', 'موج صدا و پیش‌نما'), '410 MB', ''], [T('Render temp', 'فایل موقت رندر'), '1.1 GB', '']].map(([n, v, d]) => `<div class="li"><div class="grow"><div class="fs13">${n}</div>${d ? `<div class="fs12 faint">${d}</div>` : ''}</div><span class="num fs13 muted">${N(v)}</span></div>`).join('')}</div>${btn(T('Clear generated cache (7.7 GB)', 'پاک کردن کش (۷٫۷ گیگ)'), { size: 'sm', icon: 'trash-2' })}<div class="fs12 faint">${T('Clearing never deletes your source files.', 'پاک‌سازی هرگز فایل‌های اصلی را حذف نمی‌کند.')}</div></div></div>
      ${banner('warn', 'unplug', `<b>${T('1 missing file', '۱ فایل گم‌شده')}</b> — ${T('Relink checks size, duration and fingerprint before accepting a replacement.', 'پیوند دوباره اندازه، مدت و اثرانگشت را بررسی می‌کند.')}`)}</aside></div>`,
  }),
};

// ---------- MEDIA-02 Asset detail ----------
const MEDIA02 = {
  id: 'MEDIA-02', slug: 'Asset-Detail-Preview', name: 'Asset Detail / Preview', batch: '05', validate: true,
  spec: {
    workflow: 'Play and inspect one asset: synchronized preview with waveform, probe metadata (codec, rational timebase, VFR, rotation), fingerprint, proxy state, usage across contents, aspect fit preview and relink. Timeline axis always runs left→right in both locales.',
    actions: ['Play / scrub / frame step', 'Switch proxy ⇄ original', 'Preview 9:16 / 16:9 / 1:1 fit or crop', 'Copy fingerprint', 'Relink', 'Open in Subtitle Studio'],
    states: ['Decoding with proxy', 'Unsupported codec error', 'Missing file → relink', 'Waveform generating', 'Large file playback warning'],
    minSize: 'Metadata column becomes a tab below 1300 px; waveform keeps ≥ 80 px height.',
  },
  render: () => shell({ nav: 'media', crumb: [T('Media library', 'کتابخانهٔ رسانه'), 'A001_C014.MP4'], editor: true, searchW: 200,
    actions: `${btn(T('Relink', 'پیوند دوباره'), { icon: 'link', kind: 'ghost' })}${btn(T('Open in Subtitle Studio', 'باز کردن در استودیو زیرنویس'), { icon: 'captions', kind: 'primary' })}`,
    body: `<div style="display:grid;grid-template-columns:1fr 380px;gap:14px" class="fill"><div class="col g12" style="min-height:0">
      <div class="canvas" style="flex:1;display:grid;place-items:center;position:relative"><div class="thumb" style="width:760px;height:428px;border-radius:6px"><img src="${fx('hiker-sunset')}"></div>
        <div class="row g6" style="position:absolute;top:12px;inset-inline-start:12px">${badge(T('Proxy 960×540', 'پروکسی ۹۶۰×۵۴۰'), 'out')}${badge(T('Original 3840×2160', 'اصل ۳۸۴۰×۲۱۶۰'), 'dis')}</div>
        <div class="row g6" style="position:absolute;top:12px;inset-inline-end:12px">${tabs([{ label: '16:9', active: true }, { label: '9:16' }, { label: '1:1' }])}${tabs([{ label: T('Fit', 'جاگذاری'), active: true }, { label: T('Crop', 'برش') }])}</div></div>
      <div class="panel tlx" style="flex:none"><div class="pb col g8" style="padding:12px 16px">
        <div class="row g10" style="gap:10px">${btn('', { icon: 'skip-back', size: 'sm', kind: 'ghost' })}${btn('', { icon: 'play', size: 'sm' })}${btn('', { icon: 'skip-forward', size: 'sm', kind: 'ghost' })}<span class="num fs13 ltr">00:00:12.480 / 00:00:42.000</span><span class="fs12 faint ltr">${T('frame', 'فریم')} 312 · 25/1</span><span class="grow"></span>${iconBtn('volume-2', { size: 's' })}${slider(70).replace('class="slider"', 'class="slider" style="flex:none;width:100px"')}</div>
        <div class="ruler">${['0:00', '0:05', '0:10', '0:15', '0:20', '0:25', '0:30', '0:35', '0:40'].map((t) => `<span>${t}</span>`).join('')}</div>
        <div style="position:relative;height:84px;background:var(--elevated);border-radius:8px;padding:6px 8px">${wave(180, 3)}<span class="playhead" style="left:29.7%"></span></div>
        <div class="row g8 fs12 muted">${I('audio-waveform', 'xs')}${T('Waveform from local audio extraction · 48 kHz stereo · peak −3.1 dBFS', 'موج صدا از استخراج محلی · ۴۸ کیلوهرتز')}</div></div></div>
    </div>
    <aside class="insp">${insp(T('Probe', 'بررسی فایل'), kv([[T('Container', 'ظرف'), 'MP4 (ISO BMFF)'], [T('Video', 'ویدیو'), 'H.264 High · 3840×2160'], [T('Frame rate', 'نرخ فریم'), '25/1 · CFR'], [T('Timebase', 'پایهٔ زمانی'), '<span class="ltr">1/12800</span>'], [T('Rotation', 'چرخش'), '0°'], [T('Audio', 'صدا'), 'AAC LC · 48 kHz · 2 ch'], [T('Duration', 'مدت'), '00:00:42.000'], [T('Size', 'اندازه'), '1.84 GB']], { cols: '100px 1fr', style: 'font-size:13px' }))}
      ${insp(T('Identity', 'شناسه'), `${frow(T('Fingerprint', 'اثرانگشت'), `<span class="ltr fs12">sha256 7e1c…a90b</span>${iconBtn('copy', { size: 's' })}`)}${frow(T('Path', 'مسیر'), `<span class="ltr fs12 ellipsis">D:\\Kooch\\Footage\\A001_C014.MP4</span>`)}${frow(T('Imported', 'ورود'), '5 Dec 2026 · Sara K.')}`)}
      ${insp(T('Used in', 'استفاده‌شده در'), `<div class="col g8 fs13">${[['hiker-sunset', T('Travel Promo · scene 02 · take 3 (selected)', 'تبلیغ سفر · صحنهٔ ۲ · برداشت ۳')], ['hiker-sunset', T('Subtitle project r14 (source)', 'پروژهٔ زیرنویس r14')]].map(([i, t]) => `<div class="row g8">${thumb(i, { w: 44, h: 30 })}<span class="grow">${t}</span>${I('chevron-right', 'xs')}</div>`).join('')}</div>`)}
      ${insp(T('Proxy', 'پروکسی'), `<div class="row fs13"><span class="grow">${T('960×540 H.264 · 38 MB · linked to original', 'پروکسی پیوندشده به اصل')}</span>${badge(T('Ready', 'آماده'), 'ok')}</div><div class="fs12 faint">${T('Exports always read the original file.', 'خروجی همیشه از فایل اصلی خوانده می‌شود.')}</div>`)}
    </aside></div>`,
  }),
};

export default [DIR01, DIR02, DIR04, DIR05, MEDIA01, MEDIA02];
