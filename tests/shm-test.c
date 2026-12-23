/* Tests wl_shm, which upstream's suite does not cover: memory that a client
 * shares, and memory that it takes away while the server reads it. */
#include "pair.h"

#define PAGE 4096

/* The protocol error the client got: its interface, id and code. */
static bool
got_error(const char *interface, uint32_t id, uint32_t code)
{
	const struct wl_interface *i = NULL;
	uint32_t got_id = 0;

	pump();
	uint32_t got = wl_display_get_protocol_error(display, &i, &got_id);
	if (wl_display_get_error(display) == 0) {
		fprintf(stderr, "no error\n");
		return false;
	}
	if (!i || strcmp(i->name, interface) != 0 || got_id != id ||
	    got != code) {
		fprintf(stderr, "error is %s#%u code %u: %s", i ? i->name : "?",
			got_id, got, last_log);
		return false;
	}
	return true;
}

static int
make_file(off_t size, unsigned char fill)
{
	int fd = memfd_create("shm-test", MFD_ALLOW_SEALING | MFD_CLOEXEC);

	CHECK(fd >= 0);
	CHECK(ftruncate(fd, size) == 0);
	for (off_t i = 0; i < size; i++)
		CHECK(pwrite(fd, &fill, 1, i) == 1);
	return fd;
}

static struct wl_shm_buffer *
server_buffer(struct wl_buffer *buffer)
{
	pump();
	struct wl_resource *resource = wl_client_get_object(
		client, wl_proxy_get_id((struct wl_proxy *)buffer));
	CHECK(resource);
	return wl_shm_buffer_get(resource);
}

static uint32_t
proxy_id(void *proxy)
{
	return wl_proxy_get_id(proxy);
}

static void
lists_formats(void)
{
	connect_client();
	CHECK(format_count == 3);
	CHECK(formats[0] == WL_SHM_FORMAT_ARGB8888);
	CHECK(formats[1] == WL_SHM_FORMAT_XRGB8888);
	CHECK(formats[2] == WL_SHM_FORMAT_RGB565);
}

static void
shows_pictures(void)
{
	connect_client();
	int fd = make_file(PAGE, 0xab);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, PAGE);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
		pool, 16, 10, 20, 48, WL_SHM_FORMAT_RGB565);
	struct wl_shm_buffer *b = server_buffer(buffer);

	CHECK(b);
	CHECK(wl_shm_buffer_get_width(b) == 10);
	CHECK(wl_shm_buffer_get_height(b) == 20);
	CHECK(wl_shm_buffer_get_stride(b) == 48);
	CHECK(wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_RGB565);

	/* What the client writes shows up at the buffer's offset. */
	CHECK(pwrite(fd, "xyz", 3, 16) == 3);
	wl_shm_buffer_begin_access(b);
	CHECK(memcmp(wl_shm_buffer_get_data(b), "xyz\xab", 4) == 0);
	wl_shm_buffer_end_access(b);

	/* Only a wl_buffer from a pool has a shm buffer. */
	CHECK(wl_shm_buffer_get(NULL) == NULL);
	CHECK(wl_shm_buffer_get(wl_client_get_object(client, proxy_id(pool))) ==
	      NULL);
	struct wl_resource *other =
		wl_resource_create(client, &wl_buffer_interface, 1, 0);
	CHECK(wl_shm_buffer_get(other) == NULL);
	CHECK(wl_shm_buffer_create(client, 0, 1, 1, 4, 0) == NULL);

	wl_buffer_destroy(buffer);
	wl_shm_pool_destroy(pool);
	wl_shm_release(shm);
	pump();
	CHECK(wl_display_get_error(display) == 0);
	wl_display_disconnect(display);
	wl_display_destroy_clients(server);
	wl_display_destroy(server);
}

static void
rejects(int32_t offset, int32_t width, int32_t height, int32_t stride,
	uint32_t format, uint32_t code)
{
	connect_client();
	struct wl_shm_pool *pool =
		wl_shm_create_pool(shm, make_file(PAGE, 0), PAGE);

	/* One that just fits is fine. */
	CHECK(server_buffer(wl_shm_pool_create_buffer(pool, 96, 100, 10, 400,
						      0)));
	wl_shm_pool_create_buffer(pool, offset, width, height, stride, format);
	CHECK(got_error("wl_shm_pool", proxy_id(pool), code));
}

