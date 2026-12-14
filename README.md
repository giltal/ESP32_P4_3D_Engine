# ESP32-P4 3D Engine

**e3d** is a software 3D engine for the **ESP32-P4**, originaly developed by **Michael Blostien**. It draws lit, shadowed,
depth-tested triangles into an RGB565 frame on both CPU cores, with the P4's PIE
vector unit and no GPU. On a 400x240 frame it runs scenes of a few thousand triangles
with shadows at about **60 fps**.

<p align="center">
  <img src="docs/images/demo_main.png" width="49%" alt="The demo's main scene: logos, rolling balls and a ring of text over a tiled floor">
  <img src="docs/images/demo_logo.png" width="49%" alt="The logo assembling over the floor, with shadows">
</p>
<p align="center">
  <img src="docs/images/mesh_viewer.png" width="32%" alt="A torus knot converted from STL, 3840 triangles">
  <img src="docs/images/shadows.png" width="32%" alt="A ball and a gem casting shadows on a floor">
  <img src="docs/images/demo_wire.png" width="32%" alt="The main scene in wireframe">
</p>

You can use it two ways:

- As an **ESP-IDF component**, in your own firmware.
- As part of a **PAPP**, an app for the
  [ESP32_P4_Launcher](https://github.com/giltal/ESP32_P4_Launcher).

The repository also has:

- A **Python converter** that turns STL and OBJ models into engine meshes.
- **Five examples**, including a full demo show.
- **Six games** you can install on the launcher: [Shardwall](#a-game-shardwall), a 3D
  brick-breaker, [Voidmarch](#a-second-game-voidmarch), a 3D invaders game,
  [Driftrock](#a-third-game-driftrock), rocks in space in 3D, [Dustline](#a-fourth-game-dustline),
  a rally stage against the clock, [Gorgewing](#a-fifth-game-gorgewing), a jet fighter run
  down a canyon, and [Space Karting](#a-sixth-game-space-karting), flying kart races with bonuses,
  for up to four players on four consoles over ESP-NOW.
- A **[user guide](docs/GUIDE.md)**.
- **[Faster rendering](docs/PERFORMANCE.md)**: the speed switches and what each measured on the board.

All the screenshots on this page come straight from a Guition JC1060P470C board (7"
1024x600 panel). The engine draws 400x240, and the PPA scales it up 2.5x. The frame
rate in the corner of a shot is lower than normal while the screenshot is taken.

---

## Features

- **Lit triangles:**
  - Gouraud and flat shading.
  - One point light with ambient, diffuse and Blinn-Phong specular light.
  - Normals smooth across edges below a crease angle and sharp across steeper ones.
- **Floor and shadows:**
  - A floor layer is drawn as the background.
  - Every other object casts a planar shadow on it, darkened only once per pixel.
- **Effects:**
  - Depth fog.
  - A glow at the light.
  - Wireframe, double-sided and unlit objects.
  - A background image, or a background drawn by a function.
  - 5x7 overlay text.
- **Correct geometry:** near-plane clipping, a perspective-correct depth buffer and
  sub-pixel rasterising.
- **Meshes:**
  - Built in code, made by the sphere and floor helpers, or loaded from a simple text
    format.
  - Converted from **STL / OBJ** by `tools/stl2e3d.py`.
  - Shared by any number of objects, each with its own matrix, flags and colour.
- **Fast on the P4:**
  - Geometry and rasterising both run on **both cores**.
  - The frame is drawn in 16-row bands in internal SRAM.
  - Lighting is batched in **PIE** 16-bit fixed point.
  - Most of the pipeline is integer.
- **Portable core:** one platform header (`e3d_port.h`) has backends for ESP-IDF, the
  PAPP SDK and a desktop test build.

| Limits | |
|---|---|
| Per mesh | 65535 vertices, 21845 triangles |
| Lights | one point light |
| Pixels | RGB565 |
| Not supported | textures, transparency, shadows on anything but the floor |

---

## The examples

| | Example | Kind | What it shows |
|---|---|---|---|
| 1 | [`examples/papp/demo`](#1-the-demo-show) | PAPP | the full show of the original engine: 64 objects, every feature |
| 2 | [`examples/papp/hello_cube`](#2-hello_cube) | PAPP | the smallest program: a mesh built in code |
| 3 | [`examples/papp/shadows`](#3-shadows) | PAPP | floor, shadows, a moving light, the four styles |
| 4 | [`examples/papp/mesh_viewer`](#4-mesh_viewer) | PAPP | STL models: converted at build time or loaded from the SD card |
| 5 | [`examples/idf/guition_p4_7`](#5-bare-esp-idf-firmware-guition_p4_7) | ESP-IDF | the engine without the launcher: panel driver, PPA scaling, double buffering |

### 1. The demo show

`examples/papp/demo` is the original PowerPC engine's demo, rebuilt on e3d. The camera
flies through a scripted show:

| Part | What happens |
|---|---|
| **ARE / YOU / READY** | Spinning 3D letters fly past the camera over a starry sky. |
| **Countdown** | The numbers 9 to 0 tumble towards the camera. |
| **Approach** | The camera rolls down towards the floor, which swings into view. The light's glow appears. |
| **Balls** | Five striped beach balls drop and bounce, with their shadows. |
| **Logos** | One logo rises and flies in, and the striped logo assembles from its parts. |
| **Main** | Everything turns. The balls roll and collide, and a ring of 3D text circles the scene. Then the camera flies away and the show loops. |

<p align="center">
  <img src="docs/images/demo_ready.png" width="32%" alt="READY in 3D letters">
  <img src="docs/images/demo_countdown.png" width="32%" alt="The countdown numbers">
  <img src="docs/images/demo_approach.png" width="32%" alt="The floor swinging into view">
</p>
<p align="center">
  <img src="docs/images/demo_balls.png" width="32%" alt="Bouncing balls with shadows">
  <img src="docs/images/demo_logo.png" width="32%" alt="The logo assembling">
  <img src="docs/images/demo_main.png" width="32%" alt="The main scene">
</p>

The four styles of the main scene, from left: flat, wireframe and fog. Shaded is shown
above.

<p align="center">
  <img src="docs/images/demo_flat.png" width="32%" alt="Main scene, flat shading">
  <img src="docs/images/demo_wire.png" width="32%" alt="Main scene, wireframe">
  <img src="docs/images/demo_fog.png" width="32%" alt="Main scene, fog">
</p>

Inside, the demo:

- Uses the original object files (`ReferenceCode/*.txt`), embedded into the app at build
  time.
- Draws the sky gradient and stars with a background row function.
- Has 64 objects in the main scene: the letters, numbers, 5 logo parts, 5 balls,
  the floor and the ring of text. That is 1.8-3.4k triangles plus about 800 shadow
  triangles.
- Times every motion from the elapsed time, so the show runs at the same pace at any
  frame rate.
- Presents through a presenter thread with two frame buffers, so the PPA scaling of one
  frame overlaps drawing the next.

| Button | Action |
|---|---|
| A | skip to the next part of the show |
| START | restart the show |
| Y | style: shaded, flat, wireframe, fog |
| X | HUD on or off (fps, triangles, geometry and raster ms) |
| D-pad, L1 / R1 | in the main scene: move and turn the camera |
| B | exit |

To start straight at the main scene in a given style (0-3), pass arguments:
`deploy ... -- main 2`.

| Main scene | fps (whole-run average) |
|---|---|
| shaded | 62.6 |
| flat | 64.2 |
| fog | 49.6 |
| wireframe | 37.9 |

### 2. hello_cube

<img align="right" src="docs/images/hello_cube.png" width="40%" alt="A spinning cube with six coloured faces">

This is about 100 lines. It covers:

- A cube built with `e3d_mesh_create` and `e3d_mesh_finish`, with one colour per face.
- A model matrix made each frame from a rotation and a move (`e3d_rotate`, `e3d_move`,
  `e3d_mul`).
- The frame itself: `e3d_begin`, `e3d_draw`, `e3d_end`.
- Overlay text.
- The simplest way to present in a PAPP: a surface with two buffers, locked and
  presented.

It runs at 67 fps, the pace of the display. B exits.

<br clear="right">

### 3. shadows

<img align="right" src="docs/images/shadows.png" width="40%" alt="A ball and a gem casting shadows">

A ball bounces and a faceted gem spins and hovers over a tiled floor, while the light
circles above them. It covers:

- `E3D_FLOOR`, and drawing the floor first so that objects drawn after it cast
  shadows.
- The shadow settings: `shadows`, `shadow_y` and `shadow_dark`.
- Moving the light, and its glow (`e3d_draw_light`).
- A low-poly sphere as a faceted gem (`E3D_FLAT`).
- Statistics from `e3d_get_stats`.

Y steps through the styles (shaded, flat, wireframe, fog), X turns the shadows on and
off, and B exits. It draws about 550 triangles plus 330 shadow triangles at 59 fps.

<br clear="right">

### 4. mesh_viewer

<p align="center">
  <img src="docs/images/mesh_viewer.png" width="49%" alt="The built-in knot, 3840 triangles, Gouraud shaded">
  <img src="docs/images/mesh_viewer_file.png" width="49%" alt="The knot decimated to 741 triangles and loaded from the SD card">
</p>

An orbit camera around a model. The two shots above are:

- **Left:** the built-in model, `examples/assets/knot.stl` (3840 triangles). The app's
  `build.py` runs `tools/stl2e3d.py` on it during the build and includes the generated
  header.
- **Right:** the same knot decimated to 741 triangles with `--max-tris 800`, copied to
  the SD card as a text file, and opened with
  `e3d_mesh_viewer /sd/models/knot_small.txt`. Any text file from the converter works,
  and A steps through the objects in it.

It also covers:

- Framing the model from its bounding sphere.
- A light that follows the camera.
- A gradient background drawn by `e3d_set_background_rows`.

| Button | Action |
|---|---|
| D-pad | orbit |
| L1 / R1 | zoom |
| A | next object |
| Y | style |
| X | auto-spin |
| B | exit |

The knot takes about 12 ms of engine time per frame.

### 5. Bare ESP-IDF firmware: guition_p4_7

`examples/idf/guition_p4_7` is a complete ESP-IDF 5.5 project for the Guition
JC1060P470C, with no launcher. It contains:

- `main/display.c`, which:
  - Brings up the JD9165 1024x600 MIPI-DSI panel: DSI PHY power, 2-lane bus, double
    DPI buffers.
  - Scales each 400x240 frame 2.5x with the PPA into the hidden panel buffer.
  - Flips at the next refresh.
  - Does the scaling on a task, so drawing the next frame overlaps it.
- `main/main.c`, the scene: a floor, five balls circling and bouncing around a spinning
  gem, and a moving light with shadows.
- `sdkconfig.defaults` for the board: PSRAM, 360 MHz, flash and chip revision.

The scene draws 1.3k triangles plus about 800 shadow triangles. That takes about 4 ms of
geometry and 7.5 ms of rasterising, at the panel's 67 fps.

```bash
cd examples/idf/guition_p4_7
idf.py set-target esp32p4
idf.py -p COM10 flash monitor
```

> Flashing this replaces whatever firmware the board runs, such as the launcher. To
> go back, reflash that firmware.

To use another board, keep the PPA and present task in `display.c`, and replace the
panel bring-up with your board's.

---

## A game: Shardwall

<p align="center">
  <img src="docs/images/shardwall.png" width="49%" alt="Shardwall: towers of bricks, a ball and a paddle on a lit floor, with shadows">
  <img src="docs/images/shardwall_towers.png" width="49%" alt="A close-up of the stacked brick towers">
</p>

`game/shardwall` is a complete game on e3d: a brick-breaker in 3D, and the first community
app of the [ESP32_P4_Launcher](https://github.com/giltal/ESP32_P4_Launcher). Install it from
**Settings → Apps → Community**.

- The wall is built of towers 1 to 3 bricks high. Break the bottom brick and the ones above
  drop down.
- Broken bricks burst into shards that bounce on the floor. Everything casts a shadow.
- Power-ups: a wide paddle, three balls, a slower ball. Six levels that loop, faster each time.
- The sound is synthesised in the game and played through the launcher's audio.
- The paddle follows the board's paddle knob, your finger or the D-pad / left stick, whichever
  moved last. A or a tap serves; START or the top-right corner pauses.
- The pause menu saves the game (level, score, lives and what is left of the wall, in
  `/sd/data/shardwall/save.txt`) and loads it again; the title screen offers Continue.

It runs at the display's 67 fps on the Guition 7" board, and at 55 fps on the busiest level
(90 bricks: 1.7k triangles plus 1.1k shadow triangles). Build it like the examples:

```bash
python game/shardwall/build.py          # -> build/shardwall/shardwall.papp
```

Pass `auto` to let the computer play, or `level N` to start at a level.

---

## A second game: Voidmarch

<p align="center">
  <img src="docs/images/voidmarch.png" width="49%" alt="Voidmarch: a formation of invaders on a lit plane, bunkers and the ship, everything casting shadows">
  <img src="docs/images/voidmarch_closeup.png" width="49%" alt="A close-up: the ship, the bunkers and an invader blowing up">
</p>

`game/voidmarch` is a fixed shooter in 3D: a formation of invaders marches across a lit plane,
side to side and a step nearer at each edge, faster as it thins out. The ship moves freely in
its zone at the near end of the plane: left and right, and forwards and back.

- Three kinds of invader that change pose on each step of the march, four bunkers that crumble
  block by block, and a saucer that crosses at the back now and then.
- A formation that reaches the red line in front of your zone costs a life and is pushed back.
  Clear it to finish the wave; the next one starts closer and marches faster. Extra ship at
  1500 points, then every 3000.
- From wave 2 some invaders come stacked, like Shardwall's towers of bricks: a shot takes the
  bottom one and the rest drop down. It builds up gently: every other place of the back row on
  wave 2, the whole back row on wave 3, one more row each wave up to three, and from wave 6
  some back-row stacks three high.
- Everything casts a shadow from the lamp. Hits blow up in fireballs and shards that bounce on
  the floor. The sound is synthesised in the game.
- Pad: D-pad or left stick moves (up = forwards), A or B fires. Touch: the ship follows your
  finger, a little ahead of it, and holding fires. START, SELECT or the top-right corner
  pauses (Resume, Save game, Load game, Save and exit, Restart, Exit).
- Save: one slot in `/sd/data/voidmarch/save.txt` keeps the wave, score, lives, the formation
  and the bunkers. Load it from the pause menu, or choose Continue on the title screen.

It runs at 50 to 60 fps on the Guition 7" board (1.9k triangles plus 1.3k shadow triangles with
all 35 invaders; about 42 fps on wave 6 with the most stacks), and at 48 to 60 fps on the 4.3".

```bash
python game/voidmarch/build.py          # -> build/voidmarch/voidmarch.papp
```

Pass `auto` to let the computer play, or `wave N` to start at a wave.

---

## A third game: Driftrock

<p align="center">
  <img src="docs/images/driftrock.png" width="49%" alt="Driftrock: tumbling lit rocks over a starfield, the ship in the middle, rocks breaking up">
  <img src="docs/images/driftrock_saucer.png" width="49%" alt="A saucer with chasing rim lights crosses the field">
</p>

`game/driftrock` is a game of rocks in space, seen from above at an angle. The ship turns,
thrusts and drifts on its momentum, and everything wraps from one edge of the field to the
other; while something crosses an edge it is drawn on both sides.

- The rocks are made in code: an icosahedron, subdivided once for the big and medium ones, with
  every corner pushed in or out and a few broad dents, in six shapes and colours. They tumble and
  are lit by a distant sun. A shot breaks a big rock into two medium ones, a medium one into two
  small ones, and a small one into dust and sparks.
- Saucers come by now and then: the big one fires anywhere, the small one aims, better on later
  waves. Their shots break rocks too. Hyperspace takes the ship somewhere else on the field, and
  landing on a rock is the end of it.
- Big rock 20, medium 50, small 100, big saucer 200, small saucer 1000; an extra ship every
  10000. Each wave brings one more big rock, up to 11, and they get faster.
- A starfield with a band of haze and a ringed planet far below; a thrust flame and sparks,
  fireballs and debris. The sound is synthesised in the game, with a beat that quickens as the
  wave goes on.
- Pad: left/right or the stick turn; up, A or R1 thrusts; B or X fires (hold for a stream);
  down, Y or L1 jumps to hyperspace; START or SELECT pauses. Touch: touch the field and the ship
  turns to that point and fires; THRUST and HYPER buttons at the bottom left; the top-right
  corner pauses (Resume, Save game, Load game, Save and exit, Restart, Exit).
- Save: one slot in `/sd/data/driftrock/save.txt` keeps the wave, score, lives and the rocks.
  Load it from the pause menu, or choose Continue on the title screen.

It runs at 60 fps on the Guition 7", the Guition 4.3" and the M5Stack Tab5 (wave 10: about 20
rocks, 1k triangles).

```bash
python game/driftrock/build.py          # -> build/driftrock/driftrock.papp
```

Pass `auto` to let the computer play, `wave N` to start at a wave, or `saucer` for a saucer at
once.

## A fourth game: Dustline

<p align="center">
  <img src="docs/images/dustline.png" width="49%" alt="Dustline: the red rally car from behind on the tarmac, pines, bushes and hills on the horizon">
  <img src="docs/images/dustline_gravel.png" width="49%" alt="The gravel section: a grey road with ruts, birches, hay bales and marker posts">
  <img src="docs/images/dustline_start.png" width="49%" alt="The start gantry with spectators on both sides, clouds in the sky and the lake on the right">
  <img src="docs/images/dustline_ghost.png" width="49%" alt="The ghost of the best lap ahead on the gravel, and the split time against it, +3.29 in red">
  <img src="docs/images/dustline_notes.png" width="49%" alt="A pace note sign at the top: an arrow bending right, 2 RIGHT, and INTO 2 left">
  <img src="docs/images/dustline_evening.png" width="49%" alt="Evening: a golden sky and haze, long shadows, the HAIRPIN R sign into a 1">
  <img src="docs/images/dustline_snow.png" width="49%" alt="Frost Pass: a packed snow road through snow-capped pines, white mountain peaks, the icy stretch ahead">
  <img src="docs/images/dustline_desert.png" width="49%" alt="Sun Mesa: a sandy road with ruts, cacti, flat-topped red mesas on the horizon">
</p>

`game/dustline` is a rally stage against the clock: one car on a closed course, three laps, seen
from a chase camera. Three stages, picked on the title (Stage: in its menu; remembered):

| Stage | Length | Surfaces | Look |
|---|---|---|---|
| Pine Valley | 1.85 km | tarmac, dirt, gravel | woods, rolling hills, a lake |
| Frost Pass | 1.89 km | packed snow, an icy stretch | snow-capped pines, white peaks, a frozen lake |
| Sun Mesa | 1.92 km | tarmac, a dry lake bed (hardpan), sand | cacti, acacias, red rocks, mesas, an oasis |

A stage is data (`k_stage[]` in main.c): control points, lake, colours, hill shape (rolling,
mountains, mesas) and plants. Switching frees the course meshes and builds the new stage in
place (about 0.8 s). Each stage has its own records, ghost and saved race (`records_snow.txt`,
`ghost_desert.bin`, ...; Pine Valley keeps the old names). Off the road is GRASS, DEEP SNOW or
SOFT SAND. Grip: snow 1.0, ice 0.86, sand 1.0 (and drag), hardpan 1.1.

- The course is 1.85 km: a Catmull-Rom loop through 24 control points, sampled every 2 m.
  Tarmac (dashed centre line, kerbs on the corners), then dirt with wheel ruts and a hairpin,
  then loose gravel, then a tarmac chicane to the line. It is cut into chunks of 32 m, each a
  road mesh and a scenery mesh in two levels of detail; only the chunks in front are drawn.
- The road is the floor layer, so the car's shadow falls on it. The grass, the sky and two
  rows of hills and the clouds are drawn by the background row function, by heading, so they
  turn with the camera. A lake beside the fast right is two more floor meshes (shore, water).
- The car runs on a small tyre model at 240 Hz: a bicycle model with slip angles, a friction
  circle per axle, weight transfer, four-wheel drive (40/60), traction control and ABS that
  leave the tyres their side grip. The rear grips a little more than the front, so at the
  limit the car runs wide; the handbrake throws the tail out. A stability aid pulls the turn
  rate towards what the front wheels ask (within the grip), so slides stop when you straighten. Grip by surface: tarmac 1.15,
  dirt 1.1, gravel 1.05 (arcade grip, so the loose surfaces still turn at speed; the rear a little looser there), verge 0.62, grass 0.5 (and drag).
- The car is a red rally hatchback, a lofted body (six cross-sections from nose to tail, with a
  skirt and chamfered shoulders) and a cabin whose side windows lean in. White roof, a white and
  yellow band along the doors, door number panels, wheel arch flares, mirrors, a light pod and a
  splitter on the nose, a rear wing, an exhaust; gold spoked rims set into the tyres.
- The 3D view is 320x240 in the middle of the 400x240 frame (20% fewer pixels to draw); the
  40-column bars beside it hold the gas (left) and the brake and REV (right).
- Pines, birches, rocks, hay bales on the outside of the sharp corners, marker posts and the
  start gantry; you bounce off them. Low bushes along the verges (near detail only; you drive
  through them). Spectators at the start and behind the tight corners. Dust behind the wheels on the loose stuff. A map of the
  course, lap and race times, the best lap, speed, gear and the surface.
- The engine, tyre noise and gravel rumble are synthesised in the game.
- Controls: three methods, picked on the title (Controls: in its menu; remembered in
  `settings.txt`). The first time, Touch + roller on a board with a roller (the 4.3"), else Gamepad.
  - Touch + roller: the 4.3" board's roller (paddle) steers, absolute: the middle of its travel is
    straight ahead, its ends are full lock. Gas: the slider in the left bar (70 of the 240 rows,
    centred), a lever that stays where your finger leaves it (it goes back to zero at each start).
    BRAKE and REV in the right bar, the steering arrows at the bottom right of the view.
  - Gamepad: d-pad left/right (ramped in over 0.3 s) or the left stick steer; R2 (analog) or UP gas.
  - Twin stick, for analog pads: the right stick steers, the left stick from the centre up is the
    gas, in proportion (15% dead zone); down past 10% brakes, harder the further (full brake at
    85%), and all the way down reverses.
  In the pad methods the bars show meters: the gas in the left one, the brake and REV in the right.
  The sticks steer through a 12% dead zone and a curve that is very gentle round the centre
  (half way out is about an eighth of the lock, was over a third).
  In every method: A or B brakes and takes the gas off while held, L2 brakes (analog), DOWN
  reverses (up to 25 km/h), X handbrake, Y back on the road, START or the top-right corner
  pauses. The wheels turn slower at speed. In the pad methods the roller is not read and the
  touch controls show once you touch the screen. Controls also has Swap L2 and R2 (saved), for
  pads that report the triggers the other way round: the trigger analog values and buttons trade places.
- Records: best lap and best race (3 laps) in `/sd/data/dustline/records.txt`. Save race and
  Save and exit in the pause menu (`/sd/data/dustline/save.txt`); Continue on the title loads it.
- Pace notes: the corners are found from the course's curvature and graded like a co-driver's
  notes, 1 (tightest) to 6 (fast) by the smallest radius, HAIRPIN for a tight turn of more than
  140 degrees that stays tight all the way round, LONG for one that goes on. A sign at the top
  shows the next corner (an arrow bent by its angle, the grade, yellow / orange / red) from about
  4.5 s before it (100-260 m) until you are into it, with an INTO box when the next corner follows
  within 40 m. When a sign shows, a two-tone call: a glide up for right, down for left, then a
  beep for the grade (lower is tighter; grade 1 and hairpins twice). Pine Valley has 11 notes,
  Frost Pass and Sun Mesa 7 each.
- Evening (pause menu, saved in `/sd/data/dustline/settings.txt`, or the `evening` argument): a
  low golden sun with long shadows, a golden sky and haze (the engine's fog) towards the horizon.
  The sky is painted, so the game fades it to the fog colour itself (`fog_keep_bg`).
- Ghost: the best lap drives along as a blue outline (`/sd/data/dustline/ghost.bin`, a pose every
  0.1 s); at a quarter, half and three quarters of the lap the split against it shows under the
  times, red when behind. Pause menu: Ghost on/off.

On the Guition 7" with the 320x240 view, the new car and the faster HUD (1.2.0), over an
autopilot lap of Pine Valley: 51.5 fps average, 43.4 in the worst second (1.1.0: 48.7 / 41.7).
A frame: input and physics 1.2 ms, scene 0.9 ms, the 3D render 14.2 ms (geometry 7.6 +
rasterising 7.4, both cores), HUD 2.3 ms. 1.1.0 on the Guition 4.3": Pine Valley 49 fps average, 42 in the worst second
(geometry 6.6 ms + rasterising 7.8 ms a frame); Frost Pass 49 / 44; Sun Mesa 52 / 46. Autopilot
laps 81.3 s, 90.7 s, 85.6 s (the host sim gives the same within 0.1 s, `STAGE=1` / `STAGE=2`). Evening: 42 fps, 37 in the worst second; the low sun costs
nothing, the fog about 3.5 ms a frame (it touches every pixel).

```bash
python game/dustline/build.py           # -> build/dustline/dustline.papp
```

Pass `auto` to let the computer drive (its times do not count, unless `rec`; B slows it down, to
see the ghost pull away), `laps N` (race records count for 3 laps only), or
`fps` to show the frame rate, `stage N` (0-2, not saved), `evening` / `day` for the look (`nofog`:
evening without the haze, to measure it). Each lap logs a `perf` line (average fps, the worst second,
render times) and a `frame` line (where a frame goes: input and physics, scene, render, HUD, waiting).

## A fifth game: Gorgewing

<p align="center">
  <img src="docs/images/gorgewing.png" width="49%" alt="Gorgewing: the grey jet from behind, low over the canyon floor and the river, a drone exploding with +150, a stone arch ahead">
  <img src="docs/images/gorgewing_close.png" width="49%" alt="The jet close up, banking past a red rock wall, a rock spire behind it">
  <img src="docs/images/gorgewing_lock.png" width="49%" alt="A missile lock box on a target ahead, the gunsight, the striped canyon walls">
  <img src="docs/images/gorgewing_sector.png" width="49%" alt="SECTOR 3 +1000 as the jet reaches the third sector">
  <img src="docs/images/gorgewing_title.png" width="49%" alt="The title: GORGEWING and the controls over the canyon">
</p>

`game/gorgewing` is a jet fighter run through a desert canyon that goes on and on. Fly low
between the red rock walls, under the stone arches and round the spires, shoot what is in the
way, and keep the tank full: fuel drains all the time, and only the gas balloons fill it.

- **The canyon** is a loop of 6.1 km that repeats without a seam: its centre line and width are
  sums of sines with whole periods over the loop. The width swings between about 36 and 92 m;
  the walls lean out as they rise (to 64 m), and the rock is the smooth profile plus noise per
  station and row, in six strata colours. The floor (scree, sand, a winding river) is the
  floor layer, so the jet's shadow falls on it. 192 chunks of 32 m, each a floor mesh and a wall
  mesh in two levels of detail (near: stations every 4 m, 7 rows; far: 8 m, 3 rows; the near
  rows on a chunk's first station lie on the far rows' lines, so they meet without cracks).
  Built once at start (1.3 s). When the jet passes the end of the loop, everything moves back
  by its length. Eight stone arches span it (under at up to about 30 m in the middle, or over),
  31 rock spires stand in the wider parts, boulders at the wall feet (near detail only).
- **The jet**: steer with the d-pad (yaw, banking with the turn), up climbs (Pitch: inverted in
  the menu swaps it), X / Y throttle up / down; speed 137 to 378 km/h. The camera rides behind
  it, its heading following the jet's, kept inside the canyon. Walls, the floor, spires and
  arches cost hull and bounce you off. The ceiling is 55 m (the rim is out of reach).
- **Weapons**: A = the cannon (two guns, 13 rounds a second, about 400 m), B = a homing missile
  (6 at the start, 9 at most) at the locked target: the one nearest the nose's line within 18
  degrees and 420 m, shown with a box and LOCK. A missile does 5 to what it hits and 2 to
  anything within 10 m.
- **Enemies**, more and harder with the distance (sector every 2 km, a bonus each):

  | Enemy | What it does | Hits | Points |
  |---|---|---|---|
  | Turret | on a wall or the floor; aims and fires shells at where you will be | 3 | 100 |
  | SAM site | on the floor; launches a homing missile (it can be shot down: 50) | 4 | 200 |
  | Drone | hovers in threes, then dives at the jet | 1 | 150 |
  | Helicopter | flies ahead of you, sways across, fires bursts; leaves after a while | 8 | 400 |
  | Enemy jet | head on, in ones or twos, a burst on the way | 3 | 500 |
  | Mine | floats in clusters, explodes on contact | 1 | 50 |
  | Barrage balloon | in a row across the canyon, its cable down to the floor | 3 | 75 |

- **Fuel**: 1 to 2.8% a second with the throttle (the same per kilometre at any speed). The green
  and yellow gas balloons (one every 400 to 800 m) give 22% and a missile when you fly into them;
  shoot one and it is lost. Out of fuel, the engine dies and the jet glides down: the run is over.
- **Lives**: three jets with 100 hull each; a new one comes after 2.4 s, blinking (no damage)
  for 3 s. Score: the kills, 1 a 10 m, sector bonuses. High score and the longest flight in
  `/sd/data/gorgewing/records.txt`.
- **HUD**: score, high score, lives and hull at the top, speed, altitude and sector at the
  bottom, the gunsight 150 m ahead of the nose, points where things were shot. The left bar is
  the fuel (blinks red below 20%, with a beep) and the missiles; the right bar the throttle, GUN
  and MSL.
- **Touch** (the 7" has no buttons of its own): drag in the view to steer (a stick round where
  the finger lands), the throttle slider, GUN (held) and MSL in the right bar; the top-right
  corner pauses. The left stick steers too, R2 / L2 work the throttle (analog triggers in
  proportion), R1 fires the cannon, L1 a missile.
- **Pause menu** (START, SELECT or the corner): Resume, Restart run, Pitch, Sound, Haze, Show
  fps, Exit; the settings in `/sd/data/gorgewing/settings.txt`. Haze is the engine's fog, off by
  default (it costs about 3.5 ms a frame).
- **Sound**, synthesised in the game: the turbine (a whine and a roar with the throttle), the
  guns, missiles, rumbling explosions, hits, the pick-up chime, the lock tone and the low fuel
  alarm.
- The title runs the canyon behind the text, flown by the autopilot.

On the Guition 7", over 6.4 km flown by the autopilot: 52.4 fps average, 45.4 in the worst
second. A frame: input and game 1.4 ms, scene 1.05 ms, the 3D render 14.2 ms (geometry 5.7 +
rasterising 9.5, both cores), HUD 1.7 ms. With Haze on: 43.0 fps, 41.0 in the worst second
(10 km). Now and then (not in every run) a single frame takes about 110 ms, in geometry or in
rasterising alike, also with no sound thread; a `slow frame` log line records it.

```bash
python game/gorgewing/build.py          # -> build/gorgewing/gorgewing.papp
```

Pass `auto` to let the computer fly (it scores, but no records are saved; a new run starts after
game over), `god` (no damage, no fuel used), `secs N` (exit after N s), `fps`, `haze`, `nosound`,
`keys` (log the buttons) or `icon` (a still close-up). Each run logs a `perf` line (average fps,
the worst second, render times; every 60 s on a long run) and a `frame` line (where a frame goes).

## A sixth game: Space Karting

<p align="center">
  <img src="docs/images/spacekarting.png" width="49%" alt="Space Karting: the orange kart from behind in the red canyon, colour hoops ahead, a rival kart beside it">
  <img src="docs/images/spacekarting_tunnel.png" width="49%" alt="Inside a tunnel: dark tube, neon strips, a blast door ahead">
  <img src="docs/images/spacekarting_laser.png" width="49%" alt="Neon Rift at dusk: a red laser beam across the purple canyon, a FLARES bonus held">
  <img src="docs/images/spacekarting_results.png" width="49%" alt="FINISHED 1ST and the results table with the four drivers and their times">
  <img src="docs/images/spacekarting_hoops.png" width="49%" alt="The kart close up through two colour hoops in a tunnel, rivals ahead">
  <img src="docs/images/spacekarting_title.png" width="49%" alt="The title: SPACE KARTING and the controls over the canyon">
</p>

`game/spacekarting` is a kart race in the air: up to four karts fly three laps of a canyon, you
against up to three computer drivers, or against other players on their own consoles (ESP-NOW,
up to four). Karts steer and climb like Gorgewing's jet. Fly through the
colour hoops for a boost and through the crystal pods for bonuses; tunnels, laser gates, blast
doors, arches and updraft vents keep the race unpredictable. All names, karts and bonuses are
the game's own.

- **Code in modules** (`sk.h` lists them): `track.c` (a track is a table: shape, colours,
  features), `kart.c` (flight and models), `items.c` (the bonus table), `ai.c` (computer
  drivers), `sim.c` (one step of the race), `render.c`, `hud.c`, `audio.c`, `gfx.c` (the mesh
  builder) and `net.h` / `net.c` (multiplayer).
- **Deterministic race**: `sim_step()` runs at a fixed 120 Hz. It reads only the world and four
  4-byte inputs (`kart_input_t`), and draws numbers only from the world's own generator. A driver
  is anything that fills that input: the player, the computer, or another console over the
  radio. Drawing goes between the last two steps.
- **Tracks**: two so far, Redrock Run (desert, day) and Neon Rift (dusk). A track is a 4.1 km
  loop with no seam, like Gorgewing's canyon: 128 chunks of 32 m, each with a floor, walls and
  a neon mesh (tunnels) in two levels of detail. Its features are listed by chunk:
  - **tunnels**: a 28 x 19 m tube with neon strips and frames, behind a flared mouth whose
    portal closes the canyon;
  - **hoops**: sets of 4 to 8, colours chasing through them; through one = 0.9 s of boost;
  - **pod rows**;
  - **laser gates**: three beams that take turns, never all three on at once;
  - **blast doors** in tunnels: they open and close, and a kart that hits one bounces back
    toward the gap;
  - **arches**: fly under or over;
  - **updraft vents**: they lift you.

  Moving parts depend only on the race clock.
- **Flight**: the stick steers (banking) and climbs or dives (Pitch: inverted swaps it). A is
  the gas (R2 analog), L2 the air brake. Full gas is about 280 km/h, 60% of what a kart can do: a
  boost hoop takes it to 70% (330 km/h), each further hoop in a row (within 3 s) 5% more, up to
  95%, and the ion boost bonus to 100% (470 km/h).
  Walls and ceilings scrape speed off; karts bump each other apart. Each of the four drivers
  differs a little in acceleration, top speed and turning.
- **Bonuses**: you hold up to three; L1 / R1 pick one, B, X or Y uses it (every upper face
  button: pads label them differently), L2 (braking) + B uses it backwards. What a pod gives depends on your place: the leader gets mostly defences, the back of
  the field the strong ones.

  | Bonus | What it does |
  |---|---|
  | SEEKER | a homing pulse at the kart ahead; the hit kart spins |
  | EMP MINE | dropped behind (or lobbed ahead); stalls the engine of whoever flies into it |
  | AEGIS | a shield for 8 s that stops one hit |
  | ION BOOST | 1.7 s of boost |
  | MAGNET | pulls you toward the kart ahead and holds it back |
  | FLARES | three bolts in a fan |
  | GRAV WELL | a vortex that drags karts in and slows them |
  | PHASE | for 3 s, pass through karts, doors, beams and shots |

- **Computer drivers**:
  - They follow a racing line, worked out once per track by pulling the centre line straight
    between the walls.
  - They bend that line for hoops, pods (while they have room for a bonus), the gaps between
    laser beams, arches, tunnel mouths, doors (they brake if the gap will be shut when they get
    there), mines and karts in the way.
  - They use bonuses by simple rules.
  - Levels: Easy, Normal and Hard. A light rubber band keeps the field together.
- **Multiplayer over ESP-NOW** (`net.h` has the whole plan), on boards whose launcher has
  ESP-NOW (0.39+, C6 firmware "-lx1"):
  - **Lobby:** Multiplayer > Host race offers a race with the host's track, laps, level and
    computer drivers (LEFT / RIGHT in the lobby: 0 to 3, filling the places left). Join race
    lists the races heard; each player keeps their own driver (a taken one moves to the next).
  - **The host runs the race**, every kart included, and broadcasts the whole world 15 times a
    second (about 1 KB: one ESP-NOW v2 packet).
  - **Clients don't wait for it**: they step the race themselves with their own controls at once,
    keep their inputs by step, and on each snapshot take the host's world and replay their own
    inputs up to now. The step is deterministic and the same code runs on every console, so the
    replay lands where the host is: on the v1.x 7", the v3.2 7" and the Tab5 together a player's
    own kart moved 0.00 m on average when corrected, the other karts under 1 m at most.
  - **Inputs** go to the host every frame, each packet with the last 16 steps (a lost packet
    costs nothing); a client runs its clock 3 steps ahead of the host so they arrive in time.
  - **Pauses and dropouts:** a player quiet for 3 s (the pause menu, out of range) gets a
    computer driver until they are back; after 20 s they are dropped. After the race, A takes
    everyone back to the lobby for a rematch.
- **HUD**:
  - left bar: the bonuses held, the speed;
  - right bar: place, lap, every kart's position on the lap, USE;
  - top: the race clock, lap time and best lap;
  - centre: countdown, messages, a warning when a seeker is after you;
  - at the end: a results table.

  Touch: drag in the view to steer (the gas is on while the finger is down); the left bar picks
  the next bonus, USE fires it, the top-right corner pauses.
- **Menus**: the title's menu has Race, Track, Driver, Rivals (0 to 3), Laps (1 to 5), Level,
  Pitch and Multiplayer (host or join; only on boards with ESP-NOW). Pause has Resume, Restart, Sound, Show fps, Pitch, Quit race and Exit. Records (best lap,
  best 3-lap race per track) are in `/sd/data/spacekarting/records.txt`.
- **Sound**, synthesised in the game: the engine hum, the countdown, pick-ups, each bonus, hits,
  hoops, scrapes and the finish.

On the Guition 7" (v1.x chip), four karts, computer-flown races: 53.8 fps on average, 46 in the
worst second. A frame: input and race steps 1.4 ms, scene 0.8 ms, the 3D render 14.4 ms
(geometry 5.8 + rasterising 9.4), HUD 1.4 ms. The 7" with a v3.2 chip: 53.8 / 48.8. M5Stack
Tab5: 49.6 / 44.9. Three consoles racing each other (7" v1.x hosting, 7" v3.2 and Tab5
joining, plus a computer driver): the host 45-48 fps, the clients 45 (v3.2 7") and 38 (Tab5);
a client's replays cost it 0.6-1 ms a frame.

```bash
python game/spacekarting/build.py       # -> build/spacekarting/spacekarting.papp
```

Arguments:
- `auto`: the computer flies your kart too (no records; a new race starts after each one).
- `race`: straight into a race.
- Race settings: `track N`, `laps N`, `rivals N`, `level N`, `driver N`.
- `secs N`: exit after N s.
- `fps`, `nosound`.
- Logging: `log` (the race's events), `keys` (the buttons pressed).
- `icon`: a still for the icon.
- Multiplayer: `host N` opens a lobby and starts when N players are in; `join` joins the first
  race heard. With `auto` the computer flies every player: three boards race with no hands
  (`host 3 auto laps 1` on one, `join auto` on the others).

Each race logs a `perf` line.

---

## Quick start

```c
#include "e3d.h"

e3d_t *e = e3d_create(400, 240, 2);                 /* 400x240, both cores */
e3d_mesh *ball = e3d_mesh_sphere(60, 24, 16, 230, 80, 60);

e3d_object obj;
e3d_object_init(&obj, ball);
e3d_move(&obj.m, 300, 0, 0);                        /* the camera looks along +x */
*e3d_light_get(e) = (e3d_light){ .pos = { 0, 400, -300 }, .r = 255, .g = 255, .b = 255 };

for (;;) {
    e3d_begin(e, pixels, 400);                      /* RGB565 target, stride in pixels */
    e3d_draw(e, &obj);
    e3d_end(e);                                     /* geometry + rasterising, both cores */
    show(pixels);
}
```

### In an ESP-IDF project

Point your top-level `CMakeLists.txt` at the component:

```cmake
set(EXTRA_COMPONENT_DIRS "path/to/ESP32_P4_3D_Engine/e3d")
```

Or pull it from git in `main/idf_component.yml`:

```yaml
dependencies:
  e3d:
    git: https://github.com/giltal/ESP32_P4_3D_Engine.git
    path: e3d
```

Then add `e3d` to your component's `REQUIRES`. See
[guide section 2.1](docs/GUIDE.md#21-as-an-esp-idf-component) for the sdkconfig
settings that matter.

### As a PAPP

The build uses the PAPP SDK from a launcher checkout. It looks in `../ESP32_P4_Launcher`,
or in the folder in `PAPP_LAUNCHER`. It also needs a Python with pyelftools, such as the
ESP-IDF one:

```bash
~/.espressif/python_env/idf5.5_py3.12_env/Scripts/python.exe examples/papp/demo/build.py
```

That writes `build/e3d_demo/e3d_demo.papp`. Deploy it from the launcher checkout:

```bash
python tools/papp_dev.py --port COM10 deploy ../ESP32_P4_3D_Engine/build/e3d_demo/e3d_demo.papp
```

In Git Bash, set `MSYS_NO_PATHCONV=1` before passing `/sd/...` paths. The other examples
build the same way, from their own `build.py`.

### Models from STL / OBJ

`tools/stl2e3d.py` needs only Python 3:

```bash
# the text format, for e3d_load_file
python tools/stl2e3d.py model.stl -o model.txt --size 200

# a C header with model_create()
python tools/stl2e3d.py model.stl --header model.h --color FF8020

# several models in one file, decimated to at most 3000 triangles each
python tools/stl2e3d.py a.stl b.obj -o scene.txt --max-tris 3000
```

The converter reads binary STL, ASCII STL and OBJ. For each model it:

- Maps the file's axes to the engine's: z-up for STL, y-up for OBJ, or your own mapping.
- Welds the separate corners STL stores into shared vertices.
- Scales and centres the model.
- Decimates it to a triangle limit by vertex clustering.
- Orders the corners into the engine's winding.

It then reports the bounds and whether the mesh is closed.
[Guide section 13](docs/GUIDE.md#13-models-from-stl-and-obj-files) has the details.

---

## Repository layout

```
e3d/                          the engine, an ESP-IDF component
  include/e3d.h               the API, commented
  src/e3d.c                   meshes, loader, matrices, objects
  src/e3d_render.c            the renderer: geometry, binning, rasterising
  src/e3d_simd.h              the SIMD code (lighting, fill, copy) and the choice by chip revision
  src/e3d_simd_kernels.inc    that code; built by e3d_simd_pie.c (v1.x chips) and e3d_simd_espv.c (v3.x)
  src/e3d_port.h              platform layer: ESP-IDF / PAPP / host
  src/e3d_mem.h               the engine's heap (PSRAM)
game/
  shardwall                   Shardwall, a 3D brick-breaker (a launcher community app)
  voidmarch                   Voidmarch, a 3D invaders game
  driftrock                   Driftrock, rocks in space in 3D
  dustline                    Dustline, a rally stage against the clock
  gorgewing                   Gorgewing, a jet fighter run down a canyon
  spacekarting                Space Karting, flying kart races (modules: see its sk.h)
examples/
  papp/papp_common.py         shared PAPP build helper
  papp/demo                   the demo show
  papp/hello_cube             the smallest program
  papp/shadows                floor, shadows, light, styles
  papp/mesh_viewer            STL models, orbit camera
  idf/guition_p4_7            bare ESP-IDF firmware for the Guition 7"
  assets/                     sample models (knot.stl) and the script that makes them
tools/
  stl2e3d.py                  STL / OBJ -> e3d text format and C headers
  make_icon.py                draws the demo's launcher icon
docs/
  GUIDE.md                    the user guide
  images/                     the screenshots on this page
ReferenceCode/                the original engine, demo and object files
```

## Object format

These are the original engine's text files, and one file can hold several objects:

```
<objects>
<triangles>                 per object
<v0> <v1> <v2> <R> <G> <B>  one line per triangle, colour 0..255
<vertices>
<x> <y> <z>                 one line per vertex
```

The axes follow the original engine:

- x is depth (the camera looks along +x), y is up, and z is right.
- Outward normals are `(v0 - v1) x (v2 - v1)`.

The loader repairs inconsistent windings and smooths corner normals across edges below
a crease angle.

## Engine design

- **Meshes and objects.** Meshes are shared and never change. Each object is a mesh plus a model matrix. `e3d_transform` adds a transform to an object, as the original `transformObject` did.
- **Camera.** The camera uses the original's heading, pitch and tilt, and its lens (`width / 42.44 * 35`).
- **Lighting.** One point light with ambient, diffuse and Blinn-Phong specular, using Gouraud or flat shading. Lighting is worked out in view space, where the camera is at the origin. Gouraud lighting runs in fixed point with PIE (see below).
- **Floor and shadows.** The floor is drawn as a background layer. Planar shadows land on it at `shadow_y`, and a stencil darkens each pixel only once. The light's projection onto the floor is projective, so together with the view and the object's matrix it is a single 4x4 matrix: a shadow vertex costs 4 rows and one divide. A triangle faces the light exactly when its shadow winds like a front face seen from above, so the silhouette test is the sign of the shadow's screen area.
- **Effects.** Fog, a glow at the light, wireframe, and an optional background image.
- **Clipping and depth.** Triangles are clipped at the near plane, and depth is a perspective-correct 1/x z-buffer.

### How a frame runs

1. `e3d_draw` copies the object into a list.
2. In `e3d_end`, both cores take objects from that list. Each core transforms, lights, culls, clips and projects them into its own draw lists. Each primitive is sorted into the 16-row bands it touches as soon as it is made.
3. Both cores then take bands as they come free (sky bands are cheap, floor bands are not). Each band is drawn in a colour + depth + stencil tile in internal SRAM, then copied to the frame. PSRAM is written once per pixel.
4. Lighting is computed once per unique corner normal per object.
5. Back faces are culled unless an object is `E3D_DOUBLE_SIDED`.

Most of the cost on the P4 is PSRAM traffic, not arithmetic: a cache miss costs about 1 µs while the display hardware is also using PSRAM. The design keeps per-pixel work in internal SRAM for that reason.

- **Fixed point from the projection on.** Each vertex is transformed and projected once, into a screen record: 1/x in 2.30, x and y in 12.4, and a clip code (off which screen edge, behind the near plane, outside the guard band).
  - Most triangles have all three corners on screen records. They are culled with integer tests: the AND of the clip codes for off-screen, and the sign of a 64-bit screen area for back faces. They are then written straight from the records, with no float work.
  - Only triangles that cross the near plane or reach past the guard band (1800 px from the centre, so x stays inside 12.4) take the float path, which clips them.
  - A triangle is binned only into the rows whose pixel centres it covers, and one that covers none is dropped before it is written.
  - Wireframe edges use the same records, and a closed mesh draws each shared edge once.
  - The rasteriser steps edges, depth and colours in integers. Per-triangle setup and each row's start values stay in float: keeping row state in the FPU's own registers measured faster than integer planes, which ran short of integer registers. Shadow triangles skip the colour and depth gradients.
- **Primitives in SRAM.** Each core keeps its primitives (36 bytes each, written as 9 words) in 4.6 KB chunks. The first chunks are in internal SRAM, taken one per frame while the internal heap keeps 40 KB free, up to 8 per core. Further chunks come from PSRAM. Writing a primitive to PSRAM costs about 780 cycles, because each new cache line is read before it is written. In SRAM the cost is much lower, and the rasteriser reads them back from SRAM too. The band bins (16-bit indices) are in SRAM as well. The per-object scratch stays in PSRAM, where measurements showed it costs nothing extra.
- **Engine heap.** `e3d_mem.h` sends the engine's own `malloc`s to PSRAM, 16-byte aligned for PIE. On the launcher, blocks under 1 KB would otherwise go to internal SRAM. The heap can also return the P4's LP SRAM, which is uncached and slow, so SRAM allocations check the address and give such blocks back.
- **Background.** `e3d_set_background_rows` fills each band's rows straight into the SRAM tile. That is much faster than `e3d_set_background`, which copies an image from PSRAM. The demo draws its sky gradient and stars this way.
- **PIE vector unit.** Tile clears and the copy-out use the P4's 128-bit PIE loads and stores. PIE is integer-only (it has no float SIMD or divide). A PIE vertex transform from 16-bit mesh positions was built and measured: it was about 15% slower than the scheduled float transform, because each vertex still needs a divide and a float projection, and the 16-bit pass adds memory traffic. It was therefore not kept. The float transform writes its rows out so the dependent chains overlap, which cut it from about 375 to about 150 cycles per vertex when cached.
- **Batched lighting in fixed point.** Each lit object's corner normals are lit together, 8 at a time, in 16-bit fixed point with PIE:
  - The meshes keep their normals in Q14 (`e3d_mesh.qn`).
  - The light and half vectors are made per vertex in float, since they need 1/sqrt.
  - PIE turns each normal into view space, takes n.L and n.H, raises the highlight to the shininess by squaring, and makes two colour factors per channel.
  - A corner's colour is then `base * F + S` in integers, with no branches.
  - For wireframe and double-sided objects the batch runs a second time with the normal matrix negated, which lights the back faces.

  At start-up the PIE kernel is checked against a C version of the same arithmetic, which it matches bit for bit; if it ever differed, the C version would be used. Objects with a non-uniform scale or a shininess that is not a whole number are lit per corner in float as before.
- **Chip revisions v1.x and v3.x.** Both have the PIE unit, but v3.x chips encode its instructions differently (GCC: `-march=..._xesppie` for v1.x, `..._xespv` for v3.x, the same mnemonics). Code built for one generation faults on the other. So the SIMD code (`src/e3d_simd_kernels.inc`: the lighting kernel, block fill and copy) is built twice, by `e3d_simd_pie.c` and `e3d_simd_espv.c`, each with its `-march`. The first `e3d_create` picks the set for the chip revision it runs on (`e3d_port_chip_rev`; on the launcher `papp_chip_rev`, launcher 0.33 or later) and logs it (`e3d: SIMD: PIE, chip v1.x`). The rest of the engine is plain RV32, so one binary runs on both. With an older launcher, which can't tell the revision, or `-DE3D_NO_SIMD`, the engine uses its C paths on every chip.
- **Fog** looks its factor up in a table indexed by the exponent and top 6 mantissa bits of the depth as a float. The table is made once per density, so there is no divide per pixel.
- **What is slow on the P4.** These measurements guided the code:
  - Taken branches cost several cycles, so a 3-instruction loop runs at about 5 cycles per iteration.
  - Dependent float operations wait about 4 cycles each, and `fdiv` about 20.
  - A load from PSRAM costs about twice one from internal SRAM, even when it hits the cache.
  - PIE stores are faster to PSRAM (through the cache) than to internal SRAM.
  - Code outside the fast section runs from PSRAM. A small helper called per primitive costs far more there than inlined, which is why `push` and `bin_prim` are inline with their rare paths split out. Library calls are the same: a float to `int64_t` conversion is a call to `__fixsfdi`, and using it 12 times per triangle cut the frame rate by more than half.
  - Copying a band to the frame costs about as much as drawing into it, because each new PSRAM line is read before it is written. Drawing colour straight into the frame only moved that cost. PSRAM has no uncached alias that apps may write, unlike internal L2MEM.

  Lighting and colour code is therefore unrolled and branch-free, and its arrays stay in PSRAM.
- **PPA.** The 400x240 frame is scaled to the panel with the PPA, which takes about 9 ms and blocks whoever presents. The demo keeps two frame buffers and presents through a presenter thread (`papp_disp_present_ext`), so that scaling overlaps the next frame. The ESP-IDF example does the same with a present task.

## Performance (400x240, Guition 7" P4 board)

Whole-run averages, from the launcher's compositor line:

| Scene | First version | Before fixed point | Now |
|---|---|---|---|
| Intro text | 40 fps | 67 fps | 67 fps (the display's pace) |
| Main scene, shaded (~1.8-3.4k triangles + ~830 shadow) | 13-16 fps | 51.9 fps | 62.6 fps |
| Main scene, flat | | | 64.2 fps |
| Main scene, wireframe | | 20.0 fps | 37.9 fps |
| Main scene, fog | | 38.1 fps | 49.6 fps |

In the shaded main scene, geometry takes about 5.5-7 ms and rasterising about 7.5-9.5 ms, both on both cores. The cores are evenly loaded in both phases. About 0.8 ms of the geometry figure is the demo's own scene update, which runs on core 0.

The rest of the frame, as cycles over both cores:

- **Rasterising.** Floor triangles (24x24 squares, about 60 pixels each, set up again for each band they touch) take about a third. Copying bands to the frame takes about a quarter. Opaque objects take about a fifth.
- **Geometry.** Writing and binning a primitive costs about 300 cycles, down from about 470. The corner colours of a triangle cost about 220 cycles.

## License

MIT; see [LICENSE](LICENSE).
