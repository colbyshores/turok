# HD enemies: decision log

Branch `hd-enemies`. Authority: `run-data/hd-enemies/BRIEF.md` in the main checkout. Newest entries last. Written so that
another person can resume from here: each entry says what was decided and what is still open.

## State
- Step 1 (exporter, inventory): in progress. Steps 2 to 6: not started. No new art exists.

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
