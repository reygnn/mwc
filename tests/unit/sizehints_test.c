/*
 * sizehints.c: size limits and size grids, at their limits, from views and the client
 * state wlroots keeps, made on the stack.
 */
#include <stdint.h>
#include <wlr/types/wlr_xdg_shell.h>
#include "../../src/mwc.h"
#include "unit.h"

/* ---- helpers ------------------------------------------------------------------ */

static void fit(struct view *v, int w, int h, int *gw, int *gh)
{
	*gw = w;
	*gh = h;
	view_apply_size_hints(v, gw, gh);
}

/* ---- view_apply_size_hints -------------------------------------------------------- */

/* SIZEHINTS3 */
TEST(size_without_hints_is_kept)
{
	struct view v = { 0 };
	int w, h;
	fit(&v, 300, 200, &w, &h);
	CHECK_INT(w, 300);
	CHECK_INT(h, 200);
}

/* SIZEHINTS3 */
TEST(size_never_below_one)
{
	struct view v = { 0 };
	int w, h;
	fit(&v, 0, -5, &w, &h);
	CHECK_INT(w, 1);
	CHECK_INT(h, 1);
}

/* SIZEHINTS3 */
TEST(size_min_and_max)
{
	struct view v = { 0 };
	v.min_w = 200, v.min_h = 150, v.max_w = 400, v.max_h = 300;
	int w, h;
	fit(&v, 100, 100, &w, &h);
	CHECK_INT(w, 200);
	CHECK_INT(h, 150);
	fit(&v, 1000, 1000, &w, &h);
	CHECK_INT(w, 400);
	CHECK_INT(h, 300);
}

/* SIZEHINTS3 */
TEST(size_max_zero_is_no_limit)
{
	struct view v = { 0 };
	v.min_w = 10, v.min_h = 10;
	int w, h;
	fit(&v, 5000, 4000, &w, &h);
	CHECK_INT(w, 5000);
	CHECK_INT(h, 4000);
}

/* SIZEHINTS3 */
TEST(size_extremes_dont_overflow)
{
	struct view v = { 0 };
	v.min_w = v.min_h = VIEW_MAX_SIZE;
	int w, h;
	fit(&v, 1, 1, &w, &h);
	CHECK_INT(w, VIEW_MAX_SIZE);
	CHECK_INT(h, VIEW_MAX_SIZE);
	fit(&v, INT32_MAX, INT32_MIN, &w, &h);
	CHECK_INT(w, INT32_MAX);
	CHECK_INT(h, VIEW_MAX_SIZE);
}

/* ---- read_xdg_size_hints ------------------------------------------------------------ */

static struct view xdg_with(int min_w, int min_h, int max_w, int max_h,
	struct wlr_xdg_toplevel *t)
{
	*t = (struct wlr_xdg_toplevel){ 0 };
	t->current.min_width = min_w;
	t->current.min_height = min_h;
	t->current.max_width = max_w;
	t->current.max_height = max_h;
	struct view v = { .xdg_toplevel = t };
	read_xdg_size_hints(&v);
	return v;
}

/* SIZEHINTS1 */
TEST(xdg_hints_taken)
{
	struct wlr_xdg_toplevel t;
	struct view v = xdg_with(200, 150, 400, 300, &t);
	CHECK_INT(v.min_w, 200);
	CHECK_INT(v.min_h, 150);
	CHECK_INT(v.max_w, 400);
	CHECK_INT(v.max_h, 300);
	CHECK(!view_fixed(&v));
}

/* SIZEHINTS1. Review 2026-11-18 #5: wlroots lets INT32_MAX through. */
TEST(xdg_hints_capped)
{
	struct wlr_xdg_toplevel t;
	struct view v = xdg_with(INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX, &t);
	CHECK_INT(v.min_w, VIEW_MAX_SIZE);
	CHECK_INT(v.min_h, VIEW_MAX_SIZE);
	CHECK_INT(v.max_w, VIEW_MAX_SIZE);
	CHECK_INT(v.max_h, VIEW_MAX_SIZE);
	v = xdg_with(0, 0, 0, 0, &t);
	CHECK_INT(v.max_w, 0); /* still no limit */
	CHECK_INT(v.max_h, 0);
}

