/* Tests what WAYLAND_DEBUG prints about messages. */
#include <ctype.h>

#include "pair.h"

static int real_stderr;
static int trace_fd;
/* Where the part starts that the test has not looked at. */
static off_t trace_start;

/* Asks for a trace like `wanted`, and catches it. */
static void
start_trace(const char *wanted)
{
	unsetenv("NO_COLOR");
	unsetenv("FORCE_COLOR");
	setenv("WAYLAND_DEBUG", wanted, 1);
	real_stderr = dup(2);
	trace_fd = memfd_create("trace", 0);
	CHECK(trace_fd >= 0 && dup2(trace_fd, 2) == 2);
}

/* Compares the trace since the last call. That has the time of day in front of
 * each line and the numbers of descriptors in it, which `expected` leaves out. */
static void
check_trace(const char *expected)
{
	static char text[20000], seen[20000];
	ssize_t size = pread(trace_fd, text, sizeof text - 1, trace_start);
	char *to = seen;

	dup2(real_stderr, 2);
	CHECK(size >= 0);
	trace_start += size;
	text[size] = 0;
	for (const char *from = text; *from;) {
		if (*from == '[' && (from == text || from[-1] == '\n' || from[-1] == 'm') && isdigit(from[1])) {
			unsigned h, m, s, us;
			int length = 0;
			sscanf(from, "[%2u:%2u:%2u.%6u]%n", &h, &m, &s, &us, &length);
			CHECK(length == 17 && h < 24 && m < 60 && s < 60);
			from += length + 1;
		} else if (strncmp(from, "fd ", 3) == 0 && isdigit(from[3])) {
			to += sprintf(to, "fd N");
			for (from += 3; isdigit(*from); from++) {}
		} else if (strncmp(from, "TID#", 4) == 0 && atoi(from + 4) == getpid()) {
			to += sprintf(to, "TID#N");
			for (from += 4; isdigit(*from); from++) {}
		} else {
			*to++ = *from++;
		}
	}
	*to = 0;
	if (strcmp(seen, expected) != 0) {
		fprintf(stderr, "the trace is:\n%s", seen);
		exit(1);
	}
	CHECK(dup2(trace_fd, 2) == 2);
}

static void
skip_trace(void)
{
	trace_start = lseek(trace_fd, 0, SEEK_END);
}

/* Takes any request. It makes the objects that the client asks for. */
static int
take_request(const void *data, void *target, uint32_t opcode,
	     const struct wl_message *message, union wl_argument *args)
{
	const char *type = message->signature;
	int i = 0;

	(void)data;
	(void)opcode;
	for (; *type; type++) {
		if (!strchr("iufsonah", *type))
			continue;
		if (*type == 'n') {
			struct wl_resource *made = wl_resource_create(
				client, message->types[i], wl_resource_get_version(target), args[i].n);
			wl_resource_set_dispatcher(made, take_request, NULL, NULL, NULL);
		} else if (*type == 'h') {
			close(args[i].h);
		}
		i++;
	}
	if (strcmp(message->name, "destroy") == 0 || strcmp(message->name, "release") == 0)
		wl_resource_destroy(target);
	return 0;
}

static void
on_bind(struct wl_client *c, void *interface, uint32_t version, uint32_t id)
{
	struct wl_resource *resource = wl_resource_create(c, interface, version, id);

	wl_resource_set_dispatcher(resource, take_request, NULL, NULL, NULL);
}

/* The object that the server made with the last event. */
static void *made;

/* Takes any event. */
static int
take_event(const void *data, void *target, uint32_t opcode,
	   const struct wl_message *message, union wl_argument *args)
{
	int i = 0;

	(void)data;
	(void)target;
	(void)opcode;
	for (const char *type = message->signature; *type; type++) {
		if (!strchr("iufsonah", *type))
			continue;
		if (*type == 'h')
			close(args[i].h);
		if (*type == 'n')
			made = args[i].o;
		i++;
	}
	return 0;
}

static void *
listen_to(void *proxy)
{
	CHECK(wl_proxy_add_dispatcher(proxy, take_event, NULL, NULL) == 0);
	return proxy;
}

static struct wl_resource *
resource_of(void *proxy)
{
	struct wl_resource *resource = wl_client_get_object(client, wl_proxy_get_id(proxy));

	CHECK(resource);
	return resource;
}

