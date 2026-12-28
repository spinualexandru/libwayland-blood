/* The compiler leaves out what nothing refers to. This does, and the linker
 * drops it again. */
#include "entries.h"

#define DECLARE(name) extern void name##_entry(void);
#define ADDRESS(name) name##_entry,

ENTRIES(DECLARE)

extern void (*const wl_entries[])(void);

__attribute__((visibility("hidden"), section(".data.rel.ro.wl_entries")))
void (*const wl_entries[])(void) = { ENTRIES(ADDRESS) };
