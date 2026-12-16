# Turok 3DS HOME Banner — Handoff (STOP 3)

**Status:** Phase 1 probe built and uploaded. **The box probe was inconclusive on hardware.** No usable hardware verdict was received, so the billboard-5 3D-diorama, billboard X-pitch, and billboard Z-roll assumptions remain **untested**. Do not start Phase 2 until the probe is tested/re-probed and the result is recorded.

- Repo: `/mnt/nas/Development/turok`
- Branch: `audit/o3ds-sonnet-review`
- No Phase 2 scene/audio/CGFX/CIA build has started. No game assets were extracted to disk.
- Probe CIA was built with a temporary minimal test app under `/tmp/turok_banner_probe`; artifacts copied to `banner_probe/` (untracked).
- Probe was uploaded to the console at `/cias/turok_banner_probe.cia` on FTP `192.168.4.90:5000`.

---

## 1. Reference and shot breakdown

Reference video: `https://www.youtube.com/watch?v=QO5SJaDpy80` (downloaded copy on disk below).

- 1920×1080, **30000/1001 fps = 29.97003 fps**, 1161 frames, 38.7387s.
- The reference is **~15 fps content in a 29.97 fps container** (many duplicate frames). Use engine timing as source of truth; use video only to verify at matching timestamps against unique frames.
- Extracted frames: `/tmp/turok_banner_ref/frames/f_00001.png`–`f_00142.png` (142 PNGs).
  - `f_00001` timestamp **34.000633s**; `f_00142` timestamp **38.705333s**; playback coverage ends 38.7387s.
  - Exact mapping: `t(i) = 34.000633 + (i-1) * 1001/30000` seconds; interval 33.3667ms.
  - 0:35–0:38 = `f_0031`–`f_0121` (35.002–38.005s).
- Reference audio window: `/tmp/turok_banner_ref/audio/roar_ref.wav` (35.0–38.0s, extracted stereo 44.1k).
- Contact sheets: `/tmp/turok_banner_ref/contact_every5.png`, `contact_segment.png`, `seg_every5_big.png`, `seg_abrupt_big.png`, `sheet_small.jpg`.

| Beat | Frames | Timestamp | Motion / content |
|---|---|---|---|
| Fade-out | `f_0031`–`f_0032` | 35.002–35.035s | Outgoing dinosaur/battle shot falls to black; mean luma 23.4 → 7.9/255. Fade already underway at `f_0030` (34.968s). |
| Black hold | `f_0033`–`f_0039` | 35.068–35.269s | Full black (luma ≈1/255), static, 7 frames. |
| Jungle fade-in + camera move | `f_0040`–`f_0053` | 35.302–35.736s | Fade up `f_0040`–`f_0044` (luma 16→45); camera pushes forward through 3D jungle with parallax; foreground palm fronds sweep; small logo emerges at center distance. |
| Logo scale-in | `f_0054`–`f_0068` | 35.769–36.236s | Gold Turok logo grows rapidly from small to oversized/cropped; by `f_0063` spans most of width, `f_0065`–`f_0066` fills frame; giant palm frond crosses right/center `f_0063`–`f_0066`; foliage streams outward. |
| Blue energy effect | `f_0069`–`f_0099` | 36.270–37.271s | Blue glow around globe/arrow; arrow crosses; white-blue plasma burst expands `f_0074`–`f_0082` (luma peak 95.1 at `f_0081`–`f_0082`); foreground leaf sweeps `f_0078`; from `f_0083` breaks into drifting blue smoke and fades; brief camera jolt at burst. |
| Settle + hold | `f_0100`–`f_0121` | 37.304–38.005s | Blue haze clears, framing settles `f_0100`–`f_0106`; from `f_0107` static final composition: centered gold Turok logo, green jungle, purple sky, foreground palm fronds. Static holds through `f_0142` (38.705s). |

Largest frame-to-frame diffs (for matching): `f_0063` 28.6, `f_0065` 31.3, `f_0066` 32.4, `f_0067` 32.3, `f_0068` 29.0, `f_0069` 33.6, `f_0070` 34.6, `f_0072` 36.4, `f_0073` 43.9, `f_0074` 46.4, `f_0075` 48.5, `f_0076` 33.1, `f_0077` 31.6, `f_0078` 51.1, `f_0079` 41.3, `f_0080` 50.3, `f_0081` 55.4, `f_0083` 21.4, `f_0084` 12.8, `f_0085` 16.2, `f_0086` 10.6.

---

## 2. Approved scope and timeline

Approved decisions (STOP 1/STOP 2):

1. **Start at `f_0045` (35.469s) with the jungle fully lit.** Drop the fade-out and black hold completely. Do **not** fake a fade from black.
2. **Use engine camera/effect timing as the source of truth.** Animate at the banner's native frame rate (60 fps CANM keys; sibling convention). Video is for verification at matching timestamps against unique frames only.
3. **End state:** hold final logo pose (`f_0107` onward) one-shot, as Forsaken/MDK v3 do (long CANM hold / no short restart; Forsaken uses a 36,057-frame CANM loop for its 10-minute hold; MDK v3 likewise holds its final pose). Exact CANM duration to be chosen at build.
4. **Audio timeline** (relative to approved banner start `f_0045`):
   - Roar sample starts at **+0.40s** (`f_0057`; reference onset 35.869–35.903s).
   - `SOUND_GENERIC_143` fires at **+0.83s** (`f_0069`–`f_0070`), at engine timing. Engine zoom-stage 1.0s is anchored to reference `f_0069`–`f_0070`; engine zoom-stage 0 is reference `f_0040` (35.302s). Under that anchor, approved start `f_0045` is engine stage phase 0.167s; `f_0057` is +0.57s from stage 0 but **+0.40s from `f_0045`**.
   - No music. Final CWAV ≤3s, sibling format.
