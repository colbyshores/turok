#!/usr/bin/env python3
"""Fixture test for the far emitter billboards (particle.c CParticle__StaticEventType): the static event -> particle
type runs must match the headers (aistruc.h AI_SEVENT_*, parttype.h PARTICLE_TYPE_*) and the event handlers in ai.c.
Usage: python3 tools/test_far_emitter_types.py  (from the repo root)."""
import re, sys
from pathlib import Path
eng = Path(__file__).resolve().parent.parent / "src/PR/tengine"
particle = (eng / "particle.c").read_text()
ai = (eng / "ai.c").read_text()

def defines(path):
    return {m.group(1): int(m.group(2)) for m in re.finditer(r"^#define\s+(\w+)\s+(\d+)\b", (eng / path).read_text(), re.M)}
ev, pt = defines("aistruc.h"), defines("parttype.h")

fn = particle[particle.index("static int CParticle__StaticEventType"):]
fn = fn[:fn.index("\n}\n")]
runs = re.findall(r"\{\s*AI_SEVENT_GENERIC(\d+),\s*AI_SEVENT_GENERIC(\d+),\s*PARTICLE_TYPE_GENERIC(\d+)\s*\}", fn)
fail = []
covered = set()
for a, b, t in runs:
    a, b, t = int(a), int(b), int(t)
    if a != t:
        fail.append("run %d..%d starts at PARTICLE_TYPE_GENERIC%d" % (a, b, t))
    for n in range(a, b + 1):
        covered.add(n)
        if ev["AI_SEVENT_GENERIC%d" % n] != ev["AI_SEVENT_GENERIC%d" % a] + (n - a):
            fail.append("AI_SEVENT_GENERIC%d is not consecutive in its run" % n)
        if pt["PARTICLE_TYPE_GENERIC%d" % n] != pt["PARTICLE_TYPE_GENERIC%d" % a] + (n - a):
            fail.append("PARTICLE_TYPE_GENERIC%d is not consecutive in its run" % n)
generics = sorted(int(k[len("AI_SEVENT_GENERIC"):]) for k in ev if re.fullmatch(r"AI_SEVENT_GENERIC\d+", k))
if covered != set(generics):
    fail.append("runs cover %d generic events, aistruc.h defines %d" % (len(covered), len(generics)))

# every generic handler the dispatcher calls spawns its own particle type
for n in generics:
    if not re.search(r"case AI_SEVENT_GENERIC%d:\s*AI_SEvent_Generic%d\(" % (n, n), ai):
        fail.append("AI_Single_Event does not send AI_SEVENT_GENERIC%d to AI_SEvent_Generic%d" % (n, n))
    m = re.search(r"\nvoid AI_SEvent_Generic%d\s*\([^)]*\)\s*\{(.*?)\n\}" % n, ai, re.S)
    if not m or not re.search(r"AI_(DoParticle|AimParticleAtPlayer)\s*\(\s*pThis\s*,\s*PARTICLE_TYPE_GENERIC%d\b" % n, m.group(1)):
        fail.append("AI_SEvent_Generic%d does not spawn PARTICLE_TYPE_GENERIC%d" % (n, n))
for e, f, t in (("WATER_FOAM", "WaterFoamParticles", "WATER_FOAM"), ("WATER_STEAM", "WaterSteamParticles", "WATER_STEAM")):
    if "AI_SEVENT_%s)\n\t\treturn PARTICLE_TYPE_%s;" % (e, t) not in fn:
        fail.append("CParticle__StaticEventType does not map AI_SEVENT_%s" % e)
    m = re.search(r"\nvoid AI_SEvent_%s\s*\([^)]*\)\s*\{(.*?)\n\}" % f, ai, re.S)
    if not m or "PARTICLE_TYPE_%s" % t not in m.group(1):
        fail.append("AI_SEvent_%s does not spawn PARTICLE_TYPE_%s" % (f, t))

for f in fail:
    print("test_far_emitter_types: FAIL", f)
print("test_far_emitter_types: %s (%d runs, %d generic events)" % ("FAIL" if fail else "PASS", len(runs), len(generics)))
sys.exit(1 if fail else 0)
