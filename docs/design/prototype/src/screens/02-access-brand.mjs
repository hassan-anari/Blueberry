// Batch 02 — Access & Brand (AUTH-01..04, BRAND-01..04)
import { T, N, I, btn, iconBtn, input, select, field, textarea, toggle, check, radio, slider, tabs, utabs, chip, badge, dot, avatar, progress, banner, thumb, panel, viewAll, kv, table, insp, frow, shell, fx, asset, identity, brandName, fixtureTag, empty, spinner } from '../components.mjs';

// Signed-out frame shared by AUTH-01/02 (no sidebar: the user has no workspace context yet)
function authFrame(right, o = {}) {
  return `<div style="display:grid;grid-template-columns:1fr 600px;height:1000px">
    <section style="position:relative;padding:36px 44px;display:flex;flex-direction:column;gap:22px;border-inline-end:1px solid var(--line)">
      <div class="row g12"><img src="${asset(identity.display.logoDark)}" style="width:36px;height:36px"><span style="font-size:22px;font-weight:600">${brandName()}</span>
        <span class="row g8" style="margin-inline-start:auto">${select(T('English', 'فارسی'), { icon: 'languages', size: 'sm', w: 130 })}${select(T('System theme', 'پوستهٔ سیستم'), { icon: 'contrast', size: 'sm', w: 175 })}</span></div>
      ${o.left}
      <div class="row g8 faint fs12" style="margin-top:auto">${I('info', 'xs')}${T('Core', 'هسته')} <span class="ltr">${identity.fixtureVersion.core}</span> · ${identity.display.publisher[T('en', 'fa')] || identity.display.publisher.en} · ${T('Optional modules are installed only when you choose', 'ماژول‌های اختیاری فقط با انتخاب شما نصب می‌شوند')}</div>
    </section>
    <section style="padding:56px 64px;display:flex;flex-direction:column;gap:18px;background:var(--surface)">${right}</section>
  </div>${fixtureTag()}`;
}
const collage = () => `<div style="display:grid;grid-template-columns:1.25fr 1fr;grid-template-rows:1fr 1fr;gap:12px;flex:1;max-height:640px">
  <div class="thumb" style="grid-row:span 2;width:auto;height:auto;border-radius:14px"><img src="${fx('hiker-sunset')}"><span class="ov">${I('clapperboard', 'xs')}${T('Director · scene preview', 'کارگردان · پیش‌نمایش صحنه')}</span></div>
  <div class="thumb" style="width:auto;height:auto;border-radius:14px"><img src="${fx('bazaar-arch')}"><span class="tpl-cap" style="bottom:18px;font-size:17px">بازار، جایی که قصه‌ها شروع می‌شوند</span><span class="ov">${I('captions', 'xs')}${T('Persian subtitles', 'زیرنویس فارسی')}</span></div>
  <div class="thumb" style="width:auto;height:auto;border-radius:14px"><img src="${fx('cafe')}"><span class="ov">${I('calendar', 'xs')}${T('Planned · Thu', 'برنامه‌ریزی‌شده · پنجشنبه')}</span></div>
</div>`;

const AUTH01 = {
  id: 'AUTH-01', slug: 'Sign-in-Register', name: 'Sign in / Register', batch: '02', validate: false,
  spec: {
    workflow: 'Sign in with email + password or register; or continue offline to local projects. Cloud features list what requires an account.',
    actions: ['Sign in', 'Register tab', 'Continue offline (local work)', 'Forgot password → AUTH-02', 'Language / theme switch before sign-in'],
    states: ['Invalid credentials inline error', 'Offline: sign-in disabled with reason, Continue offline primary', 'Account verification pending', 'Provider outage'],
    minSize: 'Below 1100 px width the visual column collapses; form column keeps 440 px minimum.',
  },
  render: () => authFrame(`
    <div><div class="page-title">${T('Welcome back', 'خوش آمدید')}</div><div class="page-sub">${T('Sign in to sync, publish and use the Agent. Local projects never need an account.', 'برای همگام‌سازی، انتشار و دستیار وارد شوید. پروژه‌های محلی به حساب نیاز ندارند.')}</div></div>
    ${tabs([{ label: T('Sign in', 'ورود'), active: true }, { label: T('Create account', 'ایجاد حساب') }])}
    ${field(T('Email', 'ایمیل'), input('hassan.anari@example.com', { icon: 'at-sign', ltr: true }))}
    ${field(T('Password', 'رمز عبور'), input('••••••••••••', { icon: 'lock', state: 'focused', after: I('eye-off', 's') }), { help: `<span class="row between"><span class="row g6">${check(true)} ${T('Keep me signed in on this device', 'در این دستگاه وارد بمانم')}</span><span class="acc">${T('Forgot password?', 'فراموشی رمز؟')}</span></span>` })}
    ${btn(T('Sign in', 'ورود'), { kind: 'primary', cls: 'w-full', icon: 'log-in' }).replace('class="btn', 'style="height:42px" class="btn')}
    <div class="row g12 faint fs12"><span class="hr" style="flex:1"></span>${T('or', 'یا')}<span class="hr" style="flex:1"></span></div>
    ${btn(T('Continue offline with local projects', 'ادامه به‌صورت آفلاین با پروژه‌های محلی'), { icon: 'hard-drive' }).replace('class="btn', 'style="height:42px" class="btn')}
    <div class="panel" style="margin-top:6px"><div class="pb col g8" style="padding:14px 16px">
      <span class="sect-title">${T('What needs an account', 'چه چیزهایی به حساب نیاز دارند')}</span>
      ${[['cloud', T('Sync & backup across devices', 'همگام‌سازی و پشتیبان‌گیری میان دستگاه‌ها')], ['sparkles', T('AI Agent and brand memory', 'دستیار هوشمند و حافظهٔ برند')], ['instagram', T('Instagram publishing, inbox and automation', 'انتشار، صندوق پیام و اتوماسیون اینستاگرام')], ['users', T('Team roles and approvals', 'نقش‌ها و تأییدهای تیم')]].map(([i, t]) => `<div class="row g8 fs13">${I(i, 's')}<span class="grow">${t}</span>${badge(T('Account', 'حساب'), 'out')}</div>`).join('')}
      <div class="hr"></div>
      <div class="row g8 fs13">${I('hard-drive', 's')}<span class="grow">${T('Script, Director, media and subtitles on this PC', 'فیلمنامه، کارگردان، رسانه و زیرنویس روی این رایانه')}</span>${badge(T('Works offline', 'کار آفلاین'), 'ok')}</div>
    </div></div>
    <div class="faint fs12">${T('No passwords are collected for Instagram. Connections use the official login flow later.', 'برای اینستاگرام هیچ رمزی دریافت نمی‌شود؛ اتصال بعداً از مسیر رسمی انجام می‌شود.')}</div>`,
  { left: `<div><div style="font-size:30px;font-weight:600;letter-spacing:-.02em;max-width:560px;line-height:1.2">${identity.display.tagline[T('en', 'fa')] || identity.display.tagline.en}</div><div class="page-sub" style="max-width:520px;margin-top:8px">${T('Plan, script, film, subtitle and publish — local-first, Persian-first.', 'برنامه‌ریزی، فیلمنامه، فیلمبرداری، زیرنویس و انتشار — محلی و فارسی‌محور.')}</div></div>${collage()}` }),
};