5. **Phase 2 additions approved:**
   - Aspect: source shot is 4:3, banner is 5:3 (400×240). Check what is visible in the extra width across the whole move; ensure no visible scene or sky edges. Report how the extra width was filled.
   - Size: cull every triangle never inside banner view during the move before merging. If CGFX still over budget: cut never-seen geometry → atlas resolution of distant pieces → **stop and ask**.
   - Set 632: report what the animated texture is on screen and which frame was frozen.
   - If probe shows pitch ignored: use depth-sliced Y translation fallback. If roll ignored: ship arrow without roll. Report both.
   - Verification: side-by-side images at matching timestamps against unique reference frames, per-frame difference score, max 3 rounds, then report. State how banner was rendered for comparison and how that preview was validated against real hardware in sibling repos.

---

## 3. Audio decision and sample locations

**Authorized audio plan:**

- **Roar sample:** `turoksnd/gamesfx/pcgren1a.aif` (PCM s16be, mono, 44100 Hz, 1.860499s; `.n64` source exists beside it).
  - Start at **+0.40s** on the banner timeline = approved `f_0045` + 0.40s = `f_0057` (35.869s).
- **Burst sound:** layer `SOUND_GENERIC_143` at **+0.83s** from banner start (engine zoom stage 1.0s = `f_0069`–`f_0070`).
  - `SOUND_GENERIC_143` fires from `src/PR/tengine/introcam.c:648` (`AI_DoSound(&pArrow->ah.ih, SOUND_GENERIC_143, 1, 0)`), gated by `pThis->m_StageTime >= CAMERA_INTRO_ZOOM_TIME` at `introcam.c:631`; paired with `PARTICLE_TYPE_GENERIC39` (`:647`) and `CCamera__SetShakeY(pThis,20)` (`:638`).
  - Numeric sound ID is **528** in the `sfx.h` sound enum (`SOUND_GENERIC_143`, line ~1075).
  - Sound-effects table is cartdata root block `isSoundEffects` (`cartdir.h:99–102`); for sound 528 it has two elements (`CROMSoundElement`, `romstruc.h:1262–1285`):
    - sample **41**, delay 0, priority 50, flags `0x0900`, probability 100;
    - sample **157**, delay 18 frames, priority 50, flags `0x0800`, probability 100.
  - In the retail N64 SFX bank those samples are short (sample 41 wave-table length ~1,098 bytes; sample 157 ~3,610 bytes), i.e., arrow/impact components, not the long roar. Letting the engine sound element play both at their delays is what "at engine timing" means; confirm exact 30fps delay conversion when mixing.
- **No music.**
- **Final CWAV:** ≤3 seconds, stereo 16-bit PCM (siblings/Turok Makefile use stereo 32 kHz PCM16; Turok `Makefile.3ds:326–328` runs `ffmpeg -ac 2 -ar 32000 -c:a pcm_s16le`; a mono CWAV plays silent). Use `bannertool makecwav -i WAV -o CWAV` or equivalent sibling path.

**Audio investigation evidence / caveat (why this was a STOP 2 blocker):**

- Reference roar onset `f_0057`–`f_0058` (35.87–35.90s; 20ms RMS jump from −33.8dB at `f_0056` to −19.8dB at `f_0057`), core through ~`f_0081`, decay/ends `f_0089`–`f_0090` (36.94–36.97s).
- The reference waveform matches `turoksnd/gamesfx/pcgren1a.aif` starting at 35.888s with correlation ~0.96 / 0.97 / 0.93 / 0.85 over successive 0.25s windows, then drops after ~1s.
- It originally could **not** be isolated from the N64 intro as a sound-ID trigger:
  - Intro camera has only the single `SOUND_GENERIC_143` call at stage 1s (no separate roar call at stage ~0.57s).
  - Level 42 has no static/animation sound events; arrow model 494 and player model 483 startup animations contain no `AI_SEVENT_GENERAL_SOUND` (event 248) trigger; the arrow's two animation event blocks are empty; static event blocks empty for all level 42 models.
  - `MusicID=6` sequence uses programs 9/10; no roar instrument hit in the inspected portion.
  - `pcgren1a.aif` is 1.86s; its VAPC payload is 46,152 bytes, larger than every wave in the retail N64 SEQ bank (max 21,628 bytes) and SFX bank (max 29,160 bytes). The reference's full-rate sample therefore cannot come from the shipped N64 banks.
- **Owner decision:** authorized using the source-tree `pcgren1a.aif` as the roar even though it is not a retail N64 SFX/SEQ trigger, with the burst layered at engine timing as above. Do not re-open this unless the sample cannot be read.

---

## 4. Level 42 scene census (read-only metadata; no assets extracted)

- `INTRO_ZOOM_TO_LOGO_WARP_ID = 32003` maps to cart **level 42** (`tools/tex_census_warps.txt:206`; warp ID in `introcam.c`/`scene.c`).
- Level 42 region-set data: **FOV 47.5°**, **MusicID 6**; sky is its own texture set (level block 5).
- Level layout: 4 grid sections (`CART_LEVEL_isGridSections`, `cartdir.h:112`); **136 static instances** from **16 environment models**, plus 2 animated instances:
  - Player slot: model **483**, type flag 0 (`AI_OBJECT_CHARACTER_PLAYER`, `aistruc.h:41`); off-camera/behind camera in zoom; excluded from banner diorama.
  - Arrow: model **494**, type flag 322 (`AI_OBJECT_CINEMA_TUROK_ARROW`, `aistruc.h:145`); model 494 animation event blocks empty.
