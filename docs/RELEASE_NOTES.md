# Turok: Dinosaur Hunter (3DS port) - release notes

Releases are published at https://archive.org/details/turok3ds-port as `turok.cia` (HOME-menu install, FBI) and
`turok.3dsx` (Homebrew Launcher). Both carry everything in their RomFS: the retail ROM, the
voice pack, the ground detail masks, the new models, the water pictures and the HD textures. Every release is 2.x
(the native renderer replaced the Fast3D interpreter); the CIA title version equals the release version, so FBI
installs a newer release over an older one.

## 2.14.0 (2026-12-30)

- The in-game updater downloads over four connections, resumes a dropped one and checks the file before installing. (3DS)
- 800px mode, switched by the 3D slider; off by default in options > display. (3DS)
- Old 2DS: the screen no longer goes black when the bottom backlight would turn off. (3DS)
- Installed 2.10.0 or 2.11.0? Their updater is broken: install this release once with FBI.

## 2.11.0 (2026-12-30)

- Same game as 2.10.0 with a new version number, to test the in-game updater.

## 2.10.0 (2026-12-30)

- The in-game updater downloads over four connections and is much faster. (3DS)
- 800px mode, switched by the 3D slider; off by default in options > display. (3DS)
- Old 2DS: the screen no longer goes black when the bottom backlight would turn off. (3DS)

## 2.2.0 (2026-12-23)

The best look is on from the start, with the 30 fps cap. Every part of it can be turned off.
- New 3DS: every effect at its top level, 4x draw distance, 512x512 HD textures, the new models.
- Old 3DS: 2x draw distance, 256x256 HD textures, the new models, medium water, round shadows and every other effect
  but the ground detail (its CPU time is what the fights need) at its top level. Busy fights can drop below 30 fps; draw distance and "preset" are the first things to lower.
- Settings you changed yourself are kept.

Graphics effects (options > display > effects); "preset" sets them together.
- Water: reflects the sky, pictures of its surroundings (medium), or the scene itself through a mirrored camera (high); the
  surface can ripple.
- Glow around flames, explosions and energy shots, in the shape of the flame.
- Flame light: torches and shots light the ground, grass, walls and pillars around them.
- Sun rays when you look towards the sun past trees and rocks.
- Sun shadows: enemies can cast a shadow in their own shape, from the sun or the nearest flame.
- Sunlight and shade baked into the levels, heat haze over lava and torches, and ground detail (grass that moves in the
  wind).

HD textures
- The iDDQD texture pack is now inside the CIA, nothing to copy to the SD card. Options >
  display turns it off. The art is by iDDQD: https://www.moddb.com/mods/iddqd-textures/addons/iddqd

Gameplay and display
- Distant enemies see, hunt and shoot out to the draw distance you choose; they no longer stand asleep.
- The 3D is much deeper: the slider now separates near and far as strongly as in the Forsaken port. The weapon keeps
  its own depth, and the title and the cutscenes keep the 3D they had. "3d style" in the display options brings the
  old 3D back everywhere (it replaces "invert 3d"); "3d depth" makes either milder.
- Shots, muzzle flashes and shells come out of the barrel in the deep 3D, and the menus' highlight bar lies flat.
- Enemies that teleport in fade from nothing to solid instead of popping into view. Their other effects work again too:
  the dead melt away, and frozen enemies change colour.
- 2x antialiasing smooths the edges of everything on the top screen (options > display). Off by default,
  because it costs frames.
- Waterfalls and other sounds of a place are no longer cut off when many effects play at once.
- New models: Turok, his hands on the weapons, 31 enemies and bosses, the animals and the lizard of the opening logo have
  rounder, skinned bodies without gaps at the joints (options > display > original models turns them off).
- Enemies are drawn in far fewer steps, which makes fights faster on both consoles.
- The map is on the bottom screen: tap the screen or press SELECT to open it, touch moves and zooms it. Walk is on D-pad
  left. The bottom screen's light is on only while something is shown there ("bottom light" is gone from the options).
- Health, lives and ammo are in one row along the top of the bottom screen, with or without the map, so nothing covers
  the view. "hud on top screen" (options > display) puts them back where the N64 had them.
- Frame stats (options > display) show the frame, CPU and GPU time, at the bottom of the bottom screen when the HUD is there.
- The fall death plays at the original speed and only once.
- Spirit invincibility no longer shows dark triangles, and decals no longer flicker where walls meet.

Updates
- The game can update itself: options > updates checks archive.org, downloads and installs a newer version.
  This starts with 2.2.0: 2.1.0 and older have no updater, so install this release once by hand (FBI, turok.cia).

Fixed since the effects were first tried out
- After a respawn an object could be drawn in another's place: giant flat health pickups, missing walls.
- With ground detail on, walls made of tipped ground pieces no longer show upright stripes.
- Losing the last life shows GAME OVER and returns to the title, as in the original. It used to put you back with two lives.
- An enemy's shadow no longer shows through the wall between him and you.
- The mirrored water could show blocks of sky that jumped around on a pool.
- Less memory is used when a level starts on the Old 3DS.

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
