// Batch 04 — Discovery & AI (DISC-01..03, AGENT-01)
import { T, N, I, btn, iconBtn, input, select, field, textarea, toggle, check, radio, tabs, utabs, chip, badge, dot, avatar, progress, banner, thumb, panel, viewAll, kv, table, insp, frow, shell, fx, spinner, menu } from '../components.mjs';

const discNav = (a) => tabs([{ label: T('Research', 'پژوهش'), icon: 'search', active: a === 0 }, { label: T('Inspiration library', 'کتابخانهٔ الهام'), icon: 'bookmark', active: a === 1 }, { label: T('Format library', 'کتابخانهٔ قالب'), icon: 'layout-grid', active: a === 2 }]);
const metric = (label, v) => `<span class="row g4 fs12">${v == null ? `<span class="faint">${label} —</span>` : `<span class="muted">${label}</span><span class="w6 num">${v}</span>`}</span>`;
const rcard = (img, title, src, o = {}) => `<div class="panel" style="overflow:hidden;${o.sel ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft)' : ''}">
  <div class="thumb" style="width:100%;height:${o.h || 148}px;border-radius:0"><img src="${fx(img)}">${o.dur ? `<span class="dur">${o.dur}</span>` : ''}<span class="ov">${I(o.srcIcon || 'instagram', 'xs')}${o.kind || T('Reel', 'ریل')}</span>${o.out ? `<span class="ov" style="inset-inline-start:auto;inset-inline-end:6px">${I('trending-up', 'xs')}${o.out}</span>` : ''}</div>
  <div class="pb col g6" style="padding:10px 12px 12px"><div class="w6 fs13 clamp2" style="min-height:36px">${title}</div>
  <div class="row g6 fs12 muted">${src}</div>
  <div class="row g10 wrap" style="gap:10px">${o.metrics || ''}</div>
  <div class="row g6 fs12 faint">${I('database', 'xs')}${o.prov}</div></div></div>`;

