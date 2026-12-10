# High FPS mode

A second quality mode for e3d games. A game offers **Standard** and **High FPS** in its pause
menu, and the player can switch between them while playing. High FPS trades some picture quality
for a steadier, higher frame rate.

Measured on the Guition 7" board (chip v1.x, launcher 0.40.3), December 2026.

![Dustline at each setting, same moment of an autopilot lap, with 2x close-ups of the car](images/high_fps_compare.png)

## What "high FPS" can mean on this board

The display path paces the 7" board at about **60 fps**. The compositor logs about 8.8 ms of PPA
scaling per frame plus a wait for the flip. Once the engine finishes a frame in about 12 ms, the game
simply waits for the display. A faster mode can't go past 60. What it can do:

- lift heavy games that run at 42-55 fps up to a steady 60;
- remove the slow seconds (the "worst 1 s" figure), which players notice most;
- leave headroom for more on screen.

## Where a frame's time goes

| Game (autopilot) | Geometry | Rasterising | Total game frame |
|---|---|---|---|
| Gorgewing | 4.3 ms | 9.6 ms | 58.5 fps, worst second 54.3 |
| Dustline, evening (fog on) | 6.8 ms | 9.4 ms | 49.8 fps, worst second 42.6 |

Both phases already run on both cores. On top of the 3D: game logic about 1 ms, scene setup about
0.7 ms, HUD 2 to 3 ms.

## The options, measured

Each run is an autopilot lap of Dustline's Pine Valley (evening look, fog on) or 60 s of Gorgewing.
Times are the engine's geometry + rasterising per frame.

**Render scale.** The engine draws the 3D view at a fraction of its size and stretches it when
copying bands out. The HUD stays at full resolution, because the game draws it on the full-size
frame afterwards. Nothing changes for the game: the same surface, the same lens, the same touch
mapping.

| Dustline, evening | Engine time | Average | Worst second |
|---|---|---|---|
| 100% (today) | 6.8 + 9.4 = 16.2 ms | 49.8 | 42.6 |
| 75% | 6.6 + 7.9 = 14.5 ms | 54.6 | 46.6 |
| 67% | 6.4 + 7.4 = 13.8 ms | 56.4 | 48.0 |
| 50% | 6.4 + 6.0 = 12.4 ms | 58.8 | 52.0 |

Rasterising falls, but less than the pixel count. The copy-out still writes every pixel of the full
frame, and each triangle is still set up once per band. Geometry doesn't change, so in Dustline it
becomes the limit.

**On top of 67%:**

| Dustline, 67% plus | Engine time | Average | Worst second |
|---|---|---|---|
| no shadows | 6.1 + 7.1 = 13.2 ms | 57.4 | 49.7 |
| flat shading on every object | 5.0 + 7.3 = 12.3 ms | 59.6 | 53.8 |
| no fog | 6.3 + 6.4 = 12.7 ms | 58.4 | 51.0 |
| **all three** | **4.5 + 5.9 = 10.4 ms** | **60.5** | **59.1** |

- **Flat shading** is the best saving after render scale. It removes the per-corner lighting
  (about 220 cycles a triangle) from geometry: 1.4 ms in Dustline. On low-poly art it is hard to
  see (compare the last two pictures).
- **Fog** touches every pixel. At 67% it costs about 1 ms; at full size about 3.5 ms.
- **Shadows** cost little in these two games (200-230 shadow triangles in Dustline, one jet in
  Gorgewing). They cost more in Shardwall and Voidmarch (1.1-1.3k shadow triangles).

**Game-side detail** (Gorgewing, which has two levels of detail per canyon chunk):

| Gorgewing | Engine time | Average | Worst second |
|---|---|---|---|
| today (LOD switch at 96 m, view 440 m) | 4.3 + 9.6 = 13.9 ms | 58.5 | 54.3 |
| LOD switch at 48 m | 3.7 + 9.2 = 12.9 ms | 60.0 | 56.3 |
| view distance 300 m | 3.2 + 9.5 = 12.7 ms | 60.3 | 58.4 |
| render scale 67% | 3.8 + 7.9 = 11.7 ms | 60.5 | 59.9 |
| 75% + LOD 48 m + no shadows | 3.4 + 8.0 = 11.4 ms | 60.5 | 59.8 |

Gorgewing already runs close to the 60 fps ceiling, so its gains show mostly in the worst second.