static struct wl_registry *registry;

static void *
bind_global(const struct wl_interface *interface, int version, uint32_t name)
{
	CHECK(wl_global_create(server, interface, version, (void *)interface, on_bind));
	return listen_to(wl_registry_bind(registry, name, interface, version));
}

/* What most tests need besides shared memory. */
static struct wl_compositor *compositor;
static struct wl_seat *seat;
static struct wl_data_device_manager *manager;

static void
connect_more(const char *wanted)
{
	start_trace(wanted);
	connect_client();
	registry = wl_display_get_registry(display);
	compositor = bind_global(&wl_compositor_interface, 6, 2);
	seat = bind_global(&wl_seat_interface, 10, 3);
	manager = bind_global(&wl_data_device_manager_interface, 3, 4);
	pump();
	skip_trace();
}

static void
shows_a_connection(void)
{
	start_trace("1");
	connect_client();
	check_trace(
		"{Default Queue}  -> wl_display#1.get_registry(new id wl_registry#2)\n"
		"wl_display#1.get_registry(new id wl_registry#2)\n"
		" -> wl_registry#2.global(1, \"wl_shm\", 2)\n"
		"{Default Queue} wl_registry#2.global(1, \"wl_shm\", 2)\n"
		"{Default Queue}  -> wl_registry#2.bind(1, \"wl_shm\", 2, new id [unknown]#3)\n"
		"wl_registry#2.bind(1, \"wl_shm\", 2, new id [unknown]#3)\n"
		" -> wl_shm#3.format(0)\n"
		" -> wl_shm#3.format(1)\n"
		" -> wl_shm#3.format(909199186)\n"
		"{Default Queue} wl_shm#3.format(0)\n"
		"{Default Queue} wl_shm#3.format(1)\n"
		"{Default Queue} wl_shm#3.format(909199186)\n");
}