const DISC01 = {
  id: 'DISC-01', slug: 'Research-Search', name: 'Research / Search', batch: '04',
  spec: {
    workflow: 'Search a topic, hashtag or watchlist across permitted sources; compare results visually with source, collection date and only observed metrics; save references to the library or hand off to a brief. Unsupported providers are shown as unavailable with the manual fallback.',
    actions: ['Search mode: Topic / Hashtag / Watchlist / Web', 'Filter (language, date, format, metric)', 'Sort by known metric', 'Save to collection', 'Open reference detail', 'Import link manually'],
    states: ['Provider unavailable (gate G01/G10) with manual import', 'Filter disabled because source lacks the field', 'Unknown metric shown as “—” not 0', 'Outlier score hidden when baseline < 20 posts', 'Offline: library only'],
    minSize: 'Grid 4 → 3 → 2 columns; filter rail collapses into a chip row below 1300 px.',
  },
  render: () => shell({ nav: 'discovery', title: T('Discovery', 'کشف'), sub: T('Research permitted sources and save references with provenance', 'پژوهش در منابع مجاز با منشأ مشخص'), searchW: 260,
    actions: btn(T('Import link', 'وارد کردن لینک'), { icon: 'link' }), subnav: discNav(0),
    body: `<div class="row g8">${input('پیاده‌روی جنگل هیرکانی', { icon: 'search', cls: 'grow', style: 'height:42px;font-size:15px', after: kbd2() })}${tabs([{ label: T('Topic', 'موضوع'), active: true }, { label: T('Hashtag', 'هشتگ') }, { label: T('Watchlist', 'فهرست پایش') }, { label: T('Web research', 'پژوهش وب') }])}${btn(T('Search', 'جستجو'), { kind: 'primary' })}</div>
    ${banner('warn', 'circle-alert', `<b>${T('Instagram public Reels search is not available.', 'جستجوی عمومی ریل‌های اینستاگرام در دسترس نیست.')}</b> ${T('No authorized data source is approved yet (gate G01). Showing watchlist accounts with permitted metrics, your own posts and cited web sources.', 'هنوز منبع دادهٔ مجاز تأیید نشده است. نتایج از حساب‌های پایش، پست‌های خودتان و منابع وب با ارجاع است.')}`, { action: btn(T('Add link manually', 'افزودن دستی لینک'), { size: 'sm' }) })}
    <div style="display:grid;grid-template-columns:230px 1fr;gap:16px" class="fill">
      <aside class="col g14" style="gap:14px">
        <div class="col g8"><span class="sect-title">${T('Sources', 'منابع')}</span>${[[T('Watchlist accounts (6)', 'حساب‌های پایش (۶)'), true, ''], [T('My Instagram posts', 'پست‌های من'), true, ''], [T('Web (cited)', 'وب (با ارجاع)'), true, ''], [T('Public Reels search', 'جستجوی عمومی ریل'), false, 'dis']].map(([t, on, d]) => `<div class="row fs13 ${d ? 'faint' : ''}">${d ? I('lock', 'xs') : check(on)}<span class="grow">${t}</span>${d ? badge(T('Unavailable', 'ناموجود'), 'dis') : ''}</div>`).join('')}</div>
        <div class="col g8"><span class="sect-title">${T('Language', 'زبان')}</span>${select(T('Persian', 'فارسی'), { size: 'sm' })}</div>
        <div class="col g8"><span class="sect-title">${T('Published', 'تاریخ انتشار')}</span>${select(T('Last 90 days', '۹۰ روز اخیر'), { size: 'sm' })}</div>
        <div class="col g8"><span class="sect-title">${T('Format', 'قالب')}</span><div class="row g6 wrap">${chip(T('Reel', 'ریل'), { on: true, size: 'sm' })}${chip(T('Carousel', 'کاروسل'), { size: 'sm' })}${chip(T('Article', 'مقاله'), { size: 'sm' })}</div></div>
        <div class="col g8"><span class="sect-title">${T('Metric filters', 'فیلتر شاخص')}</span><div class="row fs13">${check(true)}<span class="grow">${T('Has view count', 'دارای تعداد بازدید')}</span></div><div class="row fs13 faint">${I('lock', 'xs')}<span class="grow">${T('Watch time', 'زمان تماشا')}</span><span class="fs12">${T('not provided', 'ارائه نمی‌شود')}</span></div><div class="row fs13 faint">${I('lock', 'xs')}<span class="grow">${T('Shares', 'اشتراک‌ها')}</span><span class="fs12">${T('not provided', 'ارائه نمی‌شود')}</span></div></div>
        <div class="panel" style="margin-top:auto"><div class="pb col g6" style="padding:12px"><span class="sect-title">${T('Data quality', 'کیفیت داده')}</span><div class="fs12 muted">${T('Coverage: 6 watchlist accounts, 412 posts', 'پوشش: ۶ حساب، ۴۱۲ پست')}</div><div class="fs12 muted">${T('Freshness: collected 7 Dec 2026 06:00', 'تازگی: ۱۶ آذر ۰۶:۰۰')}</div><div class="fs12 muted">${T('Missing views on 38 posts (9%)', 'بازدید ۳۸ پست نامعلوم')}</div></div></div>
      </aside>
      <div class="col g10" style="min-height:0">
        <div class="row"><span class="fs13 muted">${T('48 results · sorted by observed views (unknowns last)', '۴۸ نتیجه · مرتب بر اساس بازدید مشاهده‌شده')}</span><span class="grow"></span>${select(T('Sort: views (observed)', 'مرتب‌سازی: بازدید'), { size: 'sm', w: 200, icon: 'arrow-up-down' })}${tabs([{ label: '', icon: 'layout-grid', active: true }, { label: '', icon: 'list' }])}</div>
        <div style="display:grid;grid-template-columns:repeat(4,1fr);gap:12px">
          ${rcard('forest-cabin', 'سه دقیقه سکوت در جنگل الیمستان', `@jangal.gard · ${T('watchlist', 'پایش')}`, { dur: '0:41', out: T('Outlier 3.1×', 'برون‌افتاده ۳٫۱×'), metrics: metric(T('Views', 'بازدید'), '182k') + metric(T('Likes', 'پسند'), '9.4k'), prov: T('Business discovery · 6 Dec · n=64', 'کشف کسب‌وکار · n=۶۴'), sel: true })}
          ${rcard('hiker-sunset', 'مسیری که هیچ تابلویی ندارد', `@safar.ba.pa · ${T('watchlist', 'پایش')}`, { dur: '0:33', out: T('Outlier 2.4×', 'برون‌افتاده ۲٫۴×'), metrics: metric(T('Views', 'بازدید'), '96k') + metric(T('Likes', 'پسند'), '5.1k'), prov: T('Business discovery · 6 Dec · n=41', 'n=۴۱') })}
          ${rcard('balloon', 'صبح بالن در دره — هزینه واقعی', `@kooch.travel · ${T('your post', 'پست شما')}`, { dur: '0:15', metrics: metric(T('Views', 'بازدید'), '41k') + metric(T('Saves', 'ذخیره'), '1.2k'), prov: T('Your insights · 7 Dec', 'تحلیل شما · ۱۶ آذر') })}
          ${rcard('desert-road', 'اولین شب کویر: چه چیزی جا نماند؟', `@kavir.nights · ${T('watchlist', 'پایش')}`, { dur: '0:52', metrics: metric(T('Views', 'بازدید'), null) + metric(T('Likes', 'پسند'), '3.8k'), prov: T('Views not returned for this account type', 'بازدید برای این نوع حساب برنمی‌گردد') })}
          ${rcard('bazaar-arch', T('How Tehran’s bazaars plan for Yalda', 'بازارهای تهران چگونه برای یلدا آماده می‌شوند'), `${T('news site', 'سایت خبری')} · <span class="ltr">example-news.ir</span>`, { kind: T('Article', 'مقاله'), srcIcon: 'newspaper', metrics: `<span class="fs12 muted">${T('Cited · 3 Dec 2026', 'ارجاع · ۱۲ آذر ۱۴۰۵')}</span>`, prov: T('Web research · source linked', 'پژوهش وب · منبع پیوندشده') })}
          ${rcard('coast', 'قشم در دی ماه؛ ارزش دارد؟', `@jazire.blue · ${T('watchlist', 'پایش')}`, { dur: '0:28', metrics: metric(T('Views', 'بازدید'), '22k') + metric(T('Likes', 'پسند'), '1.9k'), prov: T('Outlier hidden · baseline 12 posts', 'برون‌افتادگی پنهان · فقط ۱۲ پست') })}
          ${rcard('cooking', 'زرشک‌پلو مثل مادربزرگ‌های قزوین', `@ashpazi.mina · ${T('watchlist', 'پایش')}`, { dur: '0:47', metrics: metric(T('Views', 'بازدید'), '310k') + metric(T('Likes', 'پسند'), '21k'), out: T('Outlier 4.0×', 'برون‌افتاده ۴٫۰×'), prov: T('Business discovery · 5 Dec · n=88', 'n=۸۸') })}
          ${rcard('city-dusk', 'بام تهران بعد از باران', `@kooch.travel · ${T('your post', 'پست شما')}`, { dur: '0:32', metrics: metric(T('Views', 'بازدید'), '18k') + metric(T('Saves', 'ذخیره'), '640'), prov: T('Your insights · 7 Dec', 'تحلیل شما') })}
        </div>
      </div>
    </div>`,
  }),
};
function kbd2() { return `<span class="kbd">Enter</span>`; }

