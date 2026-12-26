# New models: report

The option is "original models / new models" (key `new_models`, off by default, on PC and 3DS) and covers everything alive: the
enemies and bosses (second part of this file, unchanged), and since 2026-12-23 Turok, his hands on the weapons, the animals and the
lizard of the opening logo. The pack is `new_models.pak`; `enemy_models.pak` is no longer read. The old `enemy_models` and
`enemy_lod_*` keys are still read and are saved under the new names (`new_models`, `model_lod_*`).
Sheets, captures and packs: `/mnt/nas/Development/turok/run-data/new-models/` (not in git: made from the ROM).

## Turok, his hands, the animals
Triangles and draws include the original sections that stay on the actor.

| Model | Object | Original triangles | Original draws | New: PC | 3DS close | 3DS mid | Draws by level | Two bones PC/close | Checks | Sheets |
|---|---|---|---|---|---|---|---|---|---|---|
| turok | 482 | 2642 | 49 | 20,282 | 2,682 | - | 8/8 | 34%/35% | pass | `sheets/turok/` |
| turok_knife | 482 | 2753 | 52 | 20,329 | 2,729 | - | 11/11 | 34%/35% | pass | `sheets/turok_knife/` |
| turok_bow | 482 | 2888 | 55 | 20,464 | 2,864 | - | 13/13 | 35%/35% | pass | `sheets/turok_bow/` |
| iggy | 496 | 1255 | 74 | 18,178 | 2,578 | - | 8/8 | 41%/42% | pass | `sheets/iggy/` |
| deer | 471 | 125 | 16 | 8,000 | 700 | 350 | 1/1/1 | 31%/36% | pass | `sheets/deer/` |
| monkey | 472 | 140 | 15 | 8,000 | 700 | 350 | 1/1/1 | 39%/42% | pass | `sheets/monkey/` |
| boar | 473 | 111 | 15 | 8,000 | 700 | 350 | 1/1/1 | 21%/22% | pass | `sheets/boar/` |
| bird | 470 | 32 | 7 | 8,000 | 700 | 350 | 1/1/1 | 30%/36% | pass | `sheets/bird/` |
| fish | 474 | 76 | 8 | 8,012 | 712 | 362 | 3/3/3 | 15%/18% | pass | `sheets/fish/` |
| hand_knife | 664 | 147 | 4 | 11,755 | 829 | - | 4/4 | rigid/rigid | pass | `sheets/hand_knife/` |
| hand_bow | 673 | 102 | 7 | 12,087 | 807 | - | 7/7 | rigid/rigid | pass | `sheets/hand_bow/` |
| hand_pistol | 669 | 123 | 3 | 11,726 | 830 | - | 2/2 | rigid/rigid | pass | `sheets/hand_pistol/` |
| hand_shotgun | 667 | 136 | 5 | 10,432 | 760 | - | 5/5 | rigid/rigid | pass | `sheets/hand_shotgun/` |
| hand_autoshotgun | 661 | 143 | 8 | 10,391 | 751 | - | 8/8 | rigid/rigid | pass | `sheets/hand_autoshotgun/` |
| hand_pulse | 665 | 112 | 5 | 11,404 | 814 | - | 5/5 | rigid/rigid | pass | `sheets/hand_pulse/` |
| hand_chrono | 662 | 476 | 19 | 11,768 | 1,178 | - | 16/16 | rigid/rigid | pass | `sheets/hand_chrono/` |

- **Turok** has about as many triangles on the 3DS as before (the original is unusually fine: 2,642). What he gains there is one skin
  over shoulders, elbows, hips and knees instead of parts that open, and 8 draws instead of 49. On PC he has 20,000.
- **Hands**: rounder, with knuckles and sinews raised from the picture that was painted on. The weapon, its place and its animation are
  the original's. They are one rigid piece in the original (no joint), so there is nothing to skin. Seven weapons show skin; the
  other seven do not.
- **Deer and monkey** were made again: the welded ones were poor next to the rest.

