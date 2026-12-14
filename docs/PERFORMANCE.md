# Faster rendering: what each switch does, and what it measured

The work behind this page started from one question: can an e3d game draw its 3D at 640x480 on the
ESP32-P4 and still run fast? Karting HD (`tools/make_karting_hd.py`) is that test: Space Karting
with its 3D view at twice the size. Every number below was measured on a Waveshare ESP32-P4 7B
(chip v1.x, launcher 0.46), on 30-second races, unless it says otherwise.

## What changes for the games that already exist

Nothing they can see. Every switch below is off by default except one, the faster rows, and that
one draws exactly the same pixels.

Checked on the host (`E3D_HOST`), comparing this engine with `main`:

- Cinderhorn (2 levels), Skyguard (waves 1 and 5), Skyrift (2 tracks) and Space Karting: every
  screenshot identical, built with and without fused multiply-add.
- Space Karting in High FPS: identical except the distant mesas, which this branch fixes (below).
- 300,000 random triangles (every mode, dither on and off, colours in and out of range, band
  edges, the guard band): the bands hash identically without fused multiply-add. With it, 26 of
  the 300,000 differ by one step of one colour on one pixel: the new code around the setup
  changes where the compiler fuses a multiply and an add. None of Gil's games shows such a pixel.

## The switches

| `e3d_params` / API | default | pixels | on the board |
|---|---|---|---|
| faster smooth and floor rows | on | identical | rows 10.2 to 9.4 million cycles on one frame; 24.7 to 25.4 / 25.9 fps with the next line |
| `precompute_setup`, `prepare_bands` | off | identical | on in Karting HD; set up ahead from 2 bands: 25.4 / 25.9 fps, from 3: 24.9 / 24.9 |
| `constant_spans` | off | identical | on in Karting HD: 35,000 to 85,000 pixels a frame take it |
| `fast_fog` | off | identical | on in Karting HD |
| `fast_dither` | off | identical | not measured |
| `cache_setup` | off | identical | not measured |
| `simd_raster` (PIE, 8 pixels at a time) | off | identical | **slower** in Karting HD: 17-18 fps against 21.5 |
| `e3d_set_interleave` | off | half the columns a frame | **slower** in Karting HD: 17.5 fps against 22.2 |
| `sky_light`, `ground_light`, `fill_light` | 0 | when set | lights the faces turned up, down and to the camera |
| `profile` | off | identical | cycle counts of smooth triangles (below) |
| `-DTILE_H=8` (a build flag) | 16 | identical | no faster by itself; frees 36 KB of internal RAM at 640 wide |
| `-DE3D_FAST_DEFAULTS` (a build flag) | | identical | every exact switch on at `e3d_create` |

The two slower switches are kept off, for a game whose rows are long. On these games a row costs
more before its first pixel than its pixels do, so drawing fewer pixels, or eight at a time,
saves little.

## Where a frame's time goes

`e3d_stats` gains the raster's three parts, in CPU time over both cores: `t_bg_us` (background
rows and buffer clears), `t_tris_us` (the primitives) and `t_copy_us` (writing the bands out).

With `profile` on, smooth triangles are counted in CPU cycles: setting a triangle up for a band
(`cyc_setup`), then its rows (`cyc_rows`), with how many triangle-band pairs, rows and pixels
(`prof_calls`, `prof_rows`, `prof_px`). Fitting rows and pixels against the row cycles over 67
five-second samples gave, at 640x480:

| | CPU cycles |
|---|---|
| a row, before its first pixel | about 143 |
| a pixel | about 18 |
| setting a triangle up for a band | about 578 |

Rows there are 9 pixels on average, so what a row costs before its pixels was as large as the
pixels themselves. The faster rows take the dither and mode tests, and the knee between the
triangle's two edges, out of that loop.

Karting HD starts every race on the same frame (6,392 triangle-band pairs, 36,783 rows, 317,290
pixels), so its first log line compares builds directly:

| build | setting triangles up | their rows |
|---|---|---|
| before the faster rows (Karting HD 0.8) | 3.5 million cycles | 10.2 million cycles |
| faster rows, set up ahead from 2 bands (0.9) | 3.0 million cycles | 9.4 million cycles |

## A fix in High FPS

At a render scale under 100%, a game's background rows were drawn at the smaller width. Space
Karting's skyline looks each column up in a table made for the full width, so in High FPS the
distant mesas between the canyon walls were missing or misplaced. The row is now drawn at the full
width and the columns the smaller frame needs are taken from it. At 100% nothing changes.

## Karting HD on the board

| Karting HD, mode HD | frames a second |
|---|---|
| first 640x480 version | about 15 |
| round karts only where they are big on the screen | 21.2 / 20.8 |
| launcher built with 128-byte L2 cache lines | 23.9 / 23.1 |
| HUD side bars copied only where they changed | 24.7 (peaks 27.6) |
| faster rows, triangles over 2 bands set up ahead | 25.4 / 25.9 (worst second 23.2 / 23.5) |

Space Karting at 320x240 runs at 31 to 37 on the same board.

## The launcher's L2 cache lines

`CONFIG_CACHE_L2_CACHE_LINE_128B=y` instead of the 64-byte default made everything that reads or
writes PSRAM faster in Karting HD, at no cost in internal RAM (the cache stays 128 KB):

| Karting HD 0.7, mode HD | 64-byte lines | 128-byte lines |
|---|---|---|
| frames a second | 21.2 / 20.8 | 23.9 / 23.1 |
| geometry | 8.8 / 9.3 ms | 6.5 / 7.6 ms |
| writing the bands out (both cores) | about 9-10 ms | about 5.5-6 ms |
| filling pixels | about 10 million cycles | unchanged |

A 256 KB L2 cache brought nothing more. The setting belongs to the firmware an app runs on, so it
is in the example's `sdkconfig.defaults` here, and proposed for the launcher separately.