- Static instance counts:
  - efficient static (model 254): **81** instances (2-triangle model repeated 81×);
  - static instances: model 330 ×17; 353 ×5; 99 ×5; 335 ×5; 96 ×4; 255 ×4; 105 ×3; 357 ×3; 81 ×2; 86 ×2; 347, 104, 103, 102, 101 ×1 each. Total static = 81+55 = **136**.
- After instancing: **~2,843 triangles / ~4,196 vertices** for the 16 environment models (excluding player 483). Arrow model 494 ≈ 40 tris / 105 verts.
- Texture sets used by environment models (19): `153,154,158,159,160,161,163,164,165,166,167,168,169,170,171,172,175,313,632`; arrow adds `222,891`; plus sky = **22 texture sets total**.
  - Set 891 has material flags `0x13` (no texture map); sets `0x48` opaque prelit; `0xCC`/`0xEC`/`0x8C` carry `MATERIAL_MASK` cutout, with **160** additionally `MATERIAL_DECAL_TEXTURE` (`0x20`, clamped); `0x8C` is arrow texture 222.
  - Set **632** is the only animated source texture set: five CI8 frames, 32×32, shared by models 99,101–105. **Not yet identified on screen; Phase 2 must report what it is and which frame is frozen.**
- Geometry/texture observations:
  - Source textures are mostly 32×32/64×64 CI4/CI8; source uncompressed pixel/palette bytes for scene+arrow ~38.6KB; re-encoded at native dimensions as 16bpp RGBA4 ≈ **122KiB**.
  - Scene is real 3D geometry, not a single backdrop: camera push produces genuine parallax and foreground leaf occlusion.
- Intro camera source:
  - `src/PR/tengine/introcam.c:467–468`: `CAMERA_INTRO_ZOOM_TIME = SECONDS_TO_FRAMES(1)`, `CAMERA_INTRO_ZOOM_TOTAL_TIME = SECONDS_TO_FRAMES(3)`.
  - `ZoomLogoPosTrack` at `introcam.c:486`; camera start/end eye `(0, 5·SF, −194·SF)` → `(0, 5·SF, −9·SF)`; focus fixed `(0, 5·SF, 15·SF)`; camera angle track zero; `SF = 1024/100 = 10.24` (`scaling.h:8`).
  - `Blend = m_StageTime / CAMERA_INTRO_ZOOM_TIME` (`introcam.c:655`); `CCameraView__TweenPosTrack` (`introcam.c:658`).
  - Vertical arc: `#define COSINE_ARC(t) (-((cos(ANGLE_DTOR(t*360)) - 1) * 0.5f))` (`introcam.c:580`); applied `Arc = COSINE_ARC(Blend) * 15 * SCALING_FACTOR` to `m_View.m_vEye.y` and `m_ViewC.m_vEye.y` (`introcam.c:698`).
  - Camera orientation derived from eye/focus by `CCameraView__CalculateXYRotation` (`camera.c:272`, called at `camera.c:774`); projection uses `fov = m_FieldOfView * m_YScale` (`camera.c:950`) and `guPerspectiveF` (`camera.c:979`). FOV default 47.5° vertical, `scaling.h:23`; source screen 320×240, aspect 4:3, `scaling.h:18–19`.
  - Camera shake: `CCamera__SetShakeY(pThis,20)` at `introcam.c:638`; `CShake__Set` sets `m_Shake` (`camera.c:198`), `CShake__Update` (`camera.c:208–238`): amp starts at `2 * lastShake` (=40 for 20), angle starts 90°, `Shake = sin(angle)*amp`, `angle += amp*2*3*step`, amp decelerated by `DecelerateVarFLOAT(&amp,6)`, global decay `frame_increment*3`; added to eye X/Y/Z at `camera.c:884–886`.
- Intro camera ends: at stage time >3s or Start pressed it switches `MODE_TITLE` (`introcam.c:683`); no separate roar call anywhere in `introcam.c`.

---

## 5. Texture sets and atlas plan

**Plan: 22 source sets → 2 environment atlases + 1 generated effects atlas = 3 textures / 6 meshes.**

| Texture | Size / format | Bytes | Contents |
|---|---|---:|---|
| `atlas_env_a` | 256×256 RGB565 | 131,072 | Opaque prelit environment/logo textures and sky: sets `153,161,164,167,168,169,313`, static frame of `632`; sky crop. |
| `atlas_env_b` | 256×256 RGBA4 | 131,072 | Masked/cutout textures: sets `154,158,159,160,163,165,166,170,171,172,175,222` (222 is arrow); set `891` untextured. |
| `atlas_fx` | 256×128 RGBA4 | 65,536 | Generated: ribbon gradient strip, white-hot/cyan burst composite, blue smoke sprite. |
| **Total** | | **327,680** | 71.4% of 458,752 ceiling |

Wrap / seam handling:

- Engine material flags determine clamp vs wrap: `MATERIAL_DECAL_TEXTURE` (`0x20`) gives `G_TX_CLAMP` for both axes; all others default `G_TX_WRAP` (`geometry.c:1008`, `geometry.c:1868–1876`). In level 42, **set 160** is the clamped decal (`0xEC`); the `0x48`, `0xCC`, `0x8C` sets are wrap-enabled.
- For all atlas textures: pack with 4-texel gutters (edge-colour bleed; alpha=0 for cutouts); inset UVs half a texel; no mip maps; sampler clamp 33071; use RGB565/RGBA4 only (RGBA8 broken on HOME Menu — Forsaken `SPEC.md:62–63`, README `:95–96`).
- If source UVs cross integer repeat boundaries (detected during bake), **split the polygon at integer UV lines and duplicate vertices** so each repeated tile maps into a single clamped atlas cell; no hardware repeat on atlas sub-rects.
- **Sky:** treat as the only true wrap texture; the source camera angles are zero (no rotation), so only the front cone is visible. Bake the visible front-hemisphere cone/clamp cell into `atlas_env_a`; no 360° seam is exposed.
- **Foliage/cutouts:** masked sets use alpha cutout (not blend): RGBA4 alpha = 0/15, `MATERIAL_MASK` semantics; padding under silhouette uses bled RGB + alpha 0 so bilinear doesn't pull neighbouring cells.
- **Set 632:** if source frame animation is visible in the reference, freeze to best static frame; texture animation support is unverified (see assumptions).

