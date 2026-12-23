/* Tests libwayland-cursor with themes that it writes to build/port-tests/icons.
 * What the server sees of a cursor is what counts, so there is one here too. */
#include <errno.h>
#include <sys/stat.h>

#include "pair.h"
#include "wayland-cursor.h"

#define ICONS "build/port-tests/icons"

struct picture {
	uint32_t size, width, height, hotspot_x, hotspot_y, delay;
	/* Every pixel is this plus its index. */
	uint32_t first;
};

static void
make_dirs(const char *path)
{
	char part[400];

	for (size_t i = 1; i <= strlen(path); i++) {
		if (path[i] != '/' && path[i] != 0)
			continue;
		snprintf(part, sizeof part, "%.*s", (int)i, path);
		CHECK(mkdir(part, 0755) == 0 || errno == EEXIST);
	}
}

static void
write_file(const char *dir, const char *name, const void *data, size_t size)
{
	char path[400];

	make_dirs(dir);
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "w");
	CHECK(f);
	CHECK(fwrite(data, 1, size, f) == size);
	CHECK(fclose(f) == 0);
}

static const char *
cursors_of(const char *theme)
{
	static char dir[400];

	snprintf(dir, sizeof dir, ICONS "/%s/cursors", theme);
	return dir;
}

/* The bytes of a cursor file, and their number in `size`. */
static uint32_t *
encode(const struct picture *pictures, int count, size_t *size)
{
	size_t words = 4 + 3 * count;

	for (int i = 0; i < count; i++)
		words += 9 + pictures[i].width * pictures[i].height;
	uint32_t *file = calloc(words, 4), *at = file;
	*at++ = 0x72756358;
	*at++ = 16;
	*at++ = 0x10000;
	*at++ = count;
	uint32_t *entry = at;
	at += 3 * count;
	for (int i = 0; i < count; i++) {
		const struct picture *p = &pictures[i];
		*entry++ = 0xfffd0002;
		*entry++ = p->size;
		*entry++ = (at - file) * 4;
		const uint32_t header[] = { 36, 0xfffd0002, p->size, 1,
			p->width, p->height, p->hotspot_x, p->hotspot_y,
			p->delay };
		memcpy(at, header, sizeof header);
		at += 9;
		for (uint32_t j = 0; j < p->width * p->height; j++)
			*at++ = p->first + j;
	}
	CHECK(at == file + words);
	*size = words * 4;
	return file;
}

static void
write_cursor(const char *theme, const char *name,
	     const struct picture *pictures, int count)
{
	size_t size;
	uint32_t *file = encode(pictures, count, &size);

	write_file(cursors_of(theme), name, file, size);
	free(file);
}

static void
write_index(const char *theme, const char *text)
{
	char dir[400];

	snprintf(dir, sizeof dir, ICONS "/%s", theme);
	write_file(dir, "index.theme", text, strlen(text));
}

/* A theme with one still 2x2 cursor, whose pixels start at `first`. */
static void
write_simple(const char *theme, const char *name, uint32_t first)
{
	struct picture p = { 2, 2, 2, 0, 0, 0, first };

	write_cursor(theme, name, &p, 1);
}

static struct wl_cursor_theme *
load(const char *name, int size)
{
	setenv("XCURSOR_PATH", ICONS, 1);
	if (!shm)
		connect_client();
	return wl_cursor_theme_load(name, size, shm);
}

/* Whether the server sees `p` in the buffer of `image`. */
static bool
server_sees(struct wl_cursor_image *image, const struct picture *p)
{
	struct wl_buffer *buffer = wl_cursor_image_get_buffer(image);

	CHECK(buffer && buffer == wl_cursor_image_get_buffer(image));
	CHECK(image->width == p->width && image->height == p->height);
	CHECK(image->hotspot_x == p->hotspot_x);
	CHECK(image->hotspot_y == p->hotspot_y);
	CHECK(image->delay == p->delay);
	pump();
	CHECK(wl_display_get_error(display) == 0);
	struct wl_resource *resource = wl_client_get_object(
		client, wl_proxy_get_id((struct wl_proxy *)buffer));
	CHECK(resource);
	struct wl_shm_buffer *b = wl_shm_buffer_get(resource);
	CHECK(wl_shm_buffer_get_width(b) == (int32_t)p->width);
	CHECK(wl_shm_buffer_get_height(b) == (int32_t)p->height);
	CHECK(wl_shm_buffer_get_stride(b) == (int32_t)p->width * 4);
	CHECK(wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_ARGB8888);
	uint32_t *pixels = wl_shm_buffer_get_data(b);
	for (uint32_t i = 0; i < p->width * p->height; i++) {
		if (pixels[i] != p->first + i)
			return false;
	}
	return true;
}

