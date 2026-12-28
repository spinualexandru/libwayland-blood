/* Tests a protocol logger that does something itself, which sends an event in
 * the middle of another message. That one has to stay what it was: for the next
 * logger, for its handler and for the client. */
#include "pair.h"

/* Objects for the logger to destroy. */
static struct wl_resource *spare[8];
static int spares;
/* The messages that the other logger has seen. */
static char seen[1024];
static int handled[4];

static void
destroy_a_spare(void *data, enum wl_protocol_logger_type type,
		const struct wl_protocol_logger_message *message)
{
	static bool busy;
	union wl_argument before[4];
	size_t size = message->arguments_count * sizeof before[0];

	(void)data;
	(void)type;
	if (busy || spares == 0)
		return;
	CHECK(size <= sizeof before);
	memcpy(before, message->arguments, size);
	busy = true;
	wl_resource_destroy(spare[--spares]);
	busy = false;
	CHECK(memcmp(before, message->arguments, size) == 0);
}

static void
watch(void *data, enum wl_protocol_logger_type type,
      const struct wl_protocol_logger_message *message)
{
	size_t at = strlen(seen);

	(void)data;
	(void)type;
	at += snprintf(seen + at, sizeof seen - at, "%s", message->message->name);
	for (int i = 0; i < message->arguments_count; i++)
		at += snprintf(seen + at, sizeof seen - at, " %u", message->arguments[i].u);
	snprintf(seen + at, sizeof seen - at, "\n");
}

static void
on_add(struct wl_client *c, struct wl_resource *resource, int32_t x, int32_t y,
       int32_t width, int32_t height)
{
	(void)c;
	(void)resource;
	handled[0] = x;
	handled[1] = y;
	handled[2] = width;
	handled[3] = height;
}

static const struct wl_region_interface region_implementation = { .add = on_add };

static void
on_done(void *data, struct wl_callback *callback, uint32_t serial)
{
	*(uint32_t *)data = serial;
	wl_callback_destroy(callback);
}

static const struct wl_callback_listener callback_listener = { on_done };

/* The proxy of a region that the server gets without a request. */
static struct wl_region *
create_region(struct wl_resource **resource)
{
	struct wl_proxy *proxy = wl_proxy_create(
		(struct wl_proxy *)display, &wl_region_interface);

	CHECK(proxy);
	*resource = wl_resource_create(client, &wl_region_interface, 1,
				       wl_proxy_get_id(proxy));
	CHECK(*resource);
	wl_resource_set_implementation(*resource, &region_implementation, NULL, NULL);
	return (struct wl_region *)proxy;
}

static void
messages_stay_what_they_are(void)
{
	struct wl_resource *resource;
	uint32_t ids[8], serial = 0;
	char expected[1024];

	connect_client();
	struct wl_region *region = create_region(&resource);
	for (spares = 0; spares < 8; spares++)
		ids[spares] = wl_proxy_get_id(
			(struct wl_proxy *)create_region(&spare[spares]));
	/* The last one that is added comes first. */
	wl_display_add_protocol_logger(server, watch, NULL);
	wl_display_add_protocol_logger(server, destroy_a_spare, NULL);
	wl_display_next_serial(server);

	wl_region_add(region, 1, 2, 3, 4);
	struct wl_callback *callback = wl_display_sync(display);
	uint32_t id = wl_proxy_get_id((struct wl_proxy *)callback);
	wl_callback_add_listener(callback, &callback_listener, &serial);
	pump();

	snprintf(expected, sizeof expected,
		 "delete_id %u\nadd 1 2 3 4\n"
		 "delete_id %u\nsync %u\n"
		 "delete_id %u\ndone %u\n"
		 "delete_id %u\ndelete_id %u\n",
		 ids[7], ids[6], id, ids[5], wl_display_get_serial(server), ids[4], id);
	if (strcmp(seen, expected) != 0)
		fprintf(stderr, "the logger saw:\n%sand not:\n%s", seen, expected);
	CHECK(strcmp(seen, expected) == 0);
	CHECK(handled[0] == 1 && handled[1] == 2 && handled[2] == 3 && handled[3] == 4);
	CHECK(serial == wl_display_get_serial(server));
	/* The client knows that it can use the id again. */
	callback = wl_display_sync(display);
	CHECK(wl_proxy_get_id((struct wl_proxy *)callback) == id);
	CHECK(wl_display_get_error(display) == 0);
}

int
main(void)
{
	static const struct test tests[] = {
		TEST(messages_stay_what_they_are),
	};

	return run_tests(tests, sizeof tests / sizeof tests[0]);
}
