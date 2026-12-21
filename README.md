# CYD-Elite

Elite ships tumbling through space, with a clock, on a ~$15 ESP32-2432S028 "Cheap Yellow Display".
It runs ESPHome, so Home Assistant finds it automatically and every setting (including your
**Commander name**) is an entity you can change from HA.

![CYD-Elite](docs/images/screenshot.png)

## Features

- **41 ships and objects** from 6502 Second Processor Elite and Elite-A, taken from the original blueprints
  (vertices, edges and face normals) via Mark Moxon's [bbcelite.com](https://elite.bbcelite.com):
  - Cobra Mk III, Python, Viper, Sidewinder, Mamba, Krait, Adder, Gecko, Cobra Mk I, Worm, Asp Mk II,
    Fer-de-Lance, Moray, Constrictor, Cougar, Boa, Anaconda, Shuttle, Transporter, Thargoid, Thargon,
    Coriolis and Dodo stations, missile, escape pod, cargo canister, alloy plate, asteroid, rock hermit,
    boulder, splinter and the Elite logo.
  - From **Elite-A**: Bushmaster, Chameleon, Dragon, Ghavial, Iguana, Monitor, Ophidian, Rattler and Shuttle Mk II.
- Elite-style **hidden-line removal** (back-face culling with the original face normals). You can turn it off for a full wireframe.
- **Shaded mode:** flat-shaded faces lit from the upper left, with engine vents and docking slots shown as dark recesses.
  Choose Wireframe, Shaded, or Shaded + Edges. Every ship shades, including the Thargon, Splinter and Alloy Plate.
- Every ship **tumbles in a random direction**, at the speed you set with Rotation Speed.
- Optional **random colour** for each new ship, chosen from a set of bright colours.
- The clock's **IP address** shows above the stats for 30 seconds after it connects.
- **Docking:** when you leave a Coriolis or Dodo station, the station swings round so its slot faces you, keeps
  rolling while you fly in through the slot, and the launch tunnel takes you on to the next ship.
- Ships **fly in** from the distance like the title screen, then tumble over a drifting starfield.
- **Lasers, explosions and hyperspace:** when the ship changes, it can be shot down with flickering
  Elite-style lasers from the bottom corners of the screen, blow apart (tumbling debris, particle cloud,
  shockwave) and/or jump through Elite-style hyperspace rings. **On the hour**, the current ship always explodes
  and you hyperspace to the next one.
- Big clock using the **original BBC Micro font**, or the "space-age" font from the Executive edition.
  The small text always uses the BBC font, which is easier to read.
- Header shows **Commander &lt;your name&gt;**, set from Home Assistant.
- Bottom line shows the date, and cycles through the ship's stats from the blueprint: bounty, speed, energy, and laser/missiles.
  Long-press the screen to hide or show the stats (a short "Ship info off/on" notice confirms it).
- **Radar scanner:** tap the clock panel to swap the big clock for an Elite-style 3D scanner, with a smaller clock beside it.
  Ships drift around you, each on a stalk showing whether it's above or below. Tap a blip to fly that ship in, or tap
  anywhere else in the panel to get the big clock back. While it's on, the ship's stats move up into the space view.
