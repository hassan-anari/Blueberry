"""Discovery fallback contract and Persian checker tests (G01, BB-DISC-*, BB-AGT-015)."""
import pathlib
import subprocess
import sys
from datetime import datetime, timedelta, timezone

import pytest

from blueberry_intel.discovery import (DiscoveryItem, HashtagBudget, LegalBasis, ManualReferenceProvider,
                                       hashtag_variants, outlier_scores)
from blueberry_intel.persian import estimate_speaking_seconds, normalize_for_match, word_count

NOW = datetime(2026, 12, 4, tzinfo=timezone.utc)


def _item(ref, author="creator_a", views=None, tenant="t-narenj", basis=LegalBasis.META_BUSINESS_DISCOVERY):
    return DiscoveryItem(tenant_id=tenant, item_ref=ref, author_label=author, media_type="reel", views=views,
                         collected_at=NOW, basis=basis, provider="fixture")


def test_outlier_requires_baseline_and_known_views():
    items = [_item(f"r{i}", views=1000 + 10 * i) for i in range(9)] + [_item("hit", views=9000), _item("unk")]
    res = {r.item_ref: r for r in outlier_scores(items)}
    assert res["hit"].score and res["hit"].score > 7
    assert res["unk"].score is None and res["unk"].reason == "views unavailable"
    few = {r.item_ref: r for r in outlier_scores(items[:4])}
    assert all(r.score is None for r in few.values())


def test_hashtag_budget_30_unique_per_7_days():
    b = HashtagBudget()
    assert all(b.try_spend("ig1", f"tag{i}", NOW) for i in range(30))
    assert b.try_spend("ig1", "tag3", NOW)          # repeat of an already-used tag is free
    assert not b.try_spend("ig1", "tag30", NOW)     # 31st unique blocked
    assert b.try_spend("ig2", "tag30", NOW)         # per IG user
    assert b.try_spend("ig1", "tag30", NOW + timedelta(days=7))  # window rolls


def test_manual_references_tenant_scoped_and_missing_fields_explicit():
    m = ManualReferenceProvider()
    m.add(_item("https://www.instagram.com/reel/x/", basis=LegalBasis.USER_PROVIDED).model_copy(
        update={"caption_excerpt": "آموزش قهوه دمي"}))
    hits = m.search("t-narenj", "قهوه دمی")       # Arabic yeh in stored text still matches
    assert len(hits) == 1 and "views" in hits[0].unavailable_fields
    assert m.search("t-zaban", "قهوه") == []
    with pytest.raises(ValueError):
        m.add(_item("scraped", basis=LegalBasis.LICENSED_PROVIDER))


def test_persian_hashtag_variants():
    v = hashtag_variants("#قهوه‌ی_دمي")
    assert v[0] == "قهوه ی_دمی".replace(" ", "_")
    assert len(set(v)) == len(v)


def test_persian_text_utils():
    assert normalize_for_match("كافه ۱۲") == "کافه 12"
    assert word_count("می‌شود قهوه") == 2
    assert estimate_speaking_seconds("یک " * 130) == 60.0


def test_persian_checker_valid():
    root = pathlib.Path(__file__).resolve().parents[1]
    r = subprocess.run([sys.executable, str(root / "evals" / "persian_eval.py"), "--out", "/tmp/pe.json"],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stdout + r.stderr
