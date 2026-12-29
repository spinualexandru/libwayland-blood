/* Tests that the libraries survive when memory runs out. A session between a
 * server and a client is repeated with the first allocation failing, then the
 * second, and so on. Each time it has to end in an orderly way. */
#include <errno.h>
#include <signal.h>

#include "wayland-cursor.h"
#include "wayland-egl-core.h"
#include "pair.h"

void *__libc_malloc(size_t size);
void *__libc_calloc(size_t count, size_t size);
void *__libc_realloc(void *at, size_t size);

/* The allocation to fail, counted from here on. 0 is for none. */
static int until_failure;
static bool has_failed;

static bool
fail_now(void)
{
	if (until_failure == 0 || --until_failure > 0)
		return false;
	has_failed = true;
	errno = ENOMEM;
	return true;
}

/* The libraries use these instead of the C library's. */
void *
malloc(size_t size)
{
	return fail_now() ? NULL : __libc_malloc(size);
}

void *
calloc(size_t count, size_t size)
{
	return fail_now() ? NULL : __libc_calloc(count, size);
}

void *
realloc(void *at, size_t size)
{
	return fail_now() ? NULL : __libc_realloc(at, size);
}

static void
on_client_destroyed(struct wl_listener *listener, void *data)
{
	(void)listener;
	(void)data;
	client = NULL;
}

static struct wl_listener client_destroyed = { .notify = on_client_destroyed };

/* The server's side of a session. */

static void
on_destroy(struct wl_client *c, struct wl_resource *resource)
{
	(void)c;
	wl_resource_destroy(resource);
}

static struct wl_shm_buffer *shown;

static void
on_attach(struct wl_client *c, struct wl_resource *surface,
	  struct wl_resource *buffer, int32_t x, int32_t y)
{
	(void)c;
	(void)surface;
	(void)x;
	(void)y;
	struct wl_shm_buffer *b = wl_shm_buffer_get(buffer);
	bool had_failed = has_failed;

	CHECK(b);
	wl_shm_buffer_begin_access(b);
	/* This cannot tell that it found no memory. The end of the access
	 * would abort then, as in upstream. */
	if (has_failed && !had_failed)
		exit(0);
	CHECK(*(char *)wl_shm_buffer_get_data(b) == 7);
	wl_shm_buffer_end_access(b);
	if (!shown)
		shown = wl_shm_buffer_ref(b);
}

static void
on_damage(struct wl_client *c, struct wl_resource *surface, int32_t x,
	  int32_t y, int32_t width, int32_t height)
{
	(void)c;
	(void)surface;
	(void)x;
	(void)y;
	(void)width;
	(void)height;
}

static void
on_frame(struct wl_client *c, struct wl_resource *surface, uint32_t id)
{
	(void)surface;
	struct wl_resource *callback =
		wl_resource_create(c, &wl_callback_interface, 1, id);

	if (!callback) {
		wl_client_post_no_memory(c);
		return;
	}
	wl_callback_send_done(callback, 5);
	wl_resource_destroy(callback);
}

static const struct wl_surface_interface surface_implementation = {
	.destroy = on_destroy,
	.attach = on_attach,
	.damage = on_damage,
	.frame = on_frame,
};

static void
on_create_surface(struct wl_client *c, struct wl_resource *compositor,
		  uint32_t id)
{
	(void)compositor;
	struct wl_resource *surface =
		wl_resource_create(c, &wl_surface_interface, 1, id);

	if (!surface) {
		wl_client_post_no_memory(c);
		return;
	}
	wl_resource_set_implementation(surface, &surface_implementation, NULL,
				       NULL);
}

static const struct wl_compositor_interface compositor_implementation = {
	.create_surface = on_create_surface,
};

static void
on_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id)
{
	(void)data;
	struct wl_resource *compositor =
		wl_resource_create(c, &wl_compositor_interface, version, id);

	if (!compositor) {
		wl_client_post_no_memory(c);
		return;
	}
	wl_resource_set_implementation(compositor, &compositor_implementation,
				       NULL, NULL);
}

static int
on_ready(void *data)
{
	(void)data;
	return 0;
}

static void
on_idle(void *data)
{
	(void)data;
}

static int
on_signal(int number, void *data)
{
	(void)number;
	(void)data;
	return 0;
}

static void
log_message(void *data, enum wl_protocol_logger_type type,
	    const struct wl_protocol_logger_message *message)
{
	(void)data;
	(void)type;
	CHECK(message->message_opcode >= 0);
}

static struct wl_event_source *timers[10];

/* Everything a server might have on its loop. */
static void
fill_loop(void)
{
	struct wl_event_loop *loop = wl_display_get_event_loop(server);
	struct wl_event_source *source;

	for (int i = 0; i < 10; i++) {
		timers[i] = wl_event_loop_add_timer(loop, on_ready, NULL);
		if (timers[i])
			wl_event_source_timer_update(timers[i], i + 1);
	}
	source = wl_event_loop_add_timer(loop, on_ready, NULL);
	if (source)
		wl_event_source_remove(source);
	wl_event_loop_add_idle(loop, on_idle, NULL);
	source = wl_event_loop_add_signal(loop, SIGUSR1, on_signal, NULL);
	if (source)
		wl_event_source_remove(source);
}

static void
empty_loop(void)
{
	for (int i = 0; i < 10; i++)
		if (timers[i])
			wl_event_source_remove(timers[i]);
}

/* The client's side of a session. */

static struct wl_compositor *compositor;

static void
on_offer(void *data, struct wl_registry *registry, uint32_t name,
	 const char *interface, uint32_t version)
{
	(void)data;
	(void)version;
	if (strcmp(interface, "wl_shm") == 0)
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	if (strcmp(interface, "wl_compositor") == 0)
		compositor = wl_registry_bind(registry, name,
					      &wl_compositor_interface, 1);
}

