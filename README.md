# Karura 2

![Karura 2 showing Caps sending Esc, and the Games profile](docs/screenshot.png)

Remap the keys of the Redragon K502 Karura 2 keyboard on Linux, from a
window or from the terminal, with a profile for each app. It shows which
Hyprland shortcuts each key sets off, so a remap doesn't quietly break a
keybind.

There is no official software for this keyboard, on Linux or anywhere
else. On USB it is a SONiX `0c45:7603`, and it answers no configuration
request: every feature report is refused, and the Fn combinations never
reach the computer (`re/probe.py` is the read-only probe that showed it).
Its lighting and Fn layer live in the keyboard alone and can't be changed
from here. So karura2 works on the Linux side and never writes to the
keyboard.

## How it works

A small user service, `karura2 daemon`, takes the keyboard's input events
for itself (`EVIOCGRAB`), remaps them, and types them through a virtual
keyboard called "Karura 2 (karura2)". The lock lights follow it.

- It follows the window in front through Hyprland's event socket. The
  profile whose apps match that window's class applies, on top of the
  default profile.
- It takes a saved change at once, and follows the keyboard being
  unplugged and plugged back in.
- It grabs only once every key is up, and a key held while the profile
  changes is released as what it was pressed as, so no key gets stuck.

**Both Ctrl keys and Esc together** make the service let go of the
keyboard and exit, in case a remap ever leaves it unusable. It stays
stopped until the next login or `systemctl --user start karura2`.

## Permission

Linux lets only root read the keyboard and make a virtual one. Install the
udev rule once so your user can:

```sh
karura2 udev | sudo tee /etc/udev/rules.d/70-karura2.rules
sudo udevadm control --reload && sudo udevadm trigger
```

Then start the service with your session:

```sh
systemctl --user enable --now karura2
```

The window says which of these is missing, and has a button to start the
service. The rule gives your seat read access to this keyboard, so any
program you run could read what you type on it; deleting the rule takes
that back.

## The window

`karura2 open`, or Karura 2 in the app launcher. Changes stay in the
window until you save them; the keyboard follows as soon as you do.

| Key | Action |
| --- | --- |
| ← ↑ → ↓ | Pick a key |
| Enter | Choose what the key sends (type to search) |
| Backspace | Reset the key |
| D | Turn the key off |
| 1 – 9, Ctrl+Tab | Show a profile |
| N | New profile for an app (offers the one in front) |
| A | Change the profile's name and apps |
| L | Switch between the ABNT2 and ANSI drawing |
| Space, Ctrl+S | Save; the keyboard follows at once |
| Ctrl+Z, Ctrl+Shift+Z | Undo, redo |
| ? | Show or hide the shortcuts |
| Q | Quit (asks first if there are unsaved changes) |

Key labels follow your Hyprland keyboard layout: with `br`, the key right
of L reads Ç.

## The command line

Everything the window does, with no display needed. Changes go to
`~/.config/karura2/config.json`, and the service picks them up at once.
`--json` answers in JSON.

```sh
karura2 map caps esc                         # Caps sends Esc everywhere
karura2 map rightctrl none                   # turn a key off
karura2 unmap caps
karura2 profile add Games 'steam_app_.*' cs2 # a profile for these apps
karura2 map super none --profile Games       # no Super while gaming
karura2 show --profile Games
karura2 profiles
karura2 binds return                         # Hyprland shortcuts on Enter
karura2 layout ansi
karura2 keys                                 # the key names
karura2 status
```

An app is its window class, as `hyprctl activewindow` shows it, and may be
a pattern matched against the whole class (`steam_app_.*`).

`KARURA2_DEMO=1 karura2 open` opens the window with sample profiles, without
touching your configuration.

## Build

Needs CMake, a C++17 compiler, Qt 6 (Base, Declarative, SVG) and
libxkbcommon. On Arch:
`sudo pacman -S base-devel cmake qt6-base qt6-declarative qt6-svg libxkbcommon`.

```sh
bin/test
cmake --install build --prefix ~/.local
```

The install puts the service in `~/.local/share/systemd/user`. The tests
drive it with a fake keyboard and a fake Hyprland, never the real ones.

## License

MIT, see [LICENSE](LICENSE).

Not affiliated with or endorsed by Redragon. Redragon and Karura are
trademarks of their owners; they are named here only to say which keyboard
this works with. Use it at your own risk: it never writes to the keyboard,
but it is not the vendor's software.