const AUTH02 = {
  id: 'AUTH-02', slug: 'Recovery-Session', name: 'Recovery / Session', batch: '02',
  spec: {
    workflow: 'Session expired or password forgotten → verify email code → set new password → review and revoke signed-in devices → return to the prior context.',
    actions: ['Resend code (rate-limited)', 'Verify code', 'Set password', 'Revoke selected devices / sign out all others', 'Return to last context'],
    states: ['Expired or reused code error', 'Rate-limited resend with countdown', 'Offline: recovery unavailable, local work available', 'Success with return target'],
    minSize: 'Stepper collapses to a compact header under 1100 px width.',
  },
  render: () => authFrame(`
    <div class="row g8 fs13 muted">${I('shield-check', 's')}${T('Account recovery', 'بازیابی حساب')} · ${T('Step 3 of 3', 'مرحلهٔ ۳ از ۳')}</div>
    <div class="row g8">${['Email', 'Code', 'New password'].map((s, i) => `<div class="grow col g6"><span class="prog ${i < 2 ? 'ok' : ''}"><i style="width:${i < 2 ? 100 : 55}%"></i></span><span class="fs12 ${i === 2 ? '' : 'muted'}">${[T('Email', 'ایمیل'), T('Verify code', 'تأیید کد'), T('New password', 'رمز جدید')][i]}</span></div>`).join('')}</div>
    <div><div class="page-title" style="font-size:24px">${T('Set a new password', 'رمز جدید تعیین کنید')}</div><div class="page-sub">${T('Code verified for', 'کد تأیید شد برای')} <span class="ltr">h••••@example.com</span></div></div>
    ${field(T('New password', 'رمز جدید'), input('••••••••••••••', { icon: 'lock', after: I('eye', 's') }), { help: `<span class="row g8">${progress(78, { kind: 'ok', w: 160 })}<span class="ok">${T('Strong', 'قوی')}</span> · ${T('12+ characters, not used before', 'حداقل ۱۲ نویسه، تکراری نباشد')}</span>` })}
    ${field(T('Confirm password', 'تکرار رمز'), input('••••••••••••••', { icon: 'lock', state: 'focused' }))}
    <div class="col g8"><div class="row between"><span class="sect-title">${T('Signed-in devices', 'دستگاه‌های واردشده')}</span><span class="row g6 fs13">${check(true)}${T('Sign out all other devices', 'خروج از همهٔ دستگاه‌های دیگر')}</span></div>
      <div class="panel"><div class="pb list" style="padding:4px 14px">
      ${[['laptop', 'Windows 11 · Studio PC', T('This device', 'این دستگاه'), 'ok', false], ['laptop', 'Windows 10 · Laptop', T('Tehran · 2 days ago', 'تهران · ۲ روز پیش'), '', true], ['monitor', 'Windows 11 · Office', T('Unknown location · 6 days ago', 'مکان نامشخص · ۶ روز پیش'), 'warn', true]].map(([ic, n, m, k, sel]) => `<div class="li">${I(ic, 'l')}<div class="grow"><div class="w5 fs13 ltr" style="text-align:start">${n}</div><div class="fs12 muted">${m}</div></div>${k === 'ok' ? badge(T('Current', 'فعلی'), 'ok') : k === 'warn' ? badge(T('Unrecognized', 'ناشناس'), 'warn', { icon: 'triangle-alert' }) : ''}${sel ? check(true) : ''}</div>`).join('')}
      </div></div></div>
    <div class="row g8">${btn(T('Back', 'بازگشت'), { kind: 'ghost' })}<span class="grow"></span>${btn(T('Save and return to Subtitle Studio', 'ذخیره و بازگشت به استودیو زیرنویس'), { kind: 'primary', after: 'arrow-right' })}</div>`,
  { left: `
    ${banner('warn', 'clock', `<b>${T('Your session expired', 'نشست شما منقضی شد')}</b><br>${T('Local edits were saved. After sign-in you return to', 'ویرایش‌های محلی ذخیره شدند. پس از ورود به این بخش برمی‌گردید:')} <b>${T('Subtitle Studio · Travel Promo', 'استودیو زیرنویس · تبلیغ سفر')}</b>.`)}
    <div class="panel" style="flex:1;overflow:hidden"><div class="ph-row"><h3>${T('Return to', 'بازگشت به')}</h3><span class="more">${badge(T('Saved locally 2 min ago', 'ذخیرهٔ محلی ۲ دقیقه پیش'), 'ok', { icon: 'hard-drive' })}</span></div>
      <div class="pb col g12"><div class="thumb" style="width:100%;height:340px;border-radius:10px"><img src="${fx('hiker-sunset')}"><span class="tpl-cap" style="bottom:28px;font-size:24px">یک پیاده‌روی ساده می‌تواند نگاهت را عوض کند.</span></div>
      ${kv([[T('Content', 'محتوا'), `${T('Travel Promo', 'تبلیغ سفر')} · <span class="ltr faint">CNT-0142</span>`], [T('Revision', 'نسخه'), `<span class="ltr">r14</span> · ${T('unsynced: 3 changes in outbox', 'همگام‌نشده: ۳ تغییر در صف خروجی')}`], [T('Cloud actions paused', 'اقدامات ابری متوقف'), T('Sync, Agent, publishing queue', 'همگام‌سازی، دستیار، صف انتشار')]])}</div></div>
    ${banner('err', 'circle-x', `<b>${T('Example error state', 'نمونهٔ حالت خطا')}</b> — ${T('“This code has expired or was already used. Request a new code.” Resend is available in 0:42.', '«این کد منقضی شده یا قبلاً استفاده شده است. کد جدید درخواست کنید.» ارسال مجدد تا ۰:۴۲ دیگر.')}`)}` }),
};

const wsCard = (img, name, role, meta, o = {}) => `<div class="panel" style="${o.sel ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft);' : ''}overflow:hidden">
  <div class="thumb" style="width:100%;height:150px;border-radius:0"><img src="${fx(img)}">${o.badge ? `<span class="tl">${o.badge}</span>` : ''}</div>
  <div class="pb col g8" style="padding:12px 14px 14px"><div class="row"><span class="w6 fs15 grow ellipsis">${name}</span>${badge(role, 'out')}</div>
  <div class="row g12 fs12 muted">${meta}</div>
  <div class="row g6">${o.ig || ''}</div></div></div>`;