/* SIZEHINTS2 */
TEST(xdg_fixed)
{
	struct wlr_xdg_toplevel t;
	struct view v = xdg_with(300, 200, 300, 200, &t);
	CHECK(view_fixed(&v));
	v = xdg_with(300, 200, 0, 0, &t);
	CHECK(!view_fixed(&v));
	v = xdg_with(300, 200, 300, 0, &t);
	CHECK(!view_fixed(&v));
	v = xdg_with(300, 0, 300, 0, &t); /* no limit is no largest size, equal or not */
	CHECK(!view_fixed(&v));
	v = xdg_with(0, 200, 0, 200, &t);
	CHECK(!view_fixed(&v));
}

/* ---- view_apply_size_grid ----------------------------------------------------------- */

/* A terminal's: 4x6 around cells of 9x18. */
static struct view cells(void)
{
	return (struct view){ .grid_base_w = 4, .grid_base_h = 6, .grid_inc_w = 9,
		.grid_inc_h = 18 };
}

static void grid(struct view *v, int w, int h, int floor_w, int floor_h, int *gw, int *gh)
{
	*gw = w;
	*gh = h;
	view_apply_size_grid(v, gw, gh, floor_w, floor_h);
}

/* SIZEHINTS4 */
TEST(grid_none_keeps_the_size)
{
	struct view v = { 0 };
	int w, h;
	grid(&v, 414, 252, 0, 0, &w, &h);
	CHECK_INT(w, 414);
	CHECK_INT(h, 252);
	/* a base without an increment is none either */
	v.grid_base_w = 500, v.grid_base_h = 500;
	grid(&v, 414, 252, 0, 0, &w, &h);
	CHECK_INT(w, 414);
	CHECK_INT(h, 252);
	v = (struct view){ 0 };
	/* one way only */
	v.grid_base_h = 6, v.grid_inc_h = 18;
	grid(&v, 414, 252, 0, 0, &w, &h);
	CHECK_INT(w, 414);
	CHECK_INT(h, 240);
}

/* SIZEHINTS5 */
TEST(grid_takes_the_step_below)
{
	struct view v = cells();
	int w, h;
	grid(&v, 414, 252, 0, 0, &w, &h);
	CHECK_INT(w, 409); /* 45 cells */
	CHECK_INT(h, 240); /* 13 */
	grid(&v, 409, 240, 0, 0, &w, &h);
	CHECK_INT(w, 409); /* on it: kept */
	CHECK_INT(h, 240);
	grid(&v, 417, 257, 0, 0, &w, &h);
	CHECK_INT(w, 409); /* one short of the next */
	CHECK_INT(h, 240);
	grid(&v, 418, 258, 0, 0, &w, &h);
	CHECK_INT(w, 418);
	CHECK_INT(h, 258);
}

/* SIZEHINTS4, 5 */
TEST(grid_one_step_at_least)
{
	struct view v = cells();
	int w, h;
	grid(&v, 1, 1, 0, 0, &w, &h);
	CHECK_INT(w, 13);
	CHECK_INT(h, 24);
	grid(&v, 4, 6, 0, 0, &w, &h); /* the base alone holds no cell */
	CHECK_INT(w, 13);
	CHECK_INT(h, 24);
	grid(&v, 12, 23, 0, 0, &w, &h);
	CHECK_INT(w, 13);
	CHECK_INT(h, 24);
}

/* SIZEHINTS6: what the frame needs, as its buttons in a resize: the step that holds
 * it. */
TEST(grid_floor_takes_the_step_above)
{
	struct view v = cells();
	int w, h;
	grid(&v, 87, 8, 87, 8, &w, &h);
	CHECK_INT(w, 94); /* 10 cells; 9 make 85 */
	CHECK_INT(h, 24);
	grid(&v, 94, 24, 94, 24, &w, &h);
	CHECK_INT(w, 94); /* a floor on the grid is that size */
	CHECK_INT(h, 24);
	grid(&v, 300, 200, 87, 8, &w, &h);
	CHECK_INT(w, 292); /* above the floor it has no say */
	CHECK_INT(h, 186);
}

