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

int
main(void)
{
	static const struct test tests[] = {
		TEST(events_survive_a_slow_client),
		TEST(requests_survive_a_slow_server),
	};

	return run_tests(tests, sizeof tests / sizeof tests[0]);
}
