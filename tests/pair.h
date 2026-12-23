/* A server and its one client, both in the process of the test. */
#pragma once
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/socket.h>

#include "wayland-client-protocol.h"
#include "wayland-server-protocol.h"
#include "harness.h"

static struct wl_display *server;
static struct wl_client *client;
static struct wl_display *display;
static struct wl_shm *shm;
static uint32_t formats[8];
static int format_count;
static char last_log[1024];

static void
log_handler(const char *fmt, va_list args)
{
	vsnprintf(last_log, sizeof last_log, fmt, args);
}

static void
on_format(void *data, struct wl_shm *s, uint32_t format)
{
	(void)data;
	(void)s;
	formats[format_count++] = format;
}

static const struct wl_shm_listener shm_listener = { on_format };

static void
on_global(void *data, struct wl_registry *registry, uint32_t name,
	  const char *interface, uint32_t version)
{
	(void)data;
	if (strcmp(interface, "wl_shm") != 0)
		return;
	CHECK(version == 2);
	shm = wl_registry_bind(registry, name, &wl_shm_interface, version);
	wl_shm_add_listener(shm, &shm_listener, NULL);
}

static void
on_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
	on_global, on_global_remove
};

/* Lets the server handle all requests and the client all events, unless the
 * connection has failed. */
static inline void
pump(void)
{
	for (int i = 0; i < 4; i++) {
		wl_display_flush(display);
		wl_event_loop_dispatch(wl_display_get_event_loop(server), 0);
		wl_display_flush_clients(server);
		while (wl_display_prepare_read(display) != 0) {
			if (wl_display_dispatch_pending(display) < 0)
				return;
		}
		struct pollfd p = { wl_display_get_fd(display), POLLIN, 0 };
		if (poll(&p, 1, 0) > 0)
			wl_display_read_events(display);
		else
			wl_display_cancel_read(display);
		wl_display_dispatch_pending(display);
	}
}

static inline void
connect_client(void)
{
	int s[2];

	wl_log_set_handler_server(log_handler);
	wl_log_set_handler_client(log_handler);
	server = wl_display_create();
	CHECK(server);
	CHECK(wl_display_init_shm(server) == 0);
	CHECK(*wl_display_add_shm_format(server, WL_SHM_FORMAT_RGB565) ==
	      WL_SHM_FORMAT_RGB565);
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
	client = wl_client_create(server, s[0]);
	CHECK(client);
	display = wl_display_connect_to_fd(s[1]);
	CHECK(display);
	wl_registry_add_listener(wl_display_get_registry(display),
				 &registry_listener, NULL);
	pump();
	pump();
	CHECK(shm);
}