- **In-flight messages:** HA can flash a message on screen, e.g. "Doorbell" or "Washing done".
- **5 colour themes:** Classic, Second Processor, Amber, Green Screen and Dangerous.
- **Touch controls:** see [Using the touchscreen](#using-the-touchscreen) below.
- **Docking game:** swipe up (or press **Docking Game** in HA) and fly into a rolling Coriolis station.
  Touch the space view to steer towards that point, and hold the clock panel to thrust. Arrive centred, under
  the safe speed (the red mark on the speed bar), with the slot lying level like the marks either side of the
  attitude dial. Each dock speeds up the roll and the drift; a crash ends the game. Tap the result screen to
  go back to the clock.
- Auto-cycling ships (sequential or random), auto-brightness from the on-board light sensor, and the RGB LED exposed as a light.
- Time and time zone come from Home Assistant, with SNTP as a fallback.
- One-click **web installer** and **automatic firmware updates** from GitHub Pages, the same approach as [espcontrol](https://github.com/jtenniswood/espcontrol).

![Lasers](docs/images/lasers.png) ![Explosion and hyperspace](docs/images/explosion.gif) ![Docking](docs/images/docking.gif)

![Shaded mode](docs/images/shaded.png) ![Docking game](docs/images/docking-game.png)

![Radar scanner](docs/images/scanner.gif)

![Themes](docs/images/themes.png)

## Using the touchscreen

The screen has two parts: the **space view** (the ship, top) and the **clock panel** (bottom).

| Where | Gesture | What happens |
|---|---|---|
| Space view | Tap, or swipe left | Next ship |
| Space view | Swipe right | Previous ship |
| Anywhere | Swipe up | Start the docking game |
| Anywhere | Long press (about 1 s) | Hide or show the ship stats. "Ship info off" or "Ship info on" appears to confirm it. |
| Clock panel | Tap | Switch between the big clock and the radar scanner |
| Scanner | Tap a blip | Target that ship. It flashes, then flies in with your ship change effect |
| Anywhere | Any touch | Dismisses an in-flight message |

Touches are ignored while an explosion, hyperspace or docking sequence is playing, except for toggling the scanner.

**Radar scanner.** The ship you're looking at is the blip dead ahead, in its own colour. Four other ships drift
around you, each on a stalk that shows whether it's above or below you. Stations have bigger blips. With the
scanner on, the time and date move to the left of the panel, and the cycling ship stats move to the bottom right of the
space view (after the IP address has gone). The **Radar Scanner** switch in Home Assistant does the same as tapping
the clock panel, and stays in step with it.

**Docking game.** Swipe up, or press **Docking Game** in Home Assistant. A Coriolis station rolls in front of you and drifts.
- **Steer:** touch the space view; you turn towards the point you touch.
- **Thrust:** hold the clock panel. Let go to slow back down to coasting speed.
- **To dock**, arrive at the slot centred, slower than the safe speed (the red mark on the speed bar), and with the
  slot lying level, like the marks either side of the attitude dial.
- Each successful dock is a new level: the station rolls and drifts faster. A crash ends the game, and the result
  screen shows your score and best. Tap it to go back to the clock (it also returns by itself).

## Which board do I have?

| Board | USB sockets | Display | Config file |
|---|---|---|---|
| ESP32-2432S028 (dual USB) | USB-C + micro-USB | ST7789V | `cyd-elite-st7789.yaml` |
| ESP32-2432S028 (dual USB) | USB-C + micro-USB | ILI9342 | `cyd-elite-ili9342.yaml` |
| ESP32-2432S028R (original) | micro-USB | ILI9341 | `cyd-elite-ili9341.yaml` |

There are two kinds of dual-USB board. If colours look inverted or the screen stays white, try the other dual-USB build.

## Installing

### Option 1: web installer (easiest)
1. Open **https://djl-f3d.github.io/CYD-Elite/** in Chrome or Edge.
2. Pick your board, click **Connect & Install**, and choose the CYD's serial port.
3. Enter your Wi-Fi details when asked. If you skip that step, connect to the **CYD-Elite Setup** hotspot instead.
4. In Home Assistant, go to **Settings → Devices & services**. The clock appears as a discovered ESPHome device. Click **Add**.

### Option 2: ESPHome Device Builder
Add a new device in the ESPHome dashboard and paste:

```yaml
substitutions:
  name: cyd-elite
  friendly_name: CYD Elite

packages:
  cyd_elite: github://DJL-F3D/CYD-Elite/cyd-elite-st7789.yaml@main   # pick your variant

esphome:
  name: ${name}
  friendly_name: ${friendly_name}

wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password
```

You can override any substitution from the variant file there, such as touch calibration or LDR thresholds.

## Home Assistant entities

| Entity | Type | What it does |
|---|---|---|
| Commander Name | text | Shown at the top of the screen ("Commander Jameson"). Leave it blank for `---- E L I T E ----`. |
| Ship | select | Shows the current ship; choose one to display it. |
| Next / Previous / Random Ship | button | |
| Explode Ship | button | Blow up the current ship and hyperspace to the next. |
| Docking Game | button | Start the docking minigame on the screen. |
| Ship Change Effect | select | None / Hyperspace / Explosion / Explosion + Hyperspace |
| Hourly Explosion | switch | Explode and jump to a new ship on the hour. If a station is showing, you dock instead. |
| Random Ship Colour | switch | Pick a bright random colour for each new ship (overrides the theme's ship colour). |
| Fire Lasers | switch | Shoot the ship with lasers before every explosion. |
| Auto Cycle Ships | switch | Change ship automatically. |
| Cycle Interval | number (min) | How often to change ship. |
| Cycle Order | select | Sequential or Random. |
| Rotation Speed | number 0-10 | 0 freezes the ship. |
| Colour Theme | select | Classic / Second Processor / Amber / Green Screen / Dangerous |
| Clock Font | select | BBC Micro / Executive (big clock digits only) |
| Render Mode | select | Wireframe / Shaded / Shaded + Edges |
| Radar Scanner | switch | Show the scanner in place of the big clock (tapping the clock panel also toggles it). |
| Show Ship Info | switch | The cycling ship stats. A long press on the screen also toggles it, and the switch follows. |
| 24 Hour Clock, Show Date, Starfield, Hidden Line Removal | switch | |
| Message | text | Type text to flash it on screen. Clear it to remove. |
| Message Duration | number (s) | How long messages stay up. |
| Backlight | light | Screen brightness. |
| Auto Brightness (+ Min / Max) | switch / numbers | Follows the light sensor. |
| Status LED Ship Colour | switch | On by default: the RGB LED on the back of the board glows in the colour of the ship on view. Turn it off to switch the LED off or control it yourself. |
| Status LED | light | The RGB LED itself. |
| IP Address | text sensor | The clock's current IP address. |
| Ambient Light, WiFi Signal, Uptime | sensors | Diagnostics. |
| Firmware | update | Installs new releases from GitHub. |
| Install Firmware Update / Check for Firmware Update | buttons | Install the available release, or check GitHub now. |

The clock's own web page (`http://<its IP address>/`) shows the same controls in a space-console style,
grouped into Ships, Display, Clock and Messages, Lights and System. **Install Firmware Update** and
**Check for Firmware Update** work there too (and in HA). To keep ESPHome's standard look, set
`web_theme: false` under `elite_clock:`.

### Flashing a message from an automation

```yaml
action: esphome.cyd_elite_show_message      # name follows your device name
data:
  message: "Doorbell"
  seconds: 15
```

You can also set the **Message** text entity: `action: text.set_value`.

## Tuning

- **Touch lands in the wrong place:** set the logger to `DEBUG` and watch the `touch` lines while you tap
  the corners. Then adjust `touch_x_min/max`, `touch_y_min/max`, and the `touch_mirror_x/y` / `touch_swap_xy` substitutions.
- **Picture is upside down:** change `display_rotation` to `270`.
- **Auto brightness:** the **Ambient Light** sensor shows the LDR voltage. Note the reading in a bright room and in the dark,
  and put them in `ldr_bright_volts` / `ldr_dark_volts`.

## Repository layout

```
cyd-elite-*.yaml            one file per board variant (substitutions only)
common/base.yaml            everything shared: hardware, HA entities, touch, display
components/elite_clock/     ESPHome external component (C++ renderer)
  ships.h                   generated ship blueprints
  font.h                    generated BBC Micro + Executive fonts
tools/extract_ships.py      regenerates ships.h from the bbcelite source
tools/preview_ships.py      renders all ships to a PNG to check the geometry
tools/host-test/            desktop preview of the renderer (ESPHome host + SDL)
dev/                        local-development config (uses the local component, DEBUG logs)
CLAUDE.md                   notes for Claude Code sessions: architecture, gotchas, testing, releasing
static/                     web installer page (deployed to GitHub Pages)
.github/workflows/          CI builds + release publishing
```

### Regenerating the ship data

```bash
git clone --depth 1 https://github.com/markmoxon/elite-source-code-6502-second-processor.git
git clone --depth 1 https://github.com/markmoxon/elite-a-beebasm.git
python3 tools/extract_ships.py \
  elite-source-code-6502-second-processor/1-source-files/main-sources/elite-source.asm \
  elite-a-beebasm/1-source-files/main-sources/elite-6502sp-parasite.asm \
  components/elite_clock/ships.h ships.json
python3 tools/preview_ships.py ships.json ships.png
```

### Releasing

1. Bump `project_version` in the three `cyd-elite-*.yaml` files.
2. Create a GitHub Release, e.g. `v1.0.1`.
3. The **Publish** workflow builds all variants and deploys the installer and OTA manifests to GitHub Pages.
   Clocks already running the firmware will offer the update in HA.

First time only: in the repo go to **Settings → Pages** and set **Source** to **GitHub Actions**.

## Credits

- Ship blueprints and fonts: **6502 Second Processor Elite** by Ian Bell and David Braben, © Acornsoft 1985,
  from Mark Moxon's fully documented source at [bbcelite.com](https://elite.bbcelite.com).
  This is a non-commercial fan project, and the Elite data is not covered by this repo's licence.
- Additional ships from **Elite-A** by Angus Duggan, also from Mark Moxon's documented source
  ([elite-a-beebasm](https://github.com/markmoxon/elite-a-beebasm)).
- ESPHome integration style inspired by [espcontrol](https://github.com/jtenniswood/espcontrol).
- Board community: Brian Lough's [ESP32-Cheap-Yellow-Display](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display).

Right on, Commander!
