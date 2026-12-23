# HD enemies: decision log

Branch `hd-enemies`. Authority: `run-data/hd-enemies/BRIEF.md` in the main checkout. Newest entries last. Written so that
another person can resume from here: each entry says what was decided and what is still open.

## State
- Step 1 (exporter, inventory): done. Step 2 (skinned path): done, PC and Old 3DS. Step 3 (the soldier): model, levels, pack,
  loader, toggle and menu rows work on PC and on the Old 3DS; its three-way measurement is running. Step 4: the other humans
  and the animals are being built with the same tool. Steps 5 and 6: open.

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

- 101 warps with actors, 300 frames each, and again 600 frames with scripted fighting: the same picture (a few edge pixels),
  except two accepted differences: the T-Rex laser above, and a melting corpse the game squashes flat (all layers coplanar,
  both paths z-fight, warp 7304).
- The int8 normal bug of the near clipper named above is now fixed in its own commit, because skinned actors use that clipper.

### Old 3DS, original models, stereo, timedemo, same frames (busy = frame time less the wait in C3D_FrameBegin)
| scene | frames with an enemy | busy before | busy skinned | saved |
|---|---|---|---|---|
| warp 4002 (one leaper, 2 rounds) | 799 | 21.62 ms | 18.21 ms | 3.41 ms |
| warp 202 (2 rounds) | 463 | 17.02 ms | 15.46 ms | 1.56 ms |
No hang in 8 runs. TRAP: `replay` in the harness ring includes the wait for the display refresh, so a faster game part makes it
grow; compare busy time.

## New models (steps 3 and 4)
- `weld.py`: each original part is rounded along its own vertex normals (PN triangles), turned into a signed distance (winding
  number, so open shells work) and joined with a smooth minimum; the zero surface is one closed skin. `build_actor.py`: sculpt,
  weights (part labels spread over the surface, two largest kept), decimation with more triangles at joints, unwrap, bake.
- Texture: the original image is projected from the original surface, 8 times enlarged, with contact shading and fine grain.
  No human texture set has an entry in the HD map, so all of them bake from the N64 image.
- `looks.py` says what each model is made of. A look is matched by the part each node draws, so shins, shoulders and weapons
  the game picks at random keep working; what the look does not cover stays the original section (gear).
- Levels: 3DS close and mid share one texture (the mid mesh is reduced from the close one with its unwrap). PC has one level.
- TRAP: smart unwrap needs triangles, not slivers removed: deleting zero-area triangles opened the surface.
- Rounding must not wear away claws, horns and tail tips: for animals it only fills inner corners (`keep_points`).

## Design decisions
3. Rejected: moving vertices of each original part separately and calling that the new model. It keeps the texture
   variants for free but leaves the pieces articulated, which the requirement above rules out. New bodies are welded
   first; texture and damage variants must then be carried by the welded mesh's own material groups or its baked textures.