static void
shows_every_argument(void)
{
	connect_more("1");
	struct wl_surface *surface = listen_to(wl_compositor_create_surface(compositor));
	struct wl_data_source *source = listen_to(wl_data_device_manager_create_data_source(manager));
	struct wl_data_device *device = listen_to(wl_data_device_manager_get_data_device(manager, seat));
	wl_surface_attach(surface, NULL, 0, 0);
	wl_surface_damage(surface, -1, 2, INT32_MAX, INT32_MIN);
	wl_data_source_offer(source, "text/plain;charset=\"utf-8\"");
	wl_data_device_set_selection(device, source, UINT32_MAX);
	int fd = memfd_create("pool", MFD_CLOEXEC);
	CHECK(ftruncate(fd, 4096) == 0);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 4096);
	struct wl_buffer *buffer = listen_to(wl_shm_pool_create_buffer(pool, 0, 32, 32, 128, WL_SHM_FORMAT_XRGB8888));
	wl_shm_pool_destroy(pool);
	wl_surface_attach(surface, buffer, 0, 0);
	pump();
	check_trace(
		"{Default Queue}  -> wl_compositor#5.create_surface(new id wl_surface#8)\n"
		"{Default Queue}  -> wl_data_device_manager#7.create_data_source(new id wl_data_source#9)\n"
		"{Default Queue}  -> wl_data_device_manager#7.get_data_device(new id wl_data_device#10, wl_seat#6)\n"
		"{Default Queue}  -> wl_surface#8.attach(nil, 0, 0)\n"
		"{Default Queue}  -> wl_surface#8.damage(-1, 2, 2147483647, -2147483648)\n"
		"{Default Queue}  -> wl_data_source#9.offer(\"text/plain;charset=\"utf-8\"\")\n"
		"{Default Queue}  -> wl_data_device#10.set_selection(wl_data_source#9, 4294967295)\n"
		"{Default Queue}  -> wl_shm#3.create_pool(new id wl_shm_pool#11, fd N, 4096)\n"
		"{Default Queue}  -> wl_shm_pool#11.create_buffer(new id wl_buffer#12, 0, 32, 32, 128, 1)\n"
		"{Default Queue}  -> wl_shm_pool#11.destroy()\n"
		"{Default Queue}  -> wl_surface#8.attach(wl_buffer#12, 0, 0)\n"
		"wl_compositor#5.create_surface(new id wl_surface#8)\n"
		"wl_data_device_manager#7.create_data_source(new id wl_data_source#9)\n"
		"wl_data_device_manager#7.get_data_device(new id wl_data_device#10, wl_seat#6)\n"
		"wl_surface#8.attach(nil, 0, 0)\n"
		"wl_surface#8.damage(-1, 2, 2147483647, -2147483648)\n"
		"wl_data_source#9.offer(\"text/plain;charset=\"utf-8\"\")\n"
		"wl_data_device#10.set_selection(wl_data_source#9, 4294967295)\n"
		"wl_shm#3.create_pool(new id wl_shm_pool#11, fd N, 4096)\n"
		"wl_shm_pool#11.create_buffer(new id wl_buffer#12, 0, 32, 32, 128, 1)\n"
		"wl_shm_pool#11.destroy()\n"
		" -> wl_display#1.delete_id(11)\n"
		"wl_surface#8.attach(wl_buffer#12, 0, 0)\n");

	struct wl_pointer *pointer = listen_to(wl_seat_get_pointer(seat));
	struct wl_keyboard *keyboard = listen_to(wl_seat_get_keyboard(seat));
	pump();
	check_trace(
		"{Default Queue}  -> wl_seat#6.get_pointer(new id wl_pointer#13)\n"
		"{Default Queue}  -> wl_seat#6.get_keyboard(new id wl_keyboard#14)\n"
		"wl_seat#6.get_pointer(new id wl_pointer#13)\n"
		"wl_seat#6.get_keyboard(new id wl_keyboard#14)\n");
	wl_pointer_send_motion(resource_of(pointer), 7, wl_fixed_from_double(1.5), wl_fixed_from_double(-0.25));
	wl_pointer_send_motion(resource_of(pointer), 8, INT32_MIN, INT32_MAX);
	wl_pointer_send_motion(resource_of(pointer), 9, -1, 1);
	wl_keyboard_send_keymap(resource_of(keyboard), WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP, fd, 4096);
	uint32_t held[] = { 30, 48, 46 };
	struct wl_array keys = { sizeof held, sizeof held, held };
	wl_keyboard_send_enter(resource_of(keyboard), 1, resource_of(surface), &keys);
	keys.size = 0;
	wl_keyboard_send_enter(resource_of(keyboard), 2, resource_of(surface), &keys);
	wl_seat_send_name(resource_of(seat), "si\303\250ge");
	wl_seat_send_name(resource_of(seat), "");
	pump();
	check_trace(
		" -> wl_pointer#13.motion(7, 1.50000000, -0.25000000)\n"
		" -> wl_pointer#13.motion(8, -8388608.00000000, 8388607.99609375)\n"
		" -> wl_pointer#13.motion(9, -0.00390625, 0.00390625)\n"
		" -> wl_keyboard#14.keymap(0, fd N, 4096)\n"
		" -> wl_keyboard#14.enter(1, wl_surface#8, array[12])\n"
		" -> wl_keyboard#14.enter(2, wl_surface#8, array[0])\n"
		" -> wl_seat#6.name(\"si\303\250ge\")\n"
		" -> wl_seat#6.name(\"\")\n"
		"{Display Queue} wl_display#1.delete_id(11)\n"
		"{Default Queue} wl_pointer#13.motion(7, 1.50000000, -0.25000000)\n"
		"{Default Queue} wl_pointer#13.motion(8, -8388608.00000000, 8388607.99609375)\n"
		"{Default Queue} wl_pointer#13.motion(9, -0.00390625, 0.00390625)\n"
		"{Default Queue} wl_keyboard#14.keymap(0, fd N, 4096)\n"
		"{Default Queue} wl_keyboard#14.enter(1, wl_surface#8, array[12])\n"
		"{Default Queue} wl_keyboard#14.enter(2, wl_surface#8, array[0])\n"
		"{Default Queue} wl_seat#6.name(\"si\303\250ge\")\n"
		"{Default Queue} wl_seat#6.name(\"\")\n");

	struct wl_resource *offer = wl_resource_create(client, &wl_data_offer_interface, 3, 0);
	wl_resource_set_dispatcher(offer, take_request, NULL, NULL, NULL);
	wl_data_device_send_data_offer(resource_of(device), offer);
	wl_data_device_send_selection(resource_of(device), offer);
	wl_data_device_send_selection(resource_of(device), NULL);
	pump();
	CHECK(made);
	wl_data_offer_accept(made, 3, NULL);
	wl_data_offer_accept(made, 4, "text/plain");
	pump();
	check_trace(
		" -> wl_data_device#10.data_offer(new id wl_data_offer#4278190080)\n"
		" -> wl_data_device#10.selection(wl_data_offer#4278190080)\n"
		" -> wl_data_device#10.selection(nil)\n"
		"{Default Queue} wl_data_device#10.data_offer(new id wl_data_offer#4278190080)\n"
		"{Default Queue} wl_data_device#10.selection(wl_data_offer#4278190080)\n"
		"{Default Queue} wl_data_device#10.selection(nil)\n"
		"{Default Queue}  -> wl_data_offer#4278190080.accept(3, nil)\n"
		"{Default Queue}  -> wl_data_offer#4278190080.accept(4, \"text/plain\")\n"
		"wl_data_offer#4278190080.accept(3, nil)\n"
		"wl_data_offer#4278190080.accept(4, \"text/plain\")\n");
	close(fd);
}