// ---------- DISC-02 Inspiration library ----------
const DISC02 = {
  id: 'DISC-02', slug: 'Inspiration-Library', name: 'Inspiration Library', batch: '04',
  spec: {
    workflow: 'Collect saved references and manually imported links into collections with notes and tags; reuse original format structures; start a brief from any saved item. Library works offline once metadata is saved.',
    actions: ['Add link manually (URL + author label + your notes)', 'Create collection', 'Tag / note / move', 'Start brief from reference', 'Browse format library'],
    states: ['Manual entry (no scraped data)', 'Source link no longer reachable', 'Offline available', 'Empty collection'],
    minSize: 'Collection rail collapses below 1280 px; grid reflows 4 → 2.',
  },
  render: () => shell({ nav: 'discovery', title: T('Inspiration library', 'کتابخانهٔ الهام'), sub: T('62 saved references in 6 collections · available offline', '۶۲ مرجع در ۶ مجموعه · آفلاین در دسترس'), searchW: 260,
    actions: `${btn(T('New collection', 'مجموعهٔ جدید'), { icon: 'folder', kind: 'ghost' })}${btn(T('Add reference', 'افزودن مرجع'), { icon: 'bookmark-plus', kind: 'primary' })}`, subnav: discNav(1),
    body: `<div style="display:grid;grid-template-columns:230px 1fr 340px;gap:16px" class="fill">
      <aside class="col g4">${[['bookmark', T('All references', 'همهٔ مراجع'), 62, true], ['trees', T('Forest hooks', 'قلاب‌های جنگل'), 14], ['mountain', T('Desert & night sky', 'کویر و آسمان شب'), 11], ['flame', T('Food stories', 'قصه‌های غذا'), 9], ['newspaper', T('Articles to repurpose', 'مقالات برای بازنویسی'), 8], ['star', T('Occasions: Yalda', 'مناسبت: یلدا'), 6]].map(([ic, t, c, a]) => `<div class="sb-item ${a ? 'active' : ''}" style="font-size:14px;height:38px">${I(ic, 's')}<span class="grow">${t}</span><span class="faint fs12 num">${N(c)}</span></div>`).join('')}
        <div class="sb-sep"></div><div class="sect-title" style="padding:4px 12px">${T('Tags', 'برچسب‌ها')}</div><div class="row g6 wrap" style="padding:0 10px">${['hook', 'POV', 'list', 'silence', 'cost', 'safety', 'Yalda'].map((t) => chip(`#${t}`, { size: 'sm' })).join('')}</div></aside>
      <div class="col g10" style="min-height:0">
        <div class="row">${chip(T('All types', 'همهٔ انواع'), { dd: true })}${chip(T('Has my notes', 'دارای یادداشت'), { on: true, x: true })}<span class="grow"></span>${select(T('Recently saved', 'آخرین ذخیره'), { size: 'sm', w: 170 })}</div>
        <div style="display:grid;grid-template-columns:repeat(3,1fr);gap:12px">
          ${[['forest-cabin', 'سه دقیقه سکوت در جنگل الیمستان', '@jangal.gard', T('Silence as the hook. Try with our Hyrcanian route.', 'سکوت به‌عنوان قلاب.'), ['hook', 'silence'], true], ['cooking', 'زرشک‌پلو مثل مادربزرگ‌های قزوین', '@ashpazi.mina', T('Family story + recipe; ask guide’s mom.', 'قصهٔ خانوادگی + دستور.'), ['story'], false], ['desert-road', 'اولین شب کویر: چه چیزی جا نماند؟', '@kavir.nights', T('List format, 6 items, strong save CTA.', 'قالب فهرستی، ۶ مورد.'), ['list', 'safety'], false], ['bazaar-arch', T('How Tehran’s bazaars plan for Yalda', 'بازارهای تهران و یلدا'), 'example-news.ir', T('Repurpose → carousel; cite article.', 'بازنویسی به کاروسل.'), ['Yalda'], false], ['balloon', 'صبح بالن در دره — هزینه واقعی', T('Manual import', 'ورود دستی'), T('Transparent cost breakdown.', 'شفافیت هزینه.'), ['cost'], false], ['coast', 'قشم در دی ماه؛ ارزش دارد؟', '@jazire.blue', T('Source link unreachable since 2 Dec.', 'لینک منبع از ۱۱ آذر در دسترس نیست.'), ['POV'], 'broken']].map(([img, t, src, note, tags, sel]) => `<div class="panel" style="overflow:hidden;${sel === true ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft)' : ''}"><div class="thumb" style="width:100%;height:196px;border-radius:0"><img src="${fx(img)}">${sel === 'broken' ? `<span class="ov">${I('unplug', 'xs')}${T('Link unreachable', 'لینک ناموجود')}</span>` : ''}</div><div class="pb col g6" style="padding:10px 12px 12px"><div class="w6 fs13 ellipsis" dir="auto">${t}</div><div class="fs12 muted ltr" style="text-align:start">${src}</div><div class="fs12" style="padding:6px 8px;border-radius:6px;background:var(--elevated)">${I('pencil', 'xs')} ${note}</div><div class="row g4">${tags.map((x) => chip(`#${x}`, { size: 'sm' })).join('')}</div></div></div>`).join('')}
        </div>
      </div>
      <aside class="col g12">
        <div class="panel"><div class="ph-row"><h3>${T('Add a link manually', 'افزودن دستی لینک')}</h3></div><div class="pb col g10" style="gap:10px">
          ${field(T('Link', 'لینک'), input('https://www.instagram.com/reel/…', { icon: 'link', ltr: true }))}
          ${field(T('Author label', 'برچسب نویسنده'), input('@kavir.nights'))}
          ${field(T('What caught your attention', 'چه چیزی توجه‌تان را جلب کرد'), textarea('شروع با یک پرسش: «تا حالا شب کویر رو بدون چراغ قوه دیدی؟»', { h: 70 }))}
          ${field(T('Metrics you observed (optional)', 'شاخص‌های مشاهده‌شده (اختیاری)'), `<div class="row g8">${input('', { ph: T('Views', 'بازدید'), cls: 'grow', phText: true, size: 'sm' })}${input('', { ph: T('Likes', 'پسند'), cls: 'grow', phText: true, size: 'sm' })}</div>`, { help: T('Stored as “user-entered”, never as provider data.', 'به‌عنوان «واردشده توسط کاربر» ذخیره می‌شود.') })}
          <div class="row g8">${select(T('Desert & night sky', 'کویر و آسمان شب'), { size: 'sm', cls: 'grow', icon: 'folder' })}${btn(T('Save', 'ذخیره'), { kind: 'primary', size: 'sm' })}</div>
          <div class="fs12 faint">${T('Nothing is scraped. The page is not downloaded; only your entry is saved.', 'چیزی استخراج نمی‌شود؛ فقط ورودی شما ذخیره می‌شود.')}</div></div></div>
        ${panel(T('Format library', 'کتابخانهٔ قالب'), `<div class="list">${[['list-ordered', T('Numbered tips', 'نکات شماره‌دار'), '5–7 beats'], ['git-compare', T('Expectation vs reality', 'انتظار در برابر واقعیت'), '2 acts'], ['circle-help', T('FAQ answer', 'پاسخ به پرسش'), 'Q → A → CTA'], ['book-open', T('Story arc', 'قوس داستانی'), '3 acts']].map(([ic, t, d]) => `<div class="li">${I(ic, 's faint')}<span class="grow fs13">${t}</span><span class="fs12 faint ltr">${d}</span></div>`).join('')}</div>`, { more: viewAll(), cls: 'fill' })}
      </aside></div>`,
  }),
};

// ---------- DISC-03 Reference detail / brief ----------
const seg = (w, label, kind) => `<div style="flex:${w};padding:6px 8px;border-radius:6px;background:${kind === 'hook' ? 'color-mix(in srgb, var(--accent) 22%, var(--elevated))' : 'var(--elevated)'};font-size:12px;overflow:hidden;white-space:nowrap">${label}</div>`;
const DISC03 = {
  id: 'DISC-03', slug: 'Reference-Detail-Brief', name: 'Reference Detail / Brief', batch: '04',
  spec: {
    workflow: 'Inspect one reference: provenance, observed metrics and missingness, outlier context, pattern analysis (hook, structure, CTA) separating observations from hypotheses; then create or update a content brief. Retrying never creates a duplicate content item.',
    actions: ['Open source', 'Re-run analysis', 'Edit extracted hook/structure', 'Create brief (or open existing linked brief)', 'Save to collection'],
    states: ['Metric not available vs zero', 'Outlier hidden (insufficient baseline)', 'Analysis from caption/transcript only (no raw video upload)', 'Already linked to CNT-xxxx', 'Agent unavailable → manual brief'],
    minSize: 'Brief column moves under analysis below 1320 px.',
  },
  render: () => shell({ nav: 'discovery', crumb: [T('Discovery', 'کشف'), T('REF-031 · Three minutes of silence', 'REF-031 · سه دقیقه سکوت')], editor: true, searchW: 240,
    actions: `${btn(T('Open source', 'باز کردن منبع'), { icon: 'external-link', kind: 'ghost' })}${btn(T('Save to collection', 'ذخیره در مجموعه'), { icon: 'bookmark' })}`,
    body: `<div style="display:grid;grid-template-columns:330px 1fr 380px;gap:14px" class="fill">
      <div class="col g12" style="min-height:0"><div class="thumb" style="width:100%;height:470px;border-radius:12px"><img src="${fx('creator-talk')}"><span class="tpl-cap" style="bottom:90px">سه دقیقه سکوت؛ فقط صدای جنگل</span><span class="center">${I('circle-play', 'xl')}</span><span class="dur">0:41</span></div>
        ${panel(T('Provenance', 'منشأ'), kv([[T('Author', 'نویسنده'), '<span class="ltr">@jangal.gard</span>'], [T('Source', 'منبع'), T('Instagram business discovery', 'کشف کسب‌وکار اینستاگرام')], [T('Collected', 'گردآوری'), '6 Dec 2026 06:00'], [T('License', 'مجوز'), T('Reference only · no reuse of media', 'فقط مرجع · بدون استفادهٔ مجدد')], [T('Saved in', 'ذخیره در'), T('Forest hooks', 'قلاب‌های جنگل')], [T('Tags', 'برچسب'), '#hook #silence']], { cols: '80px 1fr' }), { cls: 'fill' })}
      </div>
      <div class="col g12" style="min-height:0">
        ${panel(T('Observed metrics', 'شاخص‌های مشاهده‌شده'), `<div style="display:grid;grid-template-columns:repeat(5,auto) 1px 1.4fr;gap:20px;align-items:start">${[[T('Views', 'بازدید'), '182,400'], [T('Likes', 'پسند'), '9,410'], [T('Comments', 'نظر'), '312'], [T('Saves', 'ذخیره'), null], [T('Watch time', 'زمان تماشا'), null]].map(([l, v]) => `<div class="col g4"><span class="fs12 muted" style="white-space:nowrap">${l}</span><span class="fs22 w6 num ${v == null ? 'faint' : ''}">${v == null ? '—' : N(v)}</span>${v == null ? `<span class="fs12 faint" style="white-space:nowrap">${T('not provided', 'ارائه نمی‌شود')}</span>` : ''}</div>`).join('')}
          <div class="vr"></div><div class="col g4"><span class="fs12 muted">${T('Outlier vs account median', 'برون‌افتادگی نسبت به میانه')}</span><span class="fs22 w6 acc num">${N('3.1×')}</span><span class="fs12 faint">${T('views · n = 64 posts · 90 days', 'بازدید · ۶۴ پست · ۹۰ روز')}</span></div></div>`, { more: badge(T('Snapshot 6 Dec', 'تصویر ۱۵ آذر'), 'out') })}
        ${panel(T('Pattern analysis', 'تحلیل الگو'), `<div class="col g12">
          <div class="col g6"><span class="sect-title">${T('Structure (from transcript + caption)', 'ساختار (از رونوشت و کپشن)')}</span><div class="row g4 tlx">${seg(1, '0:00 Hook', 'hook')}${seg(3, '0:03 Silence · ambient forest')}${seg(2, '0:21 Why I come here')}${seg(1, '0:34 CTA')}</div></div>
          <div class="list">${[['eye', T('Observation', 'مشاهده'), T('Opens with on-screen text and no speech for 3 s.', '۳ ثانیه بدون صحبت با متن روی تصویر شروع می‌شود.')], ['eye', T('Observation', 'مشاهده'), T('CTA asks to save for “a stressful day”, not to follow.', 'فراخوان دعوت به ذخیره است نه دنبال‌کردن.')], ['lightbulb', T('Hypothesis', 'فرضیه'), T('Silence contrasts with typical fast travel Reels; may raise retention. Not verified — retention not provided.', 'سکوت در تضاد با ریل‌های سریع است؛ شاید ماندگاری را بالا ببرد. تأیید نشده.')]].map(([ic, k, t]) => `<div class="li" style="align-items:flex-start">${I(ic, 's faint')}${badge(k, k === T('Hypothesis', 'فرضیه') ? 'warn' : 'out')}<span class="fs13 grow">${t}</span></div>`).join('')}</div>
          <div class="row g8 fs12 faint">${I('info', 'xs')}${T('Analysis used caption and auto-transcript text only. No raw video was uploaded.', 'فقط از متن کپشن و رونوشت استفاده شد؛ ویدیو آپلود نشد.')}</div>
          <div class="col g6"><span class="sect-title">${T('Transcript excerpt', 'بخشی از رونوشت')}</span><div class="fs14" dir="rtl" style="line-height:1.8;padding:10px 12px;border-radius:8px;background:var(--elevated)">«سه ثانیه فقط گوش کن… <span class="faint">[سکوت، صدای باد و پرنده]</span> من هر وقت از شهر خسته می‌شم، میام اینجا. این ویدیو رو ذخیره کن برای یه روز شلوغ.»</div></div>
          <div class="col g6"><span class="sect-title">${T('Similar saved references', 'مراجع مشابه ذخیره‌شده')}</span><div class="row g10" style="gap:10px">${[['hiker-sunset', '0:33'], ['desert-road', '0:52'], ['balloon', '0:15']].map(([i, d]) => thumb(i, { w: 150, h: 84, dur: d })).join('')}</div></div></div>`, { more: btn(T('Re-run', 'اجرای دوباره'), { size: 'sm', kind: 'ghost', icon: 'refresh-cw' }), cls: 'fill' })}
      </div>
      <aside class="insp"><div class="insp-sec"><div class="insp-h"><span>${T('Content brief', 'بریف محتوا')}</span>${badge(T('Linked · CNT-0142', 'پیوندشده · CNT-0142'), 'ok', { icon: 'link-2' })}</div><div class="fs12 muted">${T('This reference already started “Travel Promo”. Saving again updates that brief — no duplicate is created.', 'این مرجع قبلاً «تبلیغ سفر» را ساخته؛ ذخیرهٔ دوباره همان بریف را به‌روز می‌کند.')}</div></div>
        <div class="insp-sec">${field(T('Topic', 'موضوع'), input('سکوت جنگل هیرکانی در مسیر تور ما'))}${field(T('Hook', 'قلاب'), input('«سه ثانیه فقط گوش کن…»'))}<div class="row g8">${field(T('Format', 'قالب'), select(T('Reel · story arc', 'ریل · قوس داستانی'), { size: 'sm' }), { cls: 'grow' })}${field(T('Target length', 'طول هدف'), select('0:40', { size: 'sm' }), { style: 'width:110px' })}</div>${field(T('Audience', 'مخاطب'), select(T('Weekend escaper', 'فراری آخر هفته'), { size: 'sm' }))}${field(T('Goal', 'هدف'), select(T('Fill spring forest tours', 'تکمیل تورهای بهاری'), { size: 'sm' }))}${field('CTA', input(T('Save for a stressful day · DM “tour”', 'ذخیره برای روز پرتنش · پیام «تور»')))}</div>
        <div class="insp-sec" style="margin-top:auto"><div class="row g8">${btn(T('Discard', 'لغو'), { kind: 'ghost' })}<span class="grow"></span>${btn(T('Update brief', 'به‌روزرسانی بریف'), { kind: 'primary' })}</div></div>
      </aside></div>`,
  }),
};

// ---------- AGENT-01 AI agent workspace ----------
const AGENT01 = {
  id: 'AGENT-01', slug: 'AI-Agent-Workspace', name: 'AI Agent Workspace', batch: '04',
  spec: {
    workflow: 'Converse with the brand-scoped Agent; watch its task plan and tool calls; inspect cited sources and assumptions; review proposals as diffs and approve, edit or reject. External sends and major schedule changes always require approval.',
    actions: ['New chat / search / rename / export / delete history', 'Change context scope explicitly', 'Approve / reject proposal (exact digest)', 'Cancel running task', 'Retry failed request (no duplicate effect)'],
    states: ['Tool running with cancel', 'Proposal pending approval', 'Budget near limit / degraded model', 'Service outage → local workspace stays usable', 'Malformed tool call rejected without mutation'],
    minSize: 'History collapses to an icon rail below 1360 px; context panel becomes a toggle.',
  },
  render: () => shell({ nav: 'agent', title: T('AI Agent', 'دستیار هوشمند'), sub: T('Brand-scoped assistant for Kooch Travel Studio', 'دستیار ویژهٔ برند استودیو سفر کوچ'), searchW: 260,
    actions: btn(T('New chat', 'گفتگوی جدید'), { icon: 'plus' }),
    body: `<div style="display:grid;grid-template-columns:260px 1fr 330px;gap:14px" class="fill">
      <aside class="panel"><div class="pb col g10" style="padding:12px;flex:1">${input('', { icon: 'search', ph: T('Search chats', 'جستجوی گفتگوها'), size: 'sm', phText: true })}
        <div class="sect-title">${T('Today', 'امروز')}</div>${[[T('Rebalance December plan', 'متعادل‌سازی برنامهٔ آذر'), true, 'list-todo'], [T('Caption ideas: Forest Walk', 'ایدهٔ کپشن: جنگل'), false, 'captions']].map(([t, a, ic]) => `<div class="sb-item ${a ? 'active' : ''}" style="height:36px;font-size:13.5px">${I(ic, 's')}<span class="ellipsis">${t}</span></div>`).join('')}
        <div class="sect-title">${T('This week', 'این هفته')}</div>${[[T('Desert Road shot list', 'فهرست نمای جادهٔ کویر'), 'clapperboard'], [T('Reply drafts for tour DMs', 'پیش‌نویس پاسخ پیام‌ها'), 'mail'], [T('November performance review', 'بازبینی عملکرد آبان'), 'chart-column'], [T('Qeshm research', 'پژوهش قشم'), 'compass']].map(([t, ic]) => `<div class="sb-item" style="height:36px;font-size:13.5px">${I(ic, 's')}<span class="ellipsis">${t}</span></div>`).join('')}
        <div class="fs12 faint" style="margin-top:auto">${T('History kept 180 days · export or delete anytime', 'تاریخچه ۱۸۰ روز نگه‌داری می‌شود')}</div></div></aside>
      <section class="panel" style="min-height:0;overflow:hidden"><div class="ph-row" style="border-bottom:1px solid var(--line);padding-bottom:12px"><h3>${T('Rebalance December plan', 'متعادل‌سازی برنامهٔ آذر')}</h3><span class="more">${chip(T('Scope: Calendar · Dec 2026', 'دامنه: تقویم · آذر'), { size: 'sm', icon: 'calendar', dd: true })}${iconBtn('ellipsis')}</span></div>
        <div class="pb col g14" style="gap:14px;padding-top:14px;flex:1;overflow:hidden">
          <div class="msg user"><span class="avatar sm">HA</span><div class="bubble">${T('Week of 28 Dec is below our Reel target because Reza is away. Can you rebalance without touching anything already approved?', 'هفتهٔ ۷ دی به خاطر نبودن رضا کمتر از هدف است. بدون تغییر موارد تأییدشده متعادلش کن.')}</div></div>
          <div class="msg"><span class="agent-ic">${I('sparkles', 's')}</span><div class="col g8" style="flex:1">
            <div class="toolrun">${I('circle-check', 's ok')}${T('Read calendar · 21 items, 6 approved (locked)', 'خواندن تقویم · ۲۱ مورد، ۶ قفل')}<span class="grow"></span><span class="faint">0.4 s</span></div>
            <div class="toolrun">${I('circle-check', 's ok')}${T('Checked crew & equipment availability', 'بررسی دسترسی گروه و تجهیزات')}<span class="grow"></span><span class="faint">0.2 s</span></div>
            <div class="toolrun">${I('circle-check', 's ok')}${T('Drafted proposal p6 (no changes applied)', 'پیشنهاد p6 آماده شد (بدون اعمال تغییر)')}<span class="grow"></span><span class="faint">2.1 s</span></div>
            <div class="bubble">${T('Moving two Studio-insert Reels into that week keeps you at 4 Reels without the drone. I kept all approved posts fixed. One assumption: Studio session on 23 Dec still has Sara.', 'با انتقال دو ریل استودیویی به آن هفته بدون پهپاد به ۴ ریل می‌رسید. موارد تأییدشده ثابت ماندند. فرض: سارا در جلسهٔ ۳ دی حضور دارد.')} <span class="cite">1</span> <span class="cite">2</span></div>
            <div class="panel" style="border-color:var(--accentSoft)"><div class="ph-row" style="padding:12px 14px 8px">${I('git-compare', 's acc')}<h3 style="font-size:15px">${T('Proposal p6 · plan r4 → r5', 'پیشنهاد p6 · برنامهٔ r4 ← r5')}</h3><span class="more">${badge(T('Needs your approval', 'نیازمند تأیید شما'), 'acc')}</span></div>
              <div class="pb col g6" style="padding:0 14px 12px">${[['plus', 'ok', T('Add “Night bus to the Kavir” · Wed 23 Dec 19:30', 'افزودن «اتوبوس شب به کویر» · ۳ دی')], ['move-right', 'info', T('Move “What to pack” Sat 26 → Mon 28 Dec', 'انتقال «وسایل ۲ روزه» به ۷ دی')], ['minus', 'err', T('Drop “Tehran cafés” (cadence > 5/week)', 'حذف «کافه‌های تهران»')]].map(([ic, k, t]) => `<div class="row g8 fs13">${I(ic, `xs ${k}`)}<span>${t}</span></div>`).join('')}
              <div class="row g8" style="margin-top:6px">${btn(T('Open full diff', 'نمایش کامل تفاوت'), { size: 'sm', kind: 'ghost', icon: 'git-compare' })}<span class="grow"></span>${btn(T('Reject', 'رد'), { size: 'sm' })}${btn(T('Approve 3 changes', 'تأیید ۳ تغییر'), { size: 'sm', kind: 'primary' })}</div></div></div>
          </div></div>
          <div class="msg user"><span class="avatar sm">HA</span><div class="bubble">${T('Also check if Yalda Night needs a second post.', 'بررسی کن آیا شب یلدا پست دوم لازم دارد.')}</div></div>
          <div class="msg"><span class="agent-ic">${I('sparkles', 's')}</span><div class="col g8" style="flex:1">
            <div class="toolrun">${spinner()}${T('Reading occasion calendar (official + custom)…', 'خواندن تقویم مناسبت‌ها…')}<span class="grow"></span>${btn(T('Cancel', 'لغو'), { size: 'xs', kind: 'ghost' })}</div>
            <div class="toolrun" style="border-color:color-mix(in srgb, var(--error) 45%, var(--line))">${I('circle-x', 's err')}${T('Web research timed out — nothing was changed', 'پژوهش وب زمان‌بر شد — چیزی تغییر نکرد')}<span class="grow"></span>${btn(T('Retry', 'تلاش دوباره'), { size: 'xs', icon: 'refresh-cw' })}</div>
          </div></div>
        </div>
        <div style="padding:0 16px 16px"><div class="composer"><span class="faint fs14">${T('Ask, or type / for tools…', 'بپرسید یا / را برای ابزارها تایپ کنید…')}</span><div class="row g6">${chip(T('Attach image', 'پیوست تصویر'), { size: 'sm', icon: 'paperclip' })}${chip(T('Brand memory on', 'حافظهٔ برند فعال'), { size: 'sm', icon: 'brain' })}<span class="grow"></span><span class="fs12 faint">${T('Approval required for external actions', 'اقدام خارجی نیاز به تأیید دارد')}</span>${btn('', { icon: 'arrow-up', kind: 'primary', size: 'sm' })}</div></div></div></section>
      <aside class="insp">${insp(T('Context in use', 'زمینهٔ در حال استفاده'), `<div class="col g8 fs13"><div class="row g8">${I('calendar', 's faint')}<span class="grow">${T('Calendar · Dec 2026', 'تقویم · آذر ۱۴۰۵')}</span>${I('x', 'xs faint')}</div><div class="row g8">${I('tag', 's faint')}<span class="grow">${T('Brand strategy r9', 'راهبرد برند r9')}</span></div><div class="row g8">${I('boxes', 's faint')}<span class="grow">${T('Resources & availability', 'منابع و دسترسی')}</span></div><div class="fs12 faint">${T('Only Kooch Travel Studio data. Other workspaces are never visible.', 'فقط داده‌های همین فضای کار.')}</div></div>`)}
        ${insp(T('Sources', 'منابع'), `<div class="col g8 fs13"><div class="row g8"><span class="cite">1</span><span class="grow">${T('Memory: “Tours run Thu–Fri”', 'حافظه: «تورها پنجشنبه و جمعه»')}</span></div><div class="row g8"><span class="cite">2</span><span class="grow">${T('Availability: Reza blocked 28–30 Dec', 'دسترسی: رضا مسدود ۷ تا ۹ دی')}</span></div><div class="fs12 faint">${T('Confidence: medium · 1 assumption flagged', 'اطمینان: متوسط · ۱ فرض')}</div></div>`)}
        ${insp(T('Permissions', 'مجوزها'), `<div class="col g6 fs13">${[[T('Read workspace data', 'خواندن داده‌ها'), 'ok', T('Allowed', 'مجاز')], [T('Edit plan (internal)', 'ویرایش برنامه'), 'acc', T('Ask first', 'با تأیید')], [T('Publish / send messages', 'انتشار / ارسال پیام'), 'acc', T('Ask first', 'با تأیید')], [T('Delete content', 'حذف محتوا'), '', T('Never', 'هرگز')]].map(([t, k, v]) => `<div class="row"><span class="grow">${t}</span>${badge(v, k)}</div>`).join('')}</div>`)}
        ${insp(T('Usage', 'مصرف'), `<div class="row fs13"><span class="grow muted">${T('AI credits this month', 'اعتبار این ماه')}</span><span class="num">${N('1,240 / 2,000')}</span></div>${progress(62)}<div class="fs12 faint">${T('Routing: standard model · falls back to a smaller model near the limit', 'مسیر: مدل استاندارد · نزدیک سقف مدل کوچک‌تر')}</div>`)}
      </aside></div>`,
  }),
};

export default [DISC01, DISC02, DISC03, AGENT01];
