# kiln-center

The Kiln Linux control center: a small native GTK 3 app in C.

| Page | What it does |
|---|---|
| Overview | Distribution, kernel, CPU, GPU, desktop, uptime; memory, swap and disk use, refreshed every 2 s while the page is visible |
| Software | Adds and removes kiln profiles (`kiln apply` / `kiln remove --purge`) through pkexec |
| Lightness | Measured memory per program (PSS from `/proc/PID/smaps_rollup`), zram savings, and switches for the programs that start with the desktop |
| Maintenance | Checks for updates (`checkupdates`) and opens `sudo pacman -Syu` in a terminal; cleans the package cache (`paccache`, keeps the newest version) and removes orphans, each previewed first |
| Appearance | Opens XFCE's own settings dialogs; switches the xfwm4 compositor |
| About | Version, system details, and Kiln updates (`kiln-update --check`, installed with `pkexec kiln-update --apply`) |

At startup it runs one `kiln-update --check` in the background; if Kiln has
updates, a toast in the bottom corner says so and opens About.

## Updates

kiln-center updates itself like every Kiln package: `kiln-update`
(package kiln-updates) runs daily as root and installs newer releases of the
repository in the PKGBUILD's `url`. To release, bump `pkgver` in `PKGBUILD`
and `version` in `meson.build`, then push a tag `v<pkgver>`. The workflow in
`.github/workflows/release.yml` builds in a clean Arch container and attaches
the package to the GitHub release.

Branding comes from `/etc/os-release` (`NAME`, `PRETTY_NAME`, `VERSION`, `LOGO`).

## Design rules

- The app never runs as root. Each privileged step is one `pkexec` call to
  an absolute path with validated arguments: `/usr/bin/kiln`,
  `/usr/bin/paccache`, `/usr/bin/pacman -Rns --`. No shell anywhere.
- Pages are built the first time they're opened. Slow work (scanning `/proc`,
  sizing the package cache, running pacman tools) runs in a worker thread or a
  subprocess; the GTK main thread only reads small `/proc` and `/sys` files.
- No background polling except the Overview's 2 s refresh, which stops when
  the page is hidden. No daemon.
- Nothing changes without a click, and destructive steps show a preview and
  ask first. Autostart switches write `Hidden=` into the user's copy of the
  entry, so switching back undoes it.
- Arch and systemd only, because Kiln is only that. XFCE's dialogs are opened,
  not rewritten.

## Build

```sh
sudo pacman -S --needed meson gtk3 pacman-contrib hwdata
meson setup build -Db_sanitize=address,undefined   # development
ninja -C build && meson test -C build
./build/kiln-center
KC_BENCH=1 ./build/kiln-center                     # prints time to first frame, quits
```

`scripts/build.sh` builds the package from `PKGBUILD` into the ISO's `[kiln]`
repository; the XFCE profile installs it together with `polkit-gnome`, which
`/etc/xdg/autostart/kiln-polkit-agent.desktop` starts in XFCE sessions so
pkexec can ask for a password.

## Measured

On a Ryzen 5 5600G, release build, Wayland:

- 94 KB binary
- 99–115 ms from process start to first frame (5 runs)
- 18 MB proportional memory (PSS) with the Overview open
- 0 CPU ticks over 20 s idle, after startup

## Not tested here

- Under XFCE: the Appearance dialogs, the compositor switch, and
  `polkit-gnome` autostarting.
- pkexec actions (`kiln apply/remove`, `paccache -r`, `pacman -Rns`): the
  build machine has no kiln and no polkit agent session for the test.
