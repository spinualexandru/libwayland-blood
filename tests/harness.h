/* A small test harness for the port's own C tests. Each test runs in a child, so
 * that a crash is one failed test. */
#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x)                                                               \
	do {                                                                   \
		if (!(x)) {                                                    \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__,     \
				#x);                                           \
			exit(1);                                               \
		}                                                              \
	} while (0)

struct test {
	const char *name;
	void (*run)(void);
	/* The signal that has to end the test, or 0. */
	int signal;
};

#define TEST(name) { #name, name, 0 }

static inline int
run_tests(const struct test *tests, int count)
{
	int failed = 0;
	struct rlimit no_core = { 0, 0 };

	setrlimit(RLIMIT_CORE, &no_core);
	for (int i = 0; i < count; i++) {
		int status;
		fflush(stdout);
		pid_t pid = fork();
		if (pid == 0) {
			alarm(20);
			tests[i].run();
			exit(0);
		}
		waitpid(pid, &status, 0);
		int signal = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
		bool good = signal == tests[i].signal &&
			    (signal || WEXITSTATUS(status) == 0);
		if (!good) {
			printf("FAIL %s", tests[i].name);
			if (signal)
				printf(": killed by %s", strsignal(signal));
			printf("\n");
			failed++;
		}
	}
	printf("%d tests, %d pass, %d fail\n", count, count - failed, failed);
	return failed != 0;
}
