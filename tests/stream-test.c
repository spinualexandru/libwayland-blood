/* Tests what becomes of messages when a socket takes only a part of them. */
#include "pair.h"

enum { COUNT = 6000 };

static int events;
static int requests;

/* What the messages in this test say, so that a mixed up one shows. */
static const char *
text_for(int i)
{
	static char text[64];

	snprintf(text, sizeof text, "%d %.*s", i, i % 40,
		 "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz");
	return text;
}

/* Has the socket take an odd number of bytes at a time. The kernel cuts what it
 * gets into pieces of the size asked for here, less 64 bytes. */
static void
take_odd_pieces(int fd)
{
	int size = 4001;

	CHECK(setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof size) == 0);
}

static void
on_numbered_global(void *data, struct wl_registry *registry, uint32_t name,
		   const char *interface, uint32_t version)
{
	(void)data;
	(void)registry;
	/* The server's own globals come first. */
	if (version != 77)
		return;
	CHECK(name == (uint32_t)events);
	CHECK(strcmp(interface, text_for(events)) == 0);
	events++;
}

static const struct wl_registry_listener numbered_listener = {
	on_numbered_global, on_global_remove
};

static void
events_survive_a_slow_client(void)
{
	connect_client();
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &numbered_listener, NULL);
	pump();
	struct wl_resource *resource = wl_client_get_object(
		client, wl_proxy_get_id((struct wl_proxy *)registry));
	CHECK(resource);

	take_odd_pieces(wl_client_get_fd(client));
	wl_client_set_max_buffer_size(client, 1 << 20);
	for (int round = 1; round <= 3; round++) {
		/* The buffer grows while the client does not read, and shrinks
		 * once it does. */
		while (events < 0 || requests < round * COUNT) {
			wl_registry_send_global(resource, requests,
						text_for(requests), 77);
			requests++;
			if (requests % 500 == 0)
				wl_client_flush(client);
		}
		for (int i = 0; i < 2000 && events < requests; i++)
			pump();
		CHECK(events == requests);
	}
	CHECK(wl_display_get_error(display) == 0);
}

static void
on_region_destroy(struct wl_client *c, struct wl_resource *region)
{
	(void)c;
	wl_resource_destroy(region);
}

static void
on_region_add(struct wl_client *c, struct wl_resource *region, int32_t x,
	      int32_t y, int32_t width, int32_t height)
{
	(void)c;
	(void)region;
	CHECK(x == requests && y == -x && width == 1 && height == 2);
	requests++;
}

static const struct wl_region_interface region_implementation = {
	on_region_destroy, on_region_add, on_region_add
};

static void
on_create_surface(struct wl_client *c, struct wl_resource *compositor,
		  uint32_t id)
{
	(void)c;
	(void)compositor;
	(void)id;
	CHECK(false);
}

static void
on_create_region(struct wl_client *c, struct wl_resource *compositor,
		 uint32_t id)
{
	(void)compositor;
	struct wl_resource *region =
		wl_resource_create(c, &wl_region_interface, 1, id);
	CHECK(region);
	wl_resource_set_implementation(region, &region_implementation, NULL,
				       NULL);
}

static const struct wl_compositor_interface compositor_implementation = {
	.create_surface = on_create_surface,
	.create_region = on_create_region,
};

static void
on_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id)
{
	(void)data;
	struct wl_resource *compositor =
		wl_resource_create(c, &wl_compositor_interface, version, id);
	CHECK(compositor);
	wl_resource_set_implementation(compositor, &compositor_implementation,
				       NULL, NULL);
}

static void
requests_survive_a_slow_server(void)
{
	connect_client();
	struct wl_global *global = wl_global_create(
		server, &wl_compositor_interface, 1, NULL, on_bind);
	CHECK(global);
	struct wl_registry *registry = wl_display_get_registry(display);
	struct wl_compositor *compositor =
		wl_registry_bind(registry, wl_global_get_name(global, client),
				 &wl_compositor_interface, 1);
	struct wl_region *region = wl_compositor_create_region(compositor);
	pump();

	take_odd_pieces(wl_display_get_fd(display));
	wl_display_set_max_buffer_size(display, 1 << 20);
	for (int round = 1, sent = 0; round <= 3; round++) {
		for (; sent < round * COUNT; sent++) {
			wl_region_add(region, sent, -sent, 1, 2);
			if (sent % 500 == 0)
				wl_display_flush(display);
		}
		for (int i = 0; i < 2000 && requests < sent; i++)
			pump();
		CHECK(requests == sent);
	}
	CHECK(wl_display_get_error(display) == 0);
}

/* The other end of a connection, whose events all have one number. */
struct reader {
	int fd;
	/* The part of an event that is there already. */
	uint32_t words[3];
	size_t size;
	/* The numbers go up by one. */
	int next;
};

/* Reads everything that waits in the socket. */
static void
read_numbers(struct reader *r)
{
	ssize_t got;

	while ((got = recv(r->fd, (char *)r->words + r->size,
			   sizeof r->words - r->size, MSG_DONTWAIT)) > 0) {
		r->size += got;
		if (r->size < sizeof r->words)
			continue;
		CHECK(r->words[1] == (sizeof r->words << 16 | WL_OUTPUT_SCALE));
		CHECK((int)r->words[2] == r->next++);
		r->size = 0;
	}
}

/* One client does not read what it gets, and later it is gone. The others do not
 * notice. */
static void
events_reach_the_other_clients(void)
{
	enum { CLIENTS = 6, SLOW = 2 };
	struct reader readers[CLIENTS] = { 0 };
	struct wl_resource *outputs[CLIENTS];
	int sent[CLIENTS] = { 0 };

	wl_log_set_handler_server(log_handler);
	server = wl_display_create();
	wl_display_set_default_max_buffer_size(server, 1 << 20);
	for (int i = 0; i < CLIENTS; i++) {
		int pair[2];
		CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
		take_odd_pieces(pair[0]);
		readers[i].fd = pair[1];
		outputs[i] = wl_resource_create(wl_client_create(server, pair[0]),
						&wl_output_interface, 2, 0);
		CHECK(outputs[i]);
	}

	for (int round = 0; round < 5; round++) {
		if (round == 4)
			close(readers[SLOW].fd);
		for (int i = 0; i < COUNT; i++)
			wl_output_send_scale(outputs[SLOW], sent[SLOW]++);
		/* The last client gets nothing. */
		for (int i = 0; i < CLIENTS - 1; i++)
			if (i != SLOW)
				wl_output_send_scale(outputs[i], sent[i]++);
		wl_display_flush_clients(server);
		for (int i = 0; i < CLIENTS; i++)
			if (i != SLOW) {
				read_numbers(&readers[i]);
				CHECK(readers[i].next == sent[i]);
			}
		/* It reads for once, and gets the rest without another flush. */
		for (int i = 0; round == 1 && i < 2000 && readers[SLOW].next < sent[SLOW]; i++) {
			read_numbers(&readers[SLOW]);
			wl_event_loop_dispatch(wl_display_get_event_loop(server), 0);
		}
		CHECK((readers[SLOW].next == sent[SLOW]) == (round == 1));
	}
	CHECK(wl_list_length(wl_display_get_client_list(server)) == CLIENTS - 1);
	wl_display_destroy_clients(server);
	wl_display_destroy(server);
}

int
main(void)
{
	static const struct test tests[] = {
		TEST(events_survive_a_slow_client),
		TEST(requests_survive_a_slow_server),
		TEST(events_reach_the_other_clients),
	};

	return run_tests(tests, sizeof tests / sizeof tests[0]);
}
