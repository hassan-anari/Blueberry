"""Monthly operating cost model (G13). Deterministic; no network.

Every price is a PRICING-BASED ESTIMATE from official pages retrieved 2026-12-04
(see docs/phase01/agent-c/evidence/*). Usage volumes and sizing are ASSUMPTIONS.
The only MEASURED inputs are prompt sizes from evidence/context_measurements.json
(heuristic token estimate of fixture prompts), used to sanity-check per-call figures.

Formulas
  ai_cost_user = sum_task calls(task, profile) * retry_factor *
                 (in_tok(task) * price_in(tier(task)) + out_tok(task) * price_out(tier(task))) / 1e6
  ai_cost_total = ai_cost_user * active_users
  infra_cost   = sum(component prices for size bucket)  (EUR converted at ECB rate)
  total        = ai_cost_total + infra_cost
"""
from __future__ import annotations

import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
EUR_USD = 1.0827          # ECB reference rate 2026-12-03 (eurofxref-daily.xml)
TOMAN_PER_USD = 294_050   # Tehran free market 2026-12-04 (TGJU-based reports; volatile)
RETRY_FACTOR = 1.15       # assumption: 15% extra calls for schema-invalid retries/regenerations

# USD per 1M tokens (input, output) — official list prices retrieved 2026-12-04
PRICES = {
    "economy": (0.10, 0.50, "Claude Haiku 5.5 (<=100k prompt) / OpenAI gpt-6-luna list price"),
    "efficient": (1.00, 5.00, "OpenAI gpt-6.1-terra standard list price"),
    "mid": (2.00, 10.00, "OpenAI gpt-6.2-sol / Claude Sonnet 5.5 list price"),
    "mid_batch": (1.00, 5.00, "mid tier with documented 50% Batch discount"),
}

# Planning token figures per call (assumption ~4-7x the measured fixture prompts, to cover
# JSON schema, system policy, larger real brand memory, history and references).
TASKS = {  # task: (input_tokens, output_tokens, routed_tier)
    "ideas":     (4000, 1500, "economy"),
    "script":    (4500, 1200, "efficient"),
    "revision":  (5000, 1200, "efficient"),
    "caption":   (3500, 600, "economy"),
    "plan_chunk": (6000, 4000, "efficient"),
    "location":  (8800, 1200, "efficient"),   # 4000 text + 3 images x ~1600 tokens (assumption)
    "chat":      (5000, 700, "economy"),
    "review":    (12000, 2000, "mid_batch"),  # scheduled analytics review via Batch
}

PROFILES = {  # calls per active user per month (assumption)
    "low":    {"ideas": 4, "script": 6, "revision": 4, "caption": 6, "plan_chunk": 2, "location": 1, "chat": 10, "review": 1},
    "medium": {"ideas": 10, "script": 20, "revision": 20, "caption": 20, "plan_chunk": 4, "location": 4, "chat": 40, "review": 4},
    "high":   {"ideas": 30, "script": 60, "revision": 60, "caption": 60, "plan_chunk": 8, "location": 12, "chat": 150, "review": 8},
}

# International (non-sanctioned operator) — Hetzner EU prices (EUR/month) + SaaS (USD/month)
INFRA_INTL = {
    100: {"eur": {"1x CPX22 app+worker+PostgreSQL": 16.99, "Object Storage (1 TB incl.)": 6.49,
                  "Storage Box BX11 backups": 3.20},
          "usd": {"Sentry Developer (free)": 0.0, "Grafana Cloud free": 0.0}},
    1000: {"eur": {"3x CPX22 (app, worker, PostgreSQL)": 3 * 16.99, "Volume 100 GB": 100 * 0.0572,
                   "Object Storage (1 TB incl.)": 6.49, "Storage Box BX11 backups": 3.20},
           "usd": {"Sentry Team": 26.0, "Grafana Cloud free": 0.0}},
    10000: {"eur": {"6x CPX22 (2 app, 2 worker, PG primary, PG replica)": 6 * 16.99, "Volumes 500 GB": 500 * 0.0572,
                    "Object Storage x2 (2 TB incl.)": 2 * 6.49, "Extra egress ~2 TB at EUR1/TB": 2.0,
                    "Storage Box BX11 x2 backups": 2 * 3.20},
            "usd": {"Sentry Business": 80.0, "Grafana Cloud Pro base": 19.0}},
}