const AUTH03 = {
  id: 'AUTH-03', slug: 'Workspace-Chooser', name: 'Workspace Chooser', batch: '02',
  spec: {
    workflow: 'Choose a workspace/brand to open, or create a new one. Each workspace has isolated settings, accounts, memory and assets.',
    actions: ['Open workspace', 'Create workspace', 'Search/sort workspaces', 'Leave/archive (menu)', 'Sign out'],
    states: ['Pending invitation', 'Offline: local copies open, cloud-only workspaces disabled with reason', 'Sync conflict badge', 'Empty: first workspace prompt → AUTH-04'],
    minSize: 'Grid reflows 4 → 3 → 2 columns; minimum 2.',
  },
  render: () => `<div style="height:1000px;display:flex;flex-direction:column">
    <header class="topbar" style="padding:0 40px;height:80px;border-bottom:1px solid var(--line)"><img src="${asset(identity.display.logoDark)}" style="width:32px"><span style="font-size:20px;font-weight:600">${brandName()}</span>
      <div class="acts">${input('', { icon: 'search', ph: T('Search workspaces', 'جستجوی فضای کار'), w: 280, phText: true })}${select(T('Recently opened', 'آخرین بازشده'), { size: '', w: 170, icon: 'arrow-up-down' })}<span class="row g8" style="margin-inline-start:10px">${avatar('HA')}<span class="fs13"><div class="w6">Hassan Anari</div><div class="muted fs12 ltr">hassan.anari@example.com</div></span>${I('chevron-down', 'xs')}</span></div></header>
    <div style="padding:30px 40px;display:flex;flex-direction:column;gap:20px;flex:1;min-height:0">
      <div class="row"><div><div class="page-title">${T('Choose a workspace', 'انتخاب فضای کار')}</div><div class="page-sub">${T('Each workspace keeps its own brand, accounts, memory and files — nothing is shared between them.', 'هر فضای کار برند، حساب‌ها، حافظه و فایل‌های خودش را دارد — چیزی بین آن‌ها مشترک نیست.')}</div></div><span class="grow"></span>${btn(T('New workspace', 'فضای کار جدید'), { kind: 'primary', icon: 'plus' })}</div>
      ${banner('info', 'mail', `<b>${T('Invitation', 'دعوت‌نامه')}</b> — Sara Karimi ${T('invited you to', 'شما را دعوت کرده به')} <b>${T('Saffron & Co.', 'زعفران و شرکا')}</b> ${T('as Reviewer.', 'با نقش بازبین.')}`, { action: `<span class="row g6">${btn(T('Decline', 'رد'), { size: 'sm', kind: 'ghost' })}${btn(T('Accept', 'پذیرش'), { size: 'sm' })}</span>` })}
      <div style="display:grid;grid-template-columns:repeat(4,1fr);gap:16px">
        ${wsCard('desert-road', T('Kooch Travel Studio', 'استودیو سفر کوچ'), T('Owner', 'مالک'), `<span class="row g4">${I('users', 'xs')}4</span><span class="row g4">${I('file-video', 'xs')}${T('38 contents', '۳۸ محتوا')}</span><span class="row g4">${I('clock', 'xs')}${T('Opened today', 'امروز')}</span>`, { sel: true, ig: `${badge('@kooch.travel', 'ok', { icon: 'instagram' })}${badge(T('Synced', 'همگام'), 'out', { icon: 'cloud' })}`, badge: badge(T('Last used', 'آخرین استفاده'), 'acc') })}
        ${wsCard('tea-flatlay', T('Saffron & Co.', 'زعفران و شرکا'), T('Reviewer · invited', 'بازبین · دعوت‌شده'), `<span class="row g4">${I('users', 'xs')}7</span><span class="row g4">${I('file-video', 'xs')}${T('112 contents', '۱۱۲ محتوا')}</span>`, { ig: `${badge('@saffron.co', 'ok', { icon: 'instagram' })}` })}
        ${wsCard('cooking', T('Mina’s Kitchen', 'آشپزخانهٔ مینا'), T('Editor', 'ویرایشگر'), `<span class="row g4">${I('users', 'xs')}2</span><span class="row g4">${I('file-video', 'xs')}${T('21 contents', '۲۱ محتوا')}</span><span class="row g4">${I('clock', 'xs')}${T('3 days ago', '۳ روز پیش')}</span>`, { ig: `${badge(T('Reconnect Instagram', 'اتصال دوباره'), 'warn', { icon: 'triangle-alert' })}${badge(T('2 conflicts', '۲ تعارض'), 'err', { icon: 'git-compare' })}` })}
        ${wsCard('home-studio', T('Personal sandbox', 'فضای شخصی'), T('Owner · local only', 'مالک · فقط محلی'), `<span class="row g4">${I('hard-drive', 'xs')}${T('Local, not synced', 'محلی، بدون همگام‌سازی')}</span><span class="row g4">${I('file-video', 'xs')}6</span>`, { ig: `${badge(T('No social account', 'بدون حساب اجتماعی'), 'dis')}` })}
      </div>
      <div class="row g16" style="margin-top:4px">
        <div class="panel grow" style="border-style:dashed;background:transparent"><div class="pb row g16" style="padding:18px 20px">${I('building-2', 'xl')}<div class="grow"><div class="w6 fs15">${T('Start a new brand workspace', 'شروع فضای کار برند جدید')}</div><div class="muted fs13">${T('Guided onboarding captures business, audience, goals and voice. You can skip steps and edit later.', 'راه‌اندازی هدایت‌شده کسب‌وکار، مخاطب، اهداف و لحن را ثبت می‌کند؛ مراحل قابل ردکردن و ویرایش‌اند.')}</div></div>${btn(T('Start onboarding', 'شروع راه‌اندازی'), { after: 'arrow-right' })}</div></div>
        <div class="panel" style="width:420px"><div class="pb col g8" style="padding:14px 16px"><span class="sect-title">${T('Seats & limits', 'صندلی‌ها و محدودیت‌ها')}</span>
          <div class="row fs13"><span class="grow muted">${T('Workspaces on your plan', 'فضاهای کار طرح شما')}</span><span class="num">3 / 5</span></div>${progress(60)}
          <div class="row fs13"><span class="grow muted">${T('Connected Instagram accounts', 'حساب‌های اینستاگرام متصل')}</span><span class="num">2 / 3</span></div>${progress(66)}</div></div>
      </div>
    </div></div>${fixtureTag()}`,
};

