# Turok: Dinosaur Hunter (3DS port) - release notes

Releases are published at https://archive.org/details/turok3ds-port as `turok.cia` (HOME-menu install, FBI) and
`turok.3dsx` (Homebrew Launcher). Both carry the retail ROM and the voice pack in their RomFS. Every release is 2.x
(the native renderer replaced the Fast3D interpreter); the CIA title version equals the release version, so FBI
installs a newer release over an older one.

## 2.1.0 (2026-12-18)

- CIA title version: FBI shows the installed CIA as 2.0.0, because makerom v0.19.0 ignores the minor field
  (`-minor`, and the minor bits of `-ver`). Release 2.1.0 is still 2.1.0 (tag, archive.org). Installing it over 2.0.0
  in FBI is fine.

Rendering
- Far visibility: distant translucent scenery (waterfalls, river tiles) no longer vanishes as you walk toward it
  and reappears closer; far translucent scenery is drawn nearest-first under a per-frame budget sized by measured
  Old 3DS cost. Distant still enemies and objects keep their last pose instead of being re-posed every frame, and
  ones wholly outside the view are skipped (e1d31ae1, 15ce227b, 161b5ff6, 941328d3).
- Sun: the sun, its lens-flare hexagons and glare are hidden by what is actually drawn in front of them (trees,
  rock spires, walls), read back from the rendered depth as the N64 did, instead of an approximate ray through
  the collision geometry (d0430149, 3a70e241).
- Depth: the 3DS depth buffer uses the reversed mapping, so distant surfaces that are close together no longer
  z-fight (flicker pixel by pixel) at the larger draw distances (3f18169d, 4b1bafc0).
- Cinematics: letterboxed cinematics (key pickups, deaths, resurrection) no longer leave an 80-pixel strip at the
  right edge unfilled (a151accc).
- HUD: on-screen text during letterboxed cinematics (for example "LEVEL 2 KEY") is no longer squashed into the
  band, and the full-screen dim box behind save/load messages spans the whole wide screen (35f5f72a).

Gameplay
- Death: a player killed in mid-air (jumping, knocked back, on a ledge or climbing wall) now drops to the floor,
  so the death plays out and the game moves on to the next life or game over instead of hanging on the dead
  player (4d76dcb4).

3DS system
- The freeze watchdog no longer reports a stall while the game is suspended in the HOME menu or asleep (it only
  prints in debug builds; release output is unchanged) (fe30de42).

PC build (not part of the 3DS packages)
- The sky's cloud texture no longer smears into crawling stripes on the 32-bit x87 build (8ec6ecc1).
- Envelope ramp rates in the software audio mixer now match the N64 and 3DS on the x87 build (37514440).

Release pipeline
- `make archive-upload` no longer builds; it uploads only the artifacts `make release` produced and stamped
  (e92cc66d).

## 2.0.0 (2026-12-17)

First 2.x release: the native renderer replaced the Fast3D display-list interpreter, and the DSP voice backend
(voice pack in the RomFS) plays the sound effects and music. Tagged `v2.0.0`.