static void rejects_format(void) { rejects(0, 10, 10, 40, 77, WL_SHM_ERROR_INVALID_FORMAT); }
static void rejects_negative_offset(void) { rejects(-1, 10, 10, 40, 0, WL_SHM_ERROR_INVALID_STRIDE); }
static void rejects_empty_picture(void) { rejects(0, 0, 10, 40, 0, WL_SHM_ERROR_INVALID_STRIDE); }
static void rejects_narrow_stride(void) { rejects(0, 10, 10, 9, 0, WL_SHM_ERROR_INVALID_STRIDE); }
static void rejects_overflow(void) { rejects(0, 10, 65536, 65536, 0, WL_SHM_ERROR_INVALID_STRIDE); }
static void rejects_past_the_end(void) { rejects(97, 100, 10, 400, 0, WL_SHM_ERROR_INVALID_STRIDE); }

static void
rejects_empty_pool(void)
{
	connect_client();
	wl_shm_create_pool(shm, make_file(PAGE, 0), 0);
	CHECK(got_error("wl_shm", proxy_id(shm), WL_SHM_ERROR_INVALID_STRIDE));
}

static void
rejects_a_socket(void)
{
	int s[2];

	connect_client();
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
	wl_shm_create_pool(shm, s[0], PAGE);
	CHECK(got_error("wl_shm", proxy_id(shm), WL_SHM_ERROR_INVALID_FD));
}

static void
rejects_shrinking(void)
{
	connect_client();
	struct wl_shm_pool *pool =
		wl_shm_create_pool(shm, make_file(2 * PAGE, 0), 2 * PAGE);
	wl_shm_pool_resize(pool, PAGE);
	CHECK(got_error("wl_shm_pool", proxy_id(pool),
			WL_SHM_ERROR_INVALID_FD));
}

/* Growing a pool can move it, so it waits while the server holds the pool. */
static void
grows_when_released(void)
{
	connect_client();
	int fd = make_file(PAGE, 1);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, PAGE);
	struct wl_shm_buffer *b = server_buffer(
		wl_shm_pool_create_buffer(pool, 0, 1024, 1, 4096, 0));
	struct wl_shm_pool *held = wl_shm_buffer_ref_pool(b);
	char *before = wl_shm_buffer_get_data(b);

	CHECK(ftruncate(fd, 3 * PAGE) == 0);
	CHECK(pwrite(fd, "end", 3, 3 * PAGE - 3) == 3);
	wl_shm_pool_resize(pool, 3 * PAGE);
	pump();
	last_log[0] = 0;
	CHECK(wl_shm_buffer_get_data(b) == before);
	CHECK(strstr(last_log, "deferred resize"));

	wl_shm_pool_unref(held);
	last_log[0] = 0;
	struct wl_shm_buffer *big = server_buffer(wl_shm_pool_create_buffer(
		pool, 2 * PAGE, 1024, 1, 4096, 0));
	CHECK(big);
	CHECK(memcmp((char *)wl_shm_buffer_get_data(big) + PAGE - 3, "end",
		     3) == 0);
	CHECK(last_log[0] == 0);
	CHECK(wl_display_get_error(display) == 0);
}

/* A client that takes the memory away gets an error; the server reads zeros. */
static void
survives_truncation(void)
{
	connect_client();
	int fd = make_file(2 * PAGE, 7);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
		wl_shm_create_pool(shm, fd, 2 * PAGE), 0, 1024, 2, 4096, 0);
	struct wl_shm_buffer *b = server_buffer(buffer);

	wl_shm_buffer_begin_access(b);
	wl_shm_buffer_begin_access(b);
	volatile unsigned char *data = wl_shm_buffer_get_data(b);
	CHECK(data[0] == 7);
	CHECK(ftruncate(fd, 0) == 0);
	CHECK(data[0] == 0);
	CHECK(data[2 * PAGE - 1] == 0);
	wl_shm_buffer_end_access(b);
	wl_shm_buffer_end_access(b);
	CHECK(got_error("wl_buffer", proxy_id(buffer),
			WL_SHM_ERROR_INVALID_FD));
}

