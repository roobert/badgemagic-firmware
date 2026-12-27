/* A heap without a limit that finds writes behind the end of a block, writes after
 * free() and blocks that are freed twice */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "heap.h"

#define GUARD (256) // bytes behind every block
#define GRAVES (400) // freed blocks that are kept to see if somebody writes to them

struct block {
	size_t size;
	int freed;
	unsigned char data[];
};

static struct block *graves[GRAVES];
static int errors, in_use, peak;

static struct block *block_of(void *p)
{
	return (struct block *)((char *)p - offsetof(struct block, data));
}

static void error(const char *what, size_t size)
{
	if (errors++ < 5)
		printf("    FAILED  %s, block of %zu bytes\n", what, size);
}

static int all(const unsigned char *data, size_t size, int value)
{
	for (size_t i = 0; i < size; i++)
		if (data[i] != value)
			return 0;
	return 1;
}

void *fw_malloc(size_t size)
{
	struct block *b = malloc(sizeof(*b) + size + GUARD);

	b->size = size;
	b->freed = 0;
	memset(b->data, 0xCC, size);
	memset(b->data + size, 0xA5, GUARD);
	in_use += size;
	if (in_use > peak)
		peak = in_use;
	return b->data;
}

void fw_free(void *p)
{
	static int next;
	struct block *b, *old;

	if (!p)
		return;
	b = block_of(p);
	if (b->freed) {
		error("freed twice", b->size);
		return;
	}
	if (!all(b->data + b->size, GUARD, 0xA5))
		error("written behind the end", b->size);
	b->freed = 1;
	in_use -= b->size;
	memset(b->data, 0xDD, b->size);

	old = graves[next];
	if (old && !all(old->data, old->size, 0xDD))
		error("written after free()", old->size);
	free(old);
	graves[next] = b;
	next = (next + 1) % GRAVES;
}

void *fw_calloc(size_t count, size_t size)
{
	return memset(fw_malloc(count * size), 0, count * size);
}

void *fw_realloc(void *old, size_t size)
{
	void *p = fw_malloc(size);

	if (old) {
		size_t have = block_of(old)->size;
		memcpy(p, old, have < size ? have : size);
		fw_free(old);
	}
	return p;
}

int heap_errors(void) { return errors; }
int heap_peak(void) { return peak; }
