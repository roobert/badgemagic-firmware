/* Allocates like malloc() of newlib-nano on the badge: same rounding, same order and
 * no more memory than there is. So it runs out of it in the same place. */
#include <stddef.h>
#include <string.h>

#include "heap.h"

#define LIMIT (2500) // bytes that are left on the badge, stack taken off

struct block {
	long size; // with this header
	struct block *next;
};
#define HEADER (8)

static _Alignas(16) char heap[LIMIT];
static int used, peak;
static struct block *free_list;

static struct block *block_of(void *p)
{
	return (struct block *)((char *)p - HEADER);
}

static char *end_of(struct block *b)
{
	return (char *)b + b->size;
}

void *fw_malloc(size_t size)
{
	// the list pointer of a free block takes 8 bytes on a PC, so 16 is the least
	long need = ((size + 3) / 4 * 4 + HEADER + 7) / 8 * 8;
	struct block *prev = NULL, *b = free_list;

	if (need < 16)
		need = 16;
	while (b && b->size < need) {
		prev = b;
		b = b->next;
	}
	if (b && b->size - need >= 16) {
		b->size -= need; // the end of the block, the rest stays in the list
		b = (struct block *)end_of(b);
		b->size = need;
	} else if (b) {
		if (prev)
			prev->next = b->next;
		else
			free_list = b->next;
	} else {
		if (used + need > LIMIT)
			return NULL;
		b = (struct block *)(heap + used);
		b->size = need;
		used += need;
		if (used > peak)
			peak = used;
	}
	return (char *)b + HEADER;
}

void fw_free(void *p)
{
	struct block *prev = NULL, *next = free_list, *b;

	if (!p)
		return;
	b = block_of(p);
	while (next && next < b) {
		prev = next;
		next = next->next;
	}
	b->next = next;
	if (next && end_of(b) == (char *)next) {
		b->size += next->size;
		b->next = next->next;
	}
	if (!prev) {
		free_list = b;
	} else if (end_of(prev) == (char *)b) {
		prev->size += b->size;
		prev->next = b->next;
	} else {
		prev->next = b;
	}
}

void *fw_calloc(size_t count, size_t size)
{
	void *p = fw_malloc(count * size);

	return p ? memset(p, 0, count * size) : NULL;
}

void *fw_realloc(void *old, size_t size)
{
	size_t have = old ? block_of(old)->size - HEADER : 0;
	void *p;

	if (old && have >= size)
		return old;
	p = fw_malloc(size);
	if (p && old) {
		memcpy(p, old, have);
		fw_free(old);
	}
	return p;
}

int heap_errors(void) { return 0; }
int heap_peak(void) { return peak; }
