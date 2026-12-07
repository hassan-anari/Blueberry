# Source of the application-wide navigation & routing matrix (design contract, not implemented routing).
# Regenerate NAVIGATION_ROUTING.md/.json: python3 docs/design/navigation/routes.py
import json, pathlib, re, html
HERE = pathlib.Path(__file__).resolve().parent
C = {"ws": "workspace", "cnt": "content ID", "rev": "revision", "scn": "scene ID", "sp": "subtitle project ID", "asset": "asset ID + media revision (hash)"}
# id: (route, module, entry points, outbound destinations, required context, shared overlays, active sidebar, secondary tab)
R = {
 "AUTH-01": ("auth", "Access", ["App start (signed out)", "Sign out", "Session expired (AUTH-02)"], ["AUTH-02 recovery", "AUTH-03 workspaces", "HOME-01 (continue local, signed-out)"], "none", ["OV-07"], "— (signed-out shell, no sidebar)", "—"),
 "AUTH-02": ("auth/recovery", "Access", ["AUTH-01 Forgot password", "Session expired notice"], ["AUTH-01", "AUTH-03"], "account (email/session)", ["OV-07"], "— (signed-out shell)", "—"),
 "AUTH-03": ("workspaces", "Access", ["AUTH-01 after sign-in", "OV-02 workspace switch → Manage"], ["HOME-01 (selected workspace)", "AUTH-04 (new workspace)"], "account", ["OV-07"], "— (pre-workspace shell)", "—"),
 "AUTH-04": ("onboarding", "Access", ["AUTH-03 Create workspace", "HOME-01 empty-workspace checklist"], ["HOME-01 on finish", "BRAND-01 (review profile)"], "ws (new)", ["OV-04", "OV-06"], "— (setup shell)", "Step rail"),
 "HOME-01": ("home", "Overview", ["Sidebar Overview", "AUTH-03 workspace chosen", "AUTH-04 finish", "Logo / Home key", "Back from any module root"], ["SUB-02 subtitles/:id (continue card)", "DIR-01 director/:id/script (continue card)", "PLAN-05 work/batches (filming today)", "PLAN-02 work/calendar (week)", "PLAN-01 work/board?stage= (pipeline row)", "PLAN-03 work/plan (December plan)", "PLAN-04 work/content/new (New content)", "ANL-01 analytics", "ANL-02 analytics/content/:id", "SOC-01 social/accounts (reconnect)", "SOC-02 publish → OV-11 (unknown outcome)", "OV-04 approval (attention row)", "OV-06 relink (missing file)", "OV-01 Agent dock / AGENT-01", "OV-03 Job center"], "ws", ["OV-01", "OV-02", "OV-03", "OV-04", "OV-06", "OV-11"], "Overview", "—"),
 "PLAN-01": ("work/board", "Planning", ["Sidebar Content Board", "HOME-01 pipeline / Content board link", "PLAN-04 Back"], ["PLAN-04 work/content/:id", "PLAN-02/03/05 via planning tabs", "OV-09 archive/delete"], "ws (+ stage/pillar filter)", ["OV-01", "OV-02", "OV-04", "OV-09"], "Content Board", "Board"),
 "PLAN-02": ("work/calendar", "Planning", ["Sidebar Calendar", "HOME-01 This week / Open calendar"], ["PLAN-04 (event)", "SOC-03 publish/:id (publication event)", "PLAN-05 (filming event)", "PLAN-03"], "ws + date range + timezone", ["OV-01", "OV-04"], "Calendar", "Calendar"),
 "PLAN-03": ("work/plan", "Planning", ["Planning tab Plan", "HOME-01 Review plan", "AGENT-01 plan proposal"], ["PLAN-02 after apply", "OV-04 diff/approve proposal"], "ws + plan revision (pN)", ["OV-01", "OV-04"], "Calendar", "Plan"),
 "PLAN-04": ("work/content/:id", "Planning", ["PLAN-01 card", "PLAN-02 event", "HOME-01 New content", "OV-02 search result"], ["DIR-01 director/:id/script", "SUB-02 subtitles/:id (bound project)", "SOC-03 publish/:id", "MEDIA-02 media/:asset", "DISC-03 discovery/ref/:id", "ANL-02 after publish"], "cnt + content revision", ["OV-01", "OV-04", "OV-06", "OV-09"], "Content Board", "Board (detail — breadcrumb, no tab strip)"),
 "PLAN-05": ("work/batches", "Planning", ["Planning tab Batch filming", "HOME-01 Filming today"], ["DIR-04 director/:id/shots (per item)", "DIR-05 teleprompter", "DIR-02 location"], "ws + batch ID", ["OV-01"], "Calendar", "Batch filming"),
 "BRAND-01": ("brand/profile", "Brand", ["Sidebar Brand", "AUTH-04 finish → review"], ["BRAND-02/03/04 via tabs", "OV-04 profile changes"], "ws + brand profile revision", ["OV-01", "OV-04"], "Brand", "Profile"),
 "BRAND-02": ("brand/resources", "Brand", ["Brand tab Resources", "DIR-03 Device selector → Manage"], ["DIR-02 locations", "OV-06 import"], "ws", ["OV-06"], "Brand", "Resources"),
 "BRAND-03": ("brand/memory", "Brand", ["Brand tab Memory", "OV-01 'why this suggestion'"], ["OV-04 memory change approval", "OV-09 forget"], "ws", ["OV-01", "OV-04", "OV-09"], "Brand", "Memory"),
 "BRAND-04": ("brand/team", "Brand", ["Brand tab Team", "OV-04 'who approves'"], ["OV-04"], "ws", ["OV-04"], "Brand", "Team"),
 "DISC-01": ("discovery", "Discovery", ["Sidebar Discovery"], ["DISC-03 discovery/ref/:id", "DISC-02", "OV-07 (public search unavailable, G01)"], "ws + query", ["OV-01", "OV-06", "OV-07"], "Discovery", "Research"),
 "DISC-02": ("discovery/saved", "Discovery", ["Discovery tab Inspiration"], ["DISC-03"], "ws", ["OV-06"], "Discovery", "Inspiration library"),
 "DISC-03": ("discovery/ref/:id", "Discovery", ["DISC-01/02 item", "PLAN-04 reference chip"], ["PLAN-04 (create/attach content)", "DIR-01 (brief → script)"], "reference ID", ["OV-01", "OV-04"], "Discovery", "—"),
 "AGENT-01": ("agent", "Agent", ["Sidebar AI Agent", "OV-01 Expand", "HOME-01 Ask Agent"], ["Any proposal's target route (same ID)", "OV-04 approve"], "ws + conversation ID (+ attached object IDs)", ["OV-04", "OV-03"], "AI Agent", "—"),
 "DIR-01": ("director/:id/script", "Director Studio", ["Sidebar Director Studio (last project)", "PLAN-04 Open Director", "HOME-01 continue", "DISC-03 brief"], ["DIR-03 director/:id/scene/:scene (scene row)", "DIR-04 shots", "DIR-05 teleprompter", "DIR-02 locations", "OV-04 script approval"], "cnt (= Director project key) + script rev (vN)", ["OV-01", "OV-04", "OV-05"], "Director Studio", "Script"),
 "DIR-02": ("director/locations", "Director Studio", ["Director tab Locations", "BRAND-02"], ["DIR-03 (place scene at location)", "OV-06 import photos with consent"], "ws (+ return cnt/scn)", ["OV-06"], "Director Studio", "Locations"),
 "DIR-03": ("director/:id/scene/:scene", "Director Studio", ["Director tab Scene editor (last scene)", "DIR-01 scene row", "DIR-04 shot → Edit scene", "Prev/next scene"], ["DIR-01 script (same cnt, script rev)", "DIR-04 shots?scene=:scene", "DIR-05 teleprompter", "DIR-02 locations (return to scene)", "OV-04 scene revision approval", "OV-05 asset/engine pack"], "cnt + scn + scene rev (sN) + linked script rev", ["OV-01", "OV-03", "OV-04", "OV-05", "OV-06"], "Director Studio", "Scene editor"),
 "DIR-04": ("director/:id/shots", "Director Studio", ["Director tab Shot list", "DIR-03 Set still / Shots", "PLAN-05 item"], ["DIR-03 (shot's scene)", "DIR-05", "MEDIA-01 (takes)"], "cnt (+ scn filter)", ["OV-01", "OV-04"], "Director Studio", "Shot list"),
 "DIR-05": ("director/:id/teleprompter", "Director Studio (focus mode)", ["Director tab Teleprompter", "PLAN-05"], ["Exit → previous Director tab (same cnt)"], "cnt + script rev", [], "— (full-screen focus mode; sidebar hidden)", "Teleprompter"),
 "MEDIA-01": ("media", "Media", ["Sidebar Media Library"], ["MEDIA-02 media/:asset", "OV-06 import/relink"], "ws (+ cnt filter)", ["OV-06", "OV-09", "OV-03"], "Media Library", "All"),
 "MEDIA-02": ("media/:asset", "Media", ["MEDIA-01 item", "PLAN-04 asset", "SUB-01 source preview"], ["SUB-02 (new/bound subtitle project for this asset)", "PLAN-04 (linked content)"], "asset ID + media revision", ["OV-06", "OV-10"], "Media Library", "—"),
 "SUB-01": ("subtitles", "Subtitle Studio", ["Sidebar Subtitle Studio", "Subtitle tab Projects"], ["SUB-02 subtitles/:id (existing)", "OV-06 → OV-10 → SUB-02 (standalone import, no planning/Director required)"], "ws", ["OV-06", "OV-10", "OV-05"], "Subtitle Studio", "Projects"),
 "SUB-02": ("subtitles/:id", "Subtitle Studio", ["SUB-01 project", "PLAN-04 Open subtitles", "HOME-01 continue", "MEDIA-02", "SUB-04 Back to Studio"], ["SUB-04 subtitles/:id/export?rev=&media=", "Template drawer (?panel=templates → OV-08 detail; no route change)", "SUB-03 templates (full catalog, returns to subtitles/:id)", "OV-10 re-transcribe", "OV-05 semantic model", "OV-06 relink"], "sp (bound to cnt or standalone) + transcript rev (rN) + media rev", ["OV-01", "OV-03", "OV-05", "OV-06", "OV-08", "OV-10"], "Subtitle Studio", "Studio"),
 "SUB-03": ("templates", "Templates (utility)", ["Sidebar Templates", "SUB-02 Browse all templates (return link)"], ["OV-08 detail", "SUB-02 Apply (when opened from a project)"], "ws (+ return sp)", ["OV-08", "OV-05"], "Templates", "—"),
 "SUB-04": ("subtitles/:id/export", "Subtitle Studio", ["SUB-02 Export", "Subtitle tab Export"], ["SUB-02 Back to Studio (same rev)", "SOC-03 publish/:id (attach final export)", "MEDIA-01 (exported file)"], "sp + transcript rev + media rev (exact)", ["OV-03", "OV-05"], "Subtitle Studio", "Export"),
 "SOC-01": ("social/accounts", "Publishing", ["Publishing tab Connections", "HOME-01 Reconnect", "OV-07"], ["Instagram OAuth (external, approved scopes)", "SOC-02"], "ws", ["OV-07"], "Publishing", "Connections"),
 "SOC-02": ("publish", "Publishing", ["Sidebar Publishing", "Publishing tab Queue"], ["SOC-03 publish/:id", "OV-11 delivery details", "OV-04 approval"], "ws + date range", ["OV-04", "OV-11", "OV-07"], "Publishing", "Queue"),
 "SOC-03": ("publish/:id", "Publishing", ["SOC-02 item", "PLAN-04 Publish", "PLAN-02 publication event", "SUB-04 Send to composer"], ["SUB-04 (change export)", "OV-04 Request approval", "OV-11 readiness", "Manual export & copy caption (fallback)", "SOC-02 after Schedule"], "cnt + post ID + export rev (hash) + caption rev", ["OV-01", "OV-04", "OV-07", "OV-11"], "Publishing", "Composer (detail — breadcrumb, no tab strip)"),
 "AUTO-01": ("automation", "Automation", ["Sidebar Automation"], ["AUTO-02 automation/:rule", "AUTO-03/04/05 via tabs"], "ws", ["OV-07", "OV-09"], "Automation", "Rules"),
 "AUTO-02": ("automation/:rule", "Automation", ["AUTO-01 rule", "New rule"], ["AUTO-03 (response)", "AUTO-05 (audit)", "OV-04 activate"], "rule ID + rule rev", ["OV-04", "OV-07"], "Automation", "Rules (detail — breadcrumb, no tab strip)"),
 "AUTO-03": ("automation/responses", "Automation", ["Automation tab Responses", "AUTO-02 node"], ["AUTO-02 (used by)"], "ws", ["OV-04"], "Automation", "Responses"),
 "AUTO-04": ("automation/forms", "Automation", ["Automation tab Forms & leads"], ["INBOX-01 (lead thread)"], "ws", ["OV-09"], "Automation", "Forms & leads"),
 "AUTO-05": ("automation/audit", "Automation", ["Automation tab Delivery audit", "AUTO-02"], ["INBOX-01 thread", "AUTO-02 rule"], "ws + rule filter", ["OV-07"], "Automation", "Delivery audit"),
 "INBOX-01": ("inbox", "Inbox", ["Sidebar Inbox"], ["AUTO-02 (rule that replied)", "PLAN-04 (linked content)"], "ws + thread ID", ["OV-01", "OV-07"], "Inbox", "—"),
 "ANL-01": ("analytics", "Analytics", ["Sidebar Analytics", "HOME-01 Last 7 days"], ["ANL-02 analytics/content/:id", "ANL-03"], "ws + period", ["OV-07"], "Analytics", "Overview"),
 "ANL-02": ("analytics/content/:id", "Analytics", ["ANL-01 row", "HOME-01 recently published", "PLAN-04 (published)"], ["PLAN-04 (same cnt)", "ANL-03 (experiment)"], "cnt + post ID", ["OV-07"], "Analytics", "Content insights"),
 "ANL-03": ("analytics/review", "Analytics", ["Analytics tab Review"], ["PLAN-03 (apply learning → plan proposal)", "OV-04"], "ws + period", ["OV-04"], "Analytics", "Review & experiments"),
 "SET-01": ("settings/general", "Settings", ["Sidebar Settings"], ["SET-02..05 via settings nav"], "ws + app", ["OV-09"], "Settings", "General & appearance"),
 "SET-02": ("settings/packages", "Settings", ["Sidebar Packages (alias of the same route)", "Settings nav Packages", "OV-05 Manage packages"], ["OV-05 install", "OV-03 downloads"], "app", ["OV-05", "OV-03", "OV-09"], "Packages", "Packages & resources"),
 "SET-03": ("settings/storage", "Settings", ["Settings nav Storage"], ["OV-09 recover", "OV-06 relink"], "app + ws", ["OV-09"], "Settings", "Storage, sync & recovery"),
 "SET-04": ("settings/account", "Settings", ["Settings nav Account", "Account menu"], ["WEB-02 billing portal (external browser)", "OV-09 delete account"], "account", ["OV-09"], "Settings", "Account, privacy & support"),
 "SET-05": ("settings/diagnostics", "Settings", ["Settings nav Updates", "OV-03 update staged"], ["OV-03"], "app", ["OV-03"], "Settings", "Updates & diagnostics"),
}
OV = {
 "OV-01": ("Agent dock: Ask Agent / dock button on any shell screen; context = current route's object IDs", "Close returns focus; Expand → AGENT-01 with same conversation"),
 "OV-02": ("Ctrl K / search field on any shell screen", "Result → that item's canonical route; workspace switch → HOME-01 of chosen workspace"),
 "OV-03": ("Jobs icon in top bar; job notifications", "Job → its source route (same IDs)"),
 "OV-04": ("Approve / Submit / conflict on any revisioned object", "Approve or reject the exact revision digest; stays on caller route"),
 "OV-05": ("Entering a feature whose optional pack is missing; Install buttons", "Install job → OV-03; returns to caller when ready; never auto-downloads"),
 "OV-06": ("Import / Relink / photo consent", "Back to caller with new asset IDs"),
 "OV-07": ("Unavailable capability, offline, reconnect", "SOC-01 reconnect or stay"),
 "OV-08": ("Template card or SUB-02 template drawer", "Apply/pin to current subtitle project; no route change"),
 "OV-09": ("Delete / archive / restore actions", "Recover first; stays on caller (or parent list after delete)"),
 "OV-10": ("SUB-01 new project, SUB-02 Re-transcribe, MEDIA-02", "SUB-02 subtitles/:id with new transcript rev"),
 "OV-11": ("SOC-02/SOC-03 readiness or delivery row; HOME-01 unknown outcome", "Stays on publish route; manual fallback export"),
}
EXT = {"WEB-01": "Public site (browser) — download Core from approved GitHub Release; not in desktop shell (deferred)",
       "WEB-02": "Account/billing portal (browser) — opened from SET-04; deferred",
       "OPS-01": "Operator console — separate role-scoped app; deferred",
       "OPS-02": "Template Factory — internal; deferred"}
