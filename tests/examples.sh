# Runs the example programs together: examples.sh PROGRAMS OUTPUT, both absolute.
# The compositor shows the window and saves what it looks like at the end.
set -e
programs=$1
mkdir -p "$2"
cd "$2"

# Without a theme there are the built-in cursors, which are the same everywhere.
unset XCURSOR_THEME XCURSOR_SIZE
export XCURSOR_PATH="$2/no-themes"

[ -p socket ] || mkfifo socket
timeout 30 "$programs/compositor" rings.ppm > socket &
read -r WAYLAND_DISPLAY < socket
export WAYLAND_DISPLAY

timeout 30 "$programs/globals" > globals.txt
diff -u - globals.txt <<END
1: wl_shm, version 2
2: wl_compositor, version 4
3: wl_seat, version 5
4: xdg_wm_base, version 1
END

timeout 30 "$programs/window"
wait $!

# Rings around an arrow in the middle. Look at the picture before changing this.
sum=$(cksum < rings.ppm)
if [ "$sum" != "981527188 230415" ]; then
	echo "$2/rings.ppm is another picture: $sum"
	exit 1
fi