// ---------- AUTH-04 Brand onboarding (form-heavy validation screen) ----------
const steps = () => [
  [T('Business', 'کسب‌وکار'), 'done'], [T('Website assist', 'کمک وب‌سایت'), 'current'], [T('Audience', 'مخاطب'), ''], [T('Goals & KPIs', 'اهداف و شاخص‌ها'), ''], [T('Voice & tone', 'لحن و صدا'), ''],
  [T('Visual kit', 'کیت بصری'), ''], [T('Content pillars', 'ستون‌های محتوا'), ''], [T('Products & services', 'محصولات و خدمات'), ''], [T('Equipment & crew', 'تجهیزات و گروه'), 'skip'], [T('Budget & schedule', 'بودجه و زمان‌بندی'), ''], [T('Review summary', 'مرور خلاصه'), ''],
];
const AUTH04 = {
  id: 'AUTH-04', slug: 'Brand-Onboarding', name: 'Brand Onboarding', batch: '02', validate: true,
  spec: {
    workflow: 'Wizard: business → optional website assist → audience → goals → voice → visual kit → pillars → products → equipment → constraints → editable summary confirmation. Website facts require per-fact approval before memory update.',
    actions: ['Continue / Back / Skip step', 'Fetch website facts (optional)', 'Approve / edit / reject each extracted fact', 'Save draft and exit'],
    states: ['Website unreachable or blocked → manual entry', 'Offline: website assist disabled, manual path kept', 'Extracted fact uncertain (low confidence)', 'Validation error on required field'],
    minSize: 'Step rail collapses to numbered dots below 1200 px; assist panel moves below the form.',
  },
  render: () => `<div style="height:1000px;display:grid;grid-template-columns:280px 1fr">
    <aside class="sb" style="padding:24px 18px"><div class="sb-logo"><img src="${asset(identity.display.logoDark)}"><span class="name">${brandName()}</span></div>
      <div class="fs12 muted" style="padding:4px 8px 10px">${T('New workspace · Brand setup', 'فضای کار جدید · راه‌اندازی برند')}</div>
      ${steps().map(([s, st], i) => `<div class="sb-item ${st === 'current' ? 'active' : ''}" style="height:42px;font-size:14px"><span style="width:24px;height:24px;border-radius:50%;display:grid;place-items:center;font-size:12px;font-weight:600;border:1px solid var(--line);${st === 'done' ? 'background:var(--ok-bg);color:var(--success);border-color:transparent' : ''}">${st === 'done' ? I('check', 'xs') : N(i + 1)}</span><span class="grow">${s}</span>${st === 'skip' ? `<span class="faint fs12">${T('Skipped', 'ردشده')}</span>` : ''}</div>`).join('')}
      <div class="sb-ws" style="flex-direction:column;align-items:stretch;gap:8px"><div class="row fs13"><span class="grow">${T('Progress', 'پیشرفت')}</span><span class="num">${N('2 / 11')}</span></div>${progress(18)}<span class="fs12 muted">${T('Draft saved locally', 'پیش‌نویس محلی ذخیره شد')}</span></div>
    </aside>
    <main style="display:flex;flex-direction:column;min-height:0">
      <header class="topbar" style="height:84px;padding:0 36px"><div><div class="page-title">${T('Website-assisted profile', 'پروفایل با کمک وب‌سایت')}</div><div class="page-sub">${T('Optional. We read public pages you point to and propose facts. Nothing is saved to brand memory until you approve it.', 'اختیاری. صفحات عمومی که معرفی می‌کنید خوانده و پیشنهاد می‌شود؛ تا تأیید شما چیزی در حافظهٔ برند ذخیره نمی‌شود.')}</div></div><div class="acts">${btn(T('Save draft & exit', 'ذخیره و خروج'), { kind: 'ghost' })}</div></header>
      <div style="flex:1;min-height:0;display:grid;grid-template-columns:1fr 470px;gap:20px;padding:6px 36px 20px">
        <div class="col g16" style="min-height:0">
          <div class="panel"><div class="pb col g12" style="padding:16px">
            ${field(T('Website address', 'آدرس وب‌سایت'), `<div class="row g8">${input('https://kooch.example.ir/about', { icon: 'globe', ltr: true, cls: 'grow' })}${btn(T('Fetch again', 'دریافت دوباره'), { icon: 'refresh-cw' })}</div>`, { help: T('Fetched 3 pages · 7 Dec 2026, 18:40 · robots.txt respected', '۳ صفحه دریافت شد · ۱۶ آذر ۱۴۰۵، ۱۸:۴۰ · قوانین robots رعایت شد') })}
          </div></div>
          <div class="panel" style="flex:1;min-height:0"><div class="ph-row"><h3>${T('Proposed facts', 'واقعیت‌های پیشنهادی')}</h3><span class="muted fs13">${T('6 found · 2 need review', '۶ مورد · ۲ نیازمند بررسی')}</span><span class="more">${btn(T('Approve all high-confidence', 'تأیید همهٔ موارد مطمئن'), { size: 'sm' })}</span></div>
            <div class="pb list">
            ${[
              [T('Business name', 'نام کسب‌وکار'), 'کوچ — تورهای سفر طبیعت‌گردی', 'kooch.example.ir/about', 'ok', T('High', 'بالا'), 'on'],
              [T('Field', 'حوزه'), T('Nature tourism & travel experiences', 'گردشگری طبیعت و تجربهٔ سفر'), 'kooch.example.ir/about', 'ok', T('High', 'بالا'), 'on'],
              [T('Main offering', 'خدمت اصلی'), T('Guided weekend tours: Hyrcanian forest, Kavir desert', 'تورهای آخر هفته: جنگل هیرکانی، کویر'), 'kooch.example.ir/tours', 'ok', T('High', 'بالا'), 'on'],
              [T('Price range', 'بازهٔ قیمت'), T('“from 4.8M toman” — page dated 1404, may be outdated', '«از ۴٫۸ میلیون تومان» — صفحهٔ ۱۴۰۴، شاید قدیمی باشد'), 'kooch.example.ir/tours', 'warn', T('Uncertain', 'نامطمئن'), 'edit'],
              [T('Expertise', 'تخصص'), T('Licensed nature guides, 9 years', 'راهنمایان دارای مجوز، ۹ سال سابقه'), 'kooch.example.ir/team', 'ok', T('Medium', 'متوسط'), 'on'],
              [T('Award claim', 'ادعای جایزه'), T('“Best tour operator 2023” — no source found', '«بهترین تور ۲۰۲۳» — منبعی یافت نشد'), T('unverified', 'تأییدنشده'), 'err', T('Unverified', 'تأییدنشده'), 'off'],
            ].map(([k, v, src, kind, conf, st]) => `<div class="li" style="align-items:flex-start">${st === 'on' ? check(true) : st === 'edit' ? check('mixed') : check(false)}<div class="grow col g4"><div class="row g8"><span class="fs12 muted" style="width:110px;flex:none">${k}</span><span class="w5 fs13 grow">${v}</span></div><div class="row g8 fs12 faint" style="padding-inline-start:118px">${I('link', 'xs')}<span class="ltr">${src}</span></div></div>${badge(conf, kind)}${iconBtn('pencil', { size: 's' })}</div>`).join('')}
            </div>
            <div class="pb" style="margin-top:auto;border-top:1px solid var(--line);padding-top:12px"><div class="sect-title" style="margin-bottom:8px">${T('Pages read', 'صفحات خوانده‌شده')}</div>${[['/about', T('Read', 'خوانده شد'), 'ok'], ['/tours', T('Read', 'خوانده شد'), 'ok'], ['/team', T('Read', 'خوانده شد'), 'ok'], ['/blog', T('Skipped · disallowed by robots.txt', 'ردشده · ممنوع در robots.txt'), '']].map(([u, st, k]) => `<div class="row g8 fs13" style="padding:4px 0">${I('file-text', 'xs faint')}<span class="ltr grow" style="text-align:start">kooch.example.ir${u}</span>${badge(st, k)}</div>`).join('')}</div></div>
        </div>
        <div class="col g16" style="min-height:0">
          <div class="panel"><div class="ph-row"><h3>${T('Profile so far', 'پروفایل تا اینجا')}</h3><span class="more">${badge(T('Editable', 'قابل ویرایش'), 'out')}</span></div><div class="pb col g12">
            ${field(T('Business name', 'نام کسب‌وکار'), input('کوچ — تورهای سفر طبیعت‌گردی'), { req: true })}
            ${field(T('Profile language', 'زبان پروفایل'), select(T('Persian (فارسی)', 'فارسی'), { icon: 'languages' }), { help: T('Operational default for scripts, subtitles and captions.', 'پیش‌فرض عملیاتی برای فیلمنامه، زیرنویس و کپشن.') })}
            ${field(T('Field / industry', 'حوزه / صنعت'), `<div class="row g6 wrap">${chip(T('Travel', 'سفر'), { on: true, x: true, size: 'sm' })}${chip(T('Nature tours', 'طبیعت‌گردی'), { on: true, x: true, size: 'sm' })}${chip(T('+ Add', '+ افزودن'), { size: 'sm' })}</div>`)}
            ${field(T('Short description', 'توضیح کوتاه'), textarea('تورهای کوچک و آرام آخر هفته برای کسانی که طبیعت ایران را بی‌عجله تجربه می‌کنند. Kooch برای تیم‌های ۸ تا ۱۲ نفره.', { h: 92 }), { help: `${N(96)} / ${N(280)}` })}
          </div></div>
          ${banner('info', 'shield-check', `<b>${T('Approval before memory', 'تأیید پیش از ذخیره در حافظه')}</b><br>${T('Approved facts are stored with their source URL and date. Rejected or unverified claims are never used by the Agent.', 'واقعیت‌های تأییدشده با آدرس و تاریخ منبع ذخیره می‌شوند. ادعاهای ردشده یا تأییدنشده هرگز استفاده نمی‌شوند.')}`)}
          <div class="row g8" style="margin-top:auto">${btn(T('Back', 'قبلی'), { icon: 'arrow-left' })}${btn(T('Skip this step', 'ردکردن این مرحله'), { kind: 'ghost' })}<span class="grow"></span>${btn(T('Approve 4 facts & continue', 'تأیید ۴ مورد و ادامه'), { kind: 'primary', after: 'arrow-right' })}</div>
        </div>
      </div>
    </main></div>${fixtureTag()}`,
};

