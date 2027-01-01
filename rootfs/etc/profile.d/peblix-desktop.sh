export LANG=C.UTF-8
export XCURSOR_THEME=peblix XCURSOR_SIZE=24 NO_AT_BRIDGE=1
# start the desktop on the first console; if it exits or crashes you land back in the shell
if [ "$(tty)" = /dev/tty1 ] && [ -z "$WAYLAND_DISPLAY" ]; then
    # pixman = software rendering, so no GPU drivers needed yet
    WLR_RENDERER=pixman WLR_NO_HARDWARE_CURSORS=1 peblix-wm -s 'peblix-panel wallpaper & peblix-panel & peblix-panel dock & [ -e ~/.config/peblix/setup-done ] || peblix-panel welcome & exec foot' >/tmp/peblix-wm.log 2>&1 ||
        echo "Desktop failed to start, see /tmp/peblix-wm.log"
fi
