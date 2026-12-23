/* A failed check in the Blood code has to end the program with a message. By
 * default it would return 0 to the caller, which would then carry on. */
#include "harness.h"
#include "wayland-util.h"

static void
inserts_into_nothing(void)
{
	struct wl_list element;
	int out[2];
	size_t len = 0;
	ssize_t n;
	char text[1000] = "";

	CHECK(pipe(out) == 0);
	if (fork() == 0) {
		dup2(out[1], STDERR_FILENO);
		wl_list_insert(NULL, &element);
		exit(0);
	}
	close(out[1]);
	while ((n = read(out[0], text + len, sizeof text - 1 - len)) > 0)
		len += n;
	fputs(text, stderr);
	CHECK(strstr(text, "libwayland: trap: "));
	wl_list_insert(NULL, &element);
}

static const struct test tests[] = {
	{ "inserts_into_nothing", inserts_into_nothing, SIGABRT },
};

int
main(void)
{
	return run_tests(tests, sizeof tests / sizeof *tests);
}
