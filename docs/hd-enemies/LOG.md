# HD enemies: decision log

Branch `hd-enemies`. Authority: `run-data/hd-enemies/BRIEF.md` in the main checkout. Newest entries last. Written so that
another person can resume from here: each entry says what was decided and what is still open.

## State
- Step 1 (exporter, inventory): done, looked at (`run-data/hd-enemies/sheets/original/`). Step 2 (skinned path): in progress.
  Steps 3 to 6: not started. No new art exists.

## Requirements added after the start
- 2026-12-23, owner, relayed by the coordinator (brief, section "True skinning"): every new model is ONE watertight
  surface over the joints with smooth two-bone blends, not articulated pieces. Weld the original parts into one body
  first, then add detail; remeshing each part on its own is not enough. Enough edge loops at shoulders, elbows, hips,
  knees, neck, jaw and tail. Separate meshes only for held weapons, armour and swappable or breakable parts, and those
  must meet the body without a gap. This applies to the PC level and both 3DS art levels.
- The original mesh at 1 bone per vertex stays only as the proof of the draw path and as the far level. If the mid-to-far
  switch shows the old joints opening, the far level becomes a skinned low mesh of about the original triangle count.
- Two checks added for every model: the share of vertices with two real weights, and an extreme-pose sheet (the deepest
  bends over all animations), original beside new.
- The step order is unchanged: exporter, draw path proven with the originals, then the soldier.

## How to regenerate the inputs
    tools/hd_enemies/build_actor_dump.sh BIN && BIN baserom.us.v12.z64 run-data/hd-enemies/rom       # models, animations, instances
    tools/hd/build_texset_dump.sh BIN2 && BIN2 baserom.us.v12.z64 run-data/hd-enemies/tex            # textures (slow on the NAS)
    python3 tools/hd_enemies/inventory.py .../rom .../tex docs/hd-enemies/CHECKLIST.md
    tools/hd_enemies/blender.sh tools/hd_enemies/sheet_original.py run-data/hd-enemies/sheets/original
The dumper is a stand-alone cart reader and not the banner's TUROK_BANNER_DUMP hook: the hook only sees what one scene
draws, and this work needs every part, variant and animation of every actor.

## Findings
- A human costs 22-31 draws today, not 30-60; 9-17 of those are distinct materials, so merging the ORIGINAL by material
  saves about half. Getting to one or a few draws needs the new art's own baked texture. Other actors: 25-80 draws, 5-33
  materials (CHECKLIST.md).
- The human is one model with up to 18 parts per node: 21 placed looks (soldier, longhunter men, two warriors, cyborgs,
  robosuit, demon, zombie). It is really about eight characters of new art, not one.
- Bosses other than the Humvee already have 2,300-2,700 triangles, about the 3DS boss budget. Their gain is skinning and draws.
- No enemy or boss has a morphing node. Actor models are z up.

## Design decisions
1. Skinned path (planned, not built): hook once in `CGameObjectInstance__DoDraw` after the pose pass. Merge an actor's
   sections into one mesh per distinct material, with the node index as the bone. Bones are relative to the actor's
   orientation matrix, so they are rigid and the per-draw light coefficients stay exactly those of the old path.
2. Materials (planned): each merged group is staged through one representative original section, so fades, freezing, glare,
   lighting and animated textures keep using the game's own decision code.
3. Rejected: moving vertices of each original part separately and calling that the new model. It keeps the texture
   variants for free but leaves the pieces articulated, which the requirement above rules out. New bodies are welded
   first; texture and damage variants must then be carried by the welded mesh's own material groups or its baked textures.

## Working notes
- 2026-12-23, coordinator: Blender runs with no display at all, through `tools/hd_enemies/blender.sh` (not Xvfb, never the
  owner's screen). Many frames per process. EEVEE or Workbench for sheets; Cycles only for texture bakes, denoising off
  (this build has no OpenImageDenoiser). The game itself renders headless on the GPU with the `GFX=egl` build.