---

## 6. Mesh / bone / animated-member budget

HOME/CGFX constraints from sibling repos: ≤8 meshes, ≤8 bones, ≤4 animated members, ≤458,752 texture bytes, uncompressed CGFX <512KiB. Sibling terminology: pycgfx creates model `COMMON` and skeletal animation group `COMMON`; its first skeleton bone is literally named **`Scene root`** (seen in probe: `['Scene root', 'scene', 'arrow']`). "Root bone" below means that first bone.

| Mesh | Bone (parent) | Material / texture | Geometry | Animated member |
|---|---|---|---|---:|
| `env_a` | `scene` (child of scene root, billboard 5, at origin) | `atlas_env_a` | Merged opaque jungle + logo + sky subset from 16 models/136 instances | `scene`: T (and Rx pitch if honored) |
| `env_b` | `scene` (same bone; multiple meshes per bone proven by MDK v3) | `atlas_env_b` | Merged cutout foliage/foreground cards + masked environment pieces | same `scene` member |
| `arrow` | `arrow` (child of scene root, billboard 5, origin) | shares `atlas_env_b` material | Model 494 arrow (~40 tris/105 verts) | `arrow`: T (roll only if hardware honors it) |
| `ribbon_swoosh` | `arrow` (same bone) | `atlas_fx` | 3 radial blue ribbon strips/quads | follows `arrow` member |
| `burst_hot` | `burst_hot` (child of scene root, billboard 5, origin) | `atlas_fx` | white-hot core + cyan cloud billboard quads | `burst_hot`: T/R/S |
| `smoke` | `smoke` (child of scene root, billboard 5, origin) | `atlas_fx` | blue smoke billboard quads | `smoke`: T/R/S |

Totals:

| Resource | Plan | Limit |
|---|---:|---:|
| Meshes | **6** | 8 |
| Bones (incl scene root) | **5** (`Scene root`, `scene`, `arrow`, `burst_hot`, `smoke`) | 8 |
| Animated members | **4** (`scene`, `arrow`, `burst_hot`, `smoke`) | 4 (maxed) |
| Texture bytes | **327,680** | 458,752 |
| Geometry | ~2.9k tris / ~4.4k verts incl FX; est. ~140–170KiB with headers | — |
| CGFX total | est. ~470–500KiB; must verify at build | 512 KiB |

Notes:
- Four animated members is a hard ceiling in the plan; no independent fifth animated bone is available. Ribbon rides arrow; hot burst and cloud share `burst_hot`; smoke gets its own member.
- Arrow 360° roll is an assumption: billboard-5 rotation animation was not proven on hardware; fallback per approval: ship arrow without roll if probe inconclusive/roll ignored. Report the result.
- One animated `scene` bone must carry the full inverse-camera motion; if pitch rotation is ignored by billboard-5 hardware, approved fallback is depth-sliced Y translation.

---

## 7. Camera parameters and conversion math

### HOME Menu banner camera (siblings)

- Forsaken: `banner/SPEC.md:132–134`, `banner/build_banner.py:60–62`: perspective camera, position **`(0, 1, 44.786)`**, looking down **−Z**, vertical FOV **30° = 0.523599 rad**, aspect **400/240 = 1.6667**, near **26.5**, far **1000**. View height at depth z: `2·(44.786−z)·tan 15°`, centered at y=1.
- MDK v3: `mdk_banner_source.zip:build_scene.py:60` (`CAM_Y, CAM_D, YFOV, ASPECT = 1.0, 44.786, 0.523599, 1.66666666667`) and `sim.py:64`.

### Game camera in the zoom shot

- Scale `SF = SCALING_FACTOR = 1024/100 = 10.24` (`scaling.h:8`).
- Eye start `(0, 5·SF, −194·SF)`; eye end `(0, 5·SF, −9·SF)`; focus fixed `(0, 5·SF, 15·SF)`; camera track angles zero (`introcam.c:486`, `473–490`).
- Zoom stage lasts 1s; total 3s (`introcam.c:467–468`).
- Let `b = clamp(StageTime / 1.0, 0, 1)` (`Blend`). Eye z linear between start/end; focus distance along z:
  `D_g(b) = (24 + 185·(1−b))·SF`; start `209·SF = 2140.16`, final `24·SF = 245.76`, distance ratio **8.708×**.
- Arc: `arc(b) = (1 − cos(2πb))/2 = sin²(πb)`; eye y += `15·SF·arc(b)` (`introcam.c:580,698`).
- Because focus is fixed, camera pitch from eye→focus is
  `θ(b) = atan2(arc(b)·15·SF, D_g(b))`, peak **7.337°** at b=0.5 (`D_g=116.5·SF`).
- Game FOV: **47.5° vertical** (`scaling.h:23`; level 42 region-set value also 47.5); source aspect **320×240 = 4:3** (`scaling.h:18–19`; projection `camera.c:950,979`). Port widescreen is optional; reference framing must be verified.
- Shake: `CCamera__SetShakeY(pThis,20)` at stage 1s (`introcam.c:638`); `CShake__Update` (`camera.c:208–238`) adds `sin(angle)·amp` to eye Y; amp starts `2·20=40`, initial angle 90°, angle advances by `amp·6·frame_increment`, amp decays via `DecelerateVarFLOAT(amp,6)` and global `frame_increment·3`; sample at engine ticks, then resample to 60fps.