- **Mouths**: five models of the enemy set (T-Rex, leaper, both dimetrodons, triceratops) had their lips welded together, so an open mouth was
  a stretched skin. They were rebuilt with the mouth open and bite now (`captures/heads_original_above_new.png`).

Left original: the half of Turok the T-Rex chews on (its parts vanish one at a time), the stone beast of level 49 (a statue), and the
machines (robot, bunker turret, humvee: rigid, and a smoother version would gain nothing you see).

## Checks
- `check_actor.py`: every model passes. The hands have their own check in `build_hand.py` (open edges in place, nothing flipped).
- Game state (`TUROK_STATEHASH`, which includes the cart cache's order): identical with the models on and off in 59 runs of 500 frames
  with scripted fighting and walking over 53 warps, in every cinematic (death, fall, water death, resurrection, key, victory with
  the knife, the escape at the end, the T-Rex eating him, the title with the bow, the opening logo) and with all seven weapons. `new models` off:
  the frames of `tools/dettick_ab.sh` are byte-identical to the base at 10 warps, and those of the automatic shotgun too.
- The option flipped every 7 frames through three cinematics, 2,200 frames each: no crash, same game state.
- Found and fixed on the way: after a level load the skinned draw asked for textures in another order than the engine, and that order is
  game state. The enemy set had it already (warps 5436 and 7301).
- The shaped shadows still leave the player out: with `fx_shadows 2` his cinematic is pixel-identical to `fx_shadows 0`.

## Old 3DS
Stereo, 2x draw distance, effects off, frame cap lifted, the same frames of the same scripted run, one run each. Busy = the CPU's
frame time without its waits.

| what | frames | busy before | busy after | GPU | draws |
|---|---|---|---|---|---|
| hand on the knife, warp 0 | 1024 | 19.57 ms | 19.66 ms | 5.6 to 6.6 ms | 54 to 54 |
| hand on the automatic shotgun, warp 0 | 1024 | 19.78 ms | 19.89 ms | 5.9 to 6.7 ms | 63 to 63 |
| death and resurrection of Turok | 511 | 44.9 ms | 43.2 ms | 7.7 to 8.4 ms | 122 to 90 |

The hands cost 0.1 ms of CPU and 0.8 to 1.0 ms of GPU, which is not the limit. In the first row all other models are new in both
arms; in the others everything is original before.

The first captures on the console showed the weapon twisted out of the hand: on the 3DS a merged mesh could share the vertex buffer of
an unskinned section with the same bytes. PC cannot show it. Fixed, and all seven weapons looked at again in an emulator, the automatic
shotgun, Turok and the lizard on the console (`captures/old3ds_turok_key_logo_shotgun.png`).

Soak, 8 minutes as shipped (30 fps cap, 30 Hz logic) with every effect, HD textures, new models and scripted fighting, 25 level loads:
no hang, no failed allocation, lowest free linear heap **14.9 MB** (the floor is 12). With the final code and pack again for 5 minutes,
17 level loads: the same, lowest 14.2 MB. Packs: 3DS 5.4 MB, PC 56 MB.

## Not tested
- The New 3DS (off limits for me). A whole playthrough. The option in the menu on the 3DS itself (the same code was switched on PC).
- The bird, the deer, the monkey, the boar and the fish by eye on the 3DS: seen in the game on PC only.

# The enemies and bosses: report
Branch `hd-enemies`, base `61c77cc5`. New, continuous skinned models for the enemies and bosses, off by default, behind a menu
row (now "original models / new models", key `new_models`) on PC and 3DS. Without `new_models.pak` nothing changes.
Everything under "sheets" and "captures" is in `/mnt/nas/Development/turok/run-data/hd-enemies/` (not in git: made from the ROM).

## What works
- **Skinned draw path** on OpenGL and the 3DS GPU, for the original meshes too (one draw per material instead of one per part).
  It is on by default and is what the far level uses. The original models look the same through it (see Checks).
- **New models** for every enemy and boss in the table below. Each is one closed surface over all joints, with two bones a
  vertex where it bends. Weapons, armour, wings, shields, caps and see-through or glowing parts stay the original's sections.
- **Levels of detail** on the 3DS: close, mid, then the original mesh. At most 3 at the close level, picked by size on the
  screen, with hysteresis. Keys `model_lod_close`, `model_lod_mid`, `model_lod_max`. PC has one level.
- **Damage**: the campaigner's and the T-Rex's wounded regions change on the new skin. Texture variants, random shins, shoulders,
  heads and weapons work. The toggle works while playing.

## Models
Triangles and draws include the original sections that stay on the actor. "Two bones": share of vertices that follow two.

<!-- table: tools/hd_enemies/report_table.py -->
| Model | Object | Original triangles | Original draws | New: PC | 3DS close | 3DS mid | Draws PC/close/mid | Two bones PC/close | Checks | Sheets |
|---|---|---|---|---|---|---|---|---|---|---|
| soldier | 476 | 657 | 23 | 12,070 | 1,270 | 670 | 3/3/3 | 39%/35% | pass | `sheets/soldier/` |
| soldier_shins | 476 | 691 | 27 | 12,112 | 1,312 | 712 | 5/5/5 | 40%/36% | pass | `sheets/soldier_shins/` |
| soldier_shield | 476 | 672 | 26 | 12,098 | 1,298 | 698 | 6/6/6 | 39%/33% | pass | `sheets/soldier_shield/` |
| hunter | 476 | 594 | 25 | 12,027 | 1,227 | 627 | 5/5/5 | 39%/34% | pass | `sheets/hunter/` |
| warrior | 476 | 641 | 24 | 12,076 | 1,276 | 676 | 4/4/4 | 39%/35% | pass | `sheets/warrior/` |
| warrior_mask | 476 | 750 | 28 | 12,189 | 1,389 | 789 | 8/8/8 | 38%/34% | pass | `sheets/warrior_mask/` |
| robosuit | 476 | 812 | 29 | 12,237 | 1,437 | 837 | 9/9/9 | 36%/36% | pass | `sheets/robosuit/` |
| demon | 476 | 655 | 25 | 12,082 | 1,282 | 682 | 5/5/5 | 39%/34% | pass | `sheets/demon/` |
| demon_claws | 476 | 690 | 23 | 12,008 | 1,208 | 608 | 3/3/3 | 37%/35% | pass | `sheets/demon_claws/` |
| zombie | 476 | 847 | 31 | 12,178 | 1,378 | 778 | 9/9/9 | 35%/32% | pass | `sheets/zombie/` |
| cyborg | 476 | 571 | 22 | 12,032 | 1,232 | 632 | 4/4/4 | 28%/27% | pass | `sheets/cyborg/` |
| leaper | 478 | 574 | 38 | 12,016 | 1,216 | 616 | 3/3/3 | 44%/39% | pass | `sheets/leaper/` |
| raptor | 487 | 671 | 37 | 12,008 | 1,208 | 608 | 4/4/5 | 49%/44% | pass | `sheets/raptor/` |
| raptor_mech | 487 | 777 | 40 | 12,008 | 1,208 | 608 | 4/4/4 | 40%/36% | pass | `sheets/raptor_mech/` |
| alien | 465 | 790 | 54 | 12,146 | 1,346 | 746 | 6/6/7 | 34%/39% | pass | `sheets/alien/` |
| hulk | 475 | 650 | 55 | 12,000 | 1,200 | 600 | 3/3/3 | 42%/46% | pass | `sheets/hulk/` |
| hulk_armed | 475 | 706 | 60 | 12,070 | 1,270 | 670 | 8/8/8 | 40%/44% | pass | `sheets/hulk_armed/` |
| beetle | 468 | 330 | 26 | 12,014 | 1,314 | 914 | 4/4/4 | 22%/24% | pass | `sheets/beetle/` |
| dragonfly | 469 | 324 | 28 | 12,016 | 1,316 | 916 | 3/3/3 | 22%/26% | pass | `sheets/dragonfly/` |
| dimetrodon | 467 | 664 | 35 | 12,008 | 1,308 | 688 | 3/3/3 | 49%/45% | pass | `sheets/dimetrodon/` |
| dimetrodon_mech | 467 | 729 | 38 | 12,011 | 1,311 | 691 | 4/4/4 | 47%/45% | pass | `sheets/dimetrodon_mech/` |
| deer | 471 | 125 | 16 | 12,000 | 1,200 | 600 | 1/1/1 | 19%/24% | pass | `sheets/deer/` |
| monkey | 472 | 140 | 15 | 12,000 | 1,200 | 600 | 1/1/1 | 30%/34% | pass | `sheets/monkey/` |
| plant | 481 | 605 | 56 | 12,048 | 1,246 | 648 | 4/4/4 | 35%/35% | pass | `sheets/plant/` |
| sludgeboy | 489 | 584 | 25 | 12,000 | 1,200 | 600 | 2/2/2 | 25%/26% | pass | `sheets/sludgeboy/` |
| subterranean | 490 | 743 | 65 | 12,004 | 1,204 | 604 | 4/4/4 | 62%/64% | pass | `sheets/subterranean/` |
| triceratops | 492 | 1382 | 64 | 18,000 | 2,400 | 1,500 | 3/3/4 | 39%/33% | pass | `sheets/triceratops/` |
| campaigner | 466 | 2717 | 47 | 18,493 | 2,893 | 1,693 | 10/10/10 | 30%/30% | pass | `sheets/campaigner/` |
| longhunter | 479 | 2556 | 40 | 18,314 | 2,714 | 1,514 | 12/12/12 | 26%/25% | pass | `sheets/longhunter/` |
| trex | 491 | 2329 | 80 | 18,054 | 2,454 | 1,254 | 7/6/7 | 63%/57% | pass | `sheets/trex/` |
| mantis | 480 | 2555 | 79 | 18,091 | 2,491 | 1,441 | 7/7/7 | 29%/28% | pass | `sheets/mantis/` |

Sheets per model: `turn_*` (all round), `poses_*` (every animation, original above new), `extreme_*` (deepest bend of each
joint), `check.json` (the numbers).

## Left on the original model, and why
- **Robot (488), bunker turret (658), humvee boss (477)**: rigid machines. A smooth surface over their joints would be wrong.
- **Bird (470), fish (474), boar (473)** (at that time; they have new models now): harmless. Built and thrown away: the bird is a 20-triangle body with card wings, the
  fish came out lumpy between its segments, the boar's open shells do not weld. Nothing gained over the original.
- **The campaigner once armour is shot off him**: his limbs change shape then, and the original model takes over.
- Far still figures, devices, and every actor while the big-head cheat is on: not touched.
The first two groups still use the merged draw, so they get cheaper too.

## Checks
- **Game state**: `tools/dettick_ab.sh` against the base with the new models on: state hash identical in 15 runs, 8 of them with
  scripted fighting. The frames differ, as they should.
- **Original models through the new path** (`tools/hd_enemies/skin_ab.py`): 101 scenes with 300 frames each, again with 600
  frames of scripted fighting: the same picture but for a few edge pixels. Two accepted differences: the T-Rex's laser is drawn
  after her body, and a melting corpse flickers differently (warp 7304; it flickers in the original too).
- **Every new model** (`check_actor.py`, over all its animations): closed surface, no flipped faces beyond 1.5% of the area, share
  of two-bone vertices, joints keep their area, nothing of the original missing, no web stretching between parts, triangle
  budget. All 31 pass. The limit for two-bone vertices is 25%, but 15% for the beetle, dragonfly, deer and monkey: rigid shells
  and thin legs (they have 19% to 34%).
- **I looked at the sheets of all 31**, and at 102 game scenes with the new models on (`captures/pc_all_scenes_*.png`). Defects found that way and fixed: missing
  heads (alien, hulk), hands welded to knees (alien), a fused leg (T-Rex), shut wing cases (beetle), a rider welded to his mount
  (triceratops), lost sail spines (dimetrodon), a lost shotgun (hunter), paint 6 to 12% too dark (all).
- **Weapons**: the engine's own list of drawn sections, in all scenes, with the PC and the 3DS pack. The 16 right-hand parts the
  game uses all keep the weapon and lose only the hand. Seen by eye on the Old 3DS: spear, club and shotgun
  (`captures/old3ds_w*.png`); on PC also the axe with shield, the torch, the cyborg's staff and his blade. The others are proven by the list only.
- **Toggle** flipped every 7 frames for 3,100 frames on PC in a throwaway build: no crash, no leak.
- `tools/check.sh`: 58 gates pass, two of them new (`test_pica_skin.py`, `test_model_pack.py`). `--full` was not run.
- The 3DS release build (`TUROK_DEV=0`) compiles and links.

## Old 3DS
Settings: 2x draw distance, stereo, effects off, 30 fps cap lifted so that the cost shows. The same frames of the same scripted
run, one run each (warp 4002 originals: two). "Before" = the old renderer with the original models; "after" = the new path
with the new models. Busy = the CPU's frame time without its wait for the GPU and the display. Averages over the frames whose
draws changed, which are the frames with an enemy in view.

| scene | frames | busy before | busy after | saved | draws | whole frame |
|---|---|---|---|---|---|---|
| 2766, warriors, **the worst one** | 930 | 38.9 ms | 32.8 ms | 6.0 ms | 350 to 267 | 47.7 to 42.2 ms |
| 750, soldiers | 249 | 39.9 ms | 35.7 ms | 4.2 ms | 192 to 171 | 48.8 to 43.6 ms |
| 4002, leaper | 699 | 23.0 ms | 19.2 ms | 3.7 ms | 65 to 41 | 28.2 to 26.3 ms |
| 8997, T-Rex | 308 | 19.8 ms | 16.0 ms | 3.8 ms | 105 to 69 | 28.3 to 24.0 ms |
| 6000 | 229 | 17.5 ms | 14.7 ms | 2.7 ms | 124 to 92 | 22.8 to 20.7 ms |

- The worst fight goes from 21.3 to 23.8 fps over the whole run: better, **still short of 30**, as it was with
  the original models.
- The GPU works 0.1 to 2.3 ms longer per frame. It is not the limit in any of these scenes.
- Soak, 8 minutes in play mode (`fps -1`, 30 Hz logic), HD textures and new models together, scripted fighting, 11 levels: no
  hang, no failed allocation, lowest free linear heap **17.1 MB** (the floor is 12). The models use at most 3 MB of it. (Run with
  the pack from just before the triceratops's last rebuild.)
- Packs: 3DS 4.1 MB, PC 44 MB.

## What needs a human eye
1. **Hands** are softer than the originals: fists and mittens, few separate fingers (hulk, soldiers). Look at `sheets/hulk/`.
2. **The hulk's open mouth**: rounder lips, less pink inside.
3. **Faces** are the original pictures on a rounder head. They keep the N64's low resolution.
4. **The switch between levels** on the 3DS, in motion. I judged still frames only. Keys: `model_lod_close`, `model_lod_mid`.
5. **Loose pieces**: the hulks (5 and 6 pieces), warriors (4 and 8), zombie (4) and alien (3) keep some separate closed bits besides
   the main surface. No gap showed in the sheets. The triceratops's rider is separate on purpose.
6. **The cyborg's right hand** is one piece with his weapon in the original and stays original.

## Not tested
- The New 3DS (off limits for me).
- The new models together with the effects (shadows, glow, water, heat). That is the merge's job; I measured with effects off.
- A whole playthrough. Each boss that was run on the console (campaigner, T-Rex) got about 40 seconds, and no boss was fought to its death on the console.
- The damaged skins of the campaigner and the T-Rex on the 3DS. Only the pack gate and PC code cover them.
- Changing the option in the menu on the 3DS itself. The same code was tested on PC, by switching the setting, not the menu row.

# The robots of the German version (issue 7)
The robots that replace the humans of object 476, made anew: hard-surface parts instead of a weld. Sheets, game pictures, packs and the built look:
`/mnt/nas/Development/turok/run-data/german/robots/` (not in git: made from the mod and the ROM).

- `robots.py` is the foot soldier's recipe (which parts, where, of what), `robots_shell.py` the recipes of the teal robot, the black
  knight and the disc head, `robot_mesh.py` the kit (carriers measured from the original's outline;
  plates, ribs, pipes, turned parts, blocks, cables), `robot_paint.py` the paint, `build_robot.py` the builder, `check_robot.py`
  sheets and checks. NumPy and a small C rasteriser on the CPU; no Blender, no graphics card. Another robot is another recipe.
- Every level is made from the recipe with fewer stations and segments, never decimated, so edges stay edges.
- The paint is a brightness per texel (mirrored sky, occlusion, worn edges, the painter's light from the enlarged original, seams
  and bolts) looked up in colour ramps measured on the original pictures, one per paint job. The 3DS picture is the PC model seen
  from the coarse one.
- Object 476 + 0x4000, so the German version finds them and the US version does not. A weapon that is in the hand's own section in the
  cart needs a look of its own (mace, blade); a robot whose forearm is a gun or whose hand is a claw does too. The pack finds the first
  look that fits, so those stand before the look of all the others.
- A look may have two reflection maps (chrome, and teal or black) if its light never changes: head and body then share one picture.
- In the 3DS picture nothing takes the red of a light beside it, and a mirror is as dark as its reflection map is on average.
- `ROBOTS_KPF=<robotsde.kpf> make_model_pack.sh ...` adds them to the pack.
- **The archive's pictures are upside down** (0.7 against 53 levels of mean difference from the same US cart pictures). Whoever
  renders the archive without flipping them designs from a wrong robot.

| look | PC | 3DS close | 3DS mid | draws | bones | outline kept PC/close/mid | rim or inside visible |
|---|---|---|---|---|---|---|---|
| robot | 19,456 | 1,210 | 618 | 3/3/3 | 18 | 96%/94%/93% | 0.2%/0.1%/0.1% |
| robot_blade | 19,482 | 1,236 | 644 | 3/3/3 | 18 | 97%/95%/94% | 0.2%/0.0%/0.0% |
| robot_mace | 19,468 | 1,222 | 630 | 3/3/3 | 18 | 97%/94%/94% | 0.2%/0.0%/0.1% |
| teal | 19,644 | 1,118 | 700 | 3/3/3 | 18 | 95%/94%/94% | 0.2%/0.2%/0.2% |
| teal_gun | 19,576 | 1,069 | 678 | 3/3/3 | 17 | 96%/94%/94% | 0.2%/0.2%/0.2% |
| knight | 19,844 | 1,272 | 680 | 3/2/2 | 18 | 97%/94%/94% | 0.2%/0.2%/0.3% |
| knight_gun | 19,776 | 1,223 | 658 | 3/2/2 | 17 | 97%/94%/94% | 0.2%/0.2%/0.2% |
| knight_mace | 19,856 | 1,284 | 692 | 3/3/3 | 18 | 97%/94%/94% | 0.2%/0.2%/0.2% |
| disc_blade | 19,988 | 1,194 | 658 | 3/2/2 | 18 | 97%/95%/95% | 0.3%/0.2%/0.3% |
| disc_mace | 19,974 | 1,180 | 644 | 3/2/2 | 18 | 97%/94%/94% | 0.3%/0.2%/0.3% |
| disc_claws | 19,962 | 1,264 | 696 | 3/1/1 | 18 | 95%/93%/93% | 0.3%/0.2%/0.4% |

Which look serves which variant of the human: robot 0-8 (blade 1-2, mace 3), teal 9, 12, 13, 25, teal_gun 10-11, knight 14, 15 (gun), 16
(mace), disc 21 (blade), 22 (mace), 23 (claws). Textures: soldier PC 1024 + 512 (body, head), 3DS 256 + 128, two paints and nine lights;
the others one picture, PC 1024, 3DS 256. Packs for these 11 looks: PC 18.9 MB, 3DS 1.46 MB (soldier 233 KB a look, the others 91-107 KB).

Tested in the PC game with the version switch (issue 7): with `new_models 1` and one pack that holds both, the US version draws its new
humans and the German version these robots; with `new_models 0` each draws its originals. Not tested: the teal robot with
sword (9) or empty hand (25) in a level.

## The horned demon, the hooded walker and the Longhunter (`robots_b.py`)
Sheets and game pictures have the prefix `demon_`, `walker_` and `longhunter_` in the same folder.

| look | PC | 3DS close | 3DS mid | draws | bones | outline kept PC/close/mid |
|---|---|---|---|---|---|---|
| robot_demon (with the staff) | 19,954 | 1,295 | 695 | 3 | 18 | 97%/95%/93% |
| robot_walker (gun; also _blade, _mace) | 19,652 (19,678) | 1,066 (1,092) | 642 (668) | 2 | 14 | 97%/95%/95% |
| robot_longhunter | 18,480 | 2,073 | 1,125 | 3 (PC 4) | 20 | 96%/94%/95% |

Textures: demon and walker PC 1024, 3DS 256, two paints; Longhunter PC 1024 + 512, 3DS 512 + 256. The counts of the demon, the
blade and the mace include what the cart holds of the weapon in the hand's own sections (112, 26 and 12 triangles).

- The demon mirrors two pictures, 994 (thighs, hands, horns, staff; it changes with the paint) and 735 (the staff's claws). The
  yellow knot of the staff stays the original's: one more draw.
- The walker's head is part of its trunk and its light never changes, so one picture does for all of it.
- The Longhunter needed nothing in the loader (`turok_models.c`, `actskin.c`). His gun is sections of its own and stays the
  original's, like the other gear. His right limbs are mirrored on other axes than x (`Longhunter.flip`), and he is painted with the
  arms of the animation that spreads them.
- `Kit.seam`: a hull of few sides starts its picture where its outline happens to begin, so close and mid disagreed on it. With `seam`
  all start in front and share one measure round. Off for the foot soldier, whose build is unchanged to the byte.
- A hull must have the same `ends` at close and mid: they share a picture, and a cap is part of its length.
- The check for turned-over faces counts the robot's own triangles: the staff's claws have original normals that point inward.

Seen in the PC game with the German version on: the demon and its leader (both paints), the walker with blade, mace and gun, the
Longhunter with his gun, all with the PC pack and the 3DS pack. Not tested: the walker's and demon's deaths in the
game, the Longhunter's fight.

## All of them in one pack
`run-data/german/robots/packs/new_models_pc.pak` (87.4 MB) and `new_models_3ds.pak` (8.1 MB): the 45 looks of release 2.4.0 to 2.6.0,
byte for byte, then the 16 robots under object + 0x4000 (`robots_*.pak` has these alone, 28.5 and 2.4 MB).

- The loader reads all 61 (`MODEL_LOOKS` is 128); at most 4 draws of a look (6), 19 bones a draw (19).
- 3DS memory for looks (`MODEL_BUDGET`, 3 MB), if every actor placed in a level were wanted at once: 2.4 MB in the worst level with the
  robots, 2.2 MB with the US humans. Only level index 50, with the most different enemies, asks for more, in both versions (3.6 and
  3.2 MB): there the last ones stay original until others have not been drawn for 900 frames.
- `make_model_pack.sh` makes the same robots: its robot part, run from the ROM and the kpf in an empty cache, gave both
  `robots_*.pak` byte for byte. The whole script with the 45 Blender looks was not run.
- Not tested for any robot: a 3DS, the emulator, Old 3DS frame time.