/* The first pixel of a cursor's only picture. */
static uint32_t
first_pixel(struct wl_cursor_theme *theme, const char *name)
{
	struct wl_cursor *cursor = wl_cursor_theme_get_cursor(theme, name);

	CHECK(cursor);
	CHECK(strcmp(cursor->name, name) == 0);
	CHECK(cursor->image_count == 1);
	struct wl_buffer *buffer =
		wl_cursor_image_get_buffer(cursor->images[0]);
	pump();
	struct wl_resource *resource = wl_client_get_object(
		client, wl_proxy_get_id((struct wl_proxy *)buffer));
	return *(uint32_t *)wl_shm_buffer_get_data(
		wl_shm_buffer_get(resource));
}

static void
finds_the_closest_size(void)
{
	static const struct picture sizes[] = {
		{ 16, 16, 15, 3, 4, 0, 0x1000 },
		{ 24, 23, 24, 5, 6, 0, 0x2000 },
		{ 32, 32, 32, 32, 32, 0, 0x3000 },
	};
	static const struct { int size, picture; } wanted[] = {
		{ 1, 0 }, { 16, 0 }, { 19, 0 }, { 20, 0 }, { 21, 1 },
		{ 24, 1 }, { 28, 1 }, { 29, 2 }, { 500, 2 },
	};

	write_cursor("sizes", "pointer", sizes, 3);
	for (size_t i = 0; i < sizeof wanted / sizeof *wanted; i++) {
		struct wl_cursor_theme *theme = load("sizes", wanted[i].size);
		struct wl_cursor *cursor =
			wl_cursor_theme_get_cursor(theme, "pointer");
		CHECK(cursor && cursor->image_count == 1);
		CHECK(strcmp(cursor->name, "pointer") == 0);
		CHECK(server_sees(cursor->images[0],
				  &sizes[wanted[i].picture]));
		CHECK(!wl_cursor_theme_get_cursor(theme, "pointe"));
		CHECK(!wl_cursor_theme_get_cursor(theme, "pointer2"));
		CHECK(!wl_cursor_theme_get_cursor(theme, ""));
		wl_cursor_theme_destroy(theme);
	}
}

static void
animates(void)
{
	static const struct picture frames[] = {
		{ 24, 24, 24, 1, 1, 10, 0x10000 },
		{ 48, 48, 48, 1, 1, 99, 0x50000 },
		{ 24, 20, 24, 2, 2, 20, 0x20000 },
		{ 24, 24, 20, 3, 3, 30, 0x30000 },
	};
	static const struct { uint32_t time; int frame; uint32_t left; } at[] = {
		{ 0, 0, 10 }, { 9, 0, 1 }, { 10, 1, 20 }, { 29, 1, 1 },
		{ 30, 2, 30 }, { 59, 2, 1 }, { 60, 0, 10 }, { 6011, 1, 19 },
		/* 0xffffffff % 60 is 15. */
		{ 0xffffffff, 1, 15 },
	};

	write_cursor("animated", "wait", frames, 4);
	struct wl_cursor *cursor =
		wl_cursor_theme_get_cursor(load("animated", 24), "wait");
	CHECK(cursor && cursor->image_count == 3);
	CHECK(server_sees(cursor->images[0], &frames[0]));
	CHECK(server_sees(cursor->images[1], &frames[2]));
	CHECK(server_sees(cursor->images[2], &frames[3]));
	for (size_t i = 0; i < sizeof at / sizeof *at; i++) {
		uint32_t left = 12345;
		CHECK(wl_cursor_frame(cursor, at[i].time) == at[i].frame);
		CHECK(wl_cursor_frame_and_duration(cursor, at[i].time, &left) ==
		      at[i].frame);
		CHECK(left == at[i].left);
		CHECK(wl_cursor_frame_and_duration(cursor, at[i].time, NULL) ==
		      at[i].frame);
	}
}