// ---------- BRAND-01 Brand profile & strategy ----------
const brandTabs = (active) => utabs([T('Overview', 'نمای کلی'), T('Profile', 'پروفایل'), T('Audience', 'مخاطب'), T('Goals', 'اهداف'), T('Voice', 'لحن'), T('Visual kit', 'کیت بصری'), T('Pillars', 'ستون‌ها'), T('Offers', 'پیشنهادها'), T('Constraints', 'محدودیت‌ها')].map((l, i) => ({ label: l, active: i === active })), );
const brandSub = (active) => tabs([{ label: T('Profile & strategy', 'پروفایل و راهبرد'), icon: 'tag', active: active === 0 }, { label: T('Resources', 'منابع'), icon: 'boxes', active: active === 1 }, { label: T('Memory & persona', 'حافظه و پرسونا'), icon: 'brain', active: active === 2 }, { label: T('Team & approvals', 'تیم و تأییدها'), icon: 'users', active: active === 3 }]);
const BRAND01 = {
  id: 'BRAND-01', slug: 'Brand-Profile-Strategy', name: 'Brand Profile & Strategy', batch: '02',
  spec: {
    workflow: 'Review and edit the brand strategy that every plan, script and caption uses: goals, pillars and allocation, audience personas, voice, visual kit, offers and constraints.',
    actions: ['Edit section (inline or tab)', 'Reorder ranked goals', 'Adjust pillar allocation', 'Ask Agent to review consistency (proposal only)', 'View revision history'],
    states: ['Unapproved Agent proposal badge', 'Pillar allocation not 100% warning', 'Expired product price validity', 'Read-only for Contributor role'],
    minSize: 'Two columns collapse to one below 1240 px; tabs scroll horizontally.',
  },
  render: () => shell({ nav: 'brand', title: T('Kooch Travel Studio', 'استودیو سفر کوچ'), sub: T('Brand strategy used by plans, scripts and captions · revision r9 · approved 2 Dec 2026', 'راهبرد برند · نسخهٔ r9'),
    actions: `${btn(T('History', 'تاریخچه'), { icon: 'history', kind: 'ghost' })}${btn(T('Edit', 'ویرایش'), { icon: 'pencil' })}`, searchW: 280,
    subnav: brandSub(0),
    body: `${brandTabs(0)}
    <div style="display:grid;grid-template-columns:1fr 1fr 400px;gap:14px;flex:1;min-height:0"><div class="col" style="gap:14px;min-height:0">
      ${panel(T('Ranked goals', 'اهداف رتبه‌بندی‌شده'), `<div class="list">${[
        ['1', T('Fill spring forest tours', 'تکمیل ظرفیت تورهای بهاری جنگل'), T('Tour inquiries via DM keyword “tour”', 'درخواست تور با کلیدواژهٔ «تور»'), '60 / mo', '20 Mar 2027', 42],
        ['2', T('Grow engaged followers', 'رشد دنبال‌کنندگان فعال'), T('Saves per Reel (account median)', 'ذخیره به ازای ریل'), '+25%', '30 Apr 2027', 30],
        ['3', T('Build trust as guides', 'اعتمادسازی به‌عنوان راهنما'), T('Profile visits from safety series', 'بازدید پروفایل از سری ایمنی'), '1.2k / mo', '30 Jun 2027', 15],
      ].map(([r, g, k, t, d, p]) => `<div class="li" style="align-items:flex-start">${I('grip-vertical', 's faint')}<span class="badge out" style="width:24px;justify-content:center">${N(r)}</span><div class="grow col g4"><div class="w6 fs14">${g}</div><div class="fs12 muted">${k}</div><div class="row g8 fs12">${progress(p, { w: 120 })}<span class="faint">${T('target', 'هدف')} <span class="ltr">${t}</span> · ${d}</span></div></div></div>`).join('')}</div>
      <div class="banner" style="margin-top:10px">${I('info', 's')}<span>${T('KPIs are measurable proxies. Sales are not inferred from engagement.', 'شاخص‌ها جایگزین‌های قابل‌اندازه‌گیری‌اند؛ فروش از تعامل استنتاج نمی‌شود.')}</span></div>`, { more: btn('', { icon: 'plus', size: 'sm' }) })}
      ${panel(T('Audience personas', 'پرسوناهای مخاطب'), `<div class="col g10" style="gap:10px">${[
        ['NS', T('Weekend escaper', 'فراری آخر هفته'), T('Office worker, Tehran, 25–38 · wants low-effort nature', 'کارمند تهرانی ۲۵ تا ۳۸ · طبیعت بی‌دردسر'), T('Objection: “Is it safe for beginners?”', 'نگرانی: «برای مبتدی امن است؟»')],
        ['FM', T('Family planner', 'برنامه‌ریز خانواده'), T('Parents with kids 6–12 · Karaj & Tehran', 'والدین با کودک ۶ تا ۱۲ · کرج و تهران'), T('Objection: facilities & food', 'نگرانی: امکانات و غذا')],
      ].map(([a, n, d, o]) => `<div class="row g12" style="align-items:flex-start">${avatar(a, { size: 'sm' })}<div class="grow"><div class="w6 fs13">${n}</div><div class="fs12 muted">${d}</div><div class="fs12 faint">${o}</div></div>${badge(T('Instagram', 'اینستاگرام'), 'out', { icon: 'instagram' })}</div>`).join('')}</div>`, { cls: 'fill', more: viewAll() })}
      </div><div class="col" style="gap:14px;min-height:0">
      ${panel(T('Content pillars', 'ستون‌های محتوا'), `<div class="col g12">${[
        ['forest-cabin', T('Hidden nature spots', 'مکان‌های بکر'), T('Inspire', 'الهام'), 40, 38],
        ['home-studio', T('Trip prep & safety', 'آماده‌سازی و ایمنی'), T('Educate', 'آموزش'), 25, 31],
        ['bazaar-arch', T('Local culture & food', 'فرهنگ و غذای محلی'), T('Connect', 'ارتباط'), 20, 19],
        ['desert-road', T('Behind the tour', 'پشت صحنهٔ تور'), T('Trust', 'اعتماد'), 15, 12],
      ].map(([img, n, intent, target, actual]) => `<div class="row g12">${thumb(img, { w: 64, h: 44 })}<div class="grow col g4"><div class="row"><span class="w6 fs13 grow">${n}</span><span class="fs12 muted">${intent}</span></div><div class="row g8">${progress(actual / 0.5, { w: 150 })}<span class="fs12 num">${T('plan', 'برنامه')} ${N(actual)}% · ${T('target', 'هدف')} ${N(target)}%</span></div></div></div>`).join('')}
      <div class="hr"></div><div class="row fs13"><span class="grow muted">${T('Allocation total', 'جمع تخصیص')}</span><span class="w6">${N('100%')}</span>${badge(T('Balanced', 'متعادل'), 'ok')}</div>
      <div class="row fs13"><span class="grow muted">${T('Frequency', 'تناوب')}</span><span>${T('4 Reels + 2 carousels / week', '۴ ریل + ۲ کاروسل در هفته')}</span></div></div>`, { more: btn(T('Edit', 'ویرایش'), { size: 'sm', kind: 'ghost' }) })}
      ${panel(T('Products & services', 'محصولات و خدمات'), `<div class="list">${[
        [T('Hyrcanian forest weekend', 'آخر هفتهٔ جنگل هیرکانی'), T('2 days · 8–12 people', '۲ روز · ۸ تا ۱۲ نفر'), T('CTA: DM “tour”', 'فراخوان: پیام «تور»'), badge(T('Price valid to 30 Dec', 'معتبر تا ۹ دی'), 'warn')],
        [T('Kavir night-sky trip', 'سفر آسمان شب کویر'), T('1 night · 10 people', '۱ شب · ۱۰ نفر'), T('CTA: link in bio', 'فراخوان: لینک بیو'), badge(T('Facts approved', 'تأییدشده'), 'ok')],
        [T('Qeshm island tour', 'تور جزیرهٔ قشم'), T('Proposed from website', 'پیشنهاد از وب‌سایت'), T('Unknown price', 'قیمت نامشخص'), badge(T('Needs review', 'نیازمند بررسی'), 'acc')],
      ].map(([n, d, c, b]) => `<div class="li"><div class="grow"><div class="w6 fs13">${n}</div><div class="fs12 muted">${d} · ${c}</div></div>${b}</div>`).join('')}</div>`, { cls: 'fill', more: viewAll() })}
      </div>
      <div class="col g14" style="min-height:0;gap:14px">
        ${panel(T('Voice & tone', 'لحن و صدا'), `<div class="col g8"><div class="row g6 wrap">${['Warm', 'Calm', 'Practical', 'No hype'].map((c) => chip(c, { size: 'sm' })).join('')}</div>
          <div class="fs13" style="line-height:1.6;padding:10px 12px;border-inline-start:2px solid var(--line)" dir="rtl">«لازم نیست عجله کنی؛ جنگل منتظرت می‌ماند. فقط کفش راحت بیاور.»</div>
          <div class="row g8 fs12">${I('ban', 'xs')}<span class="muted">${T('Prohibited: “guaranteed weather”, medical claims, competitor names', 'ممنوع: «تضمین هوا»، ادعای پزشکی، نام رقبا')}</span></div></div>`)}
        ${panel(T('Visual kit', 'کیت بصری'), `<div class="col g10" style="gap:10px"><div class="row g6">${['#2F3B2C', '#C08A4B', '#EFE6D6', '#1E2A3A', '#8FA38A'].map((c) => `<span class="swatch" style="background:${c};width:34px;height:34px"></span>`).join('')}<span class="fs12 faint">${T('brand content colours', 'رنگ‌های محتوای برند')}</span></div>
          <div class="row g12 fs13"><span class="w6" style="font-family:Vazirmatn;font-size:18px">آ ب پ</span><span class="muted">Vazirmatn 700 · ${T('subtitle preset “Kooch Calm” v2', 'پیش‌تنظیم زیرنویس «کوچ آرام» v2')}</span></div>
          <div class="row g8">${thumb('desert-road', { w: 48, h: 48 })}${badge(T('Logo · light & dark', 'لوگو · روشن و تیره'), 'out')}${badge(T('Fonts licensed', 'فونت‌ها مجوزدار'), 'ok', { icon: 'badge-check' })}</div></div>`)}
        ${panel(T('Constraints', 'محدودیت‌ها'), `<div class="col g8 fs13"><div class="row">${I('clock', 's')}<span class="grow">${T('Filming time: max 6 h per session', 'زمان فیلمبرداری: حداکثر ۶ ساعت در هر جلسه')}</span></div><div class="row">${I('calendar-x', 's')}<span class="grow">${T('No filming 28–30 Dec · max 2 travel days / month', 'بدون فیلمبرداری ۷ تا ۹ دی · حداکثر ۲ روز سفر')}</span></div><div class="row">${I('wallet', 's')}<span class="grow">${T('Production budget', 'بودجهٔ تولید')}</span><span class="num">${T('18M toman / mo', '۱۸ میلیون تومان در ماه')}</span></div></div>`, { cls: 'fill' })}
      </div>
    </div>`,
  }),
};
// lucide "ban" fallback handled by icon list

