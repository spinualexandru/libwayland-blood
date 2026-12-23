/* Shared by the variadic entry points.
 *
 * Blood cannot define a variadic function or read a va_list, so each entry
 * point packs its arguments into an array and calls the array version, which is
 * written in Blood. There is one file per library, so a library only links its
 * own. */
#ifndef VARARGS_H
#define VARARGS_H

#include <stdarg.h>
#include <stdint.h>

#include "wayland-util.h"

/* The most arguments a message can have. */
#define WL_CLOSURE_MAX_ARGS 20

/* Fills one slot per argument of a signature. */
void
wl_argument_from_va_list(const char *signature, union wl_argument *args,
			 int count, va_list ap);

/* What a proxy and a resource start with. */
struct wl_object {
	const struct wl_interface *interface;
	const void *implementation;
	uint32_t id;
};

#endif
