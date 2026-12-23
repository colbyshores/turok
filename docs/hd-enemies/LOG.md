# HD enemies: decision log

Branch `hd-enemies`. Authority: `run-data/hd-enemies/BRIEF.md` in the main checkout. Newest entries last. Written so that
another person can resume from here: each entry says what was decided and what is still open.

## State
- Step 1 (exporter, inventory): done, looked at (`run-data/hd-enemies/sheets/original/`). Step 2 (skinned path): works on PC, first Old 3DS run queued.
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

## The skinned path (step 2)
Files: `port/include/turok_skin.h` (the contract), `src/PR/tengine/actskin.c` (merges and draws), the hook in romstruc.c
`CGameObjectInstance__DoDraw`, `u_skin` in gl/02_program.inc, `skin_en` in tgfx_native.v.pica, `c3d_skin_upload` in c3d/08_draw.inc.
Switch: `actor_skin 1` in turok.dev.cfg (developer key, default 0) until the menu row exists.
1. After the pose pass an actor's sections are drawn as one mesh per material, the node index as the bone. Bones are relative
   to the orientation matrix, so they are rigid and the light coefficients of the staged record are exactly the old ones.
2. A material is drawn by drawing ONE of its original sections with the merged mesh armed in its place. Fades, freezing, glare,
   lighting and animated textures therefore stay the game's own code, and geometry.c is unchanged.
3. 19 bones a draw: 96 float registers less the program's own; the bones reuse the effects' registers. More bones = another draw.
4. The bone code sits in the vertex's unused 16-bit field, so there is no new vertex format on either platform.
5. TRAP: citro3d writes one run of dirty uniforms as one packet, whose length field ends at 64 vectors. A full skin beside
   the program's constants would overflow it. The bone rows go out in their own packets of 24 rows, never as dirty flags.
6. PC: a draw that crosses the near plane is posed on the CPU and goes through the ordinary clipper.
7. Not skinned: the player, devices, the big-heads cheat, and far still actors (they keep their captured draw).

### Proof on PC (`tools/hd_enemies/skin_ab.py`)
- The PICA program is bit-identical to the shipped one for every unskinned draw (pica_vsh_equiv, 4096 switch combinations).
- `tools/test_pica_skin.py` (new gate): position, light and reflection of a skinned vertex, 7e-07 from the reference.
- `tools/test_pica_vsh_outputs.py` did not know `mova` and read it as a second write to output 0. It now does; the rule is not
  weaker (the source of a `mova` is checked too).
- Known, not fixed: the PC clipper interpolates int8 normals as unsigned bytes, so a lit triangle cut by the near plane can
  show a false bright band (warp 1102, frame 114). Signed interpolation in a throwaway build removed it. Old behaviour, not ours.
- Accepted difference: see-through parts are drawn after the opaque ones of the same actor (the T-Rex laser), not in node order.

## Design decisions
3. Rejected: moving vertices of each original part separately and calling that the new model. It keeps the texture
   variants for free but leaves the pieces articulated, which the requirement above rules out. New bodies are welded
   first; texture and damage variants must then be carried by the welded mesh's own material groups or its baked textures.

## Working notes
- 2026-12-23, coordinator: Blender runs with no display at all, through `tools/hd_enemies/blender.sh` (not Xvfb, never the
  owner's screen). Many frames per process. EEVEE or Workbench for sheets; Cycles only for texture bakes, denoising off
  (this build has no OpenImageDenoiser). The game itself renders headless on the GPU with the `GFX=egl` build.
