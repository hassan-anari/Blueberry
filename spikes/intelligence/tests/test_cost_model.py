"""Cost model formula checks (G13). Deterministic; prices are pricing-based estimates."""
import importlib.util
import pathlib

spec = importlib.util.spec_from_file_location("cost_model", pathlib.Path(__file__).resolve().parents[1] / "scripts" / "cost_model.py")
cm = importlib.util.module_from_spec(spec); spec.loader.exec_module(cm)


def test_formula_matches_manual_calculation():
    # low profile, script task only: 6 calls * 1.15 * (4500*1.00 + 1200*5.00)/1e6
    manual = 6 * 1.15 * (4500 * 1.00 + 1200 * 5.00) / 1e6
    tin, tout, tier = cm.TASKS["script"]
    pin, pout, _ = cm.PRICES[tier]
    assert abs(cm.PROFILES["low"]["script"] * cm.RETRY_FACTOR * (tin * pin + tout * pout) / 1e6 - manual) < 1e-12


def test_monotonic_and_bounded():
    d = cm.build()
    per = d["per_user"]
    assert per["low"]["routed_usd"] < per["medium"]["routed_usd"] < per["high"]["routed_usd"]
    assert per["high"]["all_economy_usd"] < per["high"]["routed_usd"] < per["high"]["all_mid_usd"]
    for s in d["scenarios"]:
        assert abs(s["total_routed_usd"] - (s["infra_usd"] + s["ai_routed_usd"])) <= 0.011
    assert all(r["ai"].startswith("BLOCKED") for r in d["ir_infra"])


def test_no_gpu_and_no_unlimited_usage():
    assert all(sum(p.values()) < 500 for p in cm.PROFILES.values())
    flat = str(cm.INFRA_INTL) + str(cm.INFRA_IR)
    assert "GPU" not in flat.upper()
