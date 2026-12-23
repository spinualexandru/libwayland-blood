# Builds and runs a program with what pkg-config says about an installation:
# install.sh DESTDIR LIBDIR OUTPUT, with the first and the last absolute.
set -e
root=$1
export PKG_CONFIG_LIBDIR="$root$2/pkgconfig" LD_LIBRARY_PATH="$root$2"

scanner=$root$(pkg-config --variable=wayland_scanner wayland-scanner)
data=$root$(pkg-config --variable=pkgdatadir wayland-scanner)
headers=$root$(pkg-config --variable=includedir wayland-client)
"$scanner" -s client-header "$data/wayland.xml" "$3/installed.h"
cmp "$3/installed.h" "$headers/wayland-client-protocol.h"

export PKG_CONFIG_SYSROOT_DIR="$root"
modules="wayland-client wayland-server wayland-cursor wayland-egl wayland-egl-backend"
${CC:-cc} -D_GNU_SOURCE -Wno-deprecated-declarations tests/shm-test.c $(pkg-config --cflags $modules) \
	-Wl,--no-as-needed $(pkg-config --libs $modules) -o "$3/installed-test"
"$3/installed-test"
