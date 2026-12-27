#!/usr/bin/env python3
"""Every setting a menu row changes is kept in turok.cfg: its variable has a CC_PLAYER row in port/src/config.c, and the
options screen's own values (COptions) are read from turok.cfg at the start, written back, and not taken from a saved game."""
import pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parents[1]
ENG = ROOT / "src/PR/tengine"
read = lambda p: re.sub(r"/\*.*?\*/|//[^\n]*", "", p.read_text(encoding="latin-1"), flags=re.S)
cfg = read(ROOT / "port/src/config.c")
saved = set(re.findall(r"CC_PLAYER,[^&\n]*&(g_cfg_\w+)", cfg))
bad = []
menus = [ENG / "options.c", *sorted(ENG.glob("menu_*.c"))]
used = set()
for f in menus:
    used |= set(re.findall(r"\bg_cfg_\w+", read(f)))
used = {v for v in used if not re.match(r"g_cfg_(pad)?bind", v)}   # the bindings have their own lines in turok.cfg
for v in sorted(used):
    if v not in saved:
        bad.append(f"{v}: a menu uses it, turok.cfg does not keep it")
opt = read(ENG / "options.c")
defaults = opt[opt.index("void COptions__SetDefaults"):]; defaults = defaults[:defaults.index("\n}")]
save = opt[opt.index("void COptions__Save"):]; save = save[:save.index("\n}")]
load = read(ENG / "loadsave.c"); load = load[load.index("void CLoad__ExtractData"):]; load = load[:load.index("\n}")]
fields = set(re.findall(r"OPTION\((m_\w+)\)|LEVEL\(\"[^\"]*\", (m_\w+)\)", opt))
fields = {a or b for a, b in fields} - {"field"}
for f in sorted(fields):
    a = re.search(rf"{f} = (g_cfg_\w+)", defaults); b = re.search(rf"(g_cfg_\w+) = pThis->{f}\b", save)
    if not a or not b or a[1] != b[1] or a[1] not in saved:
        bad.append(f"{f}: not read from and written to one saved setting")
    if f in load:
        bad.append(f"{f}: a saved game would overwrite the player's setting")
assert len(fields) >= 7 and len(used) >= 15, "the scan found too little: menus moved?"
print("\n".join(bad) or f"options saved: PASS ({len(fields)} fields of the options screen, {len(used)} settings of the menus)")
sys.exit(1 if bad else 0)
