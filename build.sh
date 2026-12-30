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

unmount() { for m in dev/pts dev proc sys; do umount "$ROOT/$m" 2>/dev/null || true; done; }
trap unmount EXIT
unmount
rm -rf "$WORK"; mkdir -p "$WORK"/iso/{live,boot/grub} "$(dirname "$ISO")"

debootstrap --variant=minbase "$SUITE" "$ROOT" "$MIRROR"
echo "deb $MIRROR $SUITE ${APT_AREAS//,/ }" > "$ROOT/etc/apt/sources.list"
mount -t proc proc "$ROOT/proc"; mount -t sysfs sys "$ROOT/sys"
mount --bind /dev "$ROOT/dev"; mount --bind /dev/pts "$ROOT/dev/pts"

# our files go in first so the initramfs is generated with them
cp -a rootfs/. "$ROOT/"
chown -R 0:0 "$ROOT/etc" "$ROOT/usr/share/fonts/truetype/pebble"
# created here, not committed: zips turn symlinks into copies, which systemd ignores
mkdir -p "$ROOT/etc/systemd/system/multi-user.target.wants"
ln -sf ../peblix-boot-marker.service "$ROOT/etc/systemd/system/multi-user.target.wants/"
mkdir -p "$ROOT/usr/share/plymouth/themes"
cp -r boot/plymouth/peblix "$ROOT/usr/share/plymouth/themes/"

export DEBIAN_FRONTEND=noninteractive
chroot "$ROOT" apt-get update
chroot "$ROOT" apt-get install -y --no-install-recommends -o Dpkg::Options::=--force-confold $(cat config/packages.list) "$KERNEL"
chroot "$ROOT" useradd -m -G sudo -s /bin/bash peblix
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
