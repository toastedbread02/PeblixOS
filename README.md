# PeblixOS

Build (Debian 13, as root):
    apt install debootstrap squashfs-tools xorriso grub-pc-bin grub-efi-amd64-bin grub-common mtools curl
    ./build.sh
Test: `python3 tests/boot-test.py out/*.iso` (needs qemu-system-x86).
Or push to GitHub: `.github/workflows/build.yml` builds, boot-tests and uploads the ISO.
Live login: peblix / peblix.
UTM (Intel Mac): New > Virtualize > Linux > pick the ISO, 2 GB+ RAM. Display: virtio-vga (not the -gl one).
