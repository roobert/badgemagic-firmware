#ifndef __BMLIST_H__
#define __BMLIST_H__

#include <stdint.h>
#include <stdlib.h>

typedef struct bm_st {
	uint16_t   *buf;
	uint16_t    width;
	uint8_t     modes;
	int         is_flash;
	int         is_marquee;
	// TODO: feat: Brightness for each bm
	int         brightness;
	// TODO: feat: Timeout for each bm to switch to next bm
	uint32_t    timeout; // zero mean no timeout
	uint32_t    anim_step; // Animation step, zero means restart animation

	struct bm_st *next;
	struct bm_st *prev;
} bm_t;

/* The pixels of all bitmaps live in one fixed block. On the heap, messages of
 * changing sizes would break the little RAM up until a large one no longer fits.
 * 1280 columns are 29 full frames or 160 chunks of an upload. */
#define BM_RAM_COLS (1280)

void bm_ram_reset(void); // give the whole block back
bm_t *bm_new(uint16_t width);

bm_t *bmlist_insert(bm_t *at, bm_t *new);
bm_t *bmlist_append(bm_t *new);
bm_t *bmlist_drop(bm_t *bm);

bm_t *bmlist_gonext();
bm_t *bmlist_goprev() ;
bm_t *bmlist_gohead();
bm_t *bmlist_current();

bm_t *bmlist_head();

void bmlist_init(uint16_t first_bm_width);

#endif /* __BMLIST_H__ */
