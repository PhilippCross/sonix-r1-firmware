#ifndef TILEEDIT_H
#define TILEEDIT_H

#include "lvgl.h"
#include <stdbool.h>
#include <stddef.h>

// Rearranging a page of tiles by hand.
//
// The launcher grew this, and the Music page wants the same of it: hold a tile,
// the page steps back, a badge appears on everything that can be taken away, a
// press is a hand and carries a tile to the place it should take.  One way out --
// the round button with the check in it -- standing in the strip the zoom has just
// opened and across the screen at its middle, with a plus beside it where the page
// has somewhere of its own to add tiles: the mode does the quick moves, the plus
// opens that place from here.
//
// A page brings its own tiles, its own list of them and its own way of saying
// what changed, which is what the descriptor below is for.  The launcher answers
// with a row of pages that slide sideways; the Music page answers with one grid
// that runs down.  Everything else -- the hold, the step back, the badge, the
// hand, the button -- is written here once.
//
// Only one page can be in the mode at a time, which is also how it is on the
// phones this listener already knows: a page you are not looking at has nothing
// to rearrange.

#define TILE_EDIT_SCALE 230        /* 256 is full size, so about 90 % */
#define TILE_EDIT_MS 200           /* the same pace as the quick panel */
#define TILE_HOLD_MS 500           /* how still the finger has to be before a hold answers */
#define TILE_HOLD_SLOP 12          /* a held finger that moved less than this is a hold still */
#define TILE_CARRY_SLOP (TILE_HOLD_SLOP + 6)  /* the carry waits a step longer, so the two
					       * never argue over the same pixels */
#define TILE_CARRY_EDGE 72         /* how near the edge of the visible page the hand has to
				    * come before the page moves under it: 15 % of 480 px */
#define TILE_CARRY_ARM 60          /* and how far back inside it has to come before the edge
				    * offers another step: one move per visit, or the page runs
				    * along behind the tile instead of waiting for the hand */
#define TILE_CARRY_DWELL 150       /* how long the hand rests there before it moves */
#define TILE_CARRY_TURN_MS 350     /* and how often after that */

typedef struct {
	const char *name;      // said in the log line, so a log says which page it was

	// Where the tiles stand.
	lv_obj_t *screen;      // the page's surface: a carried tile is laid on it
	lv_obj_t *(*grid)(int page);    // the tiles of one page, NULL where there is none
	int (*pages)(void);
	// how many grids there are: one for a single page
	lv_obj_t *(*anchor_grid)(void); // the grid in front of the listener now
	int (*slot_place)(int slot);    // which entry of the list is drawn at a slot, -1 for none

	// What the finger waits for, and what moves while it carries.
	lv_obj_t *scrolls;     // laid aside from scrolling while a tile is in the hand
	bool vertical;         // the page runs down rather than sideways
	int (*shown_page)(void);
	void (*turn_page)(int page);    // sideways: the row turns to another grid
	void (*nudge)(int direction);   // up and down: the page slides a step that way

	// The page's list of tiles.  An index is a place in that list, which is what
	// the tiles are drawn from and what slot_place answers with.
	void (*move_entry)(int from, int to, bool make_room);
	void (*take_away)(int index);   // the badge: this tile leaves the page
	void (*told_move)(int from, int to);  // the change is made: save it, confirm it
	void (*told_hold)(int index);   // a hold that never travelled: the page's own list
	void (*rebuilt)(void);          // lay the tiles out again from the list

	// The page's surroundings.
	void (*mode_shown)(bool on);    // the dots step aside while the button is out
	bool (*can_add)(void);          // asked before the plus answers: no, said aloud by the page,
		        // leaves the mode as it is.  NULL is always yes
	void (*settings)(void);         // where the plus next to the way out leads:
		        // the sheet that adds to these tiles, or the page of
		        // settings that moves, adds and takes them away.  NULL
		        // leaves the plus off, for a page with nothing to add.
	bool (*busy)(void);             // another gesture owns the finger
	void (*named)(int index, char *out, size_t size);  // the tile's own word, for the log
} tileedit_page_t;

// The page the mode is to answer.  Bound once, when the page is built; the
// descriptor has to outlive the binding, so a page keeps its own static one.
void tileedit_bind(const tileedit_page_t *page);

// The pace a hold is answered at, asked of every pointer there is.  A page calls
// this when its tiles are filled, which is the first moment an input device
// certainly exists.
void tileedit_timing(void);

// One tile of the page: the events the mode needs, and the look of the mode when
// the page is in it.  Called for every tile as the page lays them out.
void tileedit_tile(lv_obj_t *tile, int index);

bool tileedit_open(void);   // enters the mode; false when no page is bound, or it has no tiles
void tileedit_close(void);  // the way out, the page growing back
void tileedit_leave(lv_obj_t *screen);  // a page is going away: numbers straightened,
                              // no animation, and only for the page the mode answers now
bool tileedit_active(void);
int tileedit_scale(void);   // the step back at this instant, 256 at rest

// A page rebuilt while the mode was on has new tiles, and new tiles wear nothing:
// this puts the mode's look back on them.
void tileedit_dress(void);

// The cell a hand carrying `index` would be offered at (x, y), -1 for none.
// Public because the same question has to be askable without holding a finger
// down for the length of a hold -- which is what the harness cannot do.
int tileedit_offer(int index, int x, int y);

#endif
