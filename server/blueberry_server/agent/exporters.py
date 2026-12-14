"""Deterministic trusted exporters (AGENT_OUTPUT_CONTRACT.md "Generated files and downloads").

Input is validated typed artifact data, never model code; output bytes are a pure function of (kind, data, format),
so the SHA-256 of a revision's file is reproducible. Formats: Markdown, JSON (RFC 8785 canonical), CSV (RFC 4180,
UTF-8 with BOM for spreadsheet compatibility, formula-injection neutralised). No PDF/DOCX/HTML exporter exists."""
from __future__ import annotations

import csv
import io

from ..contract import canonical

GENERATOR = ("blueberry.exporters", "1.0.0")
FORMATS = {"markdown": ("text/markdown", "md"), "json": ("application/json", "json"), "csv": ("text/csv", "csv")}
FORMULA_PREFIX = ("=", "+", "-", "@", "\t", "\r")


def _rows(kind: str, data: dict) -> tuple[list[str], list[list[str]]]:
    if kind in ("content_plan", "calendar_proposal"):
        cols = ["date", "title", "pillar", "format", "objective"]
        return cols, [[str(e.get(c, "")) for c in cols] for e in data.get("entries", [])]
    if kind == "shot_list":
        cols = ["number", "description", "duration_s", "location"]
        return cols, [[str(e.get(c, "")) for c in cols] for e in data.get("shots", [])]
    if kind == "script":
        cols = ["section", "text"]
        return cols, [[str(e.get("section", "")), str(e.get("text", ""))] for e in data.get("sections", [])]
    cols = ["key", "value"]
    return cols, [[k, canonical(v)] for k, v in sorted(data.items())]


def _cell(v: str) -> str:
    return "'" + v if v.startswith(FORMULA_PREFIX) else v


def _md_cell(v: str) -> str:
    return v.replace("|", "\\|").replace("\n", " ")


def export(kind: str, title: str, data: dict, fmt: str) -> bytes:
    if fmt == "json":
        return canonical({"kind": kind, "title": title, "data": data}).encode("utf-8")
    cols, rows = _rows(kind, data)
    if fmt == "csv":
        buf = io.StringIO()
        w = csv.writer(buf, lineterminator="\r\n")
        w.writerow(cols)
        for r in rows:
            w.writerow([_cell(c) for c in r])
        return b"\xef\xbb\xbf" + buf.getvalue().encode("utf-8")
    if fmt == "markdown":
        lines = [f"# {_md_cell(title)}", "", "| " + " | ".join(cols) + " |", "|" + "---|" * len(cols)]
        lines += ["| " + " | ".join(_md_cell(c) for c in r) + " |" for r in rows]
        return ("\n".join(lines) + "\n").encode("utf-8")
    raise ValueError(f"unsupported export format {fmt}")
