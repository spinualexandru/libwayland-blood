/* The functions as C programs see them. Each goes on to the entry of its name,
 * see cabi/entries.sh. The libraries are linked with this in front of the
 * exported functions, so these definitions count. */
#include "entries.h"

#if defined(__aarch64__)
#define JUMP b
#else
#define JUMP jmp
#endif

#define BEGIN(name) .section .text.name, "ax", %progbits; .p2align 4; .globl name; .type name, %function; name
#define END(name) .size name, . - name

#define ENTRY(name) BEGIN(name): JUMP name##_entry; END(name);

ENTRIES(ENTRY)

#if defined(__x86_64__) && defined(__LP64__)

/* The variadic functions, instead of those in the *-varargs.c files.
 *
 * Their arguments are at most eight bytes each. A caller passes the first six in
 * registers and the rest on the stack, so with the registers pushed in front of
 * that, the variadic ones are an array of union wl_argument already. The return
 * address has to move below it for the call, and back up afterwards. */

.macro take_return_address
	popq	%rax
	.cfi_adjust_cfa_offset -8
	.cfi_register %rip, %rax
.endm

.macro push register
	pushq	\register
	.cfi_adjust_cfa_offset 8
.endm

/* Calls `entry` with the address of the `size` bytes that were pushed in the
 * register `array`. `padding` makes the stack pointer a multiple of 16. */
.macro call_with_array entry, array, size, padding
	movq	%rsp, \array
	.if	\padding
	subq	$\padding, %rsp
	.cfi_adjust_cfa_offset \padding
	.endif
	push	%rax
	.cfi_rel_offset %rip, 0
	call	\entry
	popq	%rcx
	.cfi_adjust_cfa_offset -8
	.cfi_register %rip, %rcx
	.if	\size + \padding - 8
	addq	$(\size + \padding - 8), %rsp
	.cfi_adjust_cfa_offset -(\size + \padding - 8)
	.endif
	movq	%rcx, (%rsp)
	.cfi_rel_offset %rip, 0
	ret
.endm

BEGIN(wl_proxy_marshal_flags):
	.cfi_startproc
	take_return_address
	push	%r9
	call_with_array wl_proxy_marshal_array_flags_entry, %r9, 8, 0
	.cfi_endproc
	END(wl_proxy_marshal_flags)

BEGIN(wl_proxy_marshal):
	.cfi_startproc
	take_return_address
	push	%r9
	push	%r8
	push	%rcx
	push	%rdx
	call_with_array wl_proxy_marshal_array_entry, %rdx, 32, 8
	.cfi_endproc
	END(wl_proxy_marshal)

BEGIN(wl_proxy_marshal_constructor):
	.cfi_startproc
	take_return_address
	push	%r9
	push	%r8
	push	%rcx
	movq	%rdx, %rcx
	call_with_array wl_proxy_marshal_array_constructor_entry, %rdx, 24, 0
	.cfi_endproc
	END(wl_proxy_marshal_constructor)

BEGIN(wl_proxy_marshal_constructor_versioned):
	.cfi_startproc
	take_return_address
	push	%r9
	push	%r8
	movq	%rcx, %r8
	movq	%rdx, %rcx
	call_with_array wl_proxy_marshal_array_constructor_versioned_entry, %rdx, 16, 8
	.cfi_endproc
	END(wl_proxy_marshal_constructor_versioned)

BEGIN(wl_resource_post_event):
	.cfi_startproc
	take_return_address
	push	%r9
	push	%r8
	push	%rcx
	push	%rdx
	call_with_array wl_resource_post_event_array_entry, %rdx, 32, 8
	.cfi_endproc
	END(wl_resource_post_event)

BEGIN(wl_resource_queue_event):
	.cfi_startproc
	take_return_address
	push	%r9
	push	%r8
	push	%rcx
	push	%rdx
	call_with_array wl_resource_queue_event_array_entry, %rdx, 32, 8
	.cfi_endproc
	END(wl_resource_queue_event)

#endif

.section .note.GNU-stack, "", %progbits
