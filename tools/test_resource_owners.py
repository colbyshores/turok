#!/usr/bin/env python3
"""Who may free a mesh or a texture: the ownership ledger and the backends, nobody else.

Creating content that is alive already returns the live handle. A holder outside the ledger that frees "its" copy by hand frees
the one in use; the number goes to the next object, which is then drawn in its place (2026-12-23: water patches rebuilt after a
respawn turned health pickups into big flat squares). Effects hold what they make in a slot (common/02_ownership.inc).
Checks: no direct tgfx_mesh_release / tgfx_tex_release call outside the ledger, the backends and their self-tests; a create made
with no owner is one whose handle a static keeps for good (the list below). Exit 0 and "test_resource_owners: PASS" when clean."""
import re, sys
from pathlib import Path
root = Path(__file__).resolve().parent.parent
bad = []
files = sorted((root / "src/PR/tengine").glob("*.c")) + sorted(p for p in (root / "port").rglob("*") if p.suffix in (".c", ".inc", ".cpp"))
FREE_OK = {"port/src/common/02_ownership.inc"}
FREE_DIRS = ("port/src/gl/", "port/src/c3d/")
UNOWNED_OK = {"port/src/common/09_fxgrass.inc": 2, "port/src/common/09_fxheat.inc": 1, "port/src/common/09_fxlight.inc": 1,
              "port/src/common/09_fxshadow.inc": 1}      # ramps, noise, discs, strips: made once, kept for good
def code(t):
    return re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: "\n" * m.group(0).count("\n"), t, flags=re.S)
for f in files:
    rel = str(f.relative_to(root)); t = code(f.read_text(errors="replace"))
    if rel not in FREE_OK and not rel.startswith(FREE_DIRS):
        for m in re.finditer(r"\btgfx_(mesh|tex)_release\s*\(", t):
            bad.append("%s:%d frees a %s by hand" % (rel, t.count("\n", 0, m.start()) + 1, m.group(1)))
    n = len(re.findall(r"\bpinned_tex_create(?:_hd)?\s*\(|\bs_cur_owner\s*=\s*NULL", t))
    if rel not in FREE_OK and n != UNOWNED_OK.get(rel, 0):
        bad.append("%s: %d creates without an owner, %d known" % (rel, n, UNOWNED_OK.get(rel, 0)))
print("\n".join(bad)); print("test_resource_owners: %s (%d files)" % ("FAIL" if bad else "PASS", len(files))); sys.exit(bool(bad))
