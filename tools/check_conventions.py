#!/usr/bin/env python3
"""check_conventions.py -- the CLAUDE.md conventions that a text scan can hold, as a per-file ratchet.

    tools/check_conventions.py            gate: exit 0 + "check_conventions: PASS" when nothing grew
    tools/check_conventions.py --list     every counted site
    tools/check_conventions.py --bless    rewrite tools/contracts/conventions_baseline.tsv (review the diff)

Scope: the source the port compiles (src/PR/tengine, port/, turoksnd/abi), C/C++/.inc/.h; vendored code
(lib/, port/fast3d/glad) is out of scope. Comments and strings are ignored.

  C1 3ds-fork   `#if/#ifdef/#ifndef/#elif` naming PLATFORM_3DS inside src/PR/tengine (CLAUDE.md 2: keep game logic
                unmodified, platform divergence ideally in port/; 9: never #ifdef-fork game logic when a port/
                accessor will do). The 3DS-only forks of the game tree may only shrink.
  C2 raw-gate   a conditional on a compiler/OS macro instead of the project gates (9: platform gates are
                PLATFORM_PORT / PLATFORM_3DS): __3DS__, _3DS, __linux__, _WIN32, WIN32, __APPLE__, __x86_64__,
                __i386__, __arm__, __ARM_ARCH*, __MINGW32__, _MSC_VER.
  C3 bswap      a byte-swap primitive (__builtin_bswap16/32/64, bswap_16/32/64, ntohl/htonl/ntohs/htons) outside
                the files that already own the swap layer (2/9: endian swaps are centralised -- ORDERBYTES in
                cart.h, platform.h, turok_align.h; a new ad-hoc swap site is a new file here and fails).
  C4 rom-seam   a reference to the ROM image seam (romPiRead, turokRomPath, the baserom file name) (9: the single
                ROM read seam is romdata.c's romPiRead): a new file reaching for the ROM directly fails.

  C5 app-jump   DoApplicationJump anywhere (9b: never; it wedges APT on the Old 3DS). Baseline 0: any site fails.
  C6 3ds-clock  osGetTime / gettimeofday in the 3DS-compiled tree (2, 9b: svcGetSystemTick for timing and
                deadlines; the wall clock only where a calendar time is meant). New sites fail.
  C8 overlay    an overlay picture's header field (m_Width, m_Height, m_Block*: big-endian in the static blobs) read
                without ONSCRN_SW16/32 (such a read put GAME OVER 15,000 pixels off the screen). Baseline 0.
  C7 stack      port/src/sys_3ds.c defines `__stacksize__` >= 2 MB (2: the 32 KB default corrupts the heap).
                Not a ratchet: absent or smaller FAILS.

A count above its row, or a (check, file) with no row, FAILS; a lower count passes and prints "can tighten".
"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from gates_vfp import strip_code  # noqa: E402  (same repo; comments/strings -> spaces)

BASE = ROOT / "tools" / "contracts" / "conventions_baseline.tsv"
SCOPE = ("src/PR/tengine/", "port/", "turoksnd/abi/")
EXCLUDE = ("port/fast3d/glad/",)
SUFFIX = (".c", ".h", ".inc", ".cpp")
PP_COND = re.compile(r"^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif)\b(.*)$", re.M)
RAW_MACROS = re.compile(r"\b(__3DS__|_3DS|__linux__|_WIN32|WIN32|__APPLE__|__x86_64__|__i386__|__arm__|__ARM_ARCH\w*"
                        r"|__MINGW32__|_MSC_VER)\b")
BSWAP = re.compile(r"\b(__builtin_bswap(?:16|32|64)|bswap_(?:16|32|64)|ntohl|htonl|ntohs|htons)\b")
APPJUMP = re.compile(r"\b\w*DoApplicationJump\b")
CLOCK = re.compile(r"\b(osGetTime|gettimeofday)\s*\(")
ROMSEAM = re.compile(r"\b(romPiRead|turokRomPath)\b|baserom\.us\.v12\.z64")


def files() -> list[str]:
    out = subprocess.run(["git", "ls-files", "--", *SCOPE], cwd=ROOT, capture_output=True, text=True).stdout
    return sorted(f for f in out.splitlines() if f.endswith(SUFFIX) and not f.startswith(EXCLUDE)
                  and (ROOT / f).is_file())


def comments_only(text: str) -> str:
    """Comments -> spaces, preprocessor lines kept (strip_code blanks them, so re-insert them)."""
    s = strip_code(text)
    lines, raw = s.split("\n"), text.split("\n")
    for i, ln in enumerate(raw):
        if re.match(r"^[ \t]*#", ln):
            lines[i] = re.sub(r"/\*.*?\*/|//.*$", " ", ln)
    return "\n".join(lines)


def scan() -> dict[tuple[str, str], list[str]]:
    hits: dict[tuple[str, str], list[str]] = {}
    for f in files():
        text = (ROOT / f).read_text(errors="replace")
        code = comments_only(text)

        def add(check, pos, what):
            line = code.count("\n", 0, pos) + 1
            hits.setdefault((check, f), []).append("%s:%d %s" % (f, line, what))
        for m in PP_COND.finditer(code):
            cond = m.group(1)
            if f.startswith("src/PR/tengine/") and "PLATFORM_3DS" in cond:
                add("C1", m.start(), cond.strip()[:60])
            for r in RAW_MACROS.finditer(cond):
                add("C2", m.start(), r.group(1))
        for m in BSWAP.finditer(code):
            add("C3", m.start(), m.group(1))
        for m in APPJUMP.finditer(code):
            add("C5", m.start(), m.group(0))
        for m in CLOCK.finditer(code):
            add("C6", m.start(), m.group(1))
        for ln in re.finditer(r"[^\n]*->\s*m_(?:Width|Height|BlocksAcross|BlocksDown|BlockWidth|BlockHeight)\b[^\n]*", code):
            if "ONSCRN_SW" not in ln.group(0):
                add("C8", ln.start(), ln.group(0).strip()[:60])
        for m in ROMSEAM.finditer(code):
            if f != "port/src/romdata.c":
                add("C4", m.start(), m.group(0))
    return hits


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--bless", action="store_true")
    a = ap.parse_args()
    hits = scan()
    cur = {k: len(v) for k, v in hits.items()}
    if a.bless:
        with open(BASE, "w") as fh:
            fh.write("# tools/contracts/conventions_baseline.tsv -- ratchet for tools/check_conventions.py "
                     "(written by --bless; review the diff).\n# check\tfile\tcount\n")
            for (c, f), n in sorted(cur.items()):
                fh.write("%s\t%s\t%d\n" % (c, f, n))
        print("check_conventions: blessed %d rows" % len(cur))
    base = {}
    for ln in BASE.read_text().splitlines() if BASE.exists() else []:
        if ln.strip() and not ln.startswith("#"):
            c, f, n = ln.split("\t")
            base[(c, f)] = int(n)
    bad, tight = [], []
    st = re.search(r"__stacksize__\s*=\s*([^;]+);", comments_only((ROOT / "port/src/sys_3ds.c").read_text()))
    try:
        stack = eval(st.group(1), {"__builtins__": {}}) if st and re.fullmatch(r"[\d\s*+()xXa-fA-FuUlL]+",
                                                                            st.group(1)) else 0
    except Exception:
        stack = 0
    if stack < 2 * 1024 * 1024:
        bad.append("C7 port/src/sys_3ds.c: __stacksize__ %s (must be >= 2 MB)" % (st.group(1) if st else "missing"))
    for k, n in sorted(cur.items()):
        b = base.get(k)
        if b is None or n > b:
            bad.append("%s %s: %d %s" % (k[0], k[1], n, "(no baseline row)" if b is None else "> baseline %d" % b))
            bad += ["        " + h for h in hits[k]]
        elif n < b:
            tight.append("%s %s: %d < baseline %d" % (k[0], k[1], n, b))
    for k, b in sorted(base.items()):
        if k not in cur:
            tight.append("%s %s: 0 < baseline %d (row can go)" % (k[0], k[1], b))
    for c, name in (("C1", "3ds-fork"), ("C2", "raw-gate"), ("C3", "bswap"), ("C4", "rom-seam"), ("C5", "app-jump"),
                    ("C6", "3ds-clock"), ("C8", "overlay")):
        print("  %s %-9s %3d sites in %2d files (baseline %d)" % (
            c, name, sum(n for (cc, _), n in cur.items() if cc == c), sum(1 for (cc, _) in cur if cc == c),
            sum(n for (cc, _), n in base.items() if cc == c)))
    if a.list:
        for k in sorted(hits):
            for h in hits[k]:
                print("  %s %s" % (k[0], h))
    print("  C7 stack      __stacksize__ = %d KB" % (stack // 1024))
    for t in tight:
        print("  can tighten: " + t)
    for b in bad:
        print("FAIL  " + b)
    print("check_conventions: " + ("FAIL" if bad else "PASS"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
