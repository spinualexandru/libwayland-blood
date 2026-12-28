#!/bin/sh
# inlined.sh LIBRARY...: fails if one of them calls the function that checks an address for
# null, instead of doing that in place.
for library; do
	calls=$(objdump -d --no-show-raw-insn "$library" | grep -cE '(call|bl) .*ffi_ptr_nonnull')
	if [ "$calls" -gt 0 ]; then
		echo "FAIL $library calls ffi_ptr_nonnull in $calls places"
		exit 1
	fi
done
