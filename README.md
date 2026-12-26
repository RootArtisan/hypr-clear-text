# Clear Text

A small Hyprland plugin: a window lets the wallpaper through, but its text, buttons and pictures stay solid.

![At 50%, a dark page and a light page](preview.png)

Ordinary window opacity fades everything, letters included. Clear Text finds the flat background colors of the window by itself and fades only those. The more they fade, the clearer the letters get, with a soft edge of page color kept around them.

> [!WARNING]
> **Experimental.** A Hyprland plugin runs inside Hyprland itself. If it fails, the whole session closes and unsaved work is lost. Save your work before you turn it on. The theme and the slider work without it.

## Before you install

| | |
|---|---|
| Tested on | Omarchy 4.6.1, Hyprland 0.57.2, one laptop with AMD graphics. Two screens with different scaling (2 and 1.25) were tested as virtual screens, not with a real second monitor |
| Stress test | about 1,350 random actions in separate test sessions (windows opened, closed, resized, made full screen, a virtual screen added and removed, the plugin unloaded and loaded), one of them under a memory checker: no crash, no memory error |
| Not tested | NVIDIA and Intel graphics, HDR, a real second monitor, other Hyprland versions, many days of use. Hyprland's Vulkan renderer is not supported: the plugin refuses to load there |
| Needs | `make`, `g++`, `pkg-config` and Hyprland's own headers (on Arch and Omarchy they come with `base-devel` and `hyprland`) |
| Network, personal data | none: it reads the pixels of your windows on your own graphics card to find the background color, and keeps nothing |

## Use

```bash
git clone https://github.com/RootArtisan/hypr-clear-text.git ~/.local/share/hypr-clear-text-source
cd ~/.local/share/hypr-clear-text-source
./clear-text.sh on
hyprctl cleartext ADDRESS 50    # 0 to 100; 0 takes it off
```

`hyprctl activewindow` shows the address. [Window transparency](https://github.com/RootArtisan/omarchy-window-transparency) puts it on a slider in the Omarchy bar.

`./clear-text.sh off` turns it off, `./clear-text.sh status` says where it stands.

To load it at every login, use it for a few days first, then add this to `~/.config/hypr/autostart.lua`:

```lua
o.launch_on_start(os.getenv("HOME") .. "/.local/share/hypr-clear-text-source/clear-text.sh start")
```

`start` protects you in two cases: after a crash with Clear Text on, and after a Hyprland update, it stays off and tells you why.

## If something goes wrong

**All windows closed and a "Safe Mode" box is on the screen.** Hyprland crashed and started again without your settings.

1. Press **Load config** in the box.
2. If there is no bar at the top, press `Super + Return` for a terminal and run `omarchy restart shell`.
3. If the keyboard shortcuts do not work either, press `Ctrl + Alt + F3`, log in, and run `sudo reboot`. Clear Text does not come back by itself.

**It says it was built for another Hyprland version, or it stayed off after an update.** Run `./clear-text.sh on` again. If it no longer builds, the new Hyprland changed something: leave it off and look for a new version here.

**It does not build.** Run `make` to see the reason. A missing `hyprland/src/...` file means the Hyprland headers are missing or belong to another version.

**The landscape behind a window is blurred.** That is Hyprland's own blur. The slider turns it off for the windows it fades.

**Part of a picture is see-through.** A picture with large areas of one flat color, the same as the page, fades there too. Lower the value for that window.

**Text is hard to read.** Small grey text needs a lower value; around 50% works for most pages.

Never copy a new build over a file Hyprland has loaded, not even after unloading it: that crashes the session. `clear-text.sh` gives every build its own file.

## Remove it

```bash
./clear-text.sh off
rm -r ~/.local/share/hypr-clear-text ~/.local/share/hypr-clear-text-source ~/.local/state/clear-text
```

Take the line out of `autostart.lua` too, if you added it.

## Report a bug

[Report a bug](https://github.com/RootArtisan/hypr-clear-text/issues/new?template=bug.yml) with the output of `hyprctl version`, your graphics card, and what you were doing. A crash report is in `~/.cache/hyprland/`; read it before you post it, it contains your computer's name.

## Good to know

- It uses Hyprland's own window transformers and patches nothing.
- Menus that open over a window, and full-screen films and games, stay solid.
- Sharp letters over a see-through window cost little: in our measurement, a page with constant animation took Hyprland from 4% to 6% of one processor core.

MIT License.

## Follow us

New themes and tools, in short films: [@root.artisan on Instagram](https://www.instagram.com/root.artisan/).

Guide and more tools: [rootartisan.com](https://rootartisan.com/clear-text)
