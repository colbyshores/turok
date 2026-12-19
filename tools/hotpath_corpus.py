#!/usr/bin/env python3
"""hotpath_corpus.py -- refresh the gate's hot set (tools/contracts/hotpath_corpus.json) from a real profile.

    tools/hotpath_corpus.py PROFILE [--top 15] [--calls 256] [--write --captured YYYY-MM-DD]

CLAUDE.md 9c: a function is HOT if it runs per frame and is in the top 15 of a CURRENT profile, or runs >= 256
times per frame, or carries /* @hotpath */. The hot set comes from a capture, never from memory, and a function
that entered the top 15 since the last capture is in scope from that capture on. This tool turns a capture into
the list of corpus entries it implies, and says which are missing from the corpus.

PROFILE is any of:
  * a zone table as printed by the device harness analysis (run-data/o3ds_game_profile_2026-12-16/gpana.py):
        zone   adj ms p90adj    cal    raw   calls us/call
         env    6.318  10.46   6.32   6.32     1.0  6318.0
    zones are mapped to functions through tools/contracts/hotpath_zones.json (zone -> file + function);
  * `callgrind_annotate` output (host model, docs/perf/HOTPATH_AUDIT_2026-12.md method): lines
        "  1,234,567 (12.3%)  /path/file.c:function [binary]"   (ranked by Ir; no call counts);
  * a TSV "function<TAB>ms_per_frame[<TAB>calls_per_frame]" for anything else.
Rows are ranked by cost; the top N (--top) and every row with calls/frame >= --calls are candidates.

Output: one line per candidate, `IN` (already in the corpus), `ADD` (newly in scope: add it), `UNMAPPED` (a zone
with no function in hotpath_zones.json: add the mapping). Then corpus entries that this profile ranks below the
cut, as `REVIEW` (not an automatic removal: the entry may come from another capture). --write appends the ADD
rows (scope body, status active, why/source from the profile) and sets "captured" (--captured, default today).
Commit the corpus together with the profile it came from (run-data/...), then run tools/gates_vfp.py: newly hot
functions may need baseline rows (review them; a new hot function's counts are findings, not noise).
Exit 0 always unless the input is unreadable (2).
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CORPUS = ROOT / "tools" / "contracts" / "hotpath_corpus.json"
ZONES = ROOT / "tools" / "contracts" / "hotpath_zones.json"
ZONE_HDR = re.compile(r"^\s*zone\s+adj\s+ms\b")
ZONE_ROW = re.compile(r"^\s*(\w+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+([\d.]+)\s+(-?[\d.]+)\s*$")
CG_ROW = re.compile(r"^\s*([\d,]+)\s+(?:\([\d.]+%\)\s+)?(?:\S*/)?([^/\s:]+):([A-Za-z_]\w*)")


def parse(path: Path, zones: dict) -> tuple[str, list[dict]]:
    text = path.read_text(errors="replace").splitlines()
    rows = []
    if any(ZONE_HDR.match(ln) for ln in text):
        on = False
        for ln in text:
            if ZONE_HDR.match(ln):
                if rows:
                    break                     # first table only (the ALL-frames one)
                on = True
                continue
            if not on:
                continue
            m = ZONE_ROW.match(ln)
            if not m:
                if rows:
                    break
                continue
            z = m.group(1)
            if z == "unzoned":
                continue
            zm = zones.get(z)
            rows.append({"name": z, "cost": float(m.group(2)), "calls": float(m.group(6)),
                         "file": zm["file"] if zm else None, "symbol": zm["symbol"] if zm else None,
                         "label": "zone %s %.2f ms, %.1f calls/frame" % (z, float(m.group(2)), float(m.group(6)))})
        return "zones", rows
    for ln in text:
        m = CG_ROW.match(ln)
        if m:
            rows.append({"name": m.group(3), "cost": float(m.group(1).replace(",", "")), "calls": 0.0,
                         "file": None, "symbol": m.group(3), "label": "callgrind %s Ir" % m.group(1)})
    if rows:
        return "callgrind", rows
    for ln in text:
        p = ln.split("\t")
        if len(p) >= 2 and re.match(r"^[A-Za-z_]\w*$", p[0]):
            try:
                cost, calls = float(p[1]), float(p[2]) if len(p) > 2 else 0.0
            except ValueError:
                continue
            rows.append({"name": p[0], "cost": cost, "calls": calls, "file": None, "symbol": p[0],
                         "label": "%.2f ms, %.1f calls/frame" % (cost, calls)})
    return "tsv", rows


def find_file(sym: str) -> str | None:
    pat = re.compile(r"^[A-Za-z_][^;=\n]*\b" + re.escape(sym) + r"\s*\([^;]*$", re.M)
    for base in ("src/PR/tengine", "port/src", "port/fast3d", "turoksnd/abi"):
        for p in sorted((ROOT / base).rglob("*")):
            if p.suffix in (".c", ".inc", ".cpp") and "/gl/" not in str(p) and pat.search(p.read_text(errors="replace")):
                return str(p.relative_to(ROOT))
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("profile")
    ap.add_argument("--top", type=int, default=15)
    ap.add_argument("--calls", type=float, default=256.0)
    ap.add_argument("--corpus", default=str(CORPUS))
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--captured")
    a = ap.parse_args()
    try:
        zones = json.loads(ZONES.read_text())["zones"]
        corpus = json.loads(Path(a.corpus).read_text())
        kind, rows = parse(Path(a.profile), zones)
    except (OSError, ValueError, KeyError) as e:
        print("hotpath_corpus: %s" % e, file=sys.stderr)
        return 2
    rows.sort(key=lambda r: -r["cost"])
    cut = set(id(r) for r in rows[:a.top]) | set(id(r) for r in rows if r["calls"] >= a.calls)
    have = {(e["file"], e["symbol"]) for e in corpus["entries"]}
    have_sym = {e["symbol"] for e in corpus["entries"]}
    print("hotpath_corpus: %s profile %s, %d rows; candidates = top %d + calls/frame >= %g"
          % (kind, a.profile, len(rows), a.top, a.calls))
    adds = []
    for rank, r in enumerate(rows, 1):
        if id(r) not in cut:
            continue
        why = "#%d %s" % (rank, r["label"]) + (" (>= %g calls/frame)" % a.calls if r["calls"] >= a.calls else "")
        if not r["symbol"]:
            print("  UNMAPPED %-28s %s  (add the zone to tools/contracts/hotpath_zones.json)" % (r["name"], why))
            continue
        f = r["file"] or find_file(r["symbol"])
        if (f, r["symbol"]) in have or (r["file"] is None and r["symbol"] in have_sym):
            print("  IN       %-50s %s" % (r["symbol"], why))
        elif f is None:
            print("  UNMAPPED %-50s %s  (no definition found in the 3DS sources)" % (r["symbol"], why))
        else:
            print("  ADD      %-50s %s  [%s]" % (r["symbol"], why, f))
            adds.append({"file": f, "symbol": r["symbol"], "scope": "body", "why": why,
                         "source": str(a.profile), "status": "active"})
    ranked = {r["symbol"] for r in rows if id(r) in cut}
    in_profile = {r["symbol"] for r in rows}
    for e in corpus["entries"]:
        if e["symbol"] in in_profile and e["symbol"] not in ranked and e.get("status") != "pending":
            print("  REVIEW   %-50s in the corpus, below the cut in this profile (another capture may still justify it)"
                  % e["symbol"])
    if a.write and adds:
        corpus["entries"] += adds
        corpus["captured"] = a.captured or dt.date.today().isoformat()
        if str(a.profile) not in corpus.get("sources", []):
            corpus.setdefault("sources", []).append(str(a.profile))
        Path(a.corpus).write_text(json.dumps(corpus, indent=1) + "\n")
        print("hotpath_corpus: wrote %d entries to %s (captured %s)" % (len(adds), a.corpus, corpus["captured"]))
    elif adds:
        print("hotpath_corpus: %d function(s) newly in scope; --write adds them" % len(adds))
    return 0


if __name__ == "__main__":
    sys.exit(main())