## Visual cost

- **67%** is the best balance: edges are a little more stepped, and the HUD is untouched.
- **75%** looks uneven: some columns and rows are doubled and others are not. 67% (3 drawn pixels
  across 2 panel pixels in a fixed pattern) is barely worse and faster.
- **50%** is clean 2x pixel doubling. It reads as "retro", and it is the fallback for the heaviest
  scenes.
- Flat shading barely shows on these models. Turning fog off changes the evening mood in Dustline.
  Shadows matter for gameplay in some games, such as judging height in Gorgewing.

## Proposal

### Engine: one call (done)

```c
typedef enum { E3D_QUALITY_STANDARD, E3D_QUALITY_FAST } e3d_quality_t;
void          e3d_set_quality(e3d_t *e, e3d_quality_t q);   /* between frames; takes effect next frame */
e3d_quality_t e3d_quality(const e3d_t *e);                   /* for the game's own choices */
```

**E3D_QUALITY_FAST** does the following:

- **Render scale 67%** (`E3D_FAST_SCALE`). The 3D view is drawn at 67% and stretched as each band
  is copied out; the lens follows, so the framing is the same. Whatever the game draws on the
  target after `e3d_end` (HUD, text) stays sharp. Games can call `e3d_set_render_scale()` after
  `e3d_set_quality()` for another size (25..100); `e3d_render_scale()` reads it.
- **Flat lighting** on every lit object. `E3D_UNLIT` objects are unchanged.
- **No fog.** The engine ignores `fog_density` while fast; the game's value is kept. With
  `fog_keep_bg` false and no background, empty pixels are cleared to the fog colour, so a sky
  that was all fog stays that colour.
- **Shadows and the light glow** are unchanged. Only the game knows whether shadows matter for
  play: it reads `e3d_quality(e)` and sets `par->shadows` itself.

Switching is instant: no surface re-creation and no reallocation. The buffers are sized for 100%,
and 67% only uses less of them.

Measured with the real call, Dustline evening, one autopilot lap, shadows on:

| | Engine (geometry + raster) | Average fps | Worst second |
|---|---|---|---|
| Standard | 6.8 + 9.4 ms | 49.8 | 42.6 |
| `E3D_QUALITY_FAST` | 4.8 + 6.4 ms | 60.3 | 56.6 |

A lap that switched quality every 3 seconds ran clean, and the app left the same 2 allocations
at exit as a normal run.

### Games: one menu row and two knobs

- Add `GM_OPT("GRAPHICS", {"STANDARD", "FAST"}, 2, &g_quality)` to the pause menu. It is saved
  with the other settings. On return, call `e3d_set_quality`.
- Decide about shadows: keep them where they help play (Gorgewing), turn them off in fast mode
  where they are only looks (`par->shadows = e3d_quality(e) == E3D_QUALITY_STANDARD`).
- Games that have their own detail settings also read `e3d_quality(e)`:
  - switch to the far LOD at about half the distance;
  - cut the view distance by about a third, hidden by the horizon or haze;
  - lower particle and shard counts.
- Show "FAST" next to the fps counter when the fps display is on, so measurements are labelled.

### Engine work that would make fast mode better

- **Stretch the copy-out with PIE.** Today it is a C loop per pixel through a column table. With
  PIE, the 50% case (each pixel twice) is a pure shuffle.
- **Bin triangles per band only once** at reduced size. The bands are fewer, but triangle setup per
  band is still the fixed part of rasterising.
- **HUD time grows when frames get faster** (Dustline: 2.0 ms at 100%, 3.3 ms in full fast mode). It
  probably competes for PSRAM with the PPA, which now runs more often. Worth a look in the games'
  HUD code.

## Not measured yet

- The Guition 4.3" (800x480) and the M5Stack Tab5 (1280x720). Both scale with the PPA as well;
  the gains should be similar, but the 60 fps ceiling may differ.
- Shardwall, Voidmarch and Space Karting. Shardwall and Voidmarch have heavy shadows, so the
  shadow switch matters more there.
- v3.x chips.

## Status

The engine part (`e3d_set_quality`, `e3d_quality`, `e3d_set_render_scale`, `e3d_render_scale`)
is in `e3d/include/e3d.h` and `e3d/src/e3d_render.c`. In Standard, the default, the engine
behaves exactly as before. No game uses it yet. The test arguments used for these runs were
taken out of the games again.