### Conversion to fixed HOME camera

Goal: HOME camera cannot move, so move the scene root by the inverse of the game camera motion and pre-warp geometry to compensate FOV/aspect.

- **Axis pre-warp** for source→banner coordinates (camera-relative):
  - vertical/depth: `kY / kZ = tan(15°) / tan(23.75°) ≈ 0.609`;
  - horizontal/depth: `kX / kZ = tan(15°) · (400/240) / (tan(23.75°) · (4/3)) ≈ 0.761` (use 16/9 source only if reference framing confirms it).
  - choose `kZ` so final composition sits inside HOME near/far and fills the oval; no direct camera FOV animation exists.
- **Root motion:** animate `scene` root with inverse camera translation (`T_z` for the −194→−9 z push; `T_y` for vertical arc offset; `T_x=0`) and inverse X pitch `R_x = +θ(b)` (camera looks down as eye rises; scene rotates so top faces tip toward fixed camera). Camera yaw/roll are zero in `ZoomLogoPosTrack`; only Z push, Y arc translation and X pitch are needed. Shake is another Y translation sampled from `CShake__Update`, added around stage 1s. Focus must remain centered; exact inverse camera transform applies translation compensation around HOME eye:
  - Using uniform probe normalization (`S = 44.786 / (24·SF) = 0.182239`, `K_Y = S · tan15/tan23.75 ≈ 0.1110`), the probe used these curves over first 1s then held:
    - `T_z(b) = −44.786 · (185/24) · (1−b) = −345.225·(1−b)` (start −345.2 → final 0)
    - `T_y(b) = −K_Y · arc(b) · 15·SF` (0 → −17.046 → 0 at peak)
    - `R_x(b) = +atan2(arc(b)·15·SF, D_g(b))` (0 → +7.337° → 0)
  - The full Phase 2 pre-warp is non-uniform, so the exact inverse camera rotation is not a rigid TRS once pitch is nonzero; 7.3° pitch is small, but validate framing against reference. **Unresolved risk:** billboard-5 rotation animation is untested; if ignored use approved depth-sliced Y translation fallback.
- **Timeline anchor:** engine zoom stage 0 = reference `f_0040`; approved banner start `f_0045` is +0.1668s into engine zoom; stage 1.0s (`SOUND_GENERIC_143`/burst/shake) lands `f_0069`–`f_0070`; final pose hold begins `f_0107`. Generate native 60fps keys from engine curves; verify against reference at matched unique-frame timestamps.
- **Camera preview validation context:** siblings use offline software previews (`/mnt/nas/Development/forsaken/banner/preview_banner.py`, which generates `preview.gif`/`preview_final.png`; MDK `mdk_banner_source.zip:sim.py` projects at 400×240 with the same HOME camera) and a minimal `test_app` CIA (`forsaken/banner/test_app/build_cia.sh`, `bannertool` SMDH + `makebanner`, `makerom`) for on-console validation. Previews are explicitly approximations; the exact comparison/renderer for Turok Phase 2 must be documented and validated against hardware before reporting.

---

## 8. Evidence table for limits and assumptions

| Claim | Evidence (files/lines) | Status |
|---|---|---|
| Uncompressed CGFX < 512KiB | Forsaken `banner/SPEC.md:56`, `banner/build_banner.py:156` (`CGFX_LIMIT=0x80000`); MDK `mdk_banner_source.zip:make_cgfx.py:33,199` | Hardware/sibling-established HOME limit |
| ≤458,752 texture bytes | MDK `make_cgfx.py:34–35`: `KNOWN_GOOD_TEX = 458752` ("Astra's 4-mesh MDK banner, ran on the owner's New 3DS 2026-11-27 (Forsaken: 360,448)"), README `:133`; Forsaken budget 488,856 B at `SPEC.md:267` | Sibling-tested ceiling, not an official Nintendo number |
| ≤8 meshes / ≤8 bones / ≤4 animated members | MDK `make_cgfx.py:15–16,35,193–198` (`LIMITS = dict(meshes=8, bones=8, members=4, tex=KNOWN_GOOD_TEX)`); README `:33–40,128–133` ("budget this banner's freeze taught"); Forsaken shipped 4 meshes/6 bones/3 members | Sibling safety envelope; not a measured hardware cliff. Treat as hard budget |
| No material colour animation | Forsaken `SPEC.md:291–298` (tests 3–6: HOME ignored animated TEV/material colour), `build_banner.py:647–648`; MDK `make_cgfx.py:158–159`; README `:90–98` | Hardware-tested; do not rely on it |
| No skinning; rigid node TRS only | Forsaken `SPEC.md:57–60`, `build_banner.py:651–656`; MDK `make_cgfx.py:175–192`; MDK `build_scene.py:3–16` records v2 freeze (30 meshes / 31 bones / 29 members / 514,808 B CGFX) | Hardware-tested (soft skinning freezes) |
| No texture animation | No sibling hardware test found. MDK v3 avoided it via baked frame quads and one bone's Y translation (`build_scene.py:3–24`); Forsaken uses node scale instead of alpha (`SPEC.md:291–299`) | **Untested assumption**; plan freezes set 632 and avoids frame animation |
| YAxial billboard 5 on root bone at origin pins rotation | Forsaken `SPEC.md:67–89`, `build_banner.py:455–465,563–565,626–637`; MDK `build_scene.py:280–293`, `make_cgfx.py:160–173`, README `:51–59` | Hardware-tested for flat layers and spin-on-axis drill; **not tested for a volumetric 3D diorama on one billboard bone** |
| Rotation (X pitch / Z roll) animates on a billboard-5 bone | No sibling test; Forsaken uses rotation only on non-billboard axis seat; MDK uses only translation/scale on billboard bones (`build_scene.py:13–20`) | **Untested assumption** — this is exactly what the Phase 1 probe was meant to test |
| Aspect pre-warp + inverse camera produces matching framing | Derived mathematically; not hardware-tested | **Untested assumption/Phase 2 verification** |
| Probe result | Probe CIA built and uploaded; **box probe was inconclusive on hardware** (no verdict received) | **Blocking assumption status — do not treat as passed** |