static void
shows_queues(void)
{
	connect_more("client");
	struct wl_event_queue *mine = wl_display_create_queue_with_name(display, "mine");
	struct wl_event_queue *nameless = wl_display_create_queue(display);
	struct wl_surface *surface = listen_to(wl_compositor_create_surface(compositor));
	pump();
	wl_proxy_set_queue((struct wl_proxy *)surface, mine);
	wl_surface_commit(surface);
	struct wl_callback *frame = listen_to(wl_surface_frame(surface));
	pump();
	wl_callback_send_done(resource_of(frame), 1);
	pump();
	CHECK(wl_display_dispatch_queue_pending(display, mine) == 1);
	wl_proxy_set_queue((struct wl_proxy *)surface, nameless);
	wl_surface_send_preferred_buffer_scale(resource_of(surface), 2);
	wl_surface_commit(surface);
	pump();
	CHECK(wl_display_dispatch_queue_pending(display, nameless) == 1);
	check_trace(
		"{Default Queue}  -> wl_compositor#5.create_surface(new id wl_surface#8)\n"
		"{mine}  -> wl_surface#8.commit()\n"
		"{mine}  -> wl_surface#8.frame(new id wl_callback#9)\n"
		"{mine} wl_callback#9.done(1)\n"
		" -> wl_surface#8.commit()\n"
		"wl_surface#8.preferred_buffer_scale(2)\n");
}

static void
shows_discarded_messages(void)
{
	connect_more("client");
	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct wl_keyboard *keyboard = listen_to(wl_seat_get_keyboard(seat));
	struct wl_callback *callback = listen_to(wl_surface_frame(surface));
	pump();
	check_trace(
		"{Default Queue}  -> wl_compositor#5.create_surface(new id wl_surface#8)\n"
		"{Default Queue}  -> wl_seat#6.get_keyboard(new id wl_keyboard#9)\n"
		"{Default Queue}  -> wl_surface#8.frame(new id wl_callback#10)\n");

	/* Nobody listens to the surface. */
	wl_surface_send_preferred_buffer_scale(resource_of(surface), 2);
	pump();
	check_trace(
		"{Default Queue} discarded wl_surface#8.preferred_buffer_scale(2)\n");

	/* The callback goes while its event waits in the queue. */
	wl_callback_send_done(resource_of(callback), 5);
	wl_display_flush_clients(server);
	CHECK(wl_display_prepare_read(display) == 0 && wl_display_read_events(display) == 0);
	wl_callback_destroy(callback);
	CHECK(wl_display_dispatch_pending(display) == 1);
	check_trace(
		"{Default Queue} discarded wl_callback#10.done(5)\n");

	/* The keyboard goes before its events arrive. */
	int fd = memfd_create("keymap", MFD_CLOEXEC);
	wl_keyboard_send_keymap(resource_of(keyboard), WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP, fd, 4096);
	wl_keyboard_send_repeat_info(resource_of(keyboard), 1, 2);
	close(fd);
	wl_keyboard_release(keyboard);
	pump();
	check_trace(
		"{Default Queue}  -> wl_keyboard#9.release()\n"
		"discarded [zombie]#9.[event 0](1 fd, 16 byte)\n"
		"discarded [zombie]#9.[event 5](0 fd, 16 byte)\n"
		"{Display Queue} wl_display#1.delete_id(9)\n");

	/* The client never heard of this one. */
	wl_seat_send_name(wl_resource_create(client, &wl_seat_interface, 2, 0), "ghost");
	pump();
	check_trace(
		"discarded [unknown]#4278190080.[event 1](0 fd, 20 byte)\n");
}

