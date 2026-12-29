# Differences from upstream

This compares the port with libwayland at commit [f2ecaa6](https://gitlab.freedesktop.org/wayland/wayland/-/tree/f2ecaa61a3a82944ae069de5413104ab7ba2109f). Anything that differs and is not listed here is a mistake in the port.

## All libraries

- **Failed checks.** Where an assertion of upstream fails, the client, server and EGL libraries print `libwayland: ` and the reason, and abort as well. This also happens on an overflow or another mistake that C would not notice. The cursor library prints `libwayland-cursor: ` and the reason, and the call returns 0 or `NULL`.
- **No memory left.** Functions report this as in upstream. A call of the cursor library loses what it had allocated so far. Two things end the program: a line of `WAYLAND_DEBUG`, and the functions that only the port has, such as `next_event`.
- **Only Linux.** The code for FreeBSD is not ported.
- **A client that failed.** If an event cannot be sent, because its descriptor is invalid for example, the server cuts the client off before its next request. Upstream handles one more.
- **The error after a bad event.** If the compositor sends an event that does not exist and hangs up at once, `wl_display_get_error` can return `EAGAIN` where upstream has the error that an earlier call left behind, mostly `EPIPE`.
- **A client that goes away during a flush.** If `wl_display_flush_clients` drops a client, and a listener for that sends an event to another one, the event goes out in the same call. Upstream can leave it for the next one.
- **Timers.** Putting a timer off leaves the descriptor of the event loop alone. It becomes ready at the old time then, and dispatching finds nothing to do.

## Cursor themes

- A theme is searched once, even if several others inherit from it. The first cursor of a name wins either way, so this can only show in themes that inherit from each other in a circle.
- A cursor file is read when a program first asks for the cursor. So it still has to be there then, and `wl_cursor_theme_get_cursor` can send a request that makes the pool larger. Two threads must not call it for one theme at the same time.
- A cursor file is not read if the theme already has a cursor of that name.
- `Inherits=` without a name means that there is no parent. Upstream looks for cursors in the folder of all themes then.
- An `index.theme` with DOS line ends works.
- Names that are not UTF-8 are ignored.
- In a file that has pictures with the nominal size 0 among others, upstream can miss some of the others.

## wayland-scanner

The output for a valid protocol is the same, byte for byte. These things are different:

- It reads from a pipe. Upstream aborts then if it was built with libxml2.
- A file that is not well-formed gives a message with the line, and exit status 1. Upstream aborts with "Failed to read XML" if it was built with libxml2. The messages are those of expat, which upstream shows without libxml2.
- Every violation of the document type gets a line of its own, before upstream's warning. With `--strict` there is also a line that names the file.
- The output file is written at the end. After an error there is none, or still the old one.
- An argument without a type, an entry without a value, and an element in the wrong place are errors. Upstream crashes on them.
- Errors about an `enum` attribute name the line of the message. `interface.enum` has to match the whole name of the interface.
- A bad `version` attribute only matters on an interface.
- Elements inside a description or a copyright notice are ignored.
- Entities that a file declares itself are not supported, and neither is a second `DOCTYPE`.
- The warning about a `since` that does not increase has no empty line after it.
- The help lists the two modes for Blood.

## Bugs of upstream that the port does not have

The first eight are confirmed by a test that upstream's C fails and the port passes.

| Bug | Test |
| --- | --- |
| A client can crash a compositor. If it makes a pool larger than its sealed file, reading the new part kills the compositor with SIGBUS, because upstream only looks at the size of the file when the pool is new. | [shm-test](tests/shm-test.c) |
| If a client destroys a buffer that the compositor still holds, and then shrinks the file, the compositor reports the error through freed memory. | [shm-test](tests/shm-test.c) |
| A client can freeze a compositor with a file on a file system that it serves itself through FUSE ([#593](https://gitlab.freedesktop.org/wayland/wayland/-/issues/593)), because whoever reads the file or closes it waits for the client. As shared memory, the port refuses such a file with `invalid_fd`. It also refuses one from a mount that neither side knows, which before Linux 5.8 is every file on a disk. | [fuse-test](tests/fuse-test.c) |
| `wl_display_flush_clients` goes on with a freed client if a listener for the end of one client destroys the next. | [fixes-test](tests/fixes-test.c) |
| `wl_resource_queue_event` sends up to three bytes of old memory after a text or an array. | [fixes-test](tests/fixes-test.c) |
| A proxy is never freed if it is destroyed while an event that mentions it waits in a queue. | [fixes-test](tests/fixes-test.c) |
| `wl_proxy_set_queue` crashes on the display itself. | [fixes-test](tests/fixes-test.c) |
| If a connection ends in the middle of a message, whoever reads from it uses a whole processor forever ([#628](https://gitlab.freedesktop.org/wayland/wayland/-/issues/628)). That can be a client whose compositor is gone, or a compositor whose client only closed the direction in which it sends. | [fixes-test](tests/fixes-test.c) |
| Without memory for its name, a cursor stays in the theme, and the next `wl_cursor_theme_get_cursor` crashes. | [memory-test](tests/memory-test.c) |
| Without memory for the resource of a new `wl_buffer`, the freed buffer stays in a list of the client. | Valgrind, with memory-test |
| A connection that fails for lack of memory loses the names of its two queues. | Valgrind, with memory-test |

These three are only known from reading the code:

- `timespec_add` can return a time with 1,000,000,000 nanoseconds, which `ppoll` refuses.
- If a cursor theme cannot map its pool again after making it larger, the next smaller picture is written to an invalid address.
- If the list of cursors cannot grow, the pictures and the name of the new cursor are lost.

## Oddities that the port keeps

- `wl_priv_signal_emit` reverses the order of the listeners each time.
- `wl_shm_buffer_end_access` aborts if `wl_shm_buffer_begin_access` found no memory.
- `wl_display_dispatch_queue` aborts if it dispatches nothing, which can happen when another thread is faster.
- "explicitlydestroyed" is one word in a message about a proxy.
- The scanner uses the description of an `<arg>` in place of that of its message, and allows 8,192 bytes for a description or a copyright notice.