---

## 9. No-rotation rig from siblings

Rule (`../t2k/docs/DOCTRINE.md` quoted in Forsaken `README.md:100`): **"The billboard pins the turn; the origin kills the orbit."**

- Forsaken `SPEC.md:67–89`:
  - HOME Menu turns the whole model about vertical axis through model origin.
  - A billboard **does not carry over to children** (test 1).
  - Each layer that must stay still is its own **root-level bone at origin** with **billboard mode 5 (YAxial)**, placement baked into vertices. Billboard replaces bone world rotation (cancels HOME yaw); origin prevents translation sweep. Neither alone is enough.
  - A spinning mesh can only spin in place if on turn axis (x=0,z=0), using a non-billboard seat and own rotation animation.
- Implementation lines: Forsaken `banner/build_banner.py:455–465` (layer modelling rules), `:563–565` (`bones[name].billboard_mode = BillboardMode.YAxial`), validation `:626–637` (billboard mode 5, origin, axis). GlTF/rig hierarchy in `banner/SPEC.md:140–164`.
- MDK v3 equivalent: `mdk_banner_source.zip:build_scene.py:280–293` (root-level nodes named bg/kurt, extras billboardMode 5, rest at origin, offsets baked into vertices), `make_cgfx.py:160–173` (patches/checks billboard 5), README `:51–59`.
- Turok plan: `Scene root` → direct children `scene`, `arrow`, `burst_hot`, `smoke`, each rest `(0,0,0)` with billboard 5; all placements in vertices; all animation on those bones. Do not parent moving meshes to another moving bone. The arrow roll quad probe sits at origin with its quad centered on the Z axis so a Z roll would spin in place; that assumption is untested on hardware.
- Material draw order: set `transluscency_kind` (CGFX render layer 0–3; deepest/opaque 0, translucent 1–2) per Forsaken `SPEC.md:182–194`, `build_banner.py:575–591`; layer 0 all caused background drawn last. For Turok plan: env layers 0, effects layer 2 (or blend layers as required), verify on hardware.

---

## 10. Engine effects and CGFX reproduction

Engine source (`src/PR/tengine/introcam.c`):

- **Ribbons:** At zoom start `m_StageTime == 0`, three `CFxSystem__AddObjectSwoosh` objects are attached to `pArrow` (`introcam.c:621–623`) from `IntroArrowSwooshInfo` (`introcam.c:546`); three 2-vertex edges, 120° apart. Start colour (10,10,255) at alpha `MAX_OPAQ/4`, end (0,0,55)/0; lifetime 1.0s, fade-out starts at 0.8s, edge lifetime 0.5s. Dynamic ribbon geometry in `src/PR/tengine/fx.c` (`CFxSystem__AddObjectSwoosh`, `CSwoosh` simulation). Arrow orientation rotates around camera Z (arrow track); swooshes rotate with arrow.
- **Particle burst:** At `StageTime >= 1s`, `introcam.c:647–648` triggers `PARTICLE_TYPE_GENERIC39` (numeric 132, `parttype.h:141`) and `SOUND_GENERIC_143`; `introcam.c:638` sets shake ±20. Particle table definitions for type 132 (decoded from cartdata root `isParticleEffects`/particle table):
  1. 10–20 particles (`ParticleRandom=10`), 17 frames @20fps, texture set **936**, colour white → (39,201,248), size ~1.16, negative gravity;
  2. 1 particle, 5 frames @30fps, texture set **940**, white→blue, fade delays in/out, size ~0.6;
  3. 3 particles, 11 frames @30fps, texture set **924**, blue/white, size ~0.25.
  Particle sprites use frame-animated textures; camera shake starts at burst. No custom shader/particles in CGFX.
- **CGFX plan:** no particles or material/alpha animation; node TRS only.
  - `ribbon_swoosh`: 3 flat translucent blue ribbon strips/quads on arrow bone with baked RGBA4 blue-gradient texture; scale-collapse to disappear (no alpha fade).
  - `burst_hot`: white-hot core + cyan halo baked into RGBA4 billboard quads on `burst_hot` bone; scale/T/R animation for expansion and collapse.
  - `smoke`: blue smoke RGBA4 billboard on `smoke` bone; grows/translates outward; scale-collapse to disappear.
  - **Fade fidelity:** parts that fade in the original cannot do true material alpha fade in CGFX. Ribbons/hot/smoke appear and disappear by **scale from/to ~0.001** (plus translation/rotation), not opacity crossfade. At 60fps the scale transitions look like rapid grow/shrink rather than alpha dissolve; smoke and hot burst are expected to be visibly geometric collapses at the end. If hardware supports some alpha/material animation contrary to Forsaken tests, do not rely on it; record if used.
  - Four-member allocation: `scene`, `arrow` (includes ribbons), `burst_hot` (core+cloud), `smoke`. This limits separate per-layer fades; report that tradeoff.

---

## 11. Phase 2 build/verification requirements