/* A sealed file cannot shrink, but it can be smaller than the pool. */
static void
sealed(off_t file_size, bool grow)
{
	connect_client();
	int fd = make_file(file_size, 7);
	CHECK(fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK) == 0);
	struct wl_shm_pool *pool =
		wl_shm_create_pool(shm, fd, grow ? PAGE : 2 * PAGE);
	if (grow)
		wl_shm_pool_resize(pool, 2 * PAGE);
	struct wl_buffer *buffer =
		wl_shm_pool_create_buffer(pool, 0, 1024, 2, 4096, 0);
	struct wl_shm_buffer *b = server_buffer(buffer);

	CHECK(b);
	wl_shm_buffer_begin_access(b);
	volatile unsigned char *data = wl_shm_buffer_get_data(b);
	CHECK(data[2 * PAGE - 1] == (file_size == 2 * PAGE ? 7 : 0));
	wl_shm_buffer_end_access(b);
	if (file_size == 2 * PAGE) {
		pump();
		CHECK(wl_display_get_error(display) == 0);
	} else {
		CHECK(got_error("wl_buffer", proxy_id(buffer),
				WL_SHM_ERROR_INVALID_FD));
	}
}

static void reads_sealed_file(void) { sealed(2 * PAGE, false); }
static void reads_grown_sealed_file(void) { sealed(2 * PAGE, true); }
static void survives_small_sealed_file(void) { sealed(PAGE, false); }
/* Upstream crashes here: it only compares the first size with the file's. */
static void survives_growing_past_a_sealed_file(void) { sealed(PAGE, true); }

/* The server can hold a buffer after the client destroyed it. Upstream then
 * reports the error for the freed resource. */
static void
reports_for_destroyed_buffer(void)
{
	connect_client();
	int fd = make_file(PAGE, 7);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
		wl_shm_create_pool(shm, fd, PAGE), 0, 1024, 1, 4096, 0);
	struct wl_shm_buffer *b = wl_shm_buffer_ref(server_buffer(buffer));

	wl_buffer_destroy(buffer);
	pump();
	wl_shm_buffer_begin_access(b);
	CHECK(ftruncate(fd, 0) == 0);
	CHECK(*(volatile unsigned char *)wl_shm_buffer_get_data(b) == 0);
	wl_shm_buffer_end_access(b);
	CHECK(got_error("wl_display", 1, WL_DISPLAY_ERROR_IMPLEMENTATION));
	CHECK(strstr(last_log, "already been destroyed"));
	wl_shm_buffer_unref(b);
}

/* A held buffer outlives its client. */
static void
outlives_the_client(void)
{
	connect_client();
	int fd = make_file(PAGE, 7);
	struct wl_shm_buffer *b = wl_shm_buffer_ref(
		server_buffer(wl_shm_pool_create_buffer(
			wl_shm_create_pool(shm, fd, PAGE), 0, 1024, 1, 4096,
			0)));

	wl_client_destroy(client);
	wl_shm_buffer_begin_access(b);
	volatile unsigned char *data = wl_shm_buffer_get_data(b);
	CHECK(data[PAGE - 1] == 7);
	CHECK(ftruncate(fd, 0) == 0);
	CHECK(data[0] == 0);
	wl_shm_buffer_end_access(b);
	wl_shm_buffer_unref(b);
}

/* Any other SIGBUS still ends the program. */
static void
raises_other_sigbus(void)
{
	connect_client();
	struct wl_shm_buffer *b = server_buffer(wl_shm_pool_create_buffer(
		wl_shm_create_pool(shm, make_file(PAGE, 7), PAGE), 0, 1024, 1,
		4096, 0));
	int fd = make_file(PAGE, 7);
	volatile char *mine =
		mmap(NULL, PAGE, PROT_READ, MAP_SHARED, fd, 0);

	wl_shm_buffer_begin_access(b);
	CHECK(ftruncate(fd, 0) == 0);
	mine[0];
	exit(0);
}

static const struct test tests[] = {
	TEST(lists_formats),
	TEST(shows_pictures),
	TEST(rejects_format),
	TEST(rejects_negative_offset),
	TEST(rejects_empty_picture),
	TEST(rejects_narrow_stride),
	TEST(rejects_overflow),
	TEST(rejects_past_the_end),
	TEST(rejects_empty_pool),
	TEST(rejects_a_socket),
	TEST(rejects_shrinking),
	TEST(grows_when_released),
	TEST(survives_truncation),
	TEST(reads_sealed_file),
	TEST(reads_grown_sealed_file),
	TEST(survives_small_sealed_file),
	TEST(survives_growing_past_a_sealed_file),
	TEST(reports_for_destroyed_buffer),
	TEST(outlives_the_client),
	{ "raises_other_sigbus", raises_other_sigbus, SIGBUS },
};

int
main(void)
{
	return run_tests(tests, sizeof tests / sizeof *tests);
}