DIS = {"FUT-EDITOR": "Sidebar 'Video Editor · V2' — disabled, not focusable as a route; tooltip only",
       "FUT-PLATFORMS": "YouTube/TikTok entries in SOC-01 — disabled cards, no route"}
SIDEBAR = ["Overview→home", "AI Agent→agent", "Brand→brand/profile", "Discovery→discovery", "Content Board→work/board", "Calendar→work/calendar", "Director Studio→director/:last/script (or chooser)", "Media Library→media", "Subtitle Studio→subtitles", "Video Editor V2 (disabled)", "Publishing→publish", "Automation→automation", "Inbox→inbox", "Analytics→analytics", "Templates→templates", "Packages→settings/packages", "Settings→settings/general"]

def validate(out_dir):
    """Compare the matrix's active sidebar state with the built prototype HTML (en-dark)."""
    res = []
    for sid, r in R.items():
        f = next(out_dir.glob(f"en-dark/{sid}-*.html"), None)
        if not f: res.append((sid, "no html", r[6], "")); continue
        s = f.read_text()
        m = re.search(r'class="sb-item active"[^>]*title="([^"]+)"', s)
        actual = html.unescape(m.group(1)) if m else "—"
        exp = r[6].split(" (")[0]
        res.append((sid, "OK" if actual == exp or (exp == "—" and actual == "—") else "MISMATCH", exp, actual))
    return res