- Do not start until hardware probe verdict is recorded.
- Extract/merge level 42 environment + logo; player model 483 excluded; arrow model 494 kept separately.
- Atlas 22 texture sets as §5; set 160 clamp/decal; split tiled UVs; sky front cone; set 632 frozen frame (report what it is on screen and selected frame).
- Cull every triangle never inside banner view during move before merging. If over 512KiB/458,752: first remove never-seen geometry, second reduce atlas resolution of distant pieces, third **stop and ask**.
- Aspect fill: source 4:3 → banner 5:3 (400×240); inspect extra width across entire move; extend sky/jungle geometry/backdrop as needed so no visible scene/sky edges; report fill method.
- If probe shows pitch ignored: depth-sliced Y translation fallback. If roll ignored: ship arrow without roll. Report both.
- Verification stays: side-by-side images at matching timestamps against unique reference frames, per-frame difference score, max 3 rounds, then report. State renderer/preview method and how preview was validated against real hardware in sibling repos (see §7 note; must be explicit).
- Build output must be installed with SMDH `extendedbanner` bit set (`u32` at `0x2028`, bit `0x20`; probe verified `0x25` at that byte with bannertool `-f visible,allow3d,recordusage,extendedbanner`).

---

## 12. Build and CIA integration steps

### Tooling

- pycgfx pinned commit `6c2e0cd53a5f4c3265b9aa9a1f30806f8291116e`; Forsaken `banner/setup_tools.sh` clones it to `banner/.tools/pycgfx`, creates `banner/.tools/venv`, installs `gltflib pillow numpy`. Python ≥3.12.
- Bannertool at `tools/3ds-cia/bannertool` (supports `makebanner -ci` and `-ca`, `makecwav`, `makesmdh` with extendedbanner); makerom at `tools/3ds-cia/makerom`; ffmpeg/convert available.
- Probe environment was built at `/tmp/turok_banner_probe/.tools` (pycgfx clone + venv), script `banner_probe/make_probe.py`; reproducible copy of tooling still under `/tmp`.

### Planned Turok banner pipeline (Phase 2)

1. Add `banner/build_banner.py` (adapt Forsaken `banner/build_banner.py`):
   - inputs: level 42 extracted geometry/textures, `turoksnd/gamesfx/pcgren1a.aif`, `SOUND_GENERIC_143` samples 41/157;
   - outputs: `assets/banner.cgfx` (or `banner/build/turok_banner.cgfx` copied/install), `banner/build/turok_banner.wav` / `banner_audio.wav`, and `.bnr`;
   - validation inside generator: model `COMMON`, skeletal animation `COMMON`, no material animation, no skinning, all members Transform type 5, billboard 5 on root scene/arrow/burst_hot/smoke bones at origin, bone order matches glTF, textures power-of-two ≤256 RGB565/RGBA4, ≤8 meshes/8 bones/4 members/458,752 texture bytes, CGFX <512KiB.
2. Build CWAV:
   - mix `pcgren1a.aif` starting at +0.40s; trigger `SOUND_GENERIC_143` with sample 41 at +0.83s and sample 157 at its engine delay (18 frames); no music; trim ≤3s; stereo PCM16 (sibling/Turok convention 32 kHz).
   - `tools/3ds-cia/bannertool makecwav -i banner.wav -o banner.cwav` (or sibling `make_cwav.py` / pass WAV with `-a`).
3. Build BNR:
   - `tools/3ds-cia/bannertool makebanner -ci assets/banner.cgfx -ca banner.cwav -o banner.bnr` (or `-a WAV`); Forsaken `Makefile.3ds:734–741` model.
4. Modify `Makefile.3ds` (current line refs):
   - current static banner wiring: `BANNERTOOL ?= tools/3ds-cia/bannertool` line 38; `CIA_IMAGE ?= turok.jpg` line 43; `CIA_AUDIO ?= turok.wav` line 45; `$(CIA_DIR)/banner.png` lines 315; `$(CIA_DIR)/icon.smdh` using `makesmdh ... -f visible,allow3d,recordusage` lines 322–324; `$(CIA_DIR)/banner_audio.wav` ffmpeg stereo 32k PCM16 lines 326–328; `$(CIA_DIR)/banner.bnr` using `-i png -a wav` lines 329–330; `$(OUTPUT).cia` dependency and `makerom` call lines 354–357; release `.3dsx` uses `$(CIA_DIR)/icon.smdh` lines 401–403.
   - Add `BANNER_CGFX ?= assets/banner.cgfx` (fall back to existing PNG path if absent, as Forsaken SPEC `:114`), change BNR rule to use `-ci $(BANNER_CGFX)` when present, preserve fallback.
   - Create a CIA-only SMDH with `extendedbanner` (`bannertool makesmdh ... -f visible,allow3d,recordusage,extendedbanner` or copy + set bit `0x20` at byte `0x2028`; verify byte); leave `.3dsx` SMDH unchanged; point CIA `-icon` at CIA SMDH.
   - Keep `banner.bnr` and `banner_audio.wav` in CIA dependencies; Turok CIA also stages retail ROM in RomFS and runs unaligned-stores gate (`Makefile.3ds:354–357`).
5. Release/build only after Phase 2 approval; do not push to archive.org unless explicitly asked (standing directive requires "push to production"/release ask; not requested here).

### Probe app/CIA reference steps (already used; for repeat testing)

- Temporary app at `/tmp/turok_banner_probe/app` (copy of Forsaken `banner/test_app/Makefile`, `probe.rsf` modified UniqueId `0xf7054`, Title `TurokProbe`, ProductCode `CTR-P-TPB1`; source `source/main.c` hello/probe screen).
- Build: `DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -C /tmp/turok_banner_probe/app -j8` → `app.elf`.
- SMDH: `bannertool makesmdh -s "Turok Banner Probe" -l "..." -p "TurokPort" -i icon.png -f "visible,allow3d,recordusage,extendedbanner" -o out/probe.smdh`; verify `d[0x2028] & 0x20`.
- BNR: `bannertool makecwav -i scene/probe_tone.wav -o scene/probe_tone.cwav`; `bannertool makebanner -ci scene/probe.cgfx -ca scene/probe_tone.cwav -o scene/probe.bnr`.
- CIA: `makerom -f cia -o out/turok_banner_probe.cia -rsf probe.rsf -target t -exefslogo -elf app.elf -icon out/probe.smdh -banner out/probe.bnr -DAPP_ROMFS="$PWD/romfs"`.
- FTP upload: `curl -sS -T turok_banner_probe.cia ftp://192.168.4.90:5000/cias/turok_banner_probe.cia`; remote `/cias/` is the console's existing animated-banner test folder (also has `banner_AB1.cia` etc.). `/cia/` also exists; probe uploaded to `/cias/`.

