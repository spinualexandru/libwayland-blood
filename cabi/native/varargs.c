#include "varargs.h"

struct wl_closure *
wl_closure_marshal(struct wl_object *sender, uint32_t opcode,
		   union wl_argument *args, const struct wl_message *message);

void
wl_argument_from_va_list(const char *signature, union wl_argument *args,
			 int count, va_list ap)
{
	int i = 0;

	for (; *signature && i < count; signature++) {
		switch (*signature) {
		case 'i':
		case 'u':
		case 'f':
		case 'h':
			args[i++].u = va_arg(ap, uint32_t);
			break;
		case 's':
		case 'o':
		case 'n':
		case 'a':
			args[i++].s = va_arg(ap, const char *);
			break;
		}
	}
}

/* Only upstream's tests call this one. */
struct wl_closure *
wl_closure_vmarshal(struct wl_object *sender, uint32_t opcode, va_list ap,
		    const struct wl_message *message)
{
	union wl_argument args[WL_CLOSURE_MAX_ARGS];

	wl_argument_from_va_list(message->signature, args,
				 WL_CLOSURE_MAX_ARGS, ap);
	return wl_closure_marshal(sender, opcode, args, message);
}