if __name__ == "__main__":
    out = HERE.parent / "prototype" / "out"
    val = validate(out) if out.exists() else []
    rows = [dict(id=k, route=v[0], module=v[1], entry_points=v[2], outbound=v[3], context=v[4], overlays=v[5], active_sidebar=v[6], secondary_tab=v[7]) for k, v in R.items()]
    (HERE / "NAVIGATION_ROUTING.json").write_text(json.dumps({"status": "DESIGN CONTRACT — not implemented routing", "screens": rows, "overlays": OV, "external": EXT, "disabled": DIS, "sidebar": SIDEBAR, "prototype_check": [dict(id=a, result=b, expected=c, actual=d) for a, b, c, d in val]}, ensure_ascii=False, indent=1))
    md = ["# Navigation and routing matrix", "", "> **Design contract, not implemented routing.** The HTML prototype is static: each screen is rendered independently and controls carry no executable navigation (HOME-01 carries `data-to` annotations only). What *is* verified automatically is each screen's rendered sidebar active state against this matrix (section 5). Routes are the canonical routes from `SCREEN_INVENTORY.json`; none are added or duplicated.", "",
          "## 1. Rules", "",
          "- **One route per function.** The Subtitle module's *Templates* tab opens the project-scoped template drawer inside `subtitles/:id` (`?panel=templates`, OV-08 detail) — it is not a second catalog route. The global catalog is only `templates` (sidebar *Templates*). Sidebar *Packages* is an alias entry for the single route `settings/packages`.",
          "- **Back** returns to the previous route in the in-app history with its context IDs; when history is empty it goes to the module root (e.g. `director/:id/script`, `subtitles`, `publish`), then `home`. Overlays close before Back navigates.",
          "- **Context preservation.** Cross-module links carry the canonical content ID (`cnt`); editors also carry their revision. Opening an older approved revision is read-only; editing creates the next draft revision.",
          "- **Planning tabs** (Board · Calendar · Plan · Batch filming) are one module: sidebar shows *Content Board* for board/content detail and *Calendar* for calendar, plan and batches.",
          "- **Focus modes** (DIR-05 Teleprompter) hide the sidebar; Esc/Exit returns to the Director tab it came from.",
          "- **Disabled capabilities** (Video Editor V2, YouTube/TikTok, unverified Instagram features) are visible but never navigable and never look active.",
          "- **RTL** mirrors sidebar, tabs, breadcrumbs and Back/forward chevrons; timeline/flow/3D axes do not mirror.", "",
          "## 2. Director Studio identity contract", "",
          "| Route | Carries | Notes |", "|---|---|---|",
          "| `director/:id/script` | `:id` = content ID (Director project key; no separate project), script rev `vN` | Scene rows open `scene/:scene` with the script rev they were written against |",
          "| `director/:id/scene/:scene` | content ID, scene ID, scene rev `sN` (draft or approved), linked script rev | Prev/next scene keeps `:id`; Save creates `sN+1`; approval locks the digest (OV-04) |",
          "| `director/:id/shots?scene=:scene` | content ID, scene filter, shot ↔ scene rev links | *Set still* in DIR-03 writes to the shot linked to the current scene rev |",
          "| `director/:id/teleprompter` | content ID, approved script rev | Exit returns to the originating tab |",
          "| `director/locations?return=:id/:scene` | workspace; optional return target | Choosing a location returns to the same scene |", "",
          "## 3. Subtitle Studio identity contract", "",
          "| Route | Carries | Notes |", "|---|---|---|",
          "| `subtitles` | workspace | Standalone import (OV-06 → OV-10) creates a subtitle project without content/plan/Director |",
          "| `subtitles/:id` | subtitle project ID (bound to a content ID, or standalone), transcript rev `rN`, media rev (hash) | Template drawer, re-transcribe and installs are overlays; editor state stays |",
          "| `subtitles/:id/export?rev=rN&media=<hash>` | exact transcript + media revision | Back returns to Studio at the same rev; final export can be attached in SOC-03 |", "",
          "## 4. Desktop screens", "",
          "| Screen ID | Canonical route | Parent module | Entry points | Outbound destinations | Required context | Shared overlays | Active navigation state |", "|---|---|---|---|---|---|---|---|"]
    for r in rows:
        md.append(f"| {r['id']} | `{r['route']}` | {r['module']} | {'; '.join(r['entry_points'])} | {'; '.join(r['outbound'])} | {r['context']} | {', '.join(r['overlays']) or '—'} | {r['active_sidebar']} · tab: {r['secondary_tab']} |")
    md += ["", "### Shared overlays", "", "| Overlay | Invoked from | Exit / result |", "|---|---|---|"] + [f"| {k} | {a} | {b} |" for k, (a, b) in OV.items()]
    md += ["", "### External (deferred) and disabled", ""] + [f"- **{k}** — {v}" for k, v in {**EXT, **DIS}.items()]
    md += ["", "### Sidebar order", "", " · ".join(SIDEBAR), "", "## 5. Prototype check (sidebar active state, EN Dark)", "", f"{sum(1 for v in val if v[1] == 'OK')}/{len(val)} screens match.", "", "| Screen | Result | Expected | Rendered |", "|---|---|---|---|"] + [f"| {a} | {b} | {c} | {d} |" for a, b, c, d in val]
    md += ["", "Overlays (OV-*) render over a host screen whose sidebar state is the host's; external surfaces have no desktop shell.", ""]
    (HERE / "NAVIGATION_ROUTING.md").write_text("\n".join(md))
    print("rows", len(rows), "check", sum(1 for v in val if v[1] == 'OK'), "/", len(val), [v for v in val if v[1] != 'OK'])