// ---------- BRAND-02 Resources & equipment ----------
const eq = (icon, name, cat, caps, avail, o = {}) => `<div class="panel" style="${o.sel ? 'border-color:var(--accentSoft);box-shadow:0 0 0 1px var(--accentSoft)' : ''}"><div class="pb col g8" style="padding:12px 14px"><div class="row g10" style="gap:10px"><span class="agent-ic" style="width:38px;height:38px;color:var(--textSecondary)">${I(icon)}</span><div class="grow"><div class="w6 fs14 ellipsis">${name}</div><div class="fs12 muted">${cat}</div></div>${avail}</div><div class="row g4 wrap">${caps.map((c) => chip(c, { size: 'sm' })).join('')}</div></div></div>`;
const BRAND02 = {
  id: 'BRAND-02', slug: 'Resources-Equipment', name: 'Resources & Equipment', batch: '02',
  spec: {
    workflow: 'Maintain cameras, audio, lighting, crew and linked locations so shot plans and batch filming only use what is actually available.',
    actions: ['Add equipment / crew member', 'Set availability and blocked dates', 'Link location from DIR-02', 'See upcoming usage before removing'],
    states: ['Item booked for conflicting session', 'Unavailable (repair) item', 'Location missing measurements', 'Empty category prompt'],
    minSize: 'Inspector collapses into a drawer below 1280 px.',
  },
  render: () => shell({ nav: 'brand', title: T('Resources & equipment', 'منابع و تجهیزات'), sub: T('Used by shot lists, batch filming and the Agent’s planning', 'مورد استفادهٔ فهرست نما، فیلمبرداری گروهی و دستیار'), searchW: 280,
    actions: btn(T('Add resource', 'افزودن منبع'), { icon: 'plus', kind: 'primary' }), subnav: brandSub(1),
    body: `<div style="display:grid;grid-template-columns:1fr 380px;gap:14px;flex:1;min-height:0"><div class="col g12" style="min-height:0">
      <div class="row">${utabs([{ label: T('Equipment', 'تجهیزات'), c: 11, active: true }, { label: T('Crew', 'گروه'), c: 4 }, { label: T('Locations', 'مکان‌ها'), c: 5 }])}<span class="grow"></span><span class="row g6">${chip(T('All categories', 'همهٔ دسته‌ها'), { dd: true })}${chip(T('Available this week', 'در دسترس این هفته'), { on: true })}</span></div>
      <div class="sect-title">${T('Camera & phones', 'دوربین و تلفن')}</div>
      <div style="display:grid;grid-template-columns:repeat(3,1fr);gap:12px">
        ${eq('camera', 'Sony ZV-E10', T('Mirrorless camera', 'دوربین بدون آینه'), ['4K 30p', T('Vertical', 'عمودی'), T('Flip screen', 'نمایشگر چرخان')], badge(T('Available', 'در دسترس'), 'ok'), { sel: true })}
        ${eq('smartphone', 'iPhone 13', T('Phone · B-camera', 'تلفن · دوربین دوم'), ['4K 60p', T('Gimbal ready', 'سازگار با گیمبال')], badge(T('Available', 'در دسترس'), 'ok'))}
        ${eq('aperture', 'Sigma 16mm f/1.4', T('Lens', 'لنز'), [T('Wide', 'واید'), T('Low light', 'نور کم')], badge(T('Booked Thu', 'رزرو پنجشنبه'), 'warn'))}
      </div>
      <div class="sect-title">${T('Audio & lighting', 'صدا و نور')}</div>
      <div style="display:grid;grid-template-columns:repeat(3,1fr);gap:12px">
        ${eq('mic', 'Rode Wireless GO II', T('Wireless lav ×2', 'میکروفون بی‌سیم ×۲'), [T('2 speakers', '۲ گوینده'), T('Outdoor', 'فضای باز')], badge(T('Available', 'در دسترس'), 'ok'))}
        ${eq('lightbulb', T('Softbox 60 cm', 'سافت‌باکس ۶۰'), T('Key light', 'نور اصلی'), [T('Indoor only', 'فقط داخلی'), '5600K'], badge(T('Available', 'در دسترس'), 'ok'))}
        ${eq('sun', T('Ring light 18″', 'رینگ‌لایت ۱۸'), T('Fill light', 'نور پرکننده'), [T('Desk', 'میز')], badge(T('In repair', 'در تعمیر'), 'err'))}
      </div>
      <div class="sect-title">${T('Crew', 'گروه')}</div>
      <div class="panel"><div class="pb list" style="padding:4px 14px">${[['HA', 'Hassan Anari', T('Host · director', 'مجری · کارگردان'), T('Weekdays after 16:00', 'روزهای کاری بعد از ۱۶')], ['SK', 'Sara Karimi', T('Camera operator · editor', 'فیلمبردار · تدوین'), T('Thu–Fri', 'پنجشنبه و جمعه')], ['RM', 'Reza Moradi', T('Drone (licensed) · guide', 'پهپاد (مجوزدار) · راهنما'), T('Blocked 28–30 Dec', 'مسدود ۷ تا ۹ دی')]].map(([a, n, r, av], i) => `<div class="li">${avatar(a, { size: 'sm' })}<span class="w5 fs13" style="width:150px">${n}</span><span class="muted fs13 grow">${r}</span><span class="fs12 ${i === 2 ? 'warn' : 'muted'}">${av}</span></div>`).join('')}</div></div>
    </div>
    <aside class="insp"><div class="insp-sec"><div class="row g12"><span class="agent-ic" style="width:48px;height:48px;color:var(--text)">${I('camera', 'l')}</span><div class="grow"><div class="w6 fs16">Sony ZV-E10</div><div class="muted fs13">${T('Mirrorless camera · owned', 'دوربین بدون آینه · مالکیت')}</div></div>${iconBtn('ellipsis')}</div></div>
      ${insp(T('Capabilities', 'قابلیت‌ها'), `${frow(T('Max video', 'حداکثر ویدیو'), '<span class="ltr">3840×2160 · 30p</span>')}${frow(T('Vertical', 'عمودی'), T('Yes, native 9:16 crop', 'بله، برش بومی ۹:۱۶'))}${frow(T('Battery', 'باتری'), T('≈ 80 min recording', 'حدود ۸۰ دقیقه ضبط'))}${frow(T('Operator', 'اپراتور'), 'Sara Karimi')}`)}
      ${insp(T('Availability', 'دسترس‌پذیری'), `<div class="row g4">${['S', 'S', 'M', 'T', 'W', 'T', 'F'].map((d, i) => `<div class="col g4" style="flex:1;align-items:center"><span class="fs12 muted">${d}</span><span style="height:26px;width:100%;border-radius:6px;background:${i === 5 ? 'var(--warn-bg)' : 'var(--ok-bg)'}"></span></div>`).join('')}</div><div class="fs12 muted">${T('Thu 10 Dec: booked by batch “Forest weekend”', 'پنجشنبه: رزرو برای گروه «آخر هفتهٔ جنگل»')}</div>`)}
      ${insp(T('Used in', 'استفاده‌شده در'), `<div class="col g8 fs13">${[['forest-cabin', T('Forest Walk · 6 shots', 'پیاده‌روی جنگل · ۶ نما')], ['bazaar-arch', T('Bazaar Story · 4 shots', 'قصهٔ بازار · ۴ نما')]].map(([i, t]) => `<div class="row g8">${thumb(i, { w: 44, h: 30 })}<span class="grow">${t}</span>${I('chevron-right', 'xs')}</div>`).join('')}</div><div class="fs12 faint">${T('Removing an item shows affected shots first.', 'پیش از حذف، نماهای متأثر نمایش داده می‌شوند.')}</div>`)}
    </aside></div>`,
  }),
};

