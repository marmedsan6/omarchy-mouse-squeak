# Squeak

![Squeak's drop-down panel in the Omarchy bar](docs/panel.png)

Squeak sets up your mouse on Omarchy: how fast the pointer and the wheel go, acceleration, natural scrolling, left-handed buttons, and what the middle, back and forward buttons do. It also shows the mouse's battery. Every setting applies at once, and applies to that mouse only, so a touchpad or a second mouse keeps its own.

It works through Hyprland, so it needs no root and no background service:

- The settings are saved as plain data in `~/.local/state/squeak/mouse-settings`.
- `~/.config/hypr/squeak.lua`, which Squeak writes, reads that file and applies it with `hl.device` and device-limited `hl.bind`. Device names come from the hardware, so they are only ever read as data and never run as Lua.
- Each change runs that loader with `hyprctl eval`, so it takes effect immediately.
- **Keep after restart** (`K`) adds a short guarded block to `~/.config/hypr/hyprland.lua` that runs the loader when Hyprland starts. Squeak never changes that file without being asked. To stop using Squeak, delete the block.
- The battery comes from UPower over D-Bus and updates as UPower reports changes.

Two actions help with calls, on any button or either direction of the thumb wheel: **Mute or unmute the microphone**, and **Deafen**, which mutes the microphone and the sound together and restores both on the next press. They act on the system's default microphone and output through `wpctl` (PipeWire), so they work with Discord or any other call app, but they mute the whole system and don't change the icon inside the app. A press right after another is ignored for 0.4 s, since one roll of the thumb wheel sends several events.

A button set to **Its usual job** keeps working as before (back and forward in a browser, for example). A thumb or gesture button that only talks to the mouse's own software (Logitech HID++) isn't covered, and neither is the mouse's hardware DPI.

## Install

On Omarchy:

```sh
git clone https://github.com/marmedsan6/omarchy-mouse-squeak ~/squeak
cd ~/squeak
bin/install --check   # lists any missing build packages, with the pacman command
bin/install           # builds, tests, installs into ~/.local, puts the panel on the bar
```

Or open your AI coding agent in the folder and ask it to install Squeak following `INSTALL-AI.md`.

Click the mouse icon in the bar for the panel; right-click it for the full window:

![Squeak's full window](docs/screenshot.png)

## Keys

| Key | Action |
| --- | --- |
| `←` `→` | Slower or faster pointer |
| `↓` `↑` | Slower or faster scrolling |
| `A` | Acceleration on or off |
| `N` | Natural scrolling on or off |
| `L` | Left-handed on or off |
| `1` `2` `3` `4` | Choose what the middle, back, forward or extra button does |
| `5` `6` | Choose what the thumb wheel does, left or right |
| `M` | Next mouse |
| `K` | Keep the settings after Hyprland restarts |
| `R` | Reset this mouse to Hyprland's settings |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / redo |
| `?` | Show or hide the shortcuts |
| `Q` | Quit |

## Bar widget

`bar-widget/` is an Omarchy shell plugin that puts your mouse's battery in the bar. It reads UPower, turns the warning color at 15% or less, and shows a bolt while charging. A click drops down a small panel, like Bluetooth's, with the essentials: which mouse, pointer and scroll speed, acceleration, natural scrolling, left-handed, what each button does, and what each direction of the thumb wheel does. It works with the mouse or the keyboard (`j`/`k` move, `h`/`l` change, `Enter` toggles or opens a list, `M` next mouse). A right click, or **More in Squeak**, opens the full window for commands, reset, undo and keeping the settings after a restart.

The panel only draws the controls; the `squeak` binary does the rest, so Squeak must be installed (see Build):

```sh
squeak --status                      # the mice and their settings, as JSON
squeak --set DEVICE KEY VALUE        # one setting, saved and applied at once
```

`KEY` is a settings-file key: `sensitivity`, `scroll_factor`, `accel_profile` (`adaptive` or `flat`), `natural_scroll`, `left_handed` (`true` or `false`), `thumb_wheel_left` or `thumb_wheel_right`, or `button.middle|back|forward|extra`. The two directions of the thumb wheel are independent; `thumb_wheel` is still accepted as a legacy alias that sets both. Device names are passed as one argument each, never through a shell.

`--status` reports `thumbWheel` (the old single setting) only while both directions agree; when they differ it is `default`. An older panel then shows **Scroll sideways** for the wheel, and editing that row sends `thumb_wheel`, setting both directions at once. Use a current panel, or `--set thumb_wheel_left|right`, to keep them different.

Install the widget with:

```sh
cp -r bar-widget ~/.config/omarchy/plugins/mariobox.squeak
omarchy bar put mariobox.squeak --section right
```

Its logic is tested with `node bar-widget/tests/model.test.mjs`.

## Language

Squeak and its panel follow the language picked under Omarchy's Setup > Region > Language. While none is picked (there is no `~/.config/omarchy/language`), they follow the system locale (`LC_ALL`, `LC_MESSAGES`, then `LANG`), so `es_ES.UTF-8` shows Spanish. English, Spanish and Danish are included.

## Build

`bin/install` does all of it in one go: builds, runs the tests, installs into `~/.local`, puts the panel on the bar and restarts the shell (`bin/install --check` only reports missing packages). An AI agent can follow `INSTALL-AI.md` to install it for someone.

```sh
bin/build                              # cmake into build/
bin/test                               # build, then run the tests offscreen
cmake --install build --prefix ~/.local  # put it in the app launcher
```

It needs `cmake`, a C++ compiler, and Qt 6's base, declarative and SVG modules, all part of Omarchy.

## License

MIT