/* SIZEHINTS6 */
TEST(grid_min_takes_the_step_above)
{
	struct view v = cells();
	v.min_w = 200, v.min_h = 150;
	int w, h;
	grid(&v, 200, 150, 0, 0, &w, &h);
	CHECK_INT(w, 202); /* 22 cells; 21 make 193 */
	CHECK_INT(h, 150); /* 8 rows, as it is */
	grid(&v, 200, 150, 87, 8, &w, &h);
	CHECK_INT(w, 202); /* the larger of the two counts */
	grid(&v, 200, 150, 210, 160, &w, &h);
	CHECK_INT(w, 211);
	CHECK_INT(h, 168);
}

/* SIZEHINTS5, 7: up to the largest size the grid has one */
TEST(grid_within_max)
{
	struct view v = cells();
	v.max_w = 400, v.max_h = 230;
	int w, h;
	grid(&v, 400, 230, 0, 0, &w, &h);
	CHECK_INT(w, 400); /* 44 cells */
	CHECK_INT(h, 222); /* 12 rows; 13 make 240 */
}

/* SIZEHINTS7: the limits hold before the grid: where it has no size within them, the
 * size stays. */
TEST(grid_none_within_limits_keeps_the_size)
{
	struct view v = cells();
	v.min_w = 370, v.max_w = 372; /* 364 and 373 are on the grid */
	v.min_h = 230, v.max_h = 230;
	int w, h;
	grid(&v, 372, 230, 0, 0, &w, &h);
	CHECK_INT(w, 372);
	CHECK_INT(h, 230);
	grid(&v, 370, 230, 0, 0, &w, &h);
	CHECK_INT(w, 370);
	/* a floor above the largest size */
	v = cells();
	v.max_w = 50;
	grid(&v, 50, 100, 87, 8, &w, &h);
	CHECK_INT(w, 50);
	CHECK_INT(h, 96);
}

/* SIZEHINTS7 */
TEST(grid_extremes_dont_overflow)
{
	struct view v = { .grid_base_w = INT32_MAX, .grid_base_h = INT32_MAX,
		.grid_inc_w = INT32_MAX, .grid_inc_h = INT32_MAX };
	int w, h;
	grid(&v, 300, 200, INT32_MAX, INT32_MAX, &w, &h);
	CHECK_INT(w, 300); /* no size on it: left alone */
	CHECK_INT(h, 200);
	grid(&v, INT32_MAX, INT32_MAX, 0, 0, &w, &h);
	CHECK_INT(w, INT32_MAX);
	CHECK_INT(h, INT32_MAX);
	v = (struct view){ .grid_base_w = VIEW_MAX_SIZE, .grid_base_h = 0,
		.grid_inc_w = VIEW_MAX_SIZE, .grid_inc_h = VIEW_MAX_SIZE };
	grid(&v, 300, 200, 0, 0, &w, &h);
	CHECK_INT(w, 300);            /* the first step is past the largest size */
	CHECK_INT(h, VIEW_MAX_SIZE);  /* and here it is that size */
	v = (struct view){ .grid_inc_w = 1, .grid_inc_h = 1 };
	v.min_w = v.min_h = VIEW_MAX_SIZE;
	grid(&v, INT32_MAX, VIEW_MAX_SIZE, INT32_MAX, 0, &w, &h);
	CHECK_INT(w, INT32_MAX); /* a floor past every size: no size of it */
	CHECK_INT(h, VIEW_MAX_SIZE);
}

/* ---- view_grid_steps ---------------------------------------------------------------- */

