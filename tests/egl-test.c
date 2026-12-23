/* Tests libwayland-egl from both sides: as the program that has a window, and as
 * the EGL driver that draws into it. */
#include "harness.h"
#include "wayland-egl.h"
#include "wayland-egl-backend.h"

static struct wl_surface *const surface = (struct wl_surface *)0x1000;
static int driver;
static struct wl_egl_window *resized;
static void *destroyed;

static void
on_resize(struct wl_egl_window *window, void *data)
{
	CHECK(data == &driver);
	resized = window;
}

static void
on_destroy(void *data)
{
	destroyed = data;
}

static void
makes_a_window(void)
{
	struct wl_egl_window *w = wl_egl_window_create(surface, 640, 480);

	CHECK(w);
	CHECK(w->version == WL_EGL_WINDOW_VERSION);
	CHECK(w->surface == surface);
	CHECK(w->width == 640 && w->height == 480);
	CHECK(w->dx == 0 && w->dy == 0);
	CHECK(w->attached_width == 0 && w->attached_height == 0);
	CHECK(!w->driver_private && !w->resize_callback);
	CHECK(!w->destroy_window_callback);

	/* Without a driver nobody is told. */
	wl_egl_window_resize(w, 10, 20, 0, 0);
	wl_egl_window_destroy(w);
}

static void
rejects_empty_windows(void)
{
	CHECK(!wl_egl_window_create(surface, 0, 1));
	CHECK(!wl_egl_window_create(surface, 1, 0));
	CHECK(!wl_egl_window_create(surface, -1, 1));
	CHECK(!wl_egl_window_create(surface, 1, -1));
}

static void
resizes(void)
{
	struct wl_egl_window *w = wl_egl_window_create(surface, 1, 2);

	w->driver_private = &driver;
	w->resize_callback = on_resize;
	wl_egl_window_resize(w, 30, 40, -5, 6);
	CHECK(resized == w);
	CHECK(w->width == 30 && w->height == 40 && w->dx == -5 && w->dy == 6);

	resized = NULL;
	wl_egl_window_resize(w, 0, 50, 7, 8);
	wl_egl_window_resize(w, 50, -1, 7, 8);
	CHECK(!resized);
	CHECK(w->width == 30 && w->height == 40 && w->dx == -5 && w->dy == 6);
	wl_egl_window_destroy(w);
}

static void
tells_the_attached_size(void)
{
	struct wl_egl_window *w = wl_egl_window_create(surface, 1, 2);
	int width = 0, height = 0;

	w->attached_width = 300;
	w->attached_height = 400;
	wl_egl_window_get_attached_size(w, &width, &height);
	CHECK(width == 300 && height == 400);

	width = height = 0;
	wl_egl_window_get_attached_size(w, &width, NULL);
	wl_egl_window_get_attached_size(w, NULL, &height);
	wl_egl_window_get_attached_size(w, NULL, NULL);
	CHECK(width == 300 && height == 400);
	wl_egl_window_destroy(w);
}

static void
tells_the_driver_about_the_end(void)
{
	struct wl_egl_window *w = wl_egl_window_create(surface, 1, 2);

	w->driver_private = &driver;
	w->destroy_window_callback = on_destroy;
	wl_egl_window_destroy(w);
	CHECK(destroyed == &driver);
}

static const struct test tests[] = {
	TEST(makes_a_window),
	TEST(rejects_empty_windows),
	TEST(resizes),
	TEST(tells_the_attached_size),
	TEST(tells_the_driver_about_the_end),
};

int
main(void)
{
	return run_tests(tests, sizeof tests / sizeof *tests);
}
