# Enemies, bosses, animals and Turok: inventory and state

Counted from the retail cart by `tools/hd_enemies/inventory.py` (do not edit the table by hand, except the last column).
Placed = actors placed in the levels. Triangles, draws and materials are for the placed model indices. Draws = sections, one
draw each today. Materials = distinct texture, colour and flag sets, which is what a merged actor would draw at one texture
frame; nodes that show different frames of one texture add to it. Swaps = node:parts for nodes with more than one part.

| Object | Type | Name | Placed | Triangles | Draws | Materials | Joints | Animations (frames) | Model indices | Part swaps | Texture sets with frames | Material kinds | State |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 476 | 2 | Human (soldier, longhunter men, ancient warrior, cyborg, robosuit, demon) | 927 | 571-847 | 22-31 | 9-17 | 20 | 60 (1311) | 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25 | 20 nodes, up to 18 | 869 (12), 870 (12), 778 (9), 862 (8) ... | reflective, see-through, self-lit | 11 new bodies (soldier x3, hunter, warrior x2, robosuit, demon x2, zombie, cyborg) |
| 478 | 9 | Leaper | 198 | 574 | 38 | 12 | 30 | 35 (727) | 0 |  | 817 (4), 818 (4), 819 (4), 820 (4) ... | masked | new |
| 468 | 21 | Generic, green blood (insects) | 157 | 330 | 26 | 8 | 23 | 6 (80) | 0 |  |  |  | new |
| 474 | 14 | Fish (harmless) | 96 | 76 | 8 | 5 | 5 | 3 (53) | 0 |  |  | masked | new (scripted) |
| 487 | 1 | Raptor | 91 | 671-777 | 37-40 | 8-15 | 33 | 31 (626) | 0,1 | 10 nodes, up to 2 | 825 (2), 826 (2), 827 (2), 830 (2) | masked | 2 new |
| 465 | 10 | Alien (Purr-linn) | 91 | 790 | 54 | 11 | 45 | 29 (561) | 0 |  | 788 (3), 789 (3), 793 (3) | self-lit | new |
| 475 | 11 | Hulk | 72 | 650-706 | 55-60 | 9-14 | 33 | 28 (754) | 0,1 | 0:2 14:2 | 783 (2), 784 (2), 785 (2), 786 (2) ... | self-lit | 2 new |
| 488 | 12 | Robot | 43 | 495 | 32 | 16 | 24 | 12 (243) | 0 |  | 832 (2), 833 (2), 835 (2), 836 (2) ... | reflective, self-lit | original on purpose: rigid robot |
| 469 | 21 | Generic, green blood (insects) | 25 | 324 | 28 | 5 | 27 | 4 (62) | 0 |  |  |  | new |
| 470 | 20 | Generic, red blood (animals) | 24 | 32 | 7 | 2 | 7 | 1 (49) | 0 |  |  |  | new (scripted) |
| 467 | 4 | Dimetrodon | 15 | 664-729 | 35-38 | 12-15 | 27 | 17 (383) | 0,1 | 27 nodes, up to 2 |  | masked | 2 new |
| 471 | 20 | Generic, red blood (animals) | 11 | 125 | 16 | 3 | 14 | 4 (52) | 0 |  |  |  | new (scripted; the welded one was poor) |
| 481 | 16 | Plant | 11 | 605 | 56 | 8 | 47 | 7 (183) | 0 |  |  | masked | new |
| 473 | 20 | Generic, red blood (animals) | 10 | 111 | 15 | 5 | 13 | 4 (51) | 0 |  |  |  | new (scripted) |
| 489 | 15 | Sludgeboy | 9 | 584 | 25 | 8 | 24 | 13 (261) | 0 |  |  |  | new |
| 472 | 20 | Generic, red blood (animals) | 8 | 140 | 15 | 2 | 15 | 2 (161) | 0 |  |  |  | new (scripted; the welded one was poor) |
| 490 | 8 | Subterranean | 6 | 743 | 65 | 10 | 52 | 11 (297) | 0 |  |  | masked | new |
| 492 | 5 | Triceratops | 5 | 1382 | 64 | 26 | 44 | 14 (313) | 0 |  | 869 (12), 870 (12), 862 (8), 863 (8) ... |  | new (rider a separate surface) |
| 658 | 2001 | Bunker turret | 10 | 32 | 7 | 4 | 4 | 3 (9) | 0 |  |  |  | original on purpose: rigid turret |
| 477 | 1004 | Humvee (boss) | 2 | 520 | 41 | 23 | 19 | 11 (283) | 0 |  | 807 (20) | reflective, see-through | original on purpose: rigid vehicle |
| 466 | 1002 | Campaigner (boss) | 1 | 2717 | 47 | 28 | 24 | 50 (1811) | 0 | 0:2 5:2 13:2 14:2 20:2 21:2 | 410 (2), 416 (2), 420 (2), 426 (2) | reflective, self-lit | new; original once armour is shot off |
| 491 | 1001 | T-Rex (boss) | 1 | 2329 | 80 | 24 | 57 | 36 (1175) | 0 |  | 375 (2), 365 (2), 373 (2), 374 (2) ... | reflective, see-through, self-lit | new, damage regions |
| 479 | 1003 | Longhunter (boss) | 1 | 2556 | 40 | 28 | 24 | 22 (484) | 0 | 18:2 | 426 (2) | reflective, masked | new |
| 480 | 1000 | Mantis (boss) | 1 | 2555 | 79 | 33 | 46 | 49 (1003) | 0 |  |  | self-lit | new |

Notes:
- Morphing nodes: none. `CGeometry__MorphInc` runs only for the portal device and simple instances, so no enemy or boss morphs.
- Declared in the source but never placed in a retail level: saber tiger, moschops, pteranodon, bad fish, ancient warrior and
  high priest as separate types, ceiling turret. Ancient warriors are the human model with other parts and textures.
- Human texture frames are picked per node by attack style (`CGameObjectInstance__GetHumanTextureIndex`), and the held
  weapon, shins and shoulders by `CGameObjectInstance__GetModelIndex`.

## Everything else that moves (every object of the cart with an animation, 2026-12-23)

| Object | What | State |
|---|---|---|
| 482 | Turok: 39 joints, 16 animations, 2,642 triangles, 49 draws; both hands swap | new, three looks (empty hands or key, knife, bow) |
| 661, 662, 664, 665, 667, 669, 673 | his hand on the automatic shotgun, chronoscepter, knife, pulse rifle, shotgun, pistol, bow | new hands; the weapons stay |
| 660, 663, 666, 668, 670, 671, 672 | rifle, grenade launcher, minigun, rocket launcher, alien weapons | no skin on them: original |
| 496 | the lizard of the opening logo: 56 joints, 1,255 triangles | new |
| 498 | the half of Turok the T-Rex chews on | original: his parts vanish one at a time |
| 589 | a stone beast in level 49 | original: a statue |
| 64, 493-599 but those above | doors, lifts, targets, portals, feathers, logos | original: not alive |