/* SIZEHINTS8 */
TEST(grid_steps_count_cells)
{
	struct view v = cells();
	int w = 409, h = 240;
	view_grid_steps(&v, &w, &h);
	CHECK_INT(w, 45);
	CHECK_INT(h, 13);
	w = 417, h = 257; /* a size not on it: the whole cells in it */
	view_grid_steps(&v, &w, &h);
	CHECK_INT(w, 45);
	CHECK_INT(h, 13);
	w = 4, h = 1;
	view_grid_steps(&v, &w, &h);
	CHECK_INT(w, 0);
	CHECK_INT(h, 0);
	v.grid_base_w = v.grid_base_h = 100; /* far under the base: none, not fewer */
	w = 10, h = 10;
	view_grid_steps(&v, &w, &h);
	CHECK_INT(w, 0);
	CHECK_INT(h, 0);
}

/* SIZEHINTS8 */
TEST(grid_steps_without_grid_are_pixels)
{
	struct view v = { 0 };
	int w = 409, h = 240;
	view_grid_steps(&v, &w, &h);
	CHECK_INT(w, 409);
	CHECK_INT(h, 240);
}

/* ---- view_key_steps ------------------------------------------------------------------ */

/* SIZEHINTS9 */
TEST(keys_step_by_cells)
{
	struct view v = cells();
	int dx, dy;
	view_key_steps(&v, false, &dx, &dy);
	CHECK_INT(dx, 9);
	CHECK_INT(dy, 18);
	view_key_steps(&v, true, &dx, &dy); /* Shift too: nothing finer than a cell */
	CHECK_INT(dx, 9);
	CHECK_INT(dy, 18);
	v = (struct view){ .grid_inc_h = 18 }; /* one way only */
	view_key_steps(&v, false, &dx, &dy);
	CHECK_INT(dx, 10);
	CHECK_INT(dy, 18);
	/* the first size just within VIEW_MAX_SIZE */
	v = (struct view){ .grid_base_w = VIEW_MAX_SIZE - 7, .grid_inc_w = 7 };
	view_key_steps(&v, false, &dx, &dy);
	CHECK_INT(dx, 7);
}

/* SIZEHINTS9 */
TEST(keys_step_by_pixels_without_cells)
{
	struct view v = { 0 };
	int dx, dy;
	view_key_steps(&v, false, &dx, &dy);
	CHECK_INT(dx, 10);
	CHECK_INT(dy, 10);
	view_key_steps(&v, true, &dx, &dy);
	CHECK_INT(dx, 1);
	CHECK_INT(dy, 1);
	view_key_steps(NULL, false, &dx, &dy); /* a move */
	CHECK_INT(dx, 10);
	CHECK_INT(dy, 10);
	view_key_steps(NULL, true, &dx, &dy);
	CHECK_INT(dx, 1);
	CHECK_INT(dy, 1);
	/* a grid with no size up to VIEW_MAX_SIZE */
	v = (struct view){ .grid_base_w = VIEW_MAX_SIZE - 6, .grid_inc_w = 7,
		.grid_base_h = 0, .grid_inc_h = INT32_MAX };
	view_key_steps(&v, true, &dx, &dy);
	CHECK_INT(dx, 1);
	CHECK_INT(dy, 1);
}

int main(void)
{
	RUN(size_without_hints_is_kept);
	RUN(size_never_below_one);
	RUN(size_min_and_max);
	RUN(size_max_zero_is_no_limit);
	RUN(size_extremes_dont_overflow);
	RUN(xdg_hints_taken);
	RUN(xdg_hints_capped);
	RUN(xdg_fixed);
	RUN(grid_none_keeps_the_size);
	RUN(grid_takes_the_step_below);
	RUN(grid_one_step_at_least);
	RUN(grid_floor_takes_the_step_above);
	RUN(grid_min_takes_the_step_above);
	RUN(grid_within_max);
	RUN(grid_none_within_limits_keeps_the_size);
	RUN(grid_extremes_dont_overflow);
	RUN(grid_steps_count_cells);
	RUN(grid_steps_without_grid_are_pixels);
	RUN(keys_step_by_cells);
	RUN(keys_step_by_pixels_without_cells);
	return unit_done();
}