---

## 13. On-disk reference and probe files

Reference:

- `/tmp/turok_banner_ref/ref.mp4` (reference download)
- `/tmp/turok_banner_ref/frames/f_00001.png` … `f_00142.png`
- `/tmp/turok_banner_ref/audio/roar_ref.wav`
- `/tmp/turok_banner_ref/contact_every5.png`, `contact_segment.png`, `seg_every5_big.png`, `seg_abrupt_big.png`, `sheet_small.jpg`
- Mapping formula in §1.

Probe artifacts (workspace + temp):

- `/mnt/nas/Development/turok/banner_probe/turok_banner_probe.cia` — **SHA1 `4dd1211a4b747888d042d8330b506b84bd62ca9f`**, 250,816 B; uploaded to console `/cias/turok_banner_probe.cia` (250,816 B verified via FTP).
- `/mnt/nas/Development/turok/banner_probe/probe.cgfx` — SHA1 `bcebb84207ca6177ee9513ecfea7e47287f5c1c3`, 61,480 B.
- `/mnt/nas/Development/turok/banner_probe/probe.bnr` — SHA1 `1d938196972dc590dd9b3ca9f8280bc0dc1bbea0`, 136,432 B.
- `/mnt/nas/Development/turok/banner_probe/probe_tone.wav` — 1.000s, stereo, 32000 Hz, pcm_s16le; SHA1 `7033e4368a8d591837a3aea867954a8a96bbc415`.
- `/mnt/nas/Development/turok/banner_probe/make_probe.py` — probe scene generator/patcher.
- `/tmp/turok_banner_probe/` — build workspace: `make_probe.py`, `scene/` generated PNG/gltf/bin/cgfx/cwav/bnr/wav, `app/` app ELF/SMDH/BNR/CIA, `.tools/` pycgfx @ `6c2e0cd` + venv.

Probe content recap (needed to interpret hardware report):

- `Scene root` with two origin-rest billboard-5 bones: `scene` (five shaded 3-D boxes: red near-left, green far-top, blue mid-bottom, yellow near-right, magenta far-right; final play spread almost full 5:3 width at x≈8–390/y≈0–238 of 400×240) and `arrow` (one 8×2 world-unit cyan/white/red arrow quad at z=+12 centered on Z axis).
- 60 fps, 3s looping; first 1s: z push `T_z −345.225→0`, Y arc `0→−17.046→0`, X pitch `0→+7.337°→0`; arrow Z roll `0→360°`; `1–3s` final pose held; 1s 440Hz stereo test tone.
- Expected/failure signatures to record from hardware:
  - **Parallax:** near boxes grow/shift outward faster than far boxes (at 0.5s near red ~18% final size, far green ~34%; final all ~100%). Failure: all scale uniformly/flat.
  - **Y arc:** box cluster dips ~20px down around 0.5s then returns. Failure: stays centered.
  - **X pitch:** boxes tilt/shear with bright top faces visible and near/far vertical offset (far green `y≈99–124`, lower/depth boxes extend to `y≈179` at 0.5s). Failure: boxes zoom/dip but stay upright/flat-on.
  - **Arrow roll:** arrow bar spins one full in-plane turn in first 1s (horizontal pointing right at t=0, vertical at 0.5s, horizontal at 1s), fixed screen position; failure: permanently horizontal (or orbits if pivot/binding wrong).
  - **Scene rotation:** expected fixed upright boxes apart from small programmed X pitch; final 1–3s completely still. Failure: continuous yaw/orbit of boxes and/or tumbling arrow, final hold never still.
  - **Audio:** 1s tone. Failure: silence/mono.
- **Box probe was inconclusive on hardware: no verdict was reported.** Record the user's actual observations before enabling Phase 2 effects/timing.

Sibling reference paths:

- `/mnt/nas/Development/forsaken/banner/`: `build_banner.py`, `preview_banner.py`, `setup_tools.sh`, `SPEC.md`, `README.md`, `test_app/{Makefile,source/main.c,banner_test.rsf,build_cia.sh}`; `decode_bones.py`; assets under sibling `assets/`.
- `/mnt/nas/Development/mdk-sdl/banner/v3/`: `README.md`, `mdk_banner_source.zip` (members `build_scene.py`, `make_cgfx.py`, `make_bnr.py`, `make_cwav.py`, `sim.py`), `mdk_banner_v3.cgfx/.bnr`, `mdk_banner_sim.mp4`.
- Turok sources used for facts: `src/PR/tengine/introcam.c`, `camera.c`, `scaling.h`, `sfx.h`, `cartdir.h`, `romstruc.h`, `aistruc.h`, `parttype.h`, `geometry.c`; `tools/tex_census_warps.txt:206`; `tools/3ds-cia/README.md`; `Makefile.3ds`.
- Turok sample files: `turoksnd/gamesfx/pcgren1a.aif` (roar decision; `.n64` beside it), `turoksnd/sequences/roar.aif` (different 22050 Hz 1.059s sample; not the reference match), game music sequences under `turoksnd/sequences/`.

**Reminder:** the box probe was inconclusive on hardware; Phase 2 must not begin until the probe result is known/re-run. No build or extraction was performed for this handoff.
