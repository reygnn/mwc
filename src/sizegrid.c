/*
 * sizegrid.c - mwc_size_grid_v1: the sizes a window can use, told once
 *
 * A terminal has a use only for sizes of whole cells. With xdg-shell alone it takes
 * less than a configure gives, and mwc repeats the size a window chose with later
 * configures (xdg_commit() in view.c). The client cannot tell a configure sent before
 * mwc saw its size from one sent after: nothing numbers what the client chose. Under
 * load an older size arrives last and the window ends at it.
 *
 * Here the client says once what it can use, a base and an increment each way, as
 * WM_NORMAL_HINTS does on X11, and mwc picks such a size where the size is its to
 * pick: in a resize by pointer or keyboard (process_resize() in grab.c). The client
 * takes every size as it comes and chooses none, so the last configure holds, and
 * mwc never sends it back a size it chose against a configure (xdg_commit()).
 *
 * What fills a place it was given keeps that place's size, on the grid or not:
 * maximized, fullscreen, snapped, in the layout. A tab group resized gets the shown
 * tab's grid; the tabs behind it share that size. In a resize that drags one edge,
 * the other axis keeps its size, on the grid or not. The grid is no state of the
 * surface: it holds at once, changes no size the window has, and stays across an
 * unmap and a new map.
 *
 * The protocol is mwc's own (protocols/mwc-size-grid-v1.xml).
 */
#include <stdlib.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/log.h>
#include "mwc-size-grid-v1-protocol.h"
#include "mwc.h"

struct size_grid {
	struct wl_resource *resource;
	struct wlr_xdg_toplevel *toplevel; /* NULL once it is gone: inert */
	struct wl_listener toplevel_destroy;
	struct wl_list link; /* grids */
};

static struct wl_list grids;

static void grid_set(struct size_grid *grid, int base_w, int base_h, int inc_w, int inc_h)
{
	/* No view only where none could be made: new_xdg_toplevel() then ends the
	 * client with no_memory, and libwayland reads nothing more from it. */
	struct view *view = grid->toplevel ?
		view_from_surface(grid->toplevel->base->surface) : NULL;
	if (!view)
		return;
	/* Up to INT32_MAX: sizehints.c counts in int64 and leaves sizes past
	 * VIEW_MAX_SIZE alone. */
	view->grid_base_w = base_w;
	view->grid_base_h = base_h;
	view->grid_inc_w = inc_w;
	view->grid_inc_h = inc_h;
}

/* The view goes with its toplevel, and was listening first: nothing of it is left to
 * clear here. */
static void toplevel_destroy(struct wl_listener *listener, void *data)
{
	struct size_grid *grid = wl_container_of(listener, grid, toplevel_destroy);
	wl_list_remove(&grid->toplevel_destroy.link);
	wl_list_init(&grid->toplevel_destroy.link);
	grid->toplevel = NULL;
}

static void grid_resource_destroy(struct wl_resource *resource)
{
	struct size_grid *grid = wl_resource_get_user_data(resource);
	grid_set(grid, 0, 0, 0, 0);
	wl_list_remove(&grid->toplevel_destroy.link);
	wl_list_remove(&grid->link);
	free(grid);
}

static void grid_destroy(struct wl_client *client, struct wl_resource *resource)
{
	wl_resource_destroy(resource);
}

static void grid_set_grid(struct wl_client *client, struct wl_resource *resource,
	int32_t base_w, int32_t base_h, int32_t inc_w, int32_t inc_h)
{
	if (base_w < 0 || base_h < 0 || inc_w < 1 || inc_h < 1) {
		wl_resource_post_error(resource, MWC_SIZE_GRID_V1_ERROR_INVALID_GRID,
			"a base below zero or an increment below one");
		return;
	}
	grid_set(wl_resource_get_user_data(resource), base_w, base_h, inc_w, inc_h);
}

static const struct mwc_size_grid_v1_interface grid_impl = {
	.destroy = grid_destroy,
	.set_grid = grid_set_grid,
};

static void manager_get_size_grid(struct wl_client *client, struct wl_resource *resource,
	uint32_t id, struct wl_resource *toplevel_resource)
{
	/* Never NULL: wlroots lets go of a toplevel whose object lives on only on a
	 * protocol error (its surface or xdg_wm_base gone first), and libwayland reads
	 * nothing more from that client. */
	struct wlr_xdg_toplevel *toplevel = wlr_xdg_toplevel_from_resource(toplevel_resource);
	struct size_grid *grid;
	wl_list_for_each(grid, &grids, link) {
		if (grid->toplevel == toplevel) {
			wl_resource_post_error(resource,
				MWC_SIZE_GRID_MANAGER_V1_ERROR_ALREADY_EXISTS,
				"the toplevel has a size grid object already");
			return;
		}
	}
	grid = calloc(1, sizeof(*grid));
	if (!grid) {
		wl_client_post_no_memory(client);
		return;
	}
	grid->resource = wl_resource_create(client, &mwc_size_grid_v1_interface,
		wl_resource_get_version(resource), id);
	if (!grid->resource) {
		free(grid);
		wl_client_post_no_memory(client);
		return;
	}
	grid->toplevel = toplevel;
	grid->toplevel_destroy.notify = toplevel_destroy;
	wl_signal_add(&toplevel->events.destroy, &grid->toplevel_destroy);
	wl_list_insert(&grids, &grid->link);
	wl_resource_set_implementation(grid->resource, &grid_impl, grid,
		grid_resource_destroy);
}

static void manager_destroy(struct wl_client *client, struct wl_resource *resource)
{
	wl_resource_destroy(resource);
}

static const struct mwc_size_grid_manager_v1_interface manager_impl = {
	.destroy = manager_destroy,
	.get_size_grid = manager_get_size_grid,
};

static void manager_bind(struct wl_client *client, void *data, uint32_t version,
	uint32_t id)
{
	struct wl_resource *resource = wl_resource_create(client,
		&mwc_size_grid_manager_v1_interface, version, id);
	if (!resource) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(resource, &manager_impl, NULL, NULL);
}

void size_grid_init(struct server *server)
{
	wl_list_init(&grids);
	if (!wl_global_create(server->display, &mwc_size_grid_manager_v1_interface, 1, NULL,
			manager_bind))
		wlr_log(WLR_ERROR, "no mwc_size_grid_manager_v1");
}