/* A picture without a delay is where an animation stops. */
static void
stops_without_a_delay(void)
{
	static const struct picture frames[] = {
		{ 8, 1, 1, 0, 0, 10, 1 },
		{ 8, 1, 1, 0, 0, 0, 2 },
		{ 8, 1, 1, 0, 0, 10, 3 },
	};
	static const struct picture still[] = {
		{ 8, 1, 1, 0, 0, 0, 1 },
		{ 8, 1, 1, 0, 0, 0, 2 },
	};
	static const struct picture one = { 8, 1, 1, 0, 0, 50, 1 };
	uint32_t left = 12345;

	write_cursor("stops", "wait", frames, 3);
	write_cursor("stops", "still", still, 2);
	write_cursor("stops", "one", &one, 1);
	struct wl_cursor_theme *theme = load("stops", 8);
	struct wl_cursor *cursor = wl_cursor_theme_get_cursor(theme, "wait");
	CHECK(wl_cursor_frame_and_duration(cursor, 9, &left) == 0);
	CHECK(left == 1);
	CHECK(wl_cursor_frame_and_duration(cursor, 10, &left) == 1);
	CHECK(left == 1);
	CHECK(wl_cursor_frame_and_duration(cursor, 19, &left) == 1);
	CHECK(left == 1);

	cursor = wl_cursor_theme_get_cursor(theme, "still");
	CHECK(wl_cursor_frame_and_duration(cursor, 100, &left) == 0);
	CHECK(left == 0);
	left = 12345;
	cursor = wl_cursor_theme_get_cursor(theme, "one");
	CHECK(wl_cursor_frame_and_duration(cursor, 100, &left) == 0);
	CHECK(left == 0);
}

/* The shared memory starts with room for one picture and has to grow. */
static void
grows(void)
{
	struct picture p = { 32, 32, 32, 0, 0, 0, 0 };
	char name[20];

	for (int i = 0; i < 40; i++) {
		p.first = i << 16;
		p.width = 200 + i;
		snprintf(name, sizeof name, "cursor-%d", i);
		write_cursor("many", name, &p, 1);
	}
	struct wl_cursor_theme *theme = load("many", 32);
	for (int i = 0; i < 40; i++) {
		p.first = i << 16;
		p.width = 200 + i;
		snprintf(name, sizeof name, "cursor-%d", i);
		struct wl_cursor *cursor =
			wl_cursor_theme_get_cursor(theme, name);
		CHECK(cursor);
		CHECK(server_sees(cursor->images[0], &p));
	}
}

static void
inherits(void)
{
	write_simple("child", "a", 1);
	write_index("child", "[Icon Theme]\nName=x\nInherits=mother; father\n");
	write_simple("mother", "a", 2);
	write_simple("mother", "b", 2);
	write_index("mother", "Inherits =  grandmother,child\nInherits=nobody");
	write_simple("grandmother", "a", 3);
	write_simple("grandmother", "b", 3);
	write_simple("grandmother", "c", 3);
	write_simple("father", "a", 4);
	write_simple("father", "c", 4);
	write_simple("father", "d", 4);
	write_index("father", "InheritsNot=nobody\nInherits=child,father,far\n");
	write_simple("far", "e", 5);
	write_simple("nobody", "f", 6);

	struct wl_cursor_theme *theme = load("child", 2);
	CHECK(first_pixel(theme, "a") == 1);
	CHECK(first_pixel(theme, "b") == 2);
	CHECK(first_pixel(theme, "c") == 3);
	CHECK(first_pixel(theme, "d") == 4);
	CHECK(first_pixel(theme, "e") == 5);
	CHECK(!wl_cursor_theme_get_cursor(theme, "f"));
}

