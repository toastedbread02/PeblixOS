# PeblixOS

Build (Debian 13, as root):
    apt install debootstrap squashfs-tools xorriso grub-pc-bin grub-efi-amd64-bin grub-common mtools curl
    ./build.sh
Test: `python3 tests/boot-test.py out/*.iso` (needs qemu-system-x86).
Or push to GitHub: `.github/workflows/build.yml` builds, boot-tests and uploads the ISO.
Live login: peblix / peblix.
UTM (Intel Mac): New > Virtualize > Linux > pick the ISO, 2 GB+ RAM. Display: virtio-vga (not the -gl one).

## Desktop (Stage 2)

`shell/peblix-wm.c` is the compositor (wlroots 0.18). `build.sh` compiles it inside a throwaway
chroot. It starts automatically on tty1; log: `/tmp/peblix-wm.log`. Terminal look: `rootfs/etc/xdg/foot/foot.ini`.
Keys: Alt+Return new terminal, Alt+drag move, Alt+F1 cycle windows, Ctrl+Alt+Backspace quit.

Test (needs `qemu-system-x86`): `python3 tests/boot-test.py out/*.iso` checks that the system boots,
the desktop appears and the window can be dragged.

`shell/peblix-panel.c` is the top panel (layer-shell + cairo). The clock uses Europe/Zurich; build with `TIMEZONE=Area/City` to change it.

The dock is the same program run as `peblix-panel dock`; add apps to its `apps[]` list. The cursor theme is drawn by `tools/make_cursors.py`.

First run shows a setup screen (`peblix-panel welcome`): time zone and keyboard, saved in `~/.config/peblix/`.

`shell/peblix-files.c` is the file manager (GTK 3). Keys: Ctrl+N new folder, F2 rename, Delete trash, Backspace up.

`shell/peblix-settings.c` changes wallpaper, keyboard and time zone; choices are shared with setup via `shell/choices.h`.

Settings pages: appearance, display, sound (ALSA), keyboard, mouse, date and time, general, about. Network, Bluetooth and users come in Stage 4.

Apps: Alt+Space or the grid icon opens the launcher; `peblix-monitor` is the system monitor. Factory reset (Settings > General) asks for the password.
