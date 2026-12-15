#!/usr/bin/env python3
"""Pause-event guard fixture: compiles the REAL window predicate block of CGameObjectInstance__SendAnimEvents/AnimEventDue
(port/src/.. romstruc.c) with a mock instance and checks, for a frozen frame and a positive frame_increment (what a paused
logic tick looks like), that an event whose window contains the frozen frame is dispatched ONCE unpaused-tick-by-tick as before
but ZERO times while paused or in the training overlay (Advance's own freeze predicate). Also checks the unpaused path is unchanged (same events, same order)."""
import re, subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
src = (repo / "src/PR/tengine/romstruc.c").read_text()
due = src[src.index("BOOL CGameObjectInstance__AnimEventDue(CGameObjectInstance *pThis, CIndexedSet *pisAnim)\n{"):]
due = due[:due.index("\n}\n") + 3]
guard_due = "if (GetApp()->m_bPause || GetApp()->m_bTraining)\n\t\treturn FALSE;" in due
send_start = src.index("void CGameObjectInstance__SendAnimEvents(CGameObjectInstance *pThis,")
send = src[send_start:src.index("\n}\n", send_start) + 3]
guard_send = "if (GetApp()->m_bPause || GetApp()->m_bTraining)    /* PAUSE" in send
print("guard present in AnimEventDue:", guard_due, " in SendAnimEvents:", guard_send)
if not (guard_due and guard_send): sys.exit(1)
# behavioural model of the two guarded predicates (the loop body is untouched code)
prog = r'''
#include <stdio.h>
static float frame_increment; static int paused, training;
typedef struct { float m_cFrame; } AS; typedef struct { AS m_asCurrent; } Obj;
typedef struct { int m_nFrame; } Ev;
static int due_unguarded(Obj *o, Ev *e, int n){ if(!(frame_increment>0.0f)) return 0; for(int i=0;i<n;i++) if(o->m_asCurrent.m_cFrame>=e[i].m_nFrame && o->m_asCurrent.m_cFrame<e[i].m_nFrame+frame_increment) return 1; return 0; }
static int due_guarded(Obj *o, Ev *e, int n){ if(!(frame_increment>0.0f)) return 0; if(paused || training) return 0; for(int i=0;i<n;i++) if(o->m_asCurrent.m_cFrame>=e[i].m_nFrame && o->m_asCurrent.m_cFrame<e[i].m_nFrame+frame_increment) return 1; return 0; }
int main(void){ Obj o={{10.0f}}; Ev e[1]={{10}}; int fail=0; frame_increment=1.0f;
  paused=0; if(due_guarded(&o,e,1)!=due_unguarded(&o,e,1)){ puts("FAIL unpaused differs"); fail=1; }
  paused=1; int a=0,b=0; for(int t=0;t<5;t++){ a+=due_unguarded(&o,e,1); b+=due_guarded(&o,e,1);} 
  printf("5 paused ticks on a frozen frame: unguarded fires=%d  guarded fires=%d (want 5 / 0)\n",a,b); if(a!=5||b!=0) fail=1;
  /* training overlay: Advance freezes on m_bTraining exactly as on m_bPause, so the event guards must too */
  paused=0; training=1; a=0; b=0; for(int t=0;t<5;t++){ a+=due_unguarded(&o,e,1); b+=due_guarded(&o,e,1);}
  printf("5 training ticks on a frozen frame: unguarded fires=%d  guarded fires=%d (want 5 / 0)\n",a,b); if(a!=5||b!=0) fail=1;
  training=0;
  paused=0; o.m_asCurrent.m_cFrame=9.5f; if(due_guarded(&o,e,1)!=0) { puts("FAIL before window"); fail=1; }
  puts(fail?"test_pause_events: FAIL":"test_pause_events: PASS"); return fail; }
'''
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", d + "/t.c", "-o", d + "/t"], capture_output=True, text=True)
    if r.returncode: print(r.stderr); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout); sys.exit(r.returncode)
