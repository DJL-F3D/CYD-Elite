# CYD-Elite: notes for Claude

Elite (1984) ships tumbling over a starfield with a clock, on an ESP32-2432S028 "Cheap Yellow
Display". ESPHome firmware with a custom C++ external component, integrated with Home Assistant
the same way as [espcontrol](https://github.com/jtenniswood/espcontrol). Owner: Dave (GitHub `DJL-F3D`).
His board is the **dual-USB (USB-C + micro-USB) CYD**, and the **ST7789** build works on it.

The README is the user-facing documentation (features, entities, install). This file covers how
things work and what has gone wrong before.

## Layout

| Path | What |
|---|---|
| `cyd-elite-{st7789,ili9342,ili9341}.yaml` | One per board variant: substitutions only (display model, touch calibration, LDR thresholds, version, URLs). Pulls the component from `github://DJL-F3D/CYD-Elite@main`. |
| `common/base.yaml` | Everything shared: hardware pins, display, touch, HA entities, API actions, OTA/update, wifi. |
| `components/elite_clock/` | The external component: `elite_clock.{h,cpp}`, `__init__.py` (config schema), and generated `ships.h` and `font.h`. |
| `tools/extract_ships.py` | Regenerates `ships.h` from Mark Moxon's annotated sources (6502SP Elite and Elite-A). |
| `tools/preview_ships.py` | Python/Pillow contact sheet of every ship, for checking geometry. |
| `tools/host-test/` | Desktop preview of the real renderer (ESPHome host platform + SDL). See Testing. |
| `dev/dev-st7789.yaml` | Same as the ST7789 variant but uses the **local** component, for flashing work in progress. |
| `static/index.html` | ESP Web Tools installer page; deployed to GitHub Pages with the firmware. |
| `.github/workflows/ci.yml` | Builds all three variants on every push and PR. |
| `.github/workflows/publish.yml` | On a GitHub Release (or manual run): builds, then deploys installer and OTA manifests to Pages. |
| `docs/images/` | README screenshots and GIFs, made with the host test. |

## How the component works

- **Display:** `mipi_spi` with models `ESP32-2432S028-7789` / `-9342` / `ESP32-2432S028`. It uses `color_depth: 8bit` and a full
  `buffer_size: 100%` buffer (76.8 KB, allocated at runtime, so not included in the RAM % that
  the build reports). `update_interval: 50ms` and `auto_clear_enabled: false`. The display lambda only calls `id(elite).draw(it)`.
- **Elite Logo** is drawn `LOGO_ZOOM` (1.5x) closer than other ships so its lettering fills the view. Elite's data
  makes it a zero-thickness plate (outline as detail lines on an up-facing face only) under an open box, so
  `build_logo_faces_()` rebuilds its faces: plate top/bottom (faces 0/1, a concave outline filled even-odd) plus
  five box faces. `logo_plate_` makes `draw_ship_()` paint the plate top first and the bottom last, and hide box
  edges when seen from below.
- **Status LED:** the **Status LED Ship Colour** switch (default on) lets an `interval` in `base.yaml` push
  `ship_colour()` to the `status_led` light whenever it changes. Turning the switch off turns the LED off.
- **Web page:** `web_server` v3 with `log: false` and `sorting_groups`; every entity carries
  `web_server: { sorting_group_id, sorting_weight }`. Give new entities a group too. The page's
  space-console look is `components/elite_clock/web/elite-theme.js`: elite_clock's `FINAL_VALIDATE_SCHEMA`
  sets it as web_server's `js_include` with an absolute path (a path in `base.yaml` would resolve against the
  user's config dir and break adopted configs). It copies CSS into every shadow root via `adoptedStyleSheets`.
  `web_theme: false` turns it off. The stock page can show an update but not install it, hence the
  **Install Firmware Update** / **Check for Firmware Update** buttons. To preview the page without a board, serve
  the v3 UI (gunzip `INDEX_GZ` from ESPHome's `server_index_v3.h`) plus the theme and a fake `/events` SSE stream.
- **Screen layout (320x240):** the space view is at the top, down to `DIVIDER_Y = 177`. The clock below uses the
  8x8 font at scale 5, with date and ship stats on the bottom line. Constants are at the top of `elite_clock.cpp`.
- **3D:** object space is Elite's (x right, y up, z forward). `m_` is the orientation matrix (object
  to camera), `dist_` is the camera distance and `FOCAL = 256`. Hidden lines are back-face culling with Elite's own face
  normals, plus a point on each face (`face_pt_`, averaged from that face's edges).
- **Phases (`Phase` enum):** SHOW, LASER, EXPLODE, HYPERSPACE, DOCK, TUNNEL. Every ship change goes
  through `change_ship_()`, which picks the sequence: lasers, explosion and/or hyperspace from the effect setting, and
  docking when leaving a Coriolis or Dodo station (`is_station_()` matches by name). `update_phase_()`
  advances phases on timers. Only `set_ship()` actually swaps the ship. Touch input is ignored while an effect is playing.
- **Shaded mode:** `prepare_ship_()` builds an ordered polygon per face from its edges. It skips
  vertices on only one edge (antenna and gun tips), and orders the rest by angle in the face plane. It also finds closed loops of
  "detail" edges (both faces the same), which are drawn as dark recesses (vents, docking slot). Faces are
  painter-sorted, lit from the upper left, and filled with our own scanline fill after Sutherland-Hodgman
  clipping. Lines use Cohen-Sutherland clipping (`line_clipped_`).
- **Random tumble:** `set_ship()` randomises the starting attitude and shuffles the three rotation rates across
  the axes with random signs. The overall speed comes only from **Rotation Speed** (Dave asked for this).
- **Fonts:** the selectable font (BBC Micro / Executive) applies **only to the big clock digits**. All small
  text is always the BBC font, which is easier to read (Dave asked for this).
- **Settings:** all come from HA template entities in `base.yaml` calling setters. Values are restored at boot via
  `restore_value` + `on_value` (select/number/text) or `restore_mode` (switches, which fire their
  turn_on/turn_off actions). Theme, effect and render-mode selects map to C++ by **name**, so keep the
  option strings in `base.yaml` identical to the tables in `elite_clock.cpp`.
- **Ship list:** `ships.h` order = the order in the **Ship** select options in `base.yaml`. If you add a ship,
  update both and check that the names match exactly.
- **Docking game (`game_` state, `GameState`):** started by swipe up or `start_dock_game()`. While it runs it owns
  the screen (`draw_game_view_` / `draw_game_hud_` replace the clock), the touch input and `m_`/`dist_`;
  `loop()` skips auto-cycle, hourly explosions and long press, and `change_ship_()` only records the ship to show
  afterwards. The station is drawn with `draw_ship_()` plus a sideways `view_off_`. Touch above `DIVIDER_Y` steers,
  below thrusts. "Level" means the Coriolis slot's long axis (object y) is horizontal on screen. Best score is RAM only.
- **Radar scanner** (`scanner_`, `draw_scanner_()`): replaces the big clock in the bottom panel. Contact 0 is the ship
  on view, drawn dead ahead; contacts 1-4 are random other ships drifting on slow orbits with bobbing stalks
  (`update_contacts_()`). Tapping a blip sets `target_`, and `loop()` calls `change_ship_()` after `SCAN_TARGET_MS`.
  `change_ship_()` swaps the old ship into the contact slot of the new one, so blips stay consistent. Taps in the
  clock panel are handled before the phase check, so the scanner toggles even during effects. The HA switch reads its state
  back with a `lambda`, because touch also toggles it. With the scanner on, the cycling stats line moves to the IP spot.
- **HA extras:** API actions `show_message(message, seconds)` and `clear_message`. The **Message** text
  entity, IP address (shown on screen for 30 s after it's first known), and **Random Ship Colour** (12-colour palette).

## Gotchas (things that have bitten before)

- **Never use ESPHome's `filled_triangle()`.** It can hang forever on thin or degenerate triangles, which froze the
  whole clock. Use `fill_poly_clipped_()`.
- **Clip everything drawn in the space view.** Docking takes the camera to within a few units of the hull, so
  projected coordinates get huge. Unclipped lines overflow `int16` or spend ages drawing off-screen.
- **Thargon and Splinter borrow another ship's edges** (`hidden_lines = false`), and the **Alloy Plate**'s only face
  has a zero normal. `build_geo_faces_()` derives faces from the geometry for the two 4-vertex ones (Splinter as a
  tetrahedron, plate as a double-sided quad), so they shade. The Thargon's borrowed edges happen to fit its own
  faces: `faces_fit_hull_()` checks that (normals point outwards, no vertex in front of any face) and lets it shade.
  Wireframe mode still draws both without hidden lines, as Elite did.
- **Elite face normals are rounded and some faces aren't flat**, so don't use a flatness tolerance to decide
  which vertices belong to a face.
- In `on_boot` lambdas that touch `elite`, use `priority: -100`. With the default priority, the component's `setup()` runs
  afterwards and resets the ship.
- `esphome/build-action` has **no floating `v8` tag**; pin a real one (currently `v8.1.0`).
- **GitHub Pages:** the repo's Pages source must be **GitHub Actions**, and the `github-pages` environment
  (Settings → Environments) must allow `main` and `v*` tags. Pages sometimes fails with "Deployment
  failed, try again later". The publish workflow retries once, and uses a per-attempt artifact name so
  "Re-run jobs" works. A release tag uses the workflow **as it was at that tag**; if a tag predates a
  workflow fix, publish from `main` with `gh workflow run publish.yml --ref main`.
- Memory: about 32% static RAM plus the 76.8 KB frame buffer, plus TLS during update checks. Keep an eye on free
  heap if you add large features.
- **Touch on the dual-USB ST7789 board is rotated 90° from the display.** Before 1.7.2 a sideways swipe started the
  game and up/down changed ships. The ST7789 variant sets `touch_swap_xy: true` with no mirroring (1.7.2 also set
  `touch_mirror_y`, which put the clock panel at the top; fixed in 1.7.3). ESPHome swaps raw x/y *before* calibration. The ILI9342 variant is untested.
- The YAML string `"Docking computer: ON"` broke parsing (colon in a plain scalar). Quote lambdas that contain colons.

## Testing

1. **CI compile:** push, then `gh run list` / `gh run watch`. CI builds all three variants with the real
   ESP32 toolchain. The log shows RAM and flash use.
2. **Desktop preview** (fast, and shows the actual renderer). Install SDL2 (`apt install libsdl2-dev`
   or `brew install sdl2`), then `esphome run tools/host-test/host.yaml`. ESPHome's host platform doesn't
   run on native Windows, so use WSL there. Edit the `on_boot` / `interval` lambdas in that file to show what you need.
   If PlatformIO can't download the native platform (sandboxed sessions), use
   `tools/host-test/build-manual.sh`, which compiles the generated sources with g++ directly. The host
   build's log output may not appear, so drawing debug text on screen is a reliable fallback.
3. **Real board:** `esphome run dev/dev-st7789.yaml` with the CYD on USB, or OTA to its IP address. The dev
   config sets `logger: level: DEBUG`; the shared config uses INFO. Touch coordinates are logged as
   `touch at x=…`, and frame rate every 10 s as `elite_clock: … fps`. The dev config has no Wi-Fi SSID, so it
   relies on the credentials saved by the web installer (Improv). If they've been wiped, add `wifi: ssid/password`
   (via `!secret`) to the dev file, or reconnect through the "CYD-Elite Setup" hotspot.
4. **Config check:** `esphome config dev/dev-st7789.yaml`.

## Releasing

1. Bump `project_version` in all three `cyd-elite-*.yaml` files.
2. Commit and push to `main`, and check that CI is green.
3. Publish a GitHub Release tagged `vX.Y.Z` from `main`. `publish.yml` builds and deploys the installer and OTA manifests
   to `https://djl-f3d.github.io/CYD-Elite/`.
4. Running clocks pick up the update from the **Firmware** update entity in HA (checks every 12 h, or **Check for updates**).

History: 1.0 first release → 1.1 explosions and hyperspace → 1.2 lasers → 1.3 shaded mode, docking, random
tumble, clock-only font → 1.3.1 fixed tumble speed, IP sensor → 1.4 random colours, IP on screen,
antenna-triangle fix → 1.5 nine Elite-A ships (41 total) → 1.6 shaded Alloy Plate and Splinter, 1.5x Elite logo → 1.7 radar scanner, docking game, shaded Thargon (the v1.7.0 tag was built before the version bump, so it reports 1.6.0) → 1.7.1 same code, correct version → 1.7.2 ship stats no longer vanish after the docking game, ST7789 touch axes swapped → 1.7.3 ST7789 touch vertical un-flipped → 1.8.0 solid Elite logo, status LED follows the ship colour, web page without the debug log, grouped into cards, space-console theme and firmware install button.

## Ship data and licensing

- Ships come from Mark Moxon's annotated sources: `markmoxon/elite-source-code-6502-second-processor`
  (`elite-source.asm`) and `markmoxon/elite-a-beebasm` (`elite-6502sp-parasite.asm`, which holds every Elite-A
  ship). Regenerate with the command in the README.
- The C64 has exactly the same ship set as 6502SP. Spectrum Elite was a separate rewrite by Torus with no documented
  source, so nothing worth adding from either (checked Dec 2026).
- Our code is MIT. `ships.h` and `font.h` contain Elite data (© Bell & Braben / Acornsoft 1985, Elite-A by Angus
  Duggan) and are **excluded** from the licence (see `LICENSE`). Keep the project non-commercial and keep the credits.

## Ideas not yet done

- Sound effects (lasers, explosion, hyperspace) through the CYD's speaker connector (GPIO26).
- Tune touch calibration and LDR thresholds on Dave's actual board (needs the board on USB and its logs).
