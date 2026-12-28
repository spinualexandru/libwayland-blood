/* Tests cases that upstream gets wrong. DIFFERENCES.md lists them. */
#include <errno.h>
#include <malloc.h>

#include "pair.h"

static struct wl_client *companion;

static void
on_client_end(struct wl_listener *listener, void *data)
{
	(void)listener;
	(void)data;
	wl_client_destroy(companion);
}

/* A compositor may end a second client together with the first, also while all
 * of them are flushed. */
static void
flushes_when_a_client_takes_another_along(void)
{
	static struct wl_listener listener = { .notify = on_client_end };
	int a[2], b[2];

	wl_log_set_handler_server(log_handler);
	server = wl_display_create();
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, a) == 0);
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, b) == 0);
	client = wl_client_create(server, a[0]);
	companion = wl_client_create(server, b[0]);
	wl_client_add_destroy_listener(client, &listener);
	wl_callback_send_done(
		wl_resource_create(client, &wl_callback_interface, 1, 2), 1);
	wl_callback_send_done(
		wl_resource_create(companion, &wl_callback_interface, 1, 2), 1);
	close(a[1]);
	close(b[1]);
	wl_display_flush_clients(server);
	CHECK(wl_list_empty(wl_display_get_client_list(server)));
	wl_display_destroy(server);
}

/* The proxy of an object that the server gets without a request. */
static struct wl_proxy *
create_pair(const struct wl_interface *interface, struct wl_resource **resource)
{
	struct wl_proxy *proxy =
		wl_proxy_create((struct wl_proxy *)display, interface);

	CHECK(proxy);
	*resource = wl_resource_create(client, interface, interface->version,
				       wl_proxy_get_id(proxy));
	CHECK(*resource);
	return proxy;
}

static void
queue_events(void)
{
	wl_display_flush_clients(server);
	CHECK(wl_display_prepare_read(display) == 0);
	CHECK(wl_display_read_events(display) == 0);
}

/* An event waits in the queue, and the program destroys an object that the event
 * mentions. */
static void
frees_what_waiting_events_mention(void)
{
	struct wl_resource *surface_resource, *output_resource;
	size_t before = 0;

	connect_client();
	struct wl_proxy *surface =
		create_pair(&wl_surface_interface, &surface_resource);
	for (int i = 0; i < 100; i++) {
		/* The first rounds may still make buffers grow. */
		if (i == 50)
			before = mallinfo2().uordblks;
		struct wl_proxy *output =
			create_pair(&wl_output_interface, &output_resource);
		wl_surface_send_enter(surface_resource, output_resource);
		queue_events();
		wl_proxy_destroy(output);
		CHECK(wl_display_dispatch_pending(display) > 0);
		wl_resource_destroy(output_resource);
		pump();
	}
	CHECK(mallinfo2().uordblks < before + 50 * 16);
	wl_proxy_destroy(surface);
}

/* The end of a text's last word is zero, and not what was in memory before. */
static void
sends_zeros_as_padding(void)
{
	struct wl_resource *resource;
	unsigned char bytes[64];
	void *used[20];

	connect_client();
	create_pair(&wl_seat_interface, &resource);
	for (int size = 8; size <= 64; size += 8) {
		for (int i = 0; i < 20; i++)
			used[i] = memset(malloc(size), 0xaa, size);
		for (int i = 0; i < 20; i++)
			free(used[i]);
	}
	wl_resource_queue_event(resource, WL_SEAT_NAME, "default-se");
	/* Queued events go out with the next one. */
	wl_seat_send_capabilities(resource, 0);
	wl_display_flush_clients(server);
	CHECK(recv(wl_display_get_fd(display), bytes, sizeof bytes, 0) == 36);
	CHECK(memcmp(bytes + 12, "default-se\0\0", 12) == 0);
}

/* The display is an object like any other. */
static void
moves_the_display_to_a_queue(void)
{
	struct wl_proxy *proxy;

	connect_client();
	proxy = (struct wl_proxy *)display;
	struct wl_event_queue *queue = wl_display_create_queue(display);
	wl_proxy_set_queue(proxy, queue);
	CHECK(wl_proxy_get_queue(proxy) == queue);
	/* New objects are on the queue of the one that made them. */
	struct wl_callback *callback = wl_display_sync(display);
	CHECK(wl_proxy_get_queue((struct wl_proxy *)callback) == queue);
	wl_callback_destroy(callback);
	wl_proxy_set_queue(proxy, NULL);
	wl_event_queue_destroy(queue);
	pump();
	CHECK(wl_display_get_error(display) == 0);
	wl_display_disconnect(display);
}

/* A message that is whole, and the start of one that says it has 16 bytes. */
static void
write_one_and_a_half(int fd, uint32_t opcode, uint32_t argument)
{
	const uint32_t words[] = {
		1, 12 << 16 | opcode, argument, 1, 16 << 16, 0
	};

	CHECK(write(fd, words, sizeof words) == sizeof words);
}

/* The compositor ends in the middle of an event. The client has to notice, after
 * what came before that event. Upstream uses a whole processor forever. */
static void
client_notices_an_end_inside_an_event(void)
{
	int s[2];

	wl_log_set_handler_client(log_handler);
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
	display = wl_display_connect_to_fd(s[1]);
	CHECK(display);
	write_one_and_a_half(s[0], WL_DISPLAY_DELETE_ID, 4000);
	close(s[0]);
	alarm(2);
	CHECK(wl_display_roundtrip(display) == -1);
	CHECK(wl_display_get_error(display) == EPIPE);
	CHECK(strstr(last_log, "4000"));
	wl_display_disconnect(display);
}

/* A client stops sending in the middle of a request, but still listens. The same
 * happens to a compositor then. */
static void
server_notices_an_end_inside_a_request(void)
{
	char bytes[64];
	int s[2];

	wl_log_set_handler_server(log_handler);
	server = wl_display_create();
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
	client = wl_client_create(server, s[0]);
	CHECK(client);
	write_one_and_a_half(s[1], WL_DISPLAY_SYNC, 2);
	CHECK(shutdown(s[1], SHUT_WR) == 0);
	struct wl_event_loop *loop = wl_display_get_event_loop(server);
	CHECK(wl_event_loop_dispatch(loop, 0) == 0);
	wl_display_flush_clients(server);
	/* The answer to the whole request: `done` and `delete_id`. */
	CHECK(recv(s[1], bytes, sizeof bytes, MSG_DONTWAIT) == 24);
	CHECK(wl_event_loop_dispatch(loop, 0) == 0);
	CHECK(wl_list_empty(wl_display_get_client_list(server)));
	wl_display_destroy(server);
}

static const struct test tests[] = {
	TEST(flushes_when_a_client_takes_another_along),
	TEST(frees_what_waiting_events_mention),
	TEST(sends_zeros_as_padding),
	TEST(moves_the_display_to_a_queue),
	TEST(client_notices_an_end_inside_an_event),
	TEST(server_notices_an_end_inside_a_request),
};

int
main(void)
{
	return run_tests(tests, sizeof tests / sizeof *tests);
}
