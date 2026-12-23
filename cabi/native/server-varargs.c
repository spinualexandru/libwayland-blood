/* The variadic functions of wayland-server-core.h. */
#include <stdio.h>

#include "wayland-server-core.h"

#include "varargs.h"

/* What upstream cuts the text of an error off to. */
#define ERROR_SIZE 128

/* Send an error with its finished text. */
void
wl_resource_post_error_text(struct wl_resource *resource, uint32_t code,
			    const char *text);
void
wl_client_post_implementation_error_text(struct wl_client *client,
					 const char *text);

/* Packs the arguments after `opcode` for that event of `resource`. */
#define PACK_EVENT(args, resource, opcode)                                     \
	do {                                                                   \
		const struct wl_object *object = (const void *)(resource);     \
		va_list ap;                                                    \
		va_start(ap, opcode);                                          \
		wl_argument_from_va_list(                                      \
			object->interface->events[opcode].signature,           \
			args, WL_CLOSURE_MAX_ARGS, ap);                        \
		va_end(ap);                                                    \
	} while (0)

void
wl_resource_post_event(struct wl_resource *resource, uint32_t opcode, ...)
{
	union wl_argument args[WL_CLOSURE_MAX_ARGS];

	PACK_EVENT(args, resource, opcode);
	wl_resource_post_event_array(resource, opcode, args);
}

void
wl_resource_queue_event(struct wl_resource *resource, uint32_t opcode, ...)
{
	union wl_argument args[WL_CLOSURE_MAX_ARGS];

	PACK_EVENT(args, resource, opcode);
	wl_resource_queue_event_array(resource, opcode, args);
}

void
wl_resource_post_error_vargs(struct wl_resource *resource, uint32_t code,
			     const char *msg, va_list argp)
{
	char text[ERROR_SIZE];

	vsnprintf(text, sizeof text, msg, argp);
	wl_resource_post_error_text(resource, code, text);
}

void
wl_resource_post_error(struct wl_resource *resource, uint32_t code,
		       const char *msg, ...)
{
	va_list ap;

	va_start(ap, msg);
	wl_resource_post_error_vargs(resource, code, msg, ap);
	va_end(ap);
}

void
wl_client_post_implementation_error(struct wl_client *client, const char *msg,
				    ...)
{
	char text[ERROR_SIZE];
	va_list ap;

	va_start(ap, msg);
	vsnprintf(text, sizeof text, msg, ap);
	va_end(ap);
	wl_client_post_implementation_error_text(client, text);
}