// ---------- BRAND-03 Memory & persona ----------
const BRAND03 = {
  id: 'BRAND-03', slug: 'Memory-Persona', name: 'Memory & Persona', batch: '02',
  spec: {
    workflow: 'Inspect what the Agent remembers about this brand, approve or reject proposals, correct, disable or delete facts, and manage the consented transcript-derived persona.',
    actions: ['Approve / reject proposed memory', 'Edit fact (creates revision)', 'Disable from retrieval', 'Delete / redact (OV-09 confirmation)', 'Toggle transcript persona consent'],
    states: ['Proposed vs approved vs disabled', 'Source = user / website / transcript / inference', 'Deleted facts never retrievable', 'Agent unavailable: memory still viewable and editable'],
    minSize: 'Detail inspector becomes a drawer below 1280 px.',
  },
  render: () => shell({ nav: 'brand', title: T('Memory & persona', 'حافظه و پرسونا'), sub: T('What the Agent may use for Kooch Travel Studio — never shared with other workspaces', 'آنچه دستیار برای این برند استفاده می‌کند'), searchW: 280,
    actions: `${btn(T('Export', 'خروجی'), { icon: 'download', kind: 'ghost' })}${btn(T('Add fact', 'افزودن'), { icon: 'plus' })}`, subnav: brandSub(2),
    body: `<div style="display:grid;grid-template-columns:1fr 400px;gap:14px;flex:1;min-height:0"><div class="col g12" style="min-height:0">
      <div class="panel" style="border-color:var(--accentSoft)"><div class="ph-row">${I('sparkles', 's acc')}<h3>${T('Proposals awaiting review', 'پیشنهادهای منتظر بررسی')}</h3><span class="muted fs13">3</span><span class="more">${btn(T('Review all', 'بررسی همه'), { size: 'sm' })}</span></div><div class="pb list">
        ${[[T('Viewers ask about bathroom access on forest tours', 'بیننده‌ها دربارهٔ سرویس بهداشتی در تور جنگل می‌پرسند'), T('Inferred from 14 inbox threads', 'استنتاج از ۱۴ گفتگو'), 'inbox'], [T('Host often opens with a question to camera', 'مجری معمولاً با پرسش از دوربین شروع می‌کند'), T('Transcript-derived · 9 videos', 'از رونوشت ۹ ویدیو'), 'captions'], [T('New tour: Qeshm island, from 1 Feb 2027', 'تور جدید: قشم، از ۱۲ بهمن'), T('Website · kooch.example.ir/tours', 'وب‌سایت'), 'globe']].map(([t, s, ic]) => `<div class="li">${I(ic, 's faint')}<div class="grow"><div class="fs13 w5">${t}</div><div class="fs12 muted">${s}</div></div>${badge(T('Proposed', 'پیشنهادی'), 'acc')}${btn(T('Reject', 'رد'), { size: 'xs', kind: 'ghost' })}${btn(T('Approve', 'تأیید'), { size: 'xs' })}</div>`).join('')}</div></div>
      <div class="row">${utabs([{ label: T('All facts', 'همه'), c: 46, active: true }, { label: T('Business', 'کسب‌وکار'), c: 12 }, { label: T('Audience', 'مخاطب'), c: 9 }, { label: T('Voice', 'لحن'), c: 11 }, { label: T('Products', 'محصولات'), c: 8 }, { label: T('Disabled', 'غیرفعال'), c: 6 }])}<span class="grow"></span>${input('', { icon: 'search', ph: T('Search memory', 'جستجو در حافظه'), w: 220, size: 'sm', phText: true })}</div>
      <div class="panel" style="flex:1;min-height:0;overflow:hidden"><div class="pb" style="padding:0 6px">${(() => {
        const rows = [
          [T('Tours run Thu–Fri, groups of 8–12', 'تورها پنجشنبه و جمعه، گروه ۸ تا ۱۲ نفر'), T('User', 'کاربر'), 'user', T('Approved', 'تأییدشده'), 'ok', 'r3', true],
          [T('Primary audience: Tehran office workers, 25–38', 'مخاطب اصلی: کارمندان تهرانی ۲۵ تا ۳۸'), T('User', 'کاربر'), 'user', T('Approved', 'تأییدشده'), 'ok', 'r2'],
          [T('Never promise weather or wildlife sightings', 'هرگز وعدهٔ هوا یا دیدن حیات وحش نده'), T('User', 'کاربر'), 'user', T('Approved', 'تأییدشده'), 'ok', 'r1'],
          [T('Licensed guides, 9 years experience', 'راهنمایان مجوزدار، ۹ سال سابقه'), T('Website', 'وب‌سایت'), 'globe', T('Approved', 'تأییدشده'), 'ok', 'r1'],
          [T('Calm, unhurried pacing in Reels', 'ریتم آرام در ریل‌ها'), T('Transcript', 'رونوشت'), 'captions', T('Approved', 'تأییدشده'), 'ok', 'r2'],
          [T('Price from 4.8M toman', 'قیمت از ۴٫۸ میلیون تومان'), T('Website', 'وب‌سایت'), 'globe', T('Disabled · outdated', 'غیرفعال · قدیمی'), '', 'r1'],
        ];
        return `<table class="tbl"><thead><tr><th>${T('Fact', 'واقعیت')}</th><th>${T('Source', 'منبع')}</th><th>${T('Status', 'وضعیت')}</th><th>${T('Rev.', 'نسخه')}</th><th></th></tr></thead><tbody>${rows.map(([f, s, ic, st, k, r, sel]) => `<tr class="${sel ? 'sel' : ''}"><td class="w5">${f}</td><td><span class="row g6 muted">${I(ic, 'xs')}${s}</span></td><td>${badge(st, k || 'dis')}</td><td class="ltr faint">${r}</td><td>${I('ellipsis-vertical', 's faint')}</td></tr>`).join('')}</tbody></table>`;
      })()}</div></div>
    </div>
    <aside class="insp">
      <div class="insp-sec"><div class="row">${badge(T('Approved', 'تأییدشده'), 'ok')}<span class="grow"></span>${iconBtn('pencil', { size: 's' })}${iconBtn('eye-off', { size: 's' })}${iconBtn('trash-2', { size: 's' })}</div><div class="w6 fs16">${T('Tours run Thu–Fri, groups of 8–12', 'تورها پنجشنبه و جمعه، گروه ۸ تا ۱۲ نفر')}</div></div>
      ${insp(T('Provenance', 'منشأ'), `${frow(T('Source', 'منبع'), `${I('user', 'xs')} ${T('Stated by Hassan Anari', 'اعلام‌شده توسط حسن انصاری')}`)}${frow(T('Type', 'نوع'), T('Fact (not inference)', 'واقعیت (نه استنتاج)'))}${frow(T('Approved', 'تأیید'), '2 Dec 2026 · Owner')}${frow(T('Scope', 'دامنه'), T('This workspace only', 'فقط همین فضای کار'))}`)}
      ${insp(T('Revisions', 'نسخه‌ها'), `<div class="col g8 fs13">${[['r3', T('Group size 8–12 (was 10–14)', 'اندازهٔ گروه ۸ تا ۱۲'), '2 Dec'], ['r2', T('Added Friday tours', 'افزودن تور جمعه'), '14 Nov'], ['r1', T('Created during onboarding', 'ایجاد در راه‌اندازی'), '1 Oct']].map(([r, t, d], i) => `<div class="row g8"><span class="dot ${i === 0 ? 'acc' : ''}"></span><span class="ltr faint" style="width:22px">${r}</span><span class="grow">${t}</span><span class="faint fs12">${d}</span></div>`).join('')}</div>`)}
      ${insp(T('Recently retrieved by Agent', 'بازیابی اخیر توسط دستیار'), `<div class="col g6 fs13"><div class="row g8">${I('list-todo', 'xs')}<span class="grow">${T('December plan proposal', 'پیشنهاد برنامهٔ آذر')}</span><span class="faint fs12">${T('today', 'امروز')}</span></div><div class="row g8">${I('file-text', 'xs')}<span class="grow">${T('Script “Forest Walk” v3', 'فیلمنامهٔ «پیاده‌روی جنگل»')}</span><span class="faint fs12">${T('5 Dec', '۱۴ آذر')}</span></div></div>`)}
      ${insp(T('Transcript-derived persona', 'پرسونای برگرفته از رونوشت'), `<div class="row fs13"><span class="grow">${T('Allow deriving style from my transcripts', 'اجازهٔ استخراج سبک از رونوشت‌ها')}</span>${toggle(true)}</div><div class="fs12 muted">${T('Consent given 10 Nov 2026 · 9 transcripts analysed locally · proposals only', 'رضایت ۱۹ آبان ۱۴۰۵ · ۹ رونوشت · فقط پیشنهاد')}</div>${btn(T('Delete derived persona', 'حذف پرسونای مشتق'), { size: 'sm', kind: 'danger', icon: 'trash-2' })}`)}
    </aside></div>`,
  }),
};

