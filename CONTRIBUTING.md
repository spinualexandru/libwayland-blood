# Contributing

## Tests

The tests need an upstream checkout in `../libwayland`, or wherever `UPSTREAM` says, and a C++ compiler and pkg-config.

```sh
make -j4 test
```

| Command | What it checks |
| --- | --- |
| `make check` | `blood check`, `blood lint` and 77 tests in Blood. |
| `make test-upstream` | Upstream's own tests: the 23 programs of its suite, its scanner test and its two EGL checks. |
| `make test-port` | What upstream's suite leaves out: shared memory, files that a client serves itself, cursors, EGL windows, `WAYLAND_DEBUG` output, full sockets, the cases that upstream gets wrong, and a session in which each memory allocation fails once. Also the examples, a program built against an installation, the API index, the generated code, and whether the compiler inlines the check for null. |
| `make test` | All of these. |

For files on FUSE, in containers and from drivers, the tests need `fusermount3`, `bwrap` and access to `/dev/udmabuf`. A test that lacks one of these is left out, and `build/port-tests/fuse-test.log` says so.

These comparisons with upstream's C were made by hand and are not part of `make test`:

- The scanner gives the same output and exit status in 640 runs over 80 protocol files.
- `WAYLAND_DEBUG` prints the same lines for a session that uses every kind of argument.
- A million random sessions, with broken messages, split reads and clients that hang up, do the same apart from what [DIFFERENCES.md](DIFFERENCES.md) lists. That goes for the bytes, the callbacks, the log lines, the errors and the descriptors that stay open.
- Weston 14 with 12 demo programs looks the same to the pixel, with the port on either side of the connection or on both. All 20 demo programs end the same way, and so do 8 programs of GTK 3 and GTK 4.
- All built-in cursors and Adwaita at nine sizes are the same, and so are thousands of damaged cursor files, except for three.
- Valgrind finds no invalid access in any of the C test programs, even while memory runs out.

## Another version of Blood

```sh
make upgrade                   # to the latest release
make upgrade VERSION=X.Y.Z     # or to this one
```

This runs [upgrade.sh](upgrade.sh). It installs that version, updates the packages and the pinned versions, applies Blood's own migrations, builds everything and runs all the tests. At the end it says if code had to change, or what fails and needs work by hand. It starts only without uncommitted changes, and commits nothing itself.

## How it is built

- [src](src) is the `wayland` package: the shared core, and [client](src/client), [server](src/server), [cursor](src/cursor) and [egl](src/egl) on top of it. The two `protocol.blood` files are generated.
- [native](native) has the C part of that package: process-wide variables, the log functions and the protocol tables.
- [cabi](cabi) has the C entry points, upstream's headers, and the version scripts that decide what each library exports. The cursor library is a [package of its own](cabi/cursor), so that it calls the client library instead of containing it.
- [scanner](scanner) is `wayland-scanner`, written without `std.Unsafe`.
- [protocol](protocol) has upstream's `wayland.xml` and `wayland.dtd`. After a change to these or to the scanner, `make protocol` writes the generated code again.
- [examples](examples) has the programs that the [README](README.md#run-the-examples) shows, and [tests](tests) what `make test` runs.

Blood cannot define variadic functions, so nine short C functions pack their arguments and call Blood. On x86-64, assembly takes the place of the six that send messages: it passes the arguments on as they are. The inline functions are part of upstream's headers. Blood programs get their own versions of all of these. C also holds the process-wide variables, the log functions and the code that runs after a failed check. Together this is 270 lines of C and 100 lines of assembly beside 10,100 lines of Blood.

| Header | Public functions | In Blood | Variadic, in C | Inline in the header |
| --- | ---: | ---: | ---: | ---: |
| wayland-client-core.h | 53 | 49 | 4 | 0 |
| wayland-server-core.h | 113 | 104 | 5 | 4 |
| wayland-server.h | 5 | 5 | 0 | 0 |
| wayland-cursor.h | 6 | 6 | 0 | 0 |
| wayland-egl-core.h | 4 | 4 | 0 | 0 |
| wayland-util.h | 14 | 10 | 0 | 4 |
| **Total** | **195** | **178** | **9** | **8** |