static void
skips_damaged_files(void)
{
	struct picture p = { 2, 2, 2, 0, 0, 0, 1 };
	struct picture two[2] = { p, p };
	size_t size;
	uint32_t *file;
	const char *dir = cursors_of("damaged");

#define DAMAGE(name, ...)                                                      \
	do {                                                                   \
		file = encode(two, 2, &size);                                  \
		__VA_ARGS__;                                                   \
		write_file(dir, name, file, size);                             \
		free(file);                                                    \
	} while (0)
	/* The file: 4 words of header, 2 times 3 of contents, then for each
	 * picture 9 words of header and 4 pixels. */
	DAMAGE("fine", (void)0);
	DAMAGE("magic", file[0]++);
	DAMAGE("short-header", file[1] = 15);
	DAMAGE("no-pictures", file[3] = 0);
	DAMAGE("too-many", file[3] = 0x10001);
	DAMAGE("no-such-contents", file[3] = 0x10000);
	DAMAGE("other-chunks", file[4] = file[7] = 0xfffe0001);
	DAMAGE("one-other-chunk", file[4] = 0xfffe0001);
	DAMAGE("wrong-type", file[24]--);
	DAMAGE("wrong-size", file[25]++);
	DAMAGE("zero-size", file[5] = file[8] = file[12] = file[25] = 0);
	DAMAGE("no-width", file[27] = 0);
	DAMAGE("no-height", file[28] = 0);
	DAMAGE("wide", file[27] = 0x8000);
	DAMAGE("high", file[28] = 0x8000);
	DAMAGE("huge", file[27] = file[28] = 0x7fff);
	DAMAGE("hotspot-x", file[29] = 3);
	DAMAGE("hotspot-y", file[30] = 3);
	DAMAGE("hotspot-edge", file[29] = file[30] = 2);
	DAMAGE("far-away", file[9] = 0xffffff00);
	DAMAGE("truncated", size -= 1);
	DAMAGE("truncated-header", size = 35 * 4 - 80);
	DAMAGE("truncated-contents", size = 30);
	DAMAGE("tiny", size = 3);
	DAMAGE("empty", size = 0);
	DAMAGE("long-header", {
		/* Bytes that a later version could add. */
		file = realloc(file, size + 8);
		memmove(file + 6, file + 4, size - 16);
		size += 8;
		file[1] = 24;
		file[8] += 8;
		file[11] += 8;
	});
	make_dirs(ICONS "/damaged/cursors/directory");

	struct wl_cursor_theme *theme = load("damaged", 2);
	static const struct { const char *name; unsigned int count; } good[] = {
		{ "fine", 2 }, { "one-other-chunk", 1 }, { "hotspot-edge", 2 },
		{ "long-header", 2 },
	};
	for (size_t i = 0; i < sizeof good / sizeof *good; i++) {
		struct wl_cursor *cursor =
			wl_cursor_theme_get_cursor(theme, good[i].name);
		CHECK(cursor && cursor->image_count == good[i].count);
	}
	static const char *const bad[] = {
		"magic", "short-header", "no-pictures", "too-many",
		"no-such-contents", "other-chunks", "wrong-type", "wrong-size",
		"zero-size", "no-width", "no-height", "wide", "high", "huge",
		"hotspot-x", "hotspot-y", "far-away", "truncated",
		"truncated-header", "truncated-contents", "tiny", "empty",
		"directory",
	};
	for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
		if (wl_cursor_theme_get_cursor(theme, bad[i])) {
			fprintf(stderr, "%s was loaded\n", bad[i]);
			exit(1);
		}
	}
}

/* An unreadable cursor does not hide one with the same name further on. */
static void
falls_back_to_a_readable_file(void)
{
	write_file(cursors_of("broken"), "a", "Xcur", 4);
	write_index("broken", "Inherits=whole");
	write_simple("whole", "a", 77);
	CHECK(first_pixel(load("broken", 2), "a") == 77);
}

static void
falls_back_to_default(void)
{
	setenv("XCURSOR_PATH", ICONS "/some", 1);
	connect_client();

	/* Without any theme there are the built-in cursors. */
	struct wl_cursor_theme *theme = wl_cursor_theme_load("none", 2, shm);
	struct wl_cursor *cursor =
		wl_cursor_theme_get_cursor(theme, "left_ptr");
	CHECK(cursor && cursor->image_count == 1);
	struct wl_cursor_image *image = cursor->images[0];
	CHECK(image->width == 10 && image->height == 16);
	CHECK(image->hotspot_x == 1 && image->hotspot_y == 1);
	CHECK(wl_cursor_frame(cursor, 1000) == 0);
	CHECK(first_pixel(theme, "default") == 0xffffffff);
	static const char *const names[] = {
		"bottom_left_corner", "bottom_right_corner", "bottom_side",
		"grabbing", "left_ptr", "left_side", "right_side",
		"top_left_corner", "top_right_corner", "top_side", "xterm",
		"hand1", "watch", "sw-resize", "se-resize", "s-resize",
		"all-scroll", "default", "w-resize", "e-resize", "nw-resize",
		"ne-resize", "n-resize", "text", "pointer", "wait",
	};
	for (size_t i = 0; i < sizeof names / sizeof *names; i++)
		CHECK(wl_cursor_theme_get_cursor(theme, names[i]));

	/* A theme that is called default comes first. */
	write_simple("some/default", "left_ptr", 88);
	setenv("XCURSOR_PATH", ICONS "/some", 1);
	CHECK(first_pixel(wl_cursor_theme_load("none", 2, shm), "left_ptr") ==
	      88);
	theme = wl_cursor_theme_load(NULL, 2, shm);
	CHECK(first_pixel(theme, "left_ptr") == 88);
	CHECK(!wl_cursor_theme_get_cursor(theme, "xterm"));
	CHECK(unlink(ICONS "/some/default/cursors/left_ptr") == 0);
}

