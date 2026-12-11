#!/bin/bash
# test_meshidx.sh -- #27: the mesh content-hash index must agree with a full registry scan under random
# create / release / slot-reuse / duplicate-create sequences, and keep agreeing after a forced insert failure
# (latch -> scan fallback). Uses the REAL port/include/tgfx_hashidx.h; the registry wiring is the same three
# statements as tgfx_c3d.c (insert after publish, remove before unpublish, verified lookup).
set -u; cd "$(dirname "$0")/.."
W=$(mktemp -d /tmp/meshidx.XXXXXX); trap 'rm -rf "$W"' EXIT
cat > "$W/t.c" <<'C'
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "tgfx_hashidx.h"
typedef struct { int used; uint64_t hash; int refs; } M;
static M ms[512]; static int nm; static TGfxHashIdx ix; static int bad; static int fail_next;
static int hinsert(int id, uint64_t h){ if (fail_next) { fail_next = 0; return 0; } return tgfx_hidx_insert(&ix, id, h); }
static int lookup(uint64_t h){ unsigned st=0; if(!h) return 0;
  if(!bad){ int i=tgfx_hidx_find(&ix,h,&st); if(i>=0&&i<nm&&ms[i].used&&ms[i].hash==h) return i+1; return 0; }
  for(int i=0;i<nm;i++) if(ms[i].used&&ms[i].hash==h) return i+1; return 0; }
static int scan(uint64_t h){ if(!h) return 0; for(int i=0;i<nm;i++) if(ms[i].used&&ms[i].hash==h) return i+1; return 0; }
static int create(uint64_t h){ int r=lookup(h); if(r){ ms[r-1].refs++; return r; }
  int id=-1; for(int i=0;i<nm;i++) if(!ms[i].used){id=i;break;} if(id<0){ if(nm==512) return 0; id=nm++; }
  memset(&ms[id],0,sizeof ms[id]); ms[id].hash=h; ms[id].used=1; ms[id].refs=1; if(!hinsert(id,h)) bad=1; return id+1; }
static void release(int h){ int i=h-1; if(i<0||i>=nm||!ms[i].used) return; if(--ms[i].refs>0) return; tgfx_hidx_remove(&ix,i); ms[i].used=0; ms[i].hash=0; ms[i].refs=0; }
int main(void){ unsigned s=12345; int mism=0, dup=0; long ops=0;
  for(int phase=0; phase<2; phase++){ memset(ms,0,sizeof ms); nm=0; free(ix.next); free(ix.key); free(ix.in); memset(&ix,0,sizeof ix); bad=0;
    for(int k=0;k<400000;k++){ s=s*1664525u+1013904223u; unsigned r=s>>8; uint64_t h=(uint64_t)(r%700)+1; if(r%97==0) h=0;
      if(phase==1 && k==1000) fail_next=1;
      if((r>>20)%3){ create(h); } else { int t=lookup(h); if(t) release(t); }
      ops++; if(lookup(h)!=scan(h)) mism++;
      if(h){ int n=0; for(int i=0;i<nm;i++) if(ms[i].used&&ms[i].hash==h) n++; if(n>1) dup++; } } }
  free(ix.next); free(ix.key); free(ix.in);
  printf("meshidx: %ld ops, lookup!=scan: %d, duplicate hashes: %d, latch after forced insert failure: %s\n", ops, mism, dup, bad?"set (scan fallback)":"clear");
  return (mism||dup||!bad)?1:0; }
C
cc -std=gnu11 -O1 -g -fsanitize=address,undefined -Iport/include "$W/t.c" -o "$W/t" || exit 2
"$W/t" && echo "test_meshidx: PASS" || { echo "test_meshidx: FAIL"; exit 1; }
