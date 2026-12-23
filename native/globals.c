/* The process-wide state of libwayland, and the variadic log entry points.
 *
 * Blood has no mutable globals, cannot define a variadic function and cannot
 * hold a va_list. Everything else in this library is written in Blood. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <sys/socket.h>

typedef void (*wl_log_func_t)(const char *fmt, va_list args);

static void
wl_log_stderr_handler(const char *fmt, va_list args)
{
	vfprintf(stderr, fmt, args);
}

wl_log_func_t wl_log_handler = wl_log_stderr_handler;

void
wl_log(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	wl_log_handler(fmt, args);
	va_end(args);
}

void
wl_abort(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	wl_log_handler(fmt, args);
	va_end(args);

	abort();
}

/* WAYLAND_DEBUG: 1 once a client or server display asked for a protocol trace,
 * whether the trace is colored, and whether it names threads (-1: not read yet). */
int wl_debug_client = 0;
int wl_debug_server = 0;
int wl_debug_color = 0;
int wl_debug_tid = -1;

/* wl_shm: the per-thread record of the pool being read, and the SIGBUS action
 * that was installed before ours. */
pthread_once_t wl_shm_sigbus_once = PTHREAD_ONCE_INIT;
pthread_key_t wl_shm_sigbus_data_key;
struct sigaction wl_shm_old_sigbus_action;

/* The interfaces that Blood programs described as text, as a linked list. */
pthread_mutex_t wl_tables_lock = PTHREAD_MUTEX_INITIALIZER;
void *wl_tables = NULL;

/* System calls the tests replace. */
int (*wl_fcntl)(int fd, int cmd, ...) = fcntl;
int (*wl_socket)(int domain, int type, int protocol) = socket;
ssize_t (*wl_recvmsg)(int fd, struct msghdr *msg, int flags) = recvmsg;
int (*wl_epoll_create1)(int flags) = epoll_create1;

int
wl_hook_fcntl(int fd, int cmd, int arg)
{
	return wl_fcntl(fd, cmd, arg);
}

int
wl_hook_socket(int domain, int type, int protocol)
{
	return wl_socket(domain, type, protocol);
}

ssize_t
wl_hook_recvmsg(int fd, struct msghdr *msg, int flags)
{
	return wl_recvmsg(fd, msg, flags);
}

int
wl_hook_epoll_create1(int flags)
{
	return wl_epoll_create1(flags);
}