static const struct wl_registry_listener offer_listener = { on_offer,
							    on_global_remove };

static void
on_done(void *data, struct wl_callback *callback, uint32_t time)
{
	(void)data;
	CHECK(time == 5);
	wl_callback_destroy(callback);
}

static const struct wl_callback_listener done_listener = { on_done };

static struct wl_buffer *
create_buffer(void)
{
	static const char picture[4096] = { 7 };
	struct wl_buffer *buffer = NULL;
	char path[300];

	/* The server looks more closely at a file on disk than at memory,
	 * which is what the cursor theme shares. */
	snprintf(path, sizeof path, "%s/picture-XXXXXX",
		 getenv("XDG_RUNTIME_DIR"));
	int fd = mkostemp(path, O_CLOEXEC);
	CHECK(fd >= 0 && unlink(path) == 0);
	CHECK(write(fd, picture, sizeof picture) == sizeof picture);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, sizeof picture);
	if (pool) {
		buffer = wl_shm_pool_create_buffer(pool, 0, 32, 32, 128,
						   WL_SHM_FORMAT_ARGB8888);
		wl_shm_pool_destroy(pool);
	}
	close(fd);
	return buffer;
}

/* Draws one picture on a surface with a queue of its own. */
static void
draw(void)
{
	struct wl_event_queue *queue =
		wl_display_create_queue_with_name(display, "drawing");
	struct wl_surface *surface = NULL;
	struct wl_surface *wrapper = NULL;
	struct wl_buffer *buffer = NULL;

	if (!queue)
		return;
	surface = wl_compositor_create_surface(compositor);
	if (surface)
		wrapper = wl_proxy_create_wrapper(surface);
	if (wrapper) {
		wl_proxy_set_queue((struct wl_proxy *)wrapper, queue);
		struct wl_callback *callback = wl_surface_frame(wrapper);
		if (callback)
			wl_callback_add_listener(callback, &done_listener, NULL);
		buffer = create_buffer();
		if (buffer) {
			wl_surface_attach(surface, buffer, 0, 0);
			wl_buffer_destroy(buffer);
		}
		pump();
		wl_display_dispatch_queue_pending(display, queue);
		if (callback && !wl_display_get_error(display) && client)
			CHECK(buffer || has_failed);
		wl_proxy_wrapper_destroy(wrapper);
	}

	struct wl_egl_window *window =
		surface ? wl_egl_window_create(surface, 10, 10) : NULL;
	if (window)
		wl_egl_window_destroy(window);
	if (surface)
		wl_surface_destroy(surface);
	wl_event_queue_destroy(queue);
}

/* A session as real programs have it, which end when something fails. */
static void
run_session(void)
{
	struct wl_protocol_logger *logger;
	int s[2];

	wl_log_set_handler_server(log_handler);
	wl_log_set_handler_client(log_handler);
	server = wl_display_create();
	if (!server)
		return;
	logger = wl_display_add_protocol_logger(server, log_message, NULL);
	wl_display_init_shm(server);
	wl_display_add_shm_format(server, WL_SHM_FORMAT_RGB565);
	wl_global_create(server, &wl_compositor_interface, 1, NULL, on_bind);
	wl_display_add_socket_auto(server);
	fill_loop();

	CHECK(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s) == 0);
	client = wl_client_create(server, s[0]);
	if (client)
		wl_client_add_destroy_listener(client, &client_destroyed);
	else
		close(s[0]);
	display = wl_display_connect_to_fd(s[1]);
	if (display) {
		struct wl_registry *registry = wl_display_get_registry(display);
		if (registry)
			wl_registry_add_listener(registry, &offer_listener,
						 NULL);
		pump();
		if (compositor && shm)
			draw();
		if (shm) {
			struct wl_cursor_theme *theme =
				wl_cursor_theme_load(NULL, 24, shm);
			if (theme) {
				wl_cursor_theme_get_cursor(theme, "left_ptr");
				wl_cursor_theme_destroy(theme);
			}
			wl_shm_destroy(shm);
		}
		if (compositor)
			wl_compositor_destroy(compositor);
		if (registry)
			wl_registry_destroy(registry);
		pump();
		wl_display_disconnect(display);
	}
	wl_display_destroy_clients(server);
	CHECK(!client);
	if (shown)
		wl_shm_buffer_unref(shown);
	if (logger)
		wl_protocol_logger_destroy(logger);
	empty_loop();
	wl_display_destroy(server);
}

int
main(int argc, char **argv)
{
	int only = argc > 1 ? atoi(argv[1]) : 0;
	int failed = 0;
	int count = 0;
	struct rlimit no_core = { 0, 0 };

	setrlimit(RLIMIT_CORE, &no_core);
	/* There is no cursor theme, so the pictures come from the library. */
	setenv("XCURSOR_PATH", "/nowhere", 1);
	for (int i = only ? only : 1;; i++) {
		int status;
		fflush(stdout);
		pid_t pid = fork();
		if (pid == 0) {
			alarm(5);
			until_failure = i;
			run_session();
			until_failure = 0;
			exit(has_failed ? 0 : 2);
		}
		waitpid(pid, &status, 0);
		/* Without a failure this was the last one. */
		if (WIFEXITED(status) && WEXITSTATUS(status) == 2)
			break;
		count++;
		if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
			printf("FAIL allocation %d", i);
			if (WIFSIGNALED(status))
				printf(": killed by %s",
				       strsignal(WTERMSIG(status)));
			printf("\n");
			failed++;
		}
		if (only)
			break;
	}
	printf("%d tests, %d pass, %d fail\n", count, count - failed, failed);
	return failed != 0 || (count < 50 && !only);
}
