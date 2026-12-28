# libwayland-blood

A Blood 0.0.25 port of [libwayland 1.26.90](https://gitlab.freedesktop.org/wayland/wayland/-/tree/f2ecaa61a3a82944ae069de5413104ab7ba2109f) for Linux: the client, server, cursor and EGL libraries, and `wayland-scanner`.

- **C programs** run on it without being compiled again. `make` builds shared libraries with upstream's names, symbols and struct layouts. Weston, GTK 3, GTK 4 and upstream's own test programs work with them.
- **Blood programs** use the `wayland` package. It has upstream's functions as methods, and `wayland-scanner` can write typed Blood code for any protocol.

All 195 public functions are ported. The [API index](api.tsv) has the Blood name and the source file of each.

| Header | Public functions | In Blood | Variadic, in C | Inline in the header |
| --- | ---: | ---: | ---: | ---: |
| wayland-client-core.h | 53 | 49 | 4 | 0 |
| wayland-server-core.h | 113 | 104 | 5 | 4 |
| wayland-server.h | 5 | 5 | 0 | 0 |
| wayland-cursor.h | 6 | 6 | 0 | 0 |
| wayland-egl-core.h | 4 | 4 | 0 | 0 |
| wayland-util.h | 14 | 10 | 0 | 4 |
| **Total** | **195** | **178** | **9** | **8** |

Blood cannot define variadic functions, so nine short C functions pack their arguments and call Blood. On x86-64, assembly takes the place of the six that send messages: it passes the arguments on as they are. The inline functions are part of upstream's headers. Blood programs get their own versions of all of these. C also holds the process-wide variables, the log functions and the code that runs after a failed check. Together this is 270 lines of C and 100 lines of assembly beside 9,900 lines of Blood. The libraries depend on the C library only. Upstream also needs libffi, and expat and libxml2 for its scanner.

**Blood programs have to provide `std.Unsafe`.** Proxies, resources and buffers live in C memory, where C code can share them, so the compiler cannot find a use after `destroy`.

The tested platform is x86-64 with glibc. Upstream's support for FreeBSD is not ported.

## Run the examples

![Rings around a mouse pointer, drawn by the window example](examples/media/rings.png)

Install [Blood 0.0.25](https://github.com/anomalyco/blood/releases/tag/v0.0.25), Clang 16 or newer, a C compiler and Make. If you already have Blood, `blood toolchain install 0.0.25` installs the version pinned in [workspace.blood](workspace.blood). On Ubuntu:

```sh
sudo apt-get install build-essential clang
```

Then build the examples and start them in a Wayland session:

```sh
make -j4 examples
build/examples/globals    # lists what the compositor offers
build/examples/window     # draws rings around the pointer until you press Escape
```

Make runs `blood pkg fetch` to download the scanner's `xml` package pinned in [package.lock](package.lock). If you run Blood commands directly, run `blood pkg fetch` once first.

The third example is a small [compositor](examples/src/compositor.blood) without a screen. It shows one window for a second and writes what there was to see to a file. The picture above comes from it. It also lets you try the other two without a Wayland session:

```sh
build/examples/compositor rings.ppm &     # prints the name of its display, such as wayland-1
WAYLAND_DISPLAY=wayland-1 build/examples/window
```

### A desktop

[![Five windows next to each other: a terminal, red blood cells, a drop, a painted heart and source code](examples/media/desktop.png)](examples/media/desktop.mp4)

[This video](examples/media/desktop.mp4) shows a larger [compositor](examples/desktop/src/screen.blood) and five clients. All of them are written in Blood, and each window belongs to a process of its own. A [script](examples/desktop/src/record.blood) moves the pointer and types. Before each picture the compositor waits until every client has drawn, so the video says nothing about speed. It has no sound.

```sh
make desktop    # the programs, in build/desktop/
make video      # makes the video again; needs FFmpeg
```

The look is that of [blood-lang.org](https://blood-lang.org). The [fonts](examples/desktop/fonts) are OpenMono, which comes from there, and Anton. Both have the SIL Open Font License.

## Use it from C

```sh
make -j4
LD_LIBRARY_PATH=$PWD/build/lib gtk4-demo
```

If LLVM's `ld.lld` is installed, `make -j4 LTO=thin` also optimizes the libraries at link time. That gains a few percent.

`make install` puts the libraries, the headers, the scanner, the protocol and the pkg-config files where upstream's build puts them. It understands `PREFIX`, `LIBDIR`, `ICONDIR` and `DESTDIR`. The default prefix is `/usr/local`. Most systems load libraries from there first, so the whole desktop would run on the port after that. To try it out, install it into a folder of its own:

```sh
make install PREFIX=$HOME/wayland
PKG_CONFIG_PATH=$HOME/wayland/lib/pkgconfig pkg-config --cflags --libs wayland-client
```

## Use it from Blood

Blood only lets packages of your own workspace follow raw addresses, so this cannot be a Git dependency. Put a checkout into your workspace, for example as a submodule. You don't need Make for that.

```blood
// workspace.blood
Workspace { members: ["app", "libwayland-blood"], toolchain: "0.0.25" }
```

```blood
// app/package.blood
Package {
    name: "app"
    src: "src"
    caps: [.Stdio]
    deps: [Dep { name: "wayland", allow_ffi: true }]
    ffi: Ffi {}
}
```

This program lists what the compositor offers. Build it with `blood build app.main -o app-demo`.

```blood
namespace app

pub fn main() -> u8 needs { std.sys.Stdio } {
    provide { std.Unsafe, wayland.C } {
        provide { wayland.Call } { run() }
    }
}

priv fn run() -> u8 needs { wayland.Native, std.sys.Stdio } {
    let display = wayland.client.Display.connect()
    if display.is_null() { return 1 }
    defer display.disconnect()

    let registry = display.get_registry()
    defer registry.destroy()
    // The answer to this comes after all the globals.
    let done = display.sync()
    defer done.destroy()
    while display.next_event() is .Some(event) {
        if event.proxy == done.proxy { break }
        if wayland.client.RegistryEvent.of(event) is .Some(.Global { name, interface, version }) {
            std.sys.Stdio.eprintln("$name: $interface, version $version")
        }
    }
    0
}
```

`wayland.Native` stands for three services: `std.Unsafe`, the C library and calls through function pointers. `wayland.Call` only works inside of `std.Unsafe`, which is why there are two `provide` blocks. Programs that load cursors also provide `wayland.cursor.Requests.Live` in the inner one.

### Names

A function becomes a method of the type that its C name starts with. Constants lose the `WL_`.

| C | Blood |
| --- | --- |
| `wl_display_connect(NULL)` | `wayland.client.Display.connect()` |
| `wl_registry_bind(registry, name, &wl_shm_interface, 1)` | `wayland.client.Shm.bind(registry, name, 1)` |
| `wl_surface_attach(surface, buffer, 0, 0)` | `surface.attach(.Some(buffer), 0, 0)` |
| `wl_pointer_send_motion(resource, time, x, y)` | `pointer.send_motion(time, x, y)` |
| `wl_event_loop_add_fd(loop, fd, mask, func, data)` | `loop.add_fd(fd, mask, func, data)` |
| `wl_cursor_theme_load("default", 24, shm)` | `wayland.cursor.Theme.load("default", 24, shm)` |
| `WL_SHM_FORMAT_XRGB8888` | `wayland.client.SHM_FORMAT_XRGB8888` |

`blood show --sig wayland.client.Surface.attach` prints a signature.

### Events and requests

In C, messages go to callbacks. Blood programs can do the same with the address of a `@c_fn` function, but they don't have to:

- `display.next_event()` waits for the next event and returns it. The server's display has it too, and there it tells about new clients, bound globals, requests, and sources of the event loop that are ready.
- `wayland.client.PointerEvent.of(event)` turns an event into an enum with typed fields, or into `.None` if it belongs to another interface. For the server there is `wayland.server.SurfaceRequest.of(request)` and so on.
- `display.read_event(mut event)` does the same as `next_event()` in a loop that has to be fast: it uses the same `wayland.client.Event` each time, and copies nothing.
- A message can carry file descriptors. `event.close_fds()` closes those of a message that you ignore.
- `send_request` and `send_event` send messages of a protocol that is only known at run time, made of `wayland.Value`s. `event.args.value(0)` is the first argument of one that arrived.

A server has to destroy a resource itself when its client asks for that. Only `wl_shm` and its pools and buffers are up to the library.

### Other protocols

`wayland-scanner` writes the Blood code for both sides. The namespace can be anything in your package:

```sh
make scanner
build/bin/wayland-scanner blood-client app.xdg xdg-shell.xml app/src/xdg.blood
build/bin/wayland-scanner blood-server app.xdg.server xdg-shell.xml app/src/xdg_server.blood
```

The code for `wayland.xml` is part of the package. The [window](examples/src/window.blood) and the [compositor](examples/src/compositor.blood) use xdg-shell this way.

## Speed and size

The times are for both sides together, with client and server in one process on an AMD EPYC 9354P. Upstream is compiled with `-O2`.

| | C | Blood |
| --- | ---: | ---: |
| Request with four numbers | 387 ns | 90 ns |
| Pointer motion event | 387 ns | 120 ns |
| Event with a text | 327 ns | 134 ns |
| Event with a file descriptor | 2.59 µs | 2.32 µs |
| Region created, filled and destroyed | 1.16 µs | 0.37 µs |
| Frame request, commit and answer | 1.19 µs | 0.51 µs |
| Sync there and back | 11.4 µs | 9.3 µs |
| Timer put off again | 912 ns | 34 ns |
| Adwaita loaded and three cursors used, size 24 | 3.5 ms | 0.3 ms |
| Adwaita loaded and three cursors used, size 96 | 48 ms | 0.4 ms |

- **Messages** go straight into and out of the buffer of the connection. Only sending a file descriptor still takes a closure on the heap, as every message does upstream.
- **Real programs** gain less, because they do something else between two messages. The libraries then mostly wait for memory, and touch less of it than upstream: they need about 40% fewer cycles each time a program wakes up. In Weston, the server library needs a third fewer.
- **Blood programs** gain as much. The scanner knows the arguments of every message, so the check of a signature happens at compile time. With the typed functions, a request with four numbers takes 132 ns from the call on one side to the value on the other, instead of 422 ns before.
- **Cursors** are read when a program first asks for them.

The files are larger than upstream's, as each contains the parts of Blood's standard library that it uses. Stripped, the client library has 364 kB instead of 81, the server library 388 instead of 102, the cursor library 396 instead of 36, the EGL library 92 instead of 14, and the scanner 686 instead of 51.

## Differences from upstream

The port sends the same bytes, prints the same messages and has the same limits as upstream. [DIFFERENCES.md](DIFFERENCES.md) lists what is not the same, mostly in how the cursor library and the scanner deal with damaged input. It also lists the bugs of upstream that turned up on the way and that the port does not have.

## Verify the port

The tests need an upstream checkout in `../libwayland`, or wherever `UPSTREAM` says, and a C++ compiler and pkg-config.

```sh
make -j4 test
```

| Command | What it checks |
| --- | --- |
| `make check` | `blood check`, `blood lint` and 74 tests in Blood. |
| `make test-upstream` | Upstream's own tests: the 23 programs of its suite, its scanner test and its two EGL checks. |
| `make test-port` | What upstream's suite leaves out: shared memory, cursors, EGL windows, `WAYLAND_DEBUG` output, full sockets, the cases that upstream gets wrong, and a session in which each memory allocation fails once. Also the examples, a program built against an installation, the API index, the generated code, and whether the compiler inlines the check for null. |
| `make test` | All of these. |

These comparisons with upstream's C were made by hand and are not part of `make test`:

- The scanner gives the same output and exit status in 640 runs over 80 protocol files.
- `WAYLAND_DEBUG` prints the same lines for a session that uses every kind of argument.
- Weston 14 with 12 demo programs looks the same to the pixel, with the port on either side of the connection or on both. All 20 demo programs end the same way, and so do 8 programs of GTK 3 and GTK 4.
- All built-in cursors and Adwaita at nine sizes are the same, and so are thousands of damaged cursor files, except for three.
- Valgrind finds no invalid access in any of the C test programs, even while memory runs out.

### Another version of Blood

```sh
make upgrade                   # to the latest release
make upgrade VERSION=X.Y.Z     # or to this one
```

This runs [upgrade.sh](upgrade.sh). It installs that version, updates the packages and the pinned versions, applies Blood's own migrations, builds everything and runs all the tests. At the end it says if code had to change, or what fails and needs work by hand. It starts only without uncommitted changes, and commits nothing itself.

## Source layout

- [src](src) is the `wayland` package: the shared core, and [client](src/client), [server](src/server), [cursor](src/cursor) and [egl](src/egl) on top of it. The two `protocol.blood` files are generated.
- [native](native) has the C part of that package: process-wide variables, the log functions and the protocol tables.
- [cabi](cabi) has the C entry points, upstream's headers, and the version scripts that decide what each library exports. The cursor library is a [package of its own](cabi/cursor), so that it calls the client library instead of containing it.
- [scanner](scanner) is `wayland-scanner`, written without `std.Unsafe`.
- [protocol](protocol) has upstream's `wayland.xml` and `wayland.dtd`. After a change to these or to the scanner, `make protocol` writes the generated code again.
- [examples](examples) and [tests](tests) are what the sections above describe.

This is an altered version of libwayland by Kristian Høgsberg and many others. See the [license](LICENSE).
