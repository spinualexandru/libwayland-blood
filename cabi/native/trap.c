/* Decides what becomes of a failed check in Blood code.
 *
 * Every function that Blood exports to C arms a jump buffer. A failed check (an
 * index out of bounds, an integer overflow, a null pointer, a vector without
 * memory) jumps back to it, and the function returns 0 to its caller. The
 * definitions here replace the C library's inside a finished library.
 *
 * The callers of libwayland would take that 0 for an answer and carry on with a
 * corrupt display. So the jump prints the check that failed and aborts, and
 * arming costs nothing.
 *
 * libwayland-cursor is compiled with TRAPS_RETURN. Its functions return 0 for
 * every failure anyway, and a program can do without its cursors, so the jump
 * only prints first.
 *
 * This file must not include <setjmp.h>: with _FORTIFY_SOURCE that header
 * renames _longjmp, and the library would call the C library's again. */
#include <stdio.h>
#include <stdlib.h>

struct __jmp_buf_tag;

__attribute__((visibility("hidden"), noreturn)) void
_longjmp(struct __jmp_buf_tag *env, int val);

extern const char *blood_last_trap_msg(void);

#ifdef TRAPS_RETURN

__attribute__((noreturn)) void
longjmp(struct __jmp_buf_tag *env, int val);

void
_longjmp(struct __jmp_buf_tag *env, int val)
{
	fprintf(stderr, "libwayland-cursor: %s\n", blood_last_trap_msg());
	longjmp(env, val);
}

#else

/* Where the runtime looks for a jump buffer. It is always armed, so that a failed
 * check reports itself in functions without a frame too. */
__attribute__((visibility("hidden"))) __thread void *__blood_export_jmp = (void *)64;

__attribute__((visibility("hidden"))) int
_setjmp(struct __jmp_buf_tag *env);

int
_setjmp(struct __jmp_buf_tag *env)
{
	(void)env;
	return 0;
}

void
_longjmp(struct __jmp_buf_tag *env, int val)
{
	(void)env;
	(void)val;
	fprintf(stderr, "libwayland: %s\n", blood_last_trap_msg());
	abort();
}

#endif
