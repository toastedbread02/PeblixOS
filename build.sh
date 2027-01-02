#!/bin/bash
# Builds a bootable PeblixOS ISO. Run as root on Debian (see README).
set -euo pipefail
cd "$(dirname "$0")"
SUITE=${SUITE:-trixie}
MIRROR=${MIRROR:-http://deb.debian.org/debian}
APT_AREAS=${APT_AREAS:-main}
KERNEL=${KERNEL:-linux-image-amd64}
WORK=${WORK:-build}
ISO=${ISO:-out/peblixos-$SUITE-amd64.iso}
ROOT=$WORK/root
FONT=rootfs/usr/share/fonts/truetype/pebble/PebbleSans.ttf
[ -f $FONT ] || curl -fL -o $FONT https://raw.githubusercontent.com/toastedbread02/PebbleSans/main/PebbleSans.ttf
[ "$(id -u)" = 0 ] || { echo "run as root"; exit 1; }

BUILD=$WORK/buildroot
unmount() { for r in "$ROOT" "$BUILD"; do for m in dev/pts dev proc sys; do umount "$r/$m" 2>/dev/null || true; done; done; }
mounts() { mount -t proc proc "$1/proc"; mount -t sysfs sys "$1/sys"; mount --bind /dev "$1/dev"; mount --bind /dev/pts "$1/dev/pts"; }
trap unmount EXIT
unmount
rm -rf "$WORK"; mkdir -p "$WORK"/iso/{live,boot/grub} "$(dirname "$ISO")"

debootstrap --variant=minbase "$SUITE" "$ROOT" "$MIRROR"
echo "deb $MIRROR $SUITE ${APT_AREAS//,/ }" > "$ROOT/etc/apt/sources.list"
export DEBIAN_FRONTEND=noninteractive

# compile the compositor in a throwaway copy, so compilers never end up on the ISO
cp -a "$ROOT" "$BUILD"
mounts "$BUILD"
chroot "$BUILD" apt-get update
chroot "$BUILD" apt-get install -y --no-install-recommends gcc libc6-dev pkgconf libwlroots-0.18-dev libwayland-dev libwayland-bin libcairo2-dev libgtk-3-dev wayland-protocols libxkbcommon-dev
cp shell/*.c shell/*.h shell/*.xml "$BUILD/tmp/"
chroot "$BUILD" bash -ec 'cd /tmp
    wayland-scanner server-header /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml xdg-shell-protocol.h
    wayland-scanner server-header wlr-layer-shell-unstable-v1.xml wlr-layer-shell-unstable-v1-protocol.h
    cc -O2 -Wall -DWLR_USE_UNSTABLE -I. peblix-wm.c -o peblix-wm $(pkg-config --cflags --libs wlroots-0.18 wayland-server xkbcommon)
    xml=wlr-layer-shell-unstable-v1.xml
    wayland-scanner client-header $xml layer-shell.h
    wayland-scanner private-code $xml layer-shell.c
    wayland-scanner private-code /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml xdg-shell.c
    cc -O2 -Wall -I. peblix-panel.c layer-shell.c xdg-shell.c -o peblix-panel $(pkg-config --cflags --libs wayland-client cairo)
    cc -O2 -Wall -Wno-deprecated-declarations peblix-files.c -o peblix-files $(pkg-config --cflags --libs gtk+-3.0)
    cc -O2 -Wall -Wno-deprecated-declarations peblix-settings.c -o peblix-settings $(pkg-config --cflags --libs gtk+-3.0)
    for app in launcher monitor; do cc -O2 -Wall -Wno-deprecated-declarations peblix-$app.c -o peblix-$app $(pkg-config --cflags --libs gtk+-3.0 gio-unix-2.0); done'

mounts "$ROOT"

# our files go in first so the initramfs is generated with them
cp -a rootfs/. "$ROOT/"
chown -R 0:0 "$ROOT/etc" "$ROOT/usr/share/fonts/truetype/pebble"
# created here, not committed: zips turn symlinks into copies, which systemd ignores
mkdir -p "$ROOT/etc/systemd/system/multi-user.target.wants"
ln -sf ../peblix-boot-marker.service "$ROOT/etc/systemd/system/multi-user.target.wants/"
mkdir -p "$ROOT/usr/share/plymouth/themes"
cp -r boot/plymouth/peblix "$ROOT/usr/share/plymouth/themes/"

chroot "$ROOT" apt-get update
chroot "$ROOT" apt-get install -y --no-install-recommends -o Dpkg::Options::=--force-confold $(cat config/packages.list) "$KERNEL"
install -m755 "$BUILD/tmp/peblix-wm" "$BUILD/tmp/peblix-panel" "$BUILD/tmp/peblix-files" "$BUILD/tmp/peblix-settings" "$BUILD/tmp/peblix-launcher" "$BUILD/tmp/peblix-monitor" "$ROOT/usr/bin/"
ln -sf "/usr/share/zoneinfo/${TIMEZONE:-Europe/Zurich}" "$ROOT/etc/localtime" # until Settings can change it
echo '[ -r ~/.config/peblix/timezone ] && export TZ=$(cat ~/.config/peblix/timezone)' >> "$ROOT/etc/bash.bashrc"
chroot "$ROOT" useradd -m -G sudo,audio -s /bin/bash peblix
echo peblix:peblix | chroot "$ROOT" chpasswd        # live-session password
echo peblixos > "$ROOT/etc/hostname"
printf '127.0.0.1 localhost peblixos\n' > "$ROOT/etc/hosts"
if [ -x "$ROOT/usr/sbin/plymouth-set-default-theme" ]; then   # Debian
    chroot "$ROOT" plymouth-set-default-theme peblix
else                                                          # Ubuntu (test builds)
    theme=/usr/share/plymouth/themes/peblix/peblix.plymouth
    chroot "$ROOT" update-alternatives --install /usr/share/plymouth/themes/default.plymouth default.plymouth $theme 200
fi
chroot "$ROOT" update-initramfs -u
chroot "$ROOT" apt-get clean
unmount

cp "$ROOT"/boot/vmlinuz-* "$WORK/iso/live/vmlinuz"
cp "$ROOT"/boot/initrd.img-* "$WORK/iso/live/initrd.img"
mksquashfs "$ROOT" "$WORK/iso/live/filesystem.squashfs" -comp zstd -noappend -quiet -no-progress -wildcards -e 'boot/*' 'var/lib/apt/lists/*'
cp boot/grub/grub.cfg boot/grub/theme.txt boot/grub/logo.png boot/grub/bg.png "$WORK/iso/boot/grub/"
grub-mkfont -s 24 --asce=22 --desc=8 -r 0x20-0x7e -o "$WORK/iso/boot/grub/pebble24.pf2" rootfs/usr/share/fonts/truetype/pebble/PebbleSans.ttf
grub-mkrescue -o "$ISO" "$WORK/iso"
ls -lh "$ISO"