// ---------- BRAND-04 Team & approvals ----------
const BRAND04 = {
  id: 'BRAND-04', slug: 'Team-Approvals', name: 'Team & Approvals', batch: '02',
  spec: {
    workflow: 'Invite members, assign roles, define which actions need approval (publish, schedule changes, automation activation) and review audit history.',
    actions: ['Invite member', 'Change role', 'Revoke access', 'Edit approval policy', 'Filter audit log'],
    states: ['Pending invitation with expiry', 'Seat limit reached', 'Own role cannot be removed', 'Policy change itself requires Owner'],
    minSize: 'Policy column moves below the member table under 1280 px.',
  },
  render: () => shell({ nav: 'brand', title: T('Team & approvals', 'تیم و تأییدها'), sub: T('4 of 5 seats used · roles are enforced by the server', '۴ از ۵ صندلی'), searchW: 280,
    actions: btn(T('Invite member', 'دعوت عضو'), { icon: 'user-plus', kind: 'primary' }), subnav: brandSub(3),
    body: `<div style="display:grid;grid-template-columns:1fr 440px;gap:14px;flex:1;min-height:0"><div class="col g14" style="gap:14px;min-height:0">
      ${panel(T('Members', 'اعضا'), table([T('Member', 'عضو'), T('Role', 'نقش'), T('Assigned', 'واگذارشده'), T('Last active', 'آخرین فعالیت'), ''], [
        [`<span class="row g8">${avatar('HA', { size: 'sm' })}<span><div class="w5">Hassan Anari</div><div class="fs12 muted ltr">hassan.anari@example.com</div></span></span>`, badge(T('Owner', 'مالک'), 'acc'), T('12 items', '۱۲ مورد'), T('Now', 'اکنون'), ''],
        [`<span class="row g8">${avatar('SK', { size: 'sm' })}<span><div class="w5">Sara Karimi</div><div class="fs12 muted ltr">sara.k@example.com</div></span></span>`, select(T('Reviewer', 'بازبین'), { size: 'sm', w: 130 }), T('5 items', '۵ مورد'), T('2 h ago', '۲ ساعت پیش'), I('ellipsis-vertical', 's faint')],
        [`<span class="row g8">${avatar('RM', { size: 'sm' })}<span><div class="w5">Reza Moradi</div><div class="fs12 muted ltr">reza.m@example.com</div></span></span>`, select(T('Contributor', 'مشارکت‌کننده'), { size: 'sm', w: 130 }), T('3 items', '۳ مورد'), T('Yesterday', 'دیروز'), I('ellipsis-vertical', 's faint')],
        [`<span class="row g8">${avatar('NY', { size: 'sm' })}<span><div class="w5">Niloufar Yazdi</div><div class="fs12 muted ltr">niloufar@example.com</div></span></span>`, select(T('Editor', 'ویرایشگر'), { size: 'sm', w: 130 }), '—', `${badge(T('Invite pending · expires 12 Dec', 'دعوت در انتظار · انقضا ۲۱ آذر'), 'warn')}`, `<span class="row g6">${btn(T('Resend', 'ارسال مجدد'), { size: 'xs', kind: 'ghost' })}${btn(T('Revoke', 'لغو'), { size: 'xs', kind: 'danger' })}</span>`],
      ]))}
      ${panel(T('Audit log', 'گزارش ممیزی'), `<div class="list">${[
        ['badge-check', 'Sara Karimi', T('approved publication of “Forest Walk” r7 (digest 4f2a…)', 'انتشار «پیاده‌روی جنگل» r7 را تأیید کرد'), T('Today 11:20', 'امروز ۱۱:۲۰')],
        ['circle-x', 'Sara Karimi', T('requested changes on caption for “Bazaar Story”', 'برای کپشن «قصهٔ بازار» تغییر خواست'), T('Today 10:05', 'امروز ۱۰:۰۵')],
        ['user-check', 'Hassan Anari', T('assigned Reza Moradi to “Desert Road” shot list', 'رضا مرادی را به فهرست نمای «جادهٔ کویر» واگذار کرد'), T('Yesterday', 'دیروز')],
        ['shield-alert', 'Reza Moradi', T('tried to schedule “Coast Shorts” — blocked: approval required', 'تلاش برای زمان‌بندی — مسدود: نیاز به تأیید'), T('Yesterday', 'دیروز')],
      ].map(([ic, who, what, when]) => `<div class="li">${I(ic, 's faint')}<span class="fs13 grow"><b class="w6">${who}</b> ${what}</span><span class="fs12 faint">${when}</span></div>`).join('')}</div>`, { more: `${chip(T('All actions', 'همهٔ اقدامات'), { dd: true, size: 'sm' })}${btn(T('Export', 'خروجی'), { size: 'sm', kind: 'ghost', icon: 'download' })}` })}
    </div>
    <aside class="insp">
      <div class="insp-sec"><div class="insp-h"><span>${T('Approval policy', 'سیاست تأیید')}</span>${badge(T('Owner can edit', 'فقط مالک'), 'out', { icon: 'lock' })}</div><div class="fs13 muted">${T('Approvals are bound to the exact revision digest. Any later edit requires re-approval.', 'تأییدها به نسخهٔ دقیق وابسته‌اند؛ هر ویرایش بعدی تأیید دوباره می‌خواهد.')}</div></div>
      ${insp(T('Requires approval', 'نیازمند تأیید'), [[T('Publish or schedule a post', 'انتشار یا زمان‌بندی پست'), true, T('Reviewer or Owner', 'بازبین یا مالک')], [T('Major schedule change by Agent', 'تغییر عمدهٔ برنامه توسط دستیار'), true, T('Owner', 'مالک')], [T('Activate automation rule version', 'فعال‌سازی نسخهٔ قانون'), true, T('Owner', 'مالک')], [T('Send AI-drafted inbox reply', 'ارسال پاسخ پیش‌نویس هوش مصنوعی'), true, T('Assignee', 'مسئول')], [T('Delete content or media', 'حذف محتوا یا رسانه'), true, T('Owner', 'مالک')], [T('Edit brand strategy', 'ویرایش راهبرد برند'), false, '—']].map(([t, on, who]) => `<div class="row g10" style="gap:10px"><div class="grow"><div class="fs13">${t}</div><div class="fs12 faint">${who}</div></div>${toggle(on)}</div>`).join(''), { right: '' })}
      ${insp(T('Role capabilities', 'قابلیت نقش‌ها'), `<table class="tbl" style="font-size:12.5px"><thead><tr><th></th><th>${T('Owner', 'مالک')}</th><th>${T('Rev.', 'بازبین')}</th><th>${T('Editor', 'ویرایش')}</th><th>${T('Contrib.', 'مشارکت')}</th></tr></thead><tbody>${[[T('Publish', 'انتشار'), 1, 1, 0, 0], [T('Approve', 'تأیید'), 1, 1, 0, 0], [T('Edit content', 'ویرایش'), 1, 1, 1, 1], [T('Manage team', 'مدیریت تیم'), 1, 0, 0, 0]].map(([n, ...v]) => `<tr><td>${n}</td>${v.map((x) => `<td>${x ? I('check', 'xs ok') : I('minus', 'xs faint')}</td>`).join('')}</tr>`).join('')}</tbody></table>`)}
    </aside></div>`,
  }),
};

export default [AUTH01, AUTH02, AUTH03, AUTH04, BRAND01, BRAND02, BRAND03, BRAND04];