static void
searches_the_path(void)
{
	char home[1000], data[1100];

	CHECK(getcwd(home, 900));
	strcat(home, "/" ICONS "/home");
	write_simple("home/.icons/path", "a", 1);
	write_simple("home/.icons/path", "b", 1);
	write_simple("elsewhere/path", "b", 2);
	write_simple("elsewhere/path", "c", 2);
	write_simple("home/data/icons/path", "c", 3);
	write_simple("home/data/icons/path", "d", 3);
	write_simple("home/.local/share/icons/path", "c", 4);
	write_simple("home/.local/share/icons/path", "e", 4);
	connect_client();

	setenv("HOME", home, 1);
	setenv("XCURSOR_PATH", ICONS "/nowhere:~/.icons:" ICONS "/elsewhere",
	       1);
	struct wl_cursor_theme *theme = wl_cursor_theme_load("path", 2, shm);
	CHECK(first_pixel(theme, "a") == 1);
	CHECK(first_pixel(theme, "b") == 1);
	CHECK(first_pixel(theme, "c") == 2);
	CHECK(!wl_cursor_theme_get_cursor(theme, "d"));

	unsetenv("HOME");
	theme = wl_cursor_theme_load("path", 2, shm);
	CHECK(first_pixel(theme, "b") == 2);
	CHECK(!wl_cursor_theme_get_cursor(theme, "a"));

	/* The normal path: data directory, then ~/.icons. */
	unsetenv("XCURSOR_PATH");
	setenv("HOME", home, 1);
	snprintf(data, sizeof data, "%s/data", home);
	setenv("XDG_DATA_HOME", data, 1);
	theme = wl_cursor_theme_load("path", 2, shm);
	CHECK(first_pixel(theme, "a") == 1);
	CHECK(first_pixel(theme, "c") == 3);
	CHECK(first_pixel(theme, "d") == 3);
	CHECK(!wl_cursor_theme_get_cursor(theme, "e"));

	setenv("XDG_DATA_HOME", "relative/data", 1);
	theme = wl_cursor_theme_load("path", 2, shm);
	CHECK(first_pixel(theme, "c") == 4);
	CHECK(first_pixel(theme, "e") == 4);
	CHECK(!wl_cursor_theme_get_cursor(theme, "d"));
}

static void
rejects_bad_sizes(void)
{
	CHECK(!load("sizes", 0));
	CHECK(!load("sizes", -1));
	CHECK(!load("sizes", INT32_MIN));
	CHECK(!load("sizes", 23171));
	CHECK(!load("sizes", INT32_MAX));
	pump();
	CHECK(wl_display_get_error(display) == 0);
}

static int
count_descriptors(void)
{
	int count = 0;

	for (int fd = 0; fd < 100; fd++)
		count += fcntl(fd, F_GETFD) != -1;
	return count;
}

static void
count_shm_objects(struct wl_resource *resource, void *data)
{
	const char *class = wl_resource_get_class(resource);

	if (strcmp(class, "wl_buffer") == 0 ||
	    strcmp(class, "wl_shm_pool") == 0)
		++*(int *)data;
}

static enum wl_iterator_result
visit(struct wl_resource *resource, void *data)
{
	count_shm_objects(resource, data);
	return WL_ITERATOR_CONTINUE;
}

/* Destroying a theme takes its buffers, its pool and its file with it. */
static void
cleans_up(void)
{
	int objects = 0;

	write_simple("cleanup", "a", 1);
	write_simple("cleanup", "b", 1);
	connect_client();
	int before = count_descriptors();
	struct wl_cursor_theme *theme = load("cleanup", 2);
	first_pixel(theme, "a");
	first_pixel(theme, "b");
	wl_client_for_each_resource(client, visit, &objects);
	CHECK(objects == 3);

	wl_cursor_theme_destroy(theme);
	pump();
	objects = 0;
	wl_client_for_each_resource(client, visit, &objects);
	CHECK(objects == 0);
	CHECK(count_descriptors() == before);
	CHECK(wl_display_get_error(display) == 0);
}

static const struct test tests[] = {
	TEST(finds_the_closest_size),
	TEST(animates),
	TEST(stops_without_a_delay),
	TEST(grows),
	TEST(inherits),
	TEST(skips_damaged_files),
	TEST(falls_back_to_a_readable_file),
	TEST(falls_back_to_default),
	TEST(searches_the_path),
	TEST(rejects_bad_sizes),
	TEST(cleans_up),
};

int
main(void)
{
	return run_tests(tests, sizeof tests / sizeof *tests);
}