## Working notes
- 2026-12-23, coordinator: Blender runs with no display at all, through `tools/hd_enemies/blender.sh` (not Xvfb, never the
  owner's screen). Many frames per process. EEVEE or Workbench for sheets; Cycles only for texture bakes, denoising off
  (this build has no OpenImageDenoiser). The game itself renders headless on the GPU with the `GFX=egl` build.

## The soldier on the Old 3DS (step 3, 2026-12-23)
Warp 750 (several soldiers in view), stereo, timedemo, the same 1024 frames, 2x draw distance, no effects:

| arm | busy | whole frame | GPU | draws | frames over 33 ms busy |
|---|---|---|---|---|---|
| old renderer, original models | 43.1 ms | 54.4 ms | 13.2 ms | 403 | 1024 |
| skinned, original models | 37.1 ms | 45.3 ms | 14.0 ms | 344 | 530 |
| skinned, new models | 37.3 ms | 45.1 ms | 14.8 ms | 338 | 523 |

No hang. The new models cost the CPU 5.9 ms less than the old renderer does with the original ones, so step 4 goes ahead and the
set can be offered on the 3DS.

TRAP, fixed: the cart cache's order of last use is game state (it decides evictions, and an eviction rebuilds part of a level).
The merged draw used only one texture set per material and changed that order; `SkinTouch` now repeats each block's last use in
the engine's order. `tools/dettick_ab.sh` against the base with the new models ON: state hash identical at 8 warps with scripted
fighting (frames differ, as they should).

## The other enemies (step 4)
- What moves with the body is body; what is a separate thing stays the original section, drawn after the new surface: weapons,
  cap brims, headdresses, shields, armour plates, tank parts, lasers.
- Every weapon a human can hold is its own set of sections in the hand's part, so a body names the hand sections per weapon
  (`turokModelBody`, "alts"). The first pack did not, and the hunter lost his shotgun: 18 right-hand parts were then checked
  against the engine's own list of drawn sections. The cyborg's right hand is one piece with his weapon and stays original.
- Cyborg: a second texture slot for the reflective metal. Zombie: its burning eyes lie in deep sockets (face "hollow").
- Animals are welded in the clearest pose of their own animations, not in the pose of frame 0, where legs touch the belly.
- A boss's damaged regions swap textures per region. The pack holds a clean and a damaged skin, and the engine puts the
  current one together from ETC1 blocks. A campaigner that has lost GEOMETRY (armour shot off) falls back to the original
  model for that moment.
- Left original on purpose (still one merged skinned draw per material): the robot (488), the bunker turret (658), the humvee
  (477). They are rigid machines; a smooth surface over their joints would be wrong.
- Outside the skinned path: the far still figures (someone else's rules), the player's own model, hand-held devices, and
  every actor while the big-head cheat is on.
- FAILED FIRST, fixed: the alien and the hulk came out without heads and passed every check. Their necks have no texture and
  were taken for gear, and the weld kept only the largest piece. Untextured skin is body now, loose pieces are kept, and
  `check_actor.py` fails a model with a dropped piece or a part of the original too far from the new surface.

## Coordinator's notes (2026-12-23) and answers
- PICA registers: `skin_en` is b8. Bone rows use the `fx` array, c21..c77, 57 rows (19 bones x 3). c78..c95 are constants, so
  no float register is free: the array must stay 57 rows even when the effects use only 8 of them, and a new vector means a
  lower `TGFX_SKIN_BONES` (and `u_bones` in GL).
- To replay a skinned draw under another view matrix: copy the draw's skin index (or its `s_skins` entry: skinned mesh, first
  row, row count, clip flag) with its modelview. At replay set `g_tgfx_skin_rows = tgfx_skin_rows(row)`,
  `g_tgfx_skin_nrows`, `g_tgfx_skin_at = row`, `g_tgfx_skin_clip`, call `tgfx_draw_mesh_mvp` with the SKINNED mesh, then set
  `g_tgfx_skin_rows` back to NULL. `turok_native_open_mesh` stages it, armed by `tgfx_skin_next` from `CActorSkin__Draw`.
  The rows live until the end of the frame. The record's own `mesh` is only one representative original section, and a
  skinned mesh's bounds are per bone, so use the actor's posed box.

## Webs, bind poses and the last models (2026-12-23)
- Parts that touch in the bind pose grow together and stretch a web when they part. The bind pose is now put together limb by
  limb from the animations; parts at least 4 joints apart are cut free of each other in the distance field; `check_actor.py`
  fails a model with an edge that grows by more than 0.2 of the body. Before: alien 0.43, beetle 0.61. After: all below 0.18.
- TRAPS: the T-Rex's "idle" animation is lying down, so rest is each joint's average over all animations; crowded toes must not
  count, or they choose a pose with a folded leg. A thin limb or spine needs the sheets' thickness, or the surface breaks up and
  the decimator gets stuck. On an actor that is mostly legs, favouring the joints in the decimator eats the body.
- Contact shading darkened every model by 6 to 12%; it is normalised now. Models built earlier had their textures scaled once
  to the same brightness instead of a rebuild.
- Bird, fish and boar stay original (REPORT.md says why).

## New models: Turok, his hands, the wildlife (branch feat/new-models, 2026-12-23)
Owner: "Turok's model and potentially the wild life's models where not skinned at a higher number of tris ... New Enemies becomes
New Models and encompasses all of the moving creatures in the game including Turok himself". Data is in `run-data/new-models/`;
the packs and sheets of the enemy set in `run-data/hd-enemies/` are as they were.
- Names: menu row "original models" / "new models", key `new_models`, levels `model_lod_*`, pack `new_models.pak`. The old
  `enemy_*` keys are still read (config.c `s_renamed`, the way the port already renames keys) and written back under the new
  names. The pack got a new name because its content did: with the old file on the card, the row would say "new models" and Turok
  would still be the old one. The old file is ignored and can be deleted.
- **Turok** (object 482) is three looks, because the game swaps his hands: empty or with a key, with the knife, with the bow. The
  loincloth and the braids are skins of their own over the body (`layer` in looks.py): welded, they stretched webs to the legs
  and the chest. The armband is a skin of its own too, a little thicker than the arm: the original's flat band let the rounder arm
  through. Ear plates and feathers stay his original parts.
- `relief`: the N64 painters drew light on the high places and shadow in the creases, so the paint itself says where to raise and
  sink the surface. Abdomen, jeans, knuckles, fur come from that; normals carry it to the 3DS level.
- **Hands on weapons** (`build_hand.py`): seven weapons show skin, each as one open shell of 24 to 80 triangles, a section of its
  own with its own texture and fixed to one node. So they separate cleanly, and there is no joint in them to skin. They are rounded and
  get relief; the open edges stay exactly where they were, except the end of the forearm, which is drawn out by 15%, because
  the knife's swing shows it. Rifle, minigun, grenade launcher, alien weapons and rocket launcher show no skin.
- **Deer, monkey, boar, bird, fish** (`tubes.py`): a new method, because rounding their boxes keeps the edges and the holes. Each
  part is cut into slices; the slice outlines, smoothed, become a closed tube through the same joints. Deer and monkey were
  replaced too: they looked poor next to the rest (sharp ridge, a hole in the monkey's tail). Both are built in a pose with the
  limbs well apart (`clear`): in a grazing deer the neck grew onto the forelegs. Boar: body and head are one tube, the tusks cones. Bird: body and neck one tube, the
  head its own (or the eyes smear), wings closed sheets 1% of the body thick. Fish: fins stay the masked cards.
- **The lizard of the opening logo** (object 496, a "device") was found by listing every animated object; he is new too. His mouth has to
  be open when he is welded (`loose`), and the tongue is a skin of its own, or it shuts for good.
- Stay original: the half Turok the T-Rex eats (498: his parts vanish one at a time, which a single skin cannot do), the stone
  beast of level 49 (589: a statue), the rigid machines named above, feathers (512).
- The engine draws the player and devices skinned only when the pack has a look for them (`isStar` in actskin.c), always close and outside the
  count of close actors. With the option off their code path is the one it was.
- BUG FOUND AND FIXED, older than this branch: a merged model outlives a level load, its textures do not. Drawn at once, it asked
  for them in its own order, and the order of the cart cache is game state. `SkinHeld` lets the engine's own walk ask first. The enemy
  set had this too (warps 5436 and 7301 differ from the node-by-node renderer before, and no longer do).
- MOUTHS: the T-Rex, the leaper, both dimetrodons and the triceratops of the enemy set could not open theirs: welded with the jaw
  shut, the lips grew together, and the mouth stretched instead of opening. Found when the T-Rex ate Turok in a capture; the pose sheets
  are too small to show it and no check does. `loose` names the jaw, so the weld takes a pose with the mouth open. Look at a
  creature's head at its widest bite, close up, before calling it done. The T-Rex also names the head, which had grown to its neck.
- TRAP, fixed: meshes are shared by content hash, and the 3DS fills a mesh's vertex buffer once, with bone codes when it is first drawn
  skinned and without when not. A merged group of one section on bone 0 has the section's own bytes, so a weapon drawn unskinned while its
  look was being read then followed the wrong bone. The merged mesh's hash is salted. Look at 3DS pictures, not only at counters:
  every number of that run was right. The emulator shows it in 15 seconds (`capture_frame`).
