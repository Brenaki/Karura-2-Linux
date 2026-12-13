# Karura 2

![Karura 2 showing Caps sending Esc, and the Games profile](docs/screenshot.png)

Remap the keys of the Redragon K502 Karura 2 on Linux, from a window or
from the terminal, with a profile for each app. It also shows which
Hyprland shortcuts a key sets off, so a remap doesn't quietly break an
Omarchy keybind.

There is no official software for this keyboard on any system. On USB it
is a SONiX `0c45:7603`, and it answers no configuration request: every
feature report is refused and the Fn combinations never reach the
computer. Its lighting and Fn layer live in the keyboard alone. So
karura2 works on the Linux side. A small service takes the keyboard's
input events, remaps them, and sends them on through a virtual keyboard.
It never writes to the keyboard itself.

## How it works

- `karura2 daemon` grabs the keyboard's event nodes (`EVIOCGRAB`), so
  nothing else reads them, and types through a uinput keyboard called
  "Karura 2 (karura2)". The lock lights follow the virtual keyboard.
- It waits for every key to be up before it grabs, so no key is left
  held down. A key held while the profile changes is released as what it
  was pressed as.
- It follows Hyprland's event socket. When another window comes to the
  front, the profile whose apps match its class applies, on top of the
  default profile.
- It watches `~/.config/karura2/config.json` and takes a saved change at
  once. It also follows the keyboard being unplugged and plugged back in.

**Both Ctrl keys and Esc together** make the service let go of the
keyboard and exit, in case a remap ever leaves it unusable. It stays
stopped until the next login or `systemctl --user start karura2`.

## Setup

Build and install for your user:

```sh
bin/build
cmake --install build --prefix ~/.local
```

The service has to read the keyboard without root. This udev rule lets
the person at the seat do that; install it once:

```sh
karura2 udev | sudo tee /etc/udev/rules.d/70-karura2.rules
sudo udevadm control --reload && sudo udevadm trigger
```

Then start the service with your session:

```sh
systemctl --user enable --now karura2
```

The window says what's missing if any of these steps is left, and has a
button to start the service.

The rule gives your seat read access to this keyboard, so any program
you run could log what you type on it. Removing
`/etc/udev/rules.d/70-karura2.rules` takes that back.

## The window

`karura2 open`, or Karura 2 in the app launcher.

| Key | Does |
| --- | --- |
| ← ↑ → ↓ | Pick a key |
| Enter | Choose what the key sends (type to search) |
| Backspace | Reset the key |
| D | Turn the key off |
| 1–9, Ctrl+Tab | Show a profile |
| N | New profile for an app (offers the one in front) |
| A | Change the profile's name and apps |
| L | Switch between the ABNT2 and ANSI drawing |
| Space, Ctrl+S | Save; the keyboard follows at once |
| Ctrl+Z / Ctrl+Shift+Z | Undo / redo |
| ? | Show the shortcuts |
| Q | Quit (asks first with unsaved changes) |

Key labels follow your Hyprland keyboard layout (`br` shows Ç).

## The command line

```sh
karura2 map caps esc                      # Caps sends Esc everywhere
karura2 profile add Games 'steam_app_.*' cs2
karura2 map super none --profile Games    # no Super while gaming
karura2 show --profile Games
karura2 binds return                      # Hyprland shortcuts on Enter
karura2 status
```

Every command takes `--json`. `karura2 keys` lists the key names.
`karura2 --help` lists every command.

An app is its window class, as `hyprctl activewindow` shows it, and may
be a pattern (`steam_app_.*`) matched against the whole class.

## Development

```sh
bin/test
```

The tests drive the service with a fake keyboard and a fake Hyprland,
never the real ones. `re/probe.py` is the read-only probe that showed
the keyboard has no configuration channel.

## License

MIT
