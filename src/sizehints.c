/*
 * sizehints.c - a window's size limits, from xdg min/max size, and its size grid
 * (sizegrid.c), and what they make of a size. It reads the client's state and calls
 * nothing. Tested in tests/unit.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <wlr/types/wlr_xdg_shell.h>
#include "mwc.h"

void read_xdg_size_hints(struct view *view)
{
	const struct wlr_xdg_toplevel_state *st = &view->xdg_toplevel->current;
	/* SIZEHINTS1: wlroots only checks them against each other; 0 is no limit. */
	view->min_w = st->min_width < VIEW_MAX_SIZE ? st->min_width : VIEW_MAX_SIZE;
	view->min_h = st->min_height < VIEW_MAX_SIZE ? st->min_height : VIEW_MAX_SIZE;
	view->max_w = st->max_width < VIEW_MAX_SIZE ? st->max_width : VIEW_MAX_SIZE;
	view->max_h = st->max_height < VIEW_MAX_SIZE ? st->max_height : VIEW_MAX_SIZE;
}

/* SIZEHINTS2 */
bool view_fixed(struct view *view)
{
	return view->max_w && view->max_h && view->max_w == view->min_w &&
		view->max_h == view->min_h;
}

/* SIZEHINTS3 */
void view_apply_size_hints(struct view *view, int *pw, int *ph)
{
	int w = *pw, h = *ph;
	if (w < view->min_w)
		w = view->min_w;
	if (h < view->min_h)
		h = view->min_h;
	if (view->max_w && w > view->max_w)
		w = view->max_w;
	if (view->max_h && h > view->max_h)
		h = view->max_h;
	*pw = w > 1 ? w : 1;
	*ph = h > 1 ? h : 1;
}

/* v on the grid base + n * inc, n at least 1: the size next below, or the smallest
 * that is at least lo. v itself without a grid, and where the grid has no size up to
 * hi (0: no limit): the limits hold before the grid does. */
static int grid_size(int v, int base, int inc, int lo, int hi)
{
	if (!inc) /* SIZEHINTS4: no grid; sizegrid.c lets no negative one in */
		return v;
	/* SIZEHINTS4: one increment at least; SIZEHINTS6: and what reaches lo */
	int64_t first = (int64_t)base + inc;
	if (lo > first)
		first = base + ((int64_t)lo - base + inc - 1) / inc * inc;
	/* SIZEHINTS5: the size next below */
	int64_t g = v > base ? base + ((int64_t)v - base) / inc * inc : base;
	if (g < first)
		g = first;
	/* SIZEHINTS7 */
	if ((hi && g > hi) || g > VIEW_MAX_SIZE)
		return v;
	return (int)g;
}

void view_apply_size_grid(struct view *view, int *w, int *h, int floor_w, int floor_h)
{
	*w = grid_size(*w, view->grid_base_w, view->grid_inc_w,
		floor_w > view->min_w ? floor_w : view->min_w, view->max_w);
	*h = grid_size(*h, view->grid_base_h, view->grid_inc_h,
		floor_h > view->min_h ? floor_h : view->min_h, view->max_h);
}

/* SIZEHINTS8 */
void view_grid_steps(struct view *view, int *w, int *h)
{
	if (view->grid_inc_w)
		*w = *w > view->grid_base_w ? (*w - view->grid_base_w) / view->grid_inc_w : 0;
	if (view->grid_inc_h)
		*h = *h > view->grid_base_h ? (*h - view->grid_base_h) / view->grid_inc_h : 0;
}

/* SIZEHINTS9: one cell per key where the grid has sizes, else pixels. */
static int key_step(int base, int inc, bool fine)
{
	if (inc && (int64_t)base + inc <= VIEW_MAX_SIZE)
		return inc;
	return fine ? 1 : 10;
}

void view_key_steps(struct view *view, bool fine, int *dx, int *dy)
{
	if (!view) {
		*dx = *dy = fine ? 1 : 10;
		return;
	}
	*dx = key_step(view->grid_base_w, view->grid_inc_w, fine);
	*dy = key_step(view->grid_base_h, view->grid_inc_h, fine);
}