# Iran-hosted (ArvanCloud, toman/month). AI APIs: BLOCKED for Iran-located users/operator.
INFRA_IR = {
    100: {"c6-medium1 VM (2c/4GB)": 2_359_440, "DB Basic 1c/2GB": 2_076_120, "Object storage 100 GB": 360_000,
          "IPv4": 234_000},
    1000: {"2x VM 2c/4GB": 2 * 2_359_440, "DB Basic 1c/2GB x2 (primary+standby)": 2 * 2_076_120,
           "Object storage 500 GB": 1_800_000, "Download traffic ~1 TB over 250 GB free": 750 * 1_800,
           "IPv4 x2": 2 * 234_000},
    10000: {"6x VM 2c/4GB": 6 * 2_359_440, "DB 4x Basic-equivalent (sizing placeholder)": 4 * 2_076_120,
            "Object storage 2 TB": 7_200_000, "Download traffic ~4 TB": 4000 * 1_800, "IPv4 x3": 3 * 234_000},
}


def ai_cost_per_user(profile: str, override_tier: str | None = None) -> float:
    total = 0.0
    for task, n in PROFILES[profile].items():
        tin, tout, tier = TASKS[task]
        pin, pout, _ = PRICES[override_tier or tier]
        total += n * RETRY_FACTOR * (tin * pin + tout * pout) / 1e6
    return total


def tokens_per_user(profile: str) -> tuple[int, int]:
    i = o = 0
    for task, n in PROFILES[profile].items():
        tin, tout, _ = TASKS[task]
        i += int(n * RETRY_FACTOR * tin); o += int(n * RETRY_FACTOR * tout)
    return i, o


def infra_intl(users: int) -> float:
    b = INFRA_INTL[users]
    return sum(b["eur"].values()) * EUR_USD + sum(b["usd"].values())


def infra_ir_toman(users: int) -> int:
    return sum(INFRA_IR[users].values())


def build() -> dict:
    out = {"meta": {"eur_usd": EUR_USD, "toman_per_usd": TOMAN_PER_USD, "retry_factor": RETRY_FACTOR,
                    "prices_retrieved": "2026-12-04", "prices": PRICES, "tasks": TASKS, "profiles": PROFILES},
           "per_user": {}, "scenarios": [], "ir_infra": []}
    for p in PROFILES:
        ti, to = tokens_per_user(p)
        out["per_user"][p] = {"routed_usd": round(ai_cost_per_user(p), 4),
                              "all_mid_usd": round(ai_cost_per_user(p, "mid"), 4),
                              "all_economy_usd": round(ai_cost_per_user(p, "economy"), 4),
                              "input_tokens": ti, "output_tokens": to}
    for users in (100, 1000, 10000):
        inf = infra_intl(users)
        for p in PROFILES:
            ai = ai_cost_per_user(p) * users
            ai_mid = ai_cost_per_user(p, "mid") * users
            out["scenarios"].append({"users": users, "profile": p, "infra_usd": round(inf, 2),
                                     "ai_routed_usd": round(ai, 2), "total_routed_usd": round(inf + ai, 2),
                                     "per_user_routed_usd": round((inf + ai) / users, 3),
                                     "ai_all_mid_usd": round(ai_mid, 2), "total_all_mid_usd": round(inf + ai_mid, 2)})
        t = infra_ir_toman(users)
        out["ir_infra"].append({"users": users, "toman": t, "usd_free_market": round(t / TOMAN_PER_USD, 2),
                                "ai": "BLOCKED (no eligible provider for Iran-located users)"})
    return out


def markdown(d: dict) -> str:
    lines = ["| Active users | AI profile | Infra (USD) | AI routed (USD) | **Total routed (USD/mo)** | Per user | AI all-mid (USD) | Total all-mid |",
             "|---:|---|---:|---:|---:|---:|---:|---:|"]
    for s in d["scenarios"]:
        lines.append(f"| {s['users']:,} | {s['profile']} | {s['infra_usd']:,.2f} | {s['ai_routed_usd']:,.2f} | "
                     f"**{s['total_routed_usd']:,.2f}** | {s['per_user_routed_usd']:.3f} | {s['ai_all_mid_usd']:,.2f} | {s['total_all_mid_usd']:,.2f} |")
    return "\n".join(lines)


if __name__ == "__main__":
    d = build()
    (ROOT / "evidence" / "cost_model.json").write_text(json.dumps(d, indent=1), encoding="utf-8")
    print(json.dumps(d["per_user"], indent=1))
    print(markdown(d))
    print(json.dumps(d["ir_infra"], indent=1))
