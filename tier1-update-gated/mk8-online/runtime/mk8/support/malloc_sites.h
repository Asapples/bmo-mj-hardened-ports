// Diagnostic build only (MK8_MALLOC_SITES=1 when building the runtime, toolchain/host.py): every C unit of the
// runtime gets this header first, so its heap allocations are counted by the file and line that made them (#206).
// Pointers freed by code built without it (libraries) simply are not in the table: nothing changes for them.
#pragma once
#include <stdlib.h>
#include <string.h>

void *mk8_site_malloc(size_t size, const char *file, int line);
void *mk8_site_calloc(size_t count, size_t size, const char *file, int line);
void *mk8_site_realloc(void *pointer, size_t size, const char *file, int line);
char *mk8_site_strdup(const char *text, const char *file, int line);
void mk8_site_free(void *pointer);
void mk8_malloc_sites_report(void);

#define malloc(size) mk8_site_malloc((size), __FILE__, __LINE__)
#define calloc(count, size) mk8_site_calloc((count), (size), __FILE__, __LINE__)
#define realloc(pointer, size) mk8_site_realloc((pointer), (size), __FILE__, __LINE__)
#define strdup(text) mk8_site_strdup((text), __FILE__, __LINE__)
#define free(pointer) mk8_site_free(pointer)