static void
shows_one_side(void)
{
	connect_more("server");
	wl_compositor_create_region(compositor);
	pump();
	check_trace(
		"wl_compositor#5.create_region(new id wl_region#8)\n");
}

static void
shows_nothing_unasked(void)
{
	connect_more("clients,2,11,");
	wl_compositor_create_region(compositor);
	pump();
	check_trace("");
}

static void
shows_threads(void)
{
	connect_more("thread_id,client");
	wl_callback_destroy(wl_display_sync(display));
	check_trace(
		"TID#N {Default Queue}  -> wl_display#1.sync(new id wl_callback#8)\n");
}

static void
shows_colors(void)
{
	start_trace("thread_id,1");
	setenv("FORCE_COLOR", "1", 1);
	connect_client();
	skip_trace();
	wl_callback_destroy(wl_display_sync(display));
	pump();
	check_trace(
		"\033[32m\033[36mTID#N \033[33m{Default Queue} \033[31m\033[0m -> \033[34mwl_display\033[35m#1\033[36m.sync\033[0m(new id wl_callback#4)\033[0m\n"
		"\033[32m\033[36mTID#N \033[31m\033[0m\033[34mwl_display\033[35m#1\033[36m.sync\033[0m(new id wl_callback#4)\033[0m\n"
		"\033[32m\033[36mTID#N \033[31m\033[0m -> \033[34mwl_callback\033[35m#4\033[36m.done\033[0m(0)\033[0m\n"
		"\033[32m\033[36mTID#N \033[31m\033[0m -> \033[34mwl_display\033[35m#1\033[36m.delete_id\033[0m(4)\033[0m\n"
		"\033[32m\033[31mdiscarded \033[34m[unknown]\033[35m#4\033[34m.[event 0]\033[0m(0 fd, 12 byte)\n"
		"\033[32m\033[36mTID#N \033[33m{Display Queue} \033[31m\033[0m\033[34mwl_display\033[35m#1\033[36m.delete_id\033[0m(4)\033[0m\n");
}

static void
shows_no_colors(void)
{
	start_trace("client");
	setenv("FORCE_COLOR", "1", 1);
	setenv("NO_COLOR", "1", 1);
	connect_client();
	skip_trace();
	wl_callback_destroy(wl_display_sync(display));
	check_trace(
		"{Default Queue}  -> wl_display#1.sync(new id wl_callback#4)\n");
}

static void
shows_errors(void)
{
	connect_more("1");
	struct wl_surface *surface = listen_to(wl_compositor_create_surface(compositor));
	wl_surface_commit(surface);
	wl_display_flush(display);
	wl_event_loop_dispatch(wl_display_get_event_loop(server), 0);
	wl_resource_post_error(resource_of(surface), 3, "%s number %d", "error", 4);
	wl_display_flush_clients(server);
	CHECK(wl_display_dispatch(display) == -1);
	check_trace(
		"{Default Queue}  -> wl_compositor#5.create_surface(new id wl_surface#8)\n"
		"{Default Queue}  -> wl_surface#8.commit()\n"
		"wl_compositor#5.create_surface(new id wl_surface#8)\n"
		"wl_surface#8.commit()\n"
		" -> wl_display#1.error(wl_surface#8, 3, \"error number 4\")\n"
		"{Display Queue} wl_display#1.error(wl_surface#8, 3, \"error number 4\")\n");
}

static const struct test tests[] = {
	TEST(shows_a_connection),
	TEST(shows_every_argument),
	TEST(shows_queues),
	TEST(shows_discarded_messages),
	TEST(shows_one_side),
	TEST(shows_nothing_unasked),
	TEST(shows_threads),
	TEST(shows_colors),
	TEST(shows_no_colors),
	TEST(shows_errors),
};

int
main(void)
{
	return run_tests(tests, sizeof tests / sizeof *tests);
}
