/* The variadic functions of wayland-client-core.h. */
#include "wayland-client-core.h"

#include "varargs.h"

/* Packs the arguments after `last` for request `opcode` of `proxy`. */
#define PACK_REQUEST(args, proxy, opcode, last)                                \
	do {                                                                   \
		const struct wl_object *object = (const void *)(proxy);        \
		va_list ap;                                                    \
		va_start(ap, last);                                            \
		wl_argument_from_va_list(                                      \
			object->interface->methods[opcode].signature,          \
			args, WL_CLOSURE_MAX_ARGS, ap);                        \
		va_end(ap);                                                    \
	} while (0)

struct wl_proxy *
wl_proxy_marshal_flags(struct wl_proxy *proxy, uint32_t opcode,
		       const struct wl_interface *interface, uint32_t version,
		       uint32_t flags, ...)
{
	union wl_argument args[WL_CLOSURE_MAX_ARGS];

	PACK_REQUEST(args, proxy, opcode, flags);
	return wl_proxy_marshal_array_flags(proxy, opcode, interface, version,
					    flags, args);
}

void
wl_proxy_marshal(struct wl_proxy *proxy, uint32_t opcode, ...)
{
	union wl_argument args[WL_CLOSURE_MAX_ARGS];

	PACK_REQUEST(args, proxy, opcode, opcode);
	wl_proxy_marshal_array(proxy, opcode, args);
}

struct wl_proxy *
wl_proxy_marshal_constructor(struct wl_proxy *proxy, uint32_t opcode,
			     const struct wl_interface *interface, ...)
{
	union wl_argument args[WL_CLOSURE_MAX_ARGS];

	PACK_REQUEST(args, proxy, opcode, interface);
	return wl_proxy_marshal_array_constructor(proxy, opcode, args,
						  interface);
}

struct wl_proxy *
wl_proxy_marshal_constructor_versioned(struct wl_proxy *proxy, uint32_t opcode,
				       const struct wl_interface *interface,
				       uint32_t version, ...)
{
	union wl_argument args[WL_CLOSURE_MAX_ARGS];

	PACK_REQUEST(args, proxy, opcode, version);
	return wl_proxy_marshal_array_constructor_versioned(
		proxy, opcode, args, interface, version);
}
