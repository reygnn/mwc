/*
 * mwc - a Motif-style Wayland compositor. Shared types, tinywl's structure: one
 * server, listeners embedded in their objects, wlr_scene doing the rendering.
 */
#ifndef MWC_H
#define MWC_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <sys/types.h>
#include <cairo.h>
#include <pango/pango.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>
#include <wlr/util/edges.h>

struct wlr_layer_surface_v1;
struct wlr_surface;
struct wlr_xdg_surface;
struct wlr_xdg_toplevel;

#define MWC_SHELL_LAYERS 4 /* background, bottom, top, overlay */

#define MWC_GAP 8 /* around tiled and snapped windows: the desktop stays in reach */

#define MWC_DESKTOPS 4 /* shared by all outputs, see desktop.c */

/* ---- theme ------------------------------------------------------------ */

struct mwc_color {
	float r, g, b;
};

/* Motif's 3D colour set. */
struct mwc_shade {
	struct mwc_color bg, top, bottom, fg;
};

struct mwc_theme {
	struct mwc_shade active, inactive, menu;
	struct mwc_color select; /* armed menu item */
	struct mwc_color root;
	bool root_none;          /* a tool draws the desktop */
	/* Title text for clients with their own background; unset: by contrast. */
	struct mwc_color active_fg, inactive_fg;
	bool has_active_fg, has_inactive_fg;
	char *font;              /* Pango name */
	int border;              /* with resize handles: Mwm*resizeBorderWidth */
	int thin_border;         /* without: Mwm*frameBorderWidth */
	int title_height;
	int menu_item_height;
	int bevel;
};

extern struct mwc_theme theme;

void theme_init(void); /* after config_load() */
struct mwc_shade shade_from(struct mwc_color bg, struct mwc_color fg);
struct mwc_color color_mix(struct mwc_color a, struct mwc_color b, float f);
struct mwc_color color_contrast(struct mwc_color bg);
void set_source(cairo_t *cr, struct mwc_color c);
void draw_bevel(cairo_t *cr, double x, double y, double w, double h,
	int thickness, const struct mwc_shade *s, bool in);
void draw_groove_h(cairo_t *cr, double x, double y, double w,
	const struct mwc_shade *s);
void draw_groove_v(cairo_t *cr, double x, double y, double h,
	const struct mwc_shade *s);
void text_extent(const char *font, const char *text, int *w, int *h);
/* Cached per name; not to be freed. */
const PangoFontDescription *font_description(const char *font);

/* ---- cairo-backed wlr_buffer --------------------------------------------- */

struct cairo_buffer {
	struct wlr_buffer base;
	cairo_surface_t *surface;
	cairo_t *cr;
};

struct cairo_buffer *cairo_buffer_create(int width, int height);
/* The scene keeps it while shown. */
void cairo_buffer_drop(struct cairo_buffer *buf);
#define TOAST_FONT "Sans Bold 14"
#define TOAST_PAD 12
/* The text TOAST_PAD in from each side; NULL for no text. */
struct cairo_buffer *draw_toast(const char *text);
/* Top, bottom, left, right of a w x h ring, th and tw thick, corners top and bottom. */
void ring_strips(struct wlr_box out[4], int w, int h, int th, int tw);
/* Paints draw's w x h ring into the four nodes (NULL skipped), an empty strip blank. */
void ring_render(struct wlr_scene_buffer *node[4], int w, int h, int th, int tw,
	void (*draw)(cairo_t *cr, int w, int h, void *data), void *data);

/* ---- throttle, in main.c ------------------------------------------------- */

/* For work a client or a fast mouse could ask for faster than it is worth doing:
 * the first call runs at once, then at most one per ms, the last one asked for. */
struct throttle {
	int ms;
	void (*run)(void *data);
	void *data;
	struct wl_event_source *timer;
	bool resting, due;
};
void throttle_call(struct throttle *t, struct wl_event_loop *loop);
/* Drops a call that waits, and the timer. */
void throttle_cancel(struct throttle *t);

/* ---- views -------------------------------------------------------------- */

/* After mwm's clientDecoration: what a frame may lack. It always has a title, the menu
 * button and a border. */
enum {
	DECOR_RESIZEH = 1 << 0,
	DECOR_MINIMIZE = 1 << 1,
	DECOR_MAXIMIZE = 1 << 2,
	DECOR_ALL = 0x7,
};

/* After mwm's clientFunctions: what a window may be denied. Closing never is. */
enum {
	FUNC_RESIZE = 1 << 0,
	FUNC_MOVE = 1 << 1,
	FUNC_MINIMIZE = 1 << 2,
	FUNC_MAXIMIZE = 1 << 3,
	FUNC_ALL = 0xf,
};

enum window_type {
	WT_NORMAL,
	WT_DIALOG,
};

/* SNAP_MAXIMIZE is only a target: the window ends up SNAP_NONE and maximized. */
enum snap {
	SNAP_NONE,
	SNAP_LEFT,
	SNAP_RIGHT,
	SNAP_TOP_LEFT,
	SNAP_TOP_RIGHT,
	SNAP_BOTTOM_LEFT,
	SNAP_BOTTOM_RIGHT,
	SNAP_MAXIMIZE,
};

enum snap_dir {
	SNAP_DIR_LEFT,
	SNAP_DIR_RIGHT,
	SNAP_DIR_UP,
	SNAP_DIR_DOWN,
};

enum frame_part {
	PART_NONE = 0,
	PART_CLIENT,
	PART_TITLE,
	PART_TAB,   /* see frame_tab_at() */
	PART_MENU_BUTTON,
	PART_MINIMIZE_BUTTON,
	PART_MAXIMIZE_BUTTON,
	PART_RESIZE,
};

struct tab_group {
	struct wl_list members; /* view.tab_link, in tab order */
	struct view *shown;
	bool busy;              /* switching */
	int first_visible;      /* more than fit the title bar, see frame.c */
	unsigned id;            /* for the tests */
};

struct view {
	struct wl_list link; /* server.views, front to back */
	unsigned id;         /* for the tests */
	struct server *server;
	struct wlr_xdg_toplevel *xdg_toplevel;

	struct wlr_scene_tree *tree;         /* frame and client */
	struct wlr_scene_tree *content_tree; /* the client's surfaces */
	/* Top (with the title bar), bottom, left, right: not one buffer the client
	 * mostly covers. */
	struct wlr_scene_buffer *frame_nodes[4];
	/* Behind the client: shows through transparency, takes clicks outside its input
	 * region. */
	struct wlr_scene_rect *frame_fill;
	struct wlr_scene_rect *backdrop; /* black behind a fullscreen window (xdg-shell) */
	int drawn_w, drawn_h;  /* at the last frame_render() */
	char *known_title;     /* the last one seen, forgotten at unmap, to skip repeats */
	struct throttle title_redraw;
	int title_draws;       /* for the tests, */
	size_t title_drawn_len; /* and the length of the title the strip shows */
	char *known_app_id;    /* the one mwmrc's rules were last applied for */
	struct wlr_scene_buffer *icon_node;

	/* x, y: the frame's top left in the layout; width, height: the client's. */
	int x, y, width, height;
	bool mapped;
	bool placed;    /* by a state asked for before mapping: no cascading */
	bool ssd;
	enum window_type wtype;
	unsigned decor, funcs; /* see view_update_properties() */
	unsigned base_funcs;   /* before tiling takes some away */
	uint32_t wm_caps;      /* last sent, see xdg_publish_caps() */
	int min_w, min_h, max_w, max_h; /* 0: no limit */
	/* The sizes it can use, see sizegrid.c: base + n * inc; an inc of 0: any. */
	int grid_base_w, grid_base_h, grid_inc_w, grid_inc_h;
	bool hidden_with_parent; /* a dialog of a minimized window */
	struct tab_group *group; /* NULL: alone */
	struct wl_list tab_link; /* tab_group.members */
	bool tab_hidden;
	int desktop;             /* 0-based */
	bool off_desktop;
	bool attention;          /* see desktop_attention() */
	bool all_desktops;       /* Mwm*NAME*allDesktops, read at map */
	bool sticky;             /* "On All Desktops" */
	int dock_order;          /* Mwm*NAME*dock: its mwmrc line; -1: not docked */
	int tab_own_w, tab_own_h; /* before joining; 0: its own choice */
	void *deco;              /* xdg-decoration, or NULL */
	bool activated;
	bool maximized;
	bool minimized;
	bool fullscreen;
	enum snap snap;
	/* Tiling, see tile.c. */
	bool tiled;
	bool tile_main;
	bool shaded;      /* rolled up in the stack */
	bool auto_shaded; /* by the layout, for lack of room */
	bool tile_back;   /* back into the layout after fullscreen */
	bool tile_nofit;  /* this round: too big for its cell */
	bool no_tile;     /* DoNotTile, or not in TileOnly */
	long tile_seq;    /* lowest: the main window */
	struct wlr_box tile; /* the frame's cell */
	struct mwc_shade shade_active, shade_inactive;
	struct wlr_box saved;  /* before maximize, snap, fullscreen */
	double fit_px, fit_py; /* on the output its state fills */
	struct output *fit_output; /* that output, while it exists */
	/* Edges kept until the client has acked its new size. */
	uint32_t anchor_edges;
	int anchor_right, anchor_bottom;
	uint32_t anchor_serial;
	/* Right and/or bottom, from a geometry entry: kept as it resizes itself, until
	 * moved, resized or grouped. */
	uint32_t gravity_edges;
	int gravity_extra_w, gravity_extra_h; /* the frame's size then */
	int requested_w, requested_h; /* the size last sent */
	int icon_x, icon_y;
	bool icon_placed;
	long icon_seq;   /* order of becoming an icon */
	/* Its place in server.views, higher in front: the icon box's place in Alt+Tab
	 * goes by it. Set wherever the list is reordered. */
	long raise_seq;

	enum frame_part pressed; /* held down */
	bool pressed_inside;

	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
	struct wl_listener request_move;
	struct wl_listener request_resize;
	struct wl_listener request_maximize;
	struct wl_listener request_minimize;
	struct wl_listener request_fullscreen;
	struct wl_listener request_show_window_menu;
	struct wl_listener set_title;
	struct wl_listener set_app_id;
	struct wl_listener set_parent;
};

/* Not counting another desktop: what restoring undoes. */
static inline bool view_hidden_by_state(const struct view *view)
{
	return view->minimized || view->hidden_with_parent || view->tab_hidden;
}

static inline bool view_docked(const struct view *view)
{
	return view->dock_order >= 0;
}

static inline bool view_hidden(const struct view *view)
{
	return view_hidden_by_state(view) || view->off_desktop;
}

/* Fullscreen windows lose their frame for the duration. */
static inline bool view_decorated(const struct view *view)
{
	return view->ssd && !view->fullscreen;
}

/* What decides its size and place: the uppermost of what applies. Under the last two
 * the floating state, snap or maximized, is kept for later; see placement.c. */
enum placement {
	PLACE_FREE,       /* its own size, where the user or the cascade put it */
	PLACE_SNAPPED,    /* a half or quarter of its output's usable area */
	PLACE_MAXIMIZED,
	PLACE_TILED,      /* a cell of the layout */
	PLACE_FULLSCREEN,
};

static inline enum placement view_placement(const struct view *view)
{
	if (view->fullscreen)
		return PLACE_FULLSCREEN;
	if (view->tiled)
		return PLACE_TILED;
	if (view->maximized)
		return PLACE_MAXIMIZED;
	return view->snap != SNAP_NONE ? PLACE_SNAPPED : PLACE_FREE;
}

/* Fills a part of its output's usable area, and again whenever that changes. */
static inline bool view_fills_area(const struct view *view)
{
	enum placement p = view_placement(view);
	return p == PLACE_SNAPPED || p == PLACE_MAXIMIZED;
}

/* ---- menus -------------------------------------------------------------- */

enum menu_action {
	ACT_NONE,
	ACT_RESTORE,
	ACT_MOVE,
	ACT_SIZE,
	ACT_MINIMIZE,
	ACT_MAXIMIZE,
	ACT_TOGGLE_MAXIMIZE,
	ACT_LOWER,
	ACT_CLOSE,
	ACT_NEW_WINDOW,
	ACT_TAB_JOIN,
	ACT_TAB_NEXT,
	ACT_TAB_PREVIOUS,
	ACT_TAB_DETACH,
	ACT_SHUFFLE_UP,
	ACT_SHUFFLE_DOWN,
	ACT_TOGGLE_TILING,
	ACT_RAISE_TILED,
	ACT_LOWER_TILED,
	ACT_TOGGLE_STICKY,
	ACT_TO_DESKTOP, /* + n: to desktop n */
	ACT_TO_DESKTOP_LAST = ACT_TO_DESKTOP + MWC_DESKTOPS - 1,
	ACT_RUN,
	ACT_RELOAD,
	ACT_QUIT,
};

struct menu_item {
	const char *label;     /* NULL: separator */
	char mnemonic;         /* 0: none */
	const char *accel;
	enum menu_action action;
	bool sensitive;
	const char *command;   /* ACT_RUN; config.c owns it */
};

#define MENU_MAX_ITEMS 32

struct menu {
	bool open;
	const char *title;
	struct menu_item items[MENU_MAX_ITEMS];
	int n_items;
	int armed;              /* -1: none */
	struct view *target;    /* window menu */
	struct wlr_scene_tree *tree;
	struct wlr_scene_buffer *body; /* drawn once a menu */
	struct wlr_scene_buffer *highlight; /* moved to the armed item */
	int renders;            /* for the tests */
	int x, y, width, height;
	int item_y[MENU_MAX_ITEMS], item_h[MENU_MAX_ITEMS];
	uint32_t opened_msec;
	bool from_button;      /* the frame's menu button */
	double open_x, open_y;
};

/* ---- the pointer's grab --------------------------------------------------- */

enum cursor_mode {
	CURSOR_PASSTHROUGH,
	CURSOR_MOVE,
	CURSOR_RESIZE,
	CURSOR_BUTTON, /* a frame or icon box button held down */
	CURSOR_MENU,
};

/* What the pointer is doing other than pointing: a window moved or resized, a button
 * of a frame or the icon box held down, the menu. grab.c alone writes it. */
struct grab {
	enum cursor_mode mode;
	struct view *view;     /* NULL: none, or the icon box's button */
	double x, y;           /* the pointer in the frame, from the edge dragged */
	struct wlr_box geobox; /* the frame as the grab began */
	uint32_t edges;        /* of a resize */
	bool until_click;      /* from the menu or keyboard */
	uint32_t button;       /* the press: its release ends a drag */
	int tab;               /* shown unless this becomes a drag */
	struct view *take;     /* the one window a drag takes along */
	struct view *drop;     /* the window it would join */
	bool outline;
	bool detached;         /* past the drag threshold */
	bool changed;
	bool detaching;        /* the grab is freeing the window */
	double px, py;         /* the pointer as the grab began */
	struct wlr_box orig;   /* for Escape */
	bool orig_maximized;
	enum snap orig_snap;
	enum snap zone;
	struct wlr_box target;
	bool resize_waiting;   /* opaque: not sent, the client is busy */
};

/* ---- server ------------------------------------------------------------- */

struct server {
	struct wl_display *display;
	struct wl_event_loop *event_loop;
	struct wlr_backend *backend;
	struct wlr_session *session;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_compositor *compositor;
	struct wlr_scene *scene;
	struct wlr_scene_output_layout *scene_layout;

	/* Bottom to top. */
	struct wlr_scene_tree *layer_bg;
	struct wlr_scene_tree *layer_shell[MWC_SHELL_LAYERS]; /* see scene_init() */
	struct wlr_scene_tree *layer_icons;
	struct wlr_scene_tree *layer_views;
	struct wlr_scene_tree *layer_fullscreen; /* when focused */
	struct wlr_scene_tree *layer_menu;
	struct wlr_scene_tree *layer_feedback; /* outline, move/size box */
	struct wlr_scene_tree *layer_drag;

	struct wl_listener new_layer_surface;
	struct wlr_layer_surface_v1 *focused_layer;   /* has the keyboard */
	struct wlr_layer_surface_v1 *exclusive_layer; /* insists on it */

	struct wlr_xdg_shell *xdg_shell;
	struct wl_listener new_xdg_toplevel;
	struct wl_listener new_xdg_popup;
	struct wl_listener new_xdg_decoration;
	struct wl_listener new_server_decoration;
	struct wlr_server_decoration_manager *kde_decorations;
	struct wl_list views;

	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *cursor_mgr;
	struct wl_listener cursor_motion;
	struct wl_listener cursor_motion_absolute;
	struct wl_listener cursor_button;
	struct wl_listener cursor_axis;
	struct wl_listener cursor_frame;
	const char *cursor_name;

	struct wlr_seat *seat;
	struct wl_listener new_input;
	struct wl_listener request_cursor;
	struct wlr_surface *client_cursor; /* the last one a client set, for the tests */
	/* Or the cursor-shape-v1 name, till mwc or the client sets another; for the tests. */
	const char *client_shape;
	struct wl_listener request_set_shape;
	struct wl_listener client_cursor_destroy;
	struct wl_listener request_set_selection;
	struct wl_listener request_set_primary_selection;
	struct wl_listener request_start_drag;
	struct wl_listener start_drag;
	struct wl_listener keyboard_grab_end;
	bool refocus_after_grab; /* held back by a keyboard grab */
	struct wl_event_source *pointer_refresh; /* see input_pointer_changed_soon() */
	/* Down in a client, not yet up: its implicit grab. */
	uint32_t forwarded_buttons[16];
	int n_forwarded;
	double grab_surface_x, grab_surface_y; /* that surface's origin */
	struct wl_list keyboards;

	struct grab grab;
	int tab_wheel;         /* fractions of a wheel step */
	int icon_wheel;

	uint32_t last_click_msec;
	struct view *last_click_view;
	enum frame_part last_click_part;

	struct menu menu;

	struct wlr_output_layout *output_layout;
	struct wl_list outputs;
	/* Their boxes at the last layout change, to tell a real one (the first eight). */
	struct wlr_box layout_boxes[8];
	int layout_count;
	struct wl_listener new_output;
	struct wl_listener layout_change;

	int cascade;
	long raise_hi, raise_lo; /* for raise_seq */
	bool tiling;
	int desktop;     /* current */
	long tile_front; /* the newest window's tile_seq */
	const char *terminal;
	struct wlr_idle_notifier_v1 *idle_notifier;
	struct wlr_idle_inhibit_manager_v1 *idle_inhibit;
	struct wl_listener new_idle_inhibitor;
	struct wl_listener activation_new_token;
	struct wl_listener activation_request;
	struct wl_listener output_power_set_mode;
	uint32_t dark_since; /* now_msec() of the last switch off */
	bool wake_failed;    /* since then */
	uint32_t wake_button; /* the button that woke them, while held; 0: none */
	struct wlr_output_manager_v1 *output_manager; /* NULL unless outputManagement */
	struct wl_listener output_manager_apply;
	struct wl_listener output_manager_test;
	struct wl_event_source *output_manager_idle; /* an update is due */
	/* output_manager_configure(): one layout change at the end, not per output. */
	bool layout_batch, layout_dirty;
	char *wallpaper; /* a readable PNG, or NULL */
	/* The file as it was when read: a reload reads only a changed one. */
	struct wallpaper_file {
		dev_t dev;
		ino_t ino;
		off_t size;
		struct timespec mtime, ctime; /* ctime: also made unreadable */
	} wallpaper_file;
	int wallpaper_decodes; /* for the tests */
};

struct output {
	struct wl_list link;
	struct server *server;
	struct wlr_output *wlr_output;
	struct wl_list layers[MWC_SHELL_LAYERS]; /* layer_surface.link */
	struct wlr_box usable; /* what panels leave free */
	struct wlr_box open;   /* usable, but with the dock's strip */
	struct wlr_box dock;   /* the dock's box here, empty without one */
	struct throttle arrange; /* see layer_arrange_soon() */
	struct wlr_scene_rect *background;
	struct wlr_scene_buffer *wallpaper; /* NULL: none */
	int wallpaper_w, wallpaper_h;       /* rendered for */
	/* Set by a wlr-output-management client; kept while mwmrc still says
	 * managed_rc about this output. NULL: mwmrc rules. */
	char *managed_rc;
	struct wlr_output_head_v1_state managed;
	/* dark: off through wlr-output-power, clients of output management still see it
	 * on. client_off: such a client wants it off; only such a client turns it on. */
	bool dark, client_off;
	struct wlr_box off_box; /* where a client_off output comes back */
	/* Scratch for output_manager_configure(). */
	struct wlr_box box_before;
	bool named;
	struct wl_listener frame;
	struct wl_listener request_state;
	struct wl_listener commit;
	struct wl_listener destroy;
};

/* ---- view.c ------------------------------------------------------------- */

void xdg_init(struct server *server);
void xdg_fini(struct server *server);
/* In base->data for as long as the tree lives: a surface can outlast its role. */
void xdg_surface_set_tree(struct wlr_xdg_surface *base, struct wlr_scene_tree *tree);
void view_focus(struct view *view);
/* In place of a window that went away: an on-demand layer surface keeps the keys. */
void view_focus_instead(struct view *v);
void view_set_position(struct view *view, int x, int y);
void view_set_geometry(struct view *view, int x, int y, int w, int h);
void view_close(struct view *view);
void view_lower(struct view *view);
void view_minimize(struct view *view);
void view_restore(struct view *view);
void view_frame_changed(struct view *view);
void view_theme_changed(struct view *view);
const char *view_title(struct view *view);
const char *view_app_id(struct view *view);
/* Since the last call. */
bool view_app_id_changed(struct view *view);
struct wlr_surface *view_surface(struct view *view);
void view_cycle(struct server *server, bool backwards);
void view_send_size(struct view *view, int w, int h);
void view_set_activated(struct view *view, bool activated);
struct view *view_at(struct server *server, double lx, double ly,
	struct wlr_surface **surface, double *sx, double *sy,
	enum frame_part *part, uint32_t *edges, bool *on_icon);
void view_focus_next(struct view *except);
void view_focus_top(struct server *server);
/* The same, but an on-demand layer surface keeps the keyboard, as for a window gone. */
void view_focus_top_instead(struct server *server);
struct view *view_focused(struct server *server);
/* Without its dialogs. */
void view_raise_one(struct view *view);
/* With its dialogs above it. */
void view_raise(struct view *view);
void views_update_layers(struct server *server);
/* Free windows the dock on output now covers move out of its strip. */
void views_clear_dock(struct output *output);
/* wm_capabilities from funcs, sent on a change. */
void xdg_publish_caps(struct view *view);
/* The managed window a surface, a subsurface or a popup belongs to, or NULL. */
struct view *view_from_surface(struct wlr_surface *surface);
/* Nothing else follows from it. */
void view_show(struct view *view, bool show);
void view_show_content(struct view *view);
/* The client's surfaces inside the frame, after either changed; a fullscreen window's
 * black behind it. */
void view_update_content_pos(struct view *view);
void view_place(struct view *view);

/* ---- placement.c -------------------------------------------------------- */

void view_set_maximized(struct view *view, bool maximized);
void view_set_fullscreen(struct view *view, bool fullscreen);
/* asked_output: on the output the client named with its request, if any. */
void view_fullscreen_at(struct view *view, bool fullscreen, bool asked_output);
/* On the output at px, py. SNAP_NONE: the geometry from before. */
void view_snap(struct view *view, enum snap s, double px, double py);
void view_snap_back_to(struct view *view, enum snap s, double px, double py,
	struct wlr_box back);
void view_unsnap_in_place(struct view *view, struct wlr_box now);
/* The size it goes back to when it leaves its state. */
void view_remember_size(struct view *view, int w, int h);
/* apply: back to its floating geometry or state. */
void view_set_tiled(struct view *view, bool on, bool apply);
void view_apply_tile(struct view *view);
/* Out of the layout with nothing applied: a tab's place is its group's. */
void view_drop_tiled(struct view *view);
/* The same for a window unmapped, which has nothing to come back into the layout for;
 * view_reset_state() ends its floating state and fullscreen once the others closed up. */
void view_untile_unmapped(struct view *view);
void view_reset_state(struct view *view);
void view_hand_over_place(struct view *to, struct view *from);
void view_send_first_state(struct view *view);
/* What the client is told of its state: tiled edges, maximized. */
void view_publish_state(struct view *view);
void view_refit(struct view *view);
void view_refit_at(struct view *view, double px, double py);
void views_usable_area_changed(struct server *server);
/* Only the dock's box changed: snapped windows refit. */
void views_refit_snapped(struct server *server);
void views_layout_changed(struct server *server);
void views_output_gone(struct output *output);

/* ---- sizehints.c -------------------------------------------------------- */

/* Largest window size; beyond it frame sizes and placement overflow. */
#define VIEW_MAX_SIZE (1 << 20)

void read_xdg_size_hints(struct view *view);
bool view_fixed(struct view *view);
void view_apply_size_hints(struct view *view, int *w, int *h);
/* A size onto its grid within its limits and the floor, see SIZEHINTS4 to 7. */
void view_apply_size_grid(struct view *view, int *w, int *h, int floor_w, int floor_h);
/* w, h in the grid's steps, or as they are without one: what a resize shows. */
void view_grid_steps(struct view *view, int *w, int *h);
/* How far an arrow key moves the pointer; view: the one resized, or NULL. */
void view_key_steps(struct view *view, bool fine, int *dx, int *dy);

/* ---- hints.c ------------------------------------------------------------ */

/* Type and size limits from the client; decor and funcs from them. */
void view_update_properties(struct view *view);
void view_update_decorations(struct view *view);
struct view *view_parent(struct view *view);
bool view_is_transient_of(struct view *view, struct view *ancestor);
struct view *view_transient_root(struct view *view);
bool view_focusable(struct view *view);

/* ---- output.c ----------------------------------------------------------- */

/* Power, management, the layout and new outputs; before input_init(). */
void outputs_init(struct server *server);
/* The layout's changes; after input_init(), whose cursor has to hear of them first. */
void outputs_watch_layout(struct server *server);
void outputs_fini(struct server *server);
/* The output there, or else the first; NULL when there are none. */
struct output *output_at(struct server *server, double lx, double ly);
/* False once a client switched it off. */
bool output_in_layout(struct output *output);
/* The oldest in the layout; NULL if clients switched all off. */
struct output *output_first(struct server *server);
struct wlr_box output_usable_area(struct server *server, double lx, double ly);
/* Whether b reaches into the dock on o. */
bool output_dock_in_the_way(struct output *o, struct wlr_box b);
struct wlr_box output_full_area(struct server *server, double lx, double ly);
void outputs_config_changed(struct server *server);
/* Input: switches the monitors that are off through wlr-output-power back on, but only
 * when no monitor is on; true if it did. Once per dark spell if that fails. */
bool outputs_wake(struct server *server);

/* ---- main.c ------------------------------------------------------------- */

bool in_path(const char *prog);
const char *terminal_command(struct server *server);
/* The clock input events are stamped with, in ms. */
uint32_t now_msec(void);

/* ---- frame.c ------------------------------------------------------------ */

int frame_border(struct view *view);
int frame_thin_border(void); /* the icon box's and the dock's */
int frame_title(struct view *view);
int frame_top(struct view *view);
int frame_extra_w(struct view *view);
int frame_extra_h(struct view *view);
/* For a window opened at the pointer. */
void frame_title_center(struct view *view, int *x, int *y);
int frame_height(struct view *view);
void frame_render(struct view *view);
/* The top strip only, if the size is the same. */
void frame_render_title(struct view *view);
enum frame_part frame_hit(struct view *view, int fx, int fy, uint32_t *edges);
/* -1: none. */
int frame_tab_at(struct view *view, int fx);
void icon_render(struct view *view);
void icons_arrange(struct server *server);
/* The current desktop's, by icon_seq; NULL with *n = 0 for none. Caller frees. */
struct view **icons_in_order(struct server *server, int *n);
void draw_text(cairo_t *cr, const char *text, const char *font,
	struct mwc_color color, double x, double y, double w, double h,
	bool center);
/* toggled: the maximize glyph sunken. */
void draw_title_button(cairo_t *cr, enum frame_part part, int x, int y, int size,
	const struct mwc_shade *s, bool down, bool toggled);
#define ICON_W 72
#define ICON_H 72
#define ICON_MARGIN 8 /* from the usable area's edges */
int icon_gap(void); /* 0 with "tight" */

/* ---- tabs.c ------------------------------------------------------------- */

bool tabs_fit_together(struct view *view, struct view *target);
/* What Super+G joins, or NULL. */
struct view *tabs_previous(struct view *view);
struct view *tabs_nth(struct view *view, int n); /* or NULL */
/* view takes target's place, shown, in its group. */
bool tabs_join(struct view *view, struct view *target);
void tabs_detach(struct view *view);
/* As the program's doing: it takes no keys it hadn't. */
void tabs_leave(struct view *view);
void tabs_show(struct view *view);
/* Also out of an icon or fullscreen. */
void tabs_bring(struct view *view);
void tabs_step(struct view *view, bool forward);
void tabs_show_nth(struct view *view, int n);
/* Unmapping: the next takes over without its help. */
void tabs_view_gone(struct view *view);
void tabs_view_changed(struct view *view);
/* The others take the shown one's size, so a switch needn't wait. */
void tabs_sync_sizes(struct view *view);
void tabs_after_restore(struct view *view);
int tabs_index(struct view *view); /* -1: alone */
/* The size it leaves its group with. */
void tabs_own_size(struct view *view, int *w, int *h);

/* ---- menu.c ------------------------------------------------------------- */

void menu_open_window(struct server *server, struct view *view, int x, int y);
void menu_open_root(struct server *server, int x, int y);
void menu_close(struct server *server);
void menu_motion(struct server *server, double lx, double ly);
/* True when the menu took it. */
bool menu_button(struct server *server, double lx, double ly, bool pressed,
	uint32_t time_msec);
bool menu_key(struct server *server, uint32_t keysym);
void run_action(struct server *server, enum menu_action action,
	struct view *view);

/* ---- grab.c ------------------------------------------------------------- */

void grab_init(struct server *server);
/* A move or resize, if the window can be: from a press, or until_click from the menu
 * or the keyboard. */
void view_begin_interactive(struct view *view, enum cursor_mode mode,
	uint32_t edges, bool until_click);
/* Free size again under the pointer, the grab point in proportion. */
void view_drag_free(struct view *view);
/* A press: the button whose release ends what it starts. */
void grab_pressed(struct server *server, uint32_t button);
/* The move just begun takes only this window along, out of its group. */
void grab_take_one(struct server *server, struct view *take);
/* The move just begun shows this tab if it stays a click. */
void grab_click_shows_tab(struct server *server, int tab);
/* The pointer moved during a move or resize. */
void grab_motion(struct server *server);
/* The window stays where the move or resize brought it. */
void grab_end(struct server *server);
/* Escape: back to where it was, including out of a maximized state. */
void grab_cancel(struct server *server);
/* A button of view's frame is held down; no view: one of the icon box's. */
void grab_hold_button(struct server *server, struct view *view);
void grab_release_button(struct server *server);
/* The menu has the pointer, or gives it back. */
void grab_menu(struct server *server, bool on);
/* Opaque resize: the size held back while the client was busy goes out. */
void grab_resize_caught_up(struct view *view);
/* No more configures for a window going away: its surface may be half gone. */
void grab_forget(struct server *server);
/* Its state changes under a move or resize: the grab ends, the window stays. */
void grab_give_way(struct view *view);

/* ---- input.c ------------------------------------------------------------ */

void input_init(struct server *server);
void input_fini(struct server *server);
void input_config_changed(struct server *server);
/* Clients type and click as the user: wayrdp, the tests. */
void input_virtual_init(struct server *server);
void input_virtual_fini(void);
void cursor_set_name(struct server *server, const char *name);
/* What is under it changed without motion. */
void input_pointer_changed(struct server *server);
/* The same once wlroots is through: a surface going may still be in the scene. */
void input_pointer_changed_soon(struct server *server);
/* Over it or its subsurfaces. */
bool input_pointer_on(struct server *server, struct wlr_surface *surface);
/* Without the keys mwc kept. */
void input_keyboard_enter(struct server *server, struct wlr_surface *surface);
/* A client's menu holds the keyboard wherever the focus goes. Not during a drag. */
void input_end_client_grab(struct server *server);

/* ---- keys.c ------------------------------------------------------------- */

enum key_action {
	KEY_NONE,        /* not mwc's: the client's key */
	KEY_SWITCH_VT,   /* arg: 1 to 12 */
	KEY_QUIT,
	KEY_TERMINAL,
	KEY_SCREEN_SAVER,
	KEY_MONITORS_OFF,
	KEY_SCREENSHOT,  /* arg: KEY_SHOT_* */
	KEY_TAB_JOIN,
	KEY_TAB_DETACH,
	KEY_TAB_NEXT,
	KEY_TAB_PREVIOUS,
	KEY_TAB_NTH,     /* arg: from 0 */
	KEY_TILE_TOGGLE,
	KEY_SNAP,        /* arg: enum snap_dir */
	KEY_EDGE,        /* arg: enum snap_dir */
	KEY_WINDOW_MENU,
	KEY_CYCLE,
	KEY_CYCLE_BACK,
	KEY_MENU_ACTION, /* arg: enum menu_action, as chosen from the window menu */
	KEY_FULLSCREEN,
};

#define KEY_SHOT_FILE 1  /* to a file, not the clipboard */
#define KEY_SHOT_WHOLE 2 /* the screen, not a rectangle */

struct key_command {
	enum key_action action;
	int arg;
	bool always; /* also under a menu, a grab or an exclusive layer surface */
};

/* What keysym sym means with these WLR_MODIFIER_*; has_view, in_group: whether a window
 * has the focus, and is in a tab group. */
struct key_command keys_lookup(uint32_t mods, uint32_t sym, bool has_view, bool in_group);

/* ---- spawn.c ------------------------------------------------------------ */

void spawn_init(struct server *server);
void spawn(const char *cmd);
/* No shell, no quoting. */
void spawn_file(const char *path);
/* The watchers of programs started in the last second. */
void spawn_fini(void);
/* For the tests: watchers waiting; started, how many there were. */
int spawn_watching(int *started);

/* ---- number.c ----------------------------------------------------------- */

/* The digits at s, a '-' first if negative: past them, or NULL if there are none. */
const char *number_whole(const char *s, bool negative, long *out);
/* Digits, a '.' and digits optional: past them, or NULL. */
const char *number_decimal(const char *s, double *out);
/* All of s one whole number from min to max; '-' only if min < 0. */
bool number_setting(const char *s, long min, long max, long *out);

/* ---- tilelayout.c ------------------------------------------------------- */

#define TILE_MAIN_MIN 10
#define TILE_MAIN_MAX 90

/* A window as the layout sees it: what it needs, and the cell it gets. */
struct tile_window {
	int min_w, min_h; /* its smallest frame */
	int shaded_h;     /* its frame rolled up */
	bool can_shade, focused;
	bool shaded, auto_shaded; /* in and out: kept from round to round */
	struct wlr_box cell;      /* out */
	bool main;                /* out */
};

/* "60" or "60%" from TILE_MAIN_MIN to _MAX, else -1 and said; name is for the log. */
int tile_parse_pct(const char *name, const char *s);
struct config_placement; /* config.c */
/* a without the strip along the edge icons pile up from, up to the innermost. */
struct wlr_box tile_area(struct wlr_box a, const struct config_placement *p,
	const struct wlr_box *icons, int n);
/* Cells for w[0..n), main window first: the index of one that fits nowhere, or -1;
 * *overflow: the stack is too short even with all of it rolled up. */
int tile_plan(struct tile_window *w, int n, struct wlr_box a, int main_pct,
	bool *overflow);

/* ---- tile.c ------------------------------------------------------------- */

void tile_init(struct server *server);
void tile_config_changed(struct server *server);
void tile_toggle(struct server *server);
void tile_arrange(struct server *server);
/* For the tests: how often the layout was worked out. */
int tile_rounds(void);
/* What the layout fills: the first output's usable area, less the icons' strip. */
struct wlr_box tile_layout_area(struct server *server);
bool tile_can_shade(struct view *view);
bool tile_has_stack(struct server *server);
/* Main window: into the stack. Stack window: roll up or down. */
void tile_iconify(struct view *view);
/* A stack window becomes the main one. */
void tile_promote(struct view *view);
void tile_unshade(struct view *view);
/* 1: tiled on top, 0: floating on top, -1: not both kinds. */
int tile_stacking(struct server *server);
/* All tiled windows above or below all floating ones. */
void tile_stack(struct server *server, bool raise);

/* ---- snaprules.c -------------------------------------------------------- */

/* What Super+arrow does: snap to `to`, minimize, or neither. */
struct snap_move {
	bool snap, minimize;
	enum snap to;
};

struct wlr_box snap_rect(enum snap s, struct wlr_box area);
/* What snap_rect() divides for s on o: with the dock's strip beside the dock. */
struct wlr_box snap_area_on(const struct output *o, bool horizontal_dock, enum snap s);
const char *snap_name(enum snap s);
/* The zone at (px, py) on an output of box m, for a window with these funcs. */
enum snap snap_zone(struct wlr_box m, int funcs, bool fullscreen, double px, double py);
struct snap_move snap_next(enum snap cur, bool maximized, int funcs, enum snap_dir dir);
/* Where frame f goes, pushed to that edge of o's area (no o: of usable). */
struct wlr_box snap_edge_place(const struct output *o, struct wlr_box usable,
	enum snap_dir dir, struct wlr_box f);

/* ---- snap.c ------------------------------------------------------------- */

/* snap_area_on() for the output at (px, py). */
struct wlr_box snap_area(struct server *server, enum snap s, double px, double py);
enum snap snap_zone_at(struct view *view, double px, double py);
void snap_preview(struct view *view, enum snap s, double px, double py);
void snap_preview_box(struct view *view, struct wlr_box box);
/* point_accepts_input for buffers the pointer goes through. */
bool scene_buffer_no_input(struct wlr_scene_buffer *buffer, double *sx, double *sy);
void snap_preview_hide(void);
bool snap_preview_get(struct wlr_box *box); /* false while hidden */
void snap_step(struct view *view, enum snap_dir dir);
void view_move_to_edge(struct view *view, enum snap_dir dir);

/* ---- outline.c ---------------------------------------------------------- */

bool outline_wanted(void);
void outline_show(struct view *view, struct wlr_box frame_box);
void outline_hide(void);
bool outline_get(struct wlr_box *box); /* false while hidden */
void feedback_show(struct server *server, const char *text, double lx, double ly);
void feedback_hide(void);
/* "" while hidden; draws: how often it was drawn. */
const char *feedback_get(struct wlr_box *box, int *draws);

/* ---- toast.c ------------------------------------------------------------ */

/* The desktop's: replaces the one showing; for ms. */
void toast_show(struct server *server, const char *text, int ms);
/* One more below it, for ms; the same text showing only starts its time anew. */
void toast_error(struct server *server, const char *text, int ms);
void toast_hide(void);
void toast_fini(void);
/* The desktop's, "" while hidden; n: how many toasts were shown. */
const char *toast_get(struct wlr_box *box, int *n);
/* The ith error showing, from 0, the oldest; NULL past the last. */
const char *toast_error_get(int i, struct wlr_box *box);

/* ---- layer.c ------------------------------------------------------------ */

void layer_init(struct server *server);
void layer_fini(struct server *server);
void layer_arrange(struct output *output);
/* At once, then at most once per refresh. */
void layer_arrange_soon(struct output *output);
void layer_output_gone(struct output *output);
void layer_handle_click(struct server *server, struct wlr_surface *surface);
bool layer_surface_is_desktop(struct wlr_surface *surface);
/* Where a top-layer surface has the keyboard: no fullscreen window covers it there. */
struct output *layer_keyboard_output(struct server *server);
/* Raises that surface above the windows sharing the top layer with it. */
void layer_raise_keyboard(struct server *server);
/* Of the layer surface this popup parent belongs to. */
bool layer_root_coords(struct wlr_surface *surface, int *lx, int *ly);

/* ---- wallpaper.c -------------------------------------------------------- */

/* MWC_WALLPAPER or Mwm*wallpaper. True if it is another than before, or the file
 * changed. */
bool wallpaper_init(struct server *server);
void wallpaper_fini(struct server *server);
/* force: also at the same size. */
void wallpaper_place(struct output *output, bool force);

/* ---- outputrc.c --------------------------------------------------------- */

/* Each false for text mwmrc must not have; the out values are left alone then. */
bool outputrc_mode(const char *value, int *w, int *h, double *hz);
/* hz 0: the highest refresh rate. */
struct wlr_output_mode *outputrc_pick_mode(struct wl_list *modes, int w, int h, double hz);
bool outputrc_scale(const char *value, double *scale);
bool outputrc_transform(const char *value, enum wl_output_transform *transform);
bool outputrc_position(const char *value, int *x, int *y);
/* No output is on, at least one is off through wlr-output-power, and the last went off
 * at least OUTPUTRC_WAKE_AFTER_MS before now, in ms of the same clock. */
#define OUTPUTRC_WAKE_AFTER_MS 1000
bool outputrc_wakes(struct wl_list *outputs, uint32_t now, uint32_t dark_since);

/* ---- activation.c ------------------------------------------------------- */

struct activation_request {
	bool from_input;       /* the token names an input event the client got */
	bool source_had_focus; /* made by the window with the keys, or by a layer surface */
	bool focus_kept;       /* the keys are where they were then, or on the target */
	bool target_mapped;
	bool target_docked;
	bool target_off_desktop;
};
enum activation {
	ACTIVATION_NONE,
	ACTIVATION_FOCUS,
	ACTIVATION_SWITCH, /* to its desktop, then the focus */
	ACTIVATION_MARK,   /* its desktop, see desktop_attention() */
};
enum activation activation_decide(const struct activation_request *r);

/* ---- launch.c ----------------------------------------------------------- */

/* For the exit status of what, a shell command or a file: "name: why" in out, or false
 * for nothing to say. found, if given, says whether a program is in PATH. */
bool launch_failure(const char *what, bool shell, int status,
	bool (*found)(const char *program), char *out, size_t size);

/* ---- config.c ----------------------------------------------------------- */

void config_load(void);
const char *config_get(const char *resource);
/* Mwm*client*resource, or NULL. */
const char *config_get_for(const char *client, const char *resource);
/* Mwm*rootMenuItem, in file order. */
#define CONFIG_MAX_ROOT_ITEMS 20
int config_root_items(void);
void config_root_item(int i, const char **label, const char **command);
bool config_color(const char *value, struct mwc_color *out);
/* 1, 0, or -1 for unset or not a boolean; name for the log. */
int config_bool(const char *name, const char *value);
/* Mwm*NAME*geometry. at_pointer: the title bar's middle at the pointer. */
struct config_position {
	int x, y;
	bool from_right, from_bottom;
	bool at_pointer;
};
/* By a client's app_id, ignoring case: */
/* Its dock line's place in mwmrc, the dock's order; -1: not docked. */
int config_client_dock(const char *app_id);
bool config_client_all_desktops(const char *app_id);
bool config_client_position(const char *app_id, struct config_position *out);
/* Whether DoNotTile and TileOnly let it tile. */
bool config_client_tiles(const char *app_id);
/* Its frame colours: its own lines, the theme for the rest. */
void config_client_shades(const char *app_id, struct mwc_shade *active,
	struct mwc_shade *inactive);
/* A leading ~/ as $HOME. */
void config_expand_home(const char *value, char *out, size_t size);
/* Mwm*iconPlacement: "primary secondary [tight]", default "left bottom". */
struct config_placement {
	bool horizontal;
	bool from_right, from_bottom;
	bool center; /* one block in the middle of the edge */
	bool tight;
};
const struct config_placement *config_icon_placement(void);
/* Mwm*dockPlacement, iconPlacement's syntax; default "right bottom". */
const struct config_placement *config_dock_placement(void);

/* ---- configview.c ------------------------------------------------------- */

/* config_client_*() for a window; dialogs have no dock or place of their own. */
int config_view_dock(struct view *view);
bool config_view_all_desktops(struct view *view);
bool config_view_position(struct view *view, struct config_position *out);
void config_view_tiling(struct view *view);
void config_view_shades(struct view *view);
/* Reload and SIGHUP: mwmrc applied to what runs; no re-exec. */
void config_reload(struct server *server);

/* ---- testhook.c --------------------------------------------------------- */

void testhook_init(struct server *server);

/* ---- desktop.c ------------------------------------------------------------ */

bool view_on_all_desktops(struct view *view);
void desktop_view_mapped(struct view *view);
/* 0-based. */
void desktop_switch(struct server *server, int n);
/* With its dialogs and tab group. */
void view_set_desktop(struct view *view, int n);
/* It asked for the focus on another desktop. */
void desktop_attention(struct view *view);
/* What decides its desktop changed: parent, app_id, docking, tab group. */
void desktop_recheck(struct view *view);
bool desktop_urgent(struct server *server, int n);
void view_toggle_sticky(struct view *view);
/* By type or mwmrc: the menu can't change it. */
bool view_sticky_by_rule(struct view *view);
void desktop_config_changed(struct server *server);

/* ---- workspace.c ---------------------------------------------------------- */

/* ext-workspace-v1. */
void workspace_init(struct server *server);
void workspace_update(struct server *server);
struct wlr_output;
void workspace_output_new(struct wlr_output *output);
/* Before its wl_output objects go inert. */
void workspace_output_leaving(struct wlr_output *output);

/* ---- iconbox.c ------------------------------------------------------------ */

bool iconbox_enabled(void); /* Mwm*useIconBox */
/* False without the memory for its nodes, as dock_init(): mwc doesn't start then. */
bool iconbox_init(struct server *server);
/* For icons_arrange(). */
void iconbox_arrange(struct server *server);
/* Chosen with the arrows, and the box has the keyboard. */
bool iconbox_selected(struct view *view);
bool iconbox_has_focus(void);
void iconbox_focus(struct server *server);
void iconbox_blur(void);
/* Before the desktop changes. */
void iconbox_desktop_changed(void);
/* After theme_init(). */
void iconbox_config_changed(struct server *server);
/* Alt+Tab would go to next: whether the box comes first. */
bool iconbox_cycle_takes(struct view *next, bool backwards);
void iconbox_lowered(struct server *server);
bool iconbox_key(struct server *server, uint32_t mods, uint32_t sym);
bool iconbox_contains(double lx, double ly);
bool iconbox_title_at(double lx, double ly);
/* double_click: on its title bar. */
bool iconbox_press(struct server *server, uint32_t button, double lx, double ly,
	bool double_click);
/* CURSOR_BUTTON with no grabbed view. */
void iconbox_button_motion(double lx, double ly);
void iconbox_button_release(struct server *server);
bool iconbox_scrollable_at(double lx, double ly);
/* Whole icons. */
void iconbox_scroll(int steps);
void iconbox_icon_pressed(struct view *view);
/* The box or its logo; false: none. */
bool iconbox_rect(struct wlr_box *out);
void iconbox_state(FILE *f);

/* ---- dock.c -------------------------------------------------------------- */

/* Between the normal windows' layer and the top layer. */
bool dock_init(struct server *server);
/* When a docked window comes or goes, or the outputs change. */
void dock_arrange(struct server *server);
/* From layer_arrange(): takes the dock's strip off the usable area. */
void dock_reserve(struct output *output, struct wlr_box *usable);
/* The dock's box on output, empty if it is elsewhere or empty. */
struct wlr_box dock_box(struct output *output);
/* A row along the top or bottom edge, not a column along a side. */
bool dock_horizontal(void);
/* Takes what docked windows can't have: a state, a tab group, an icon. */
void dock_admit(struct view *view);
/* Its size or frame changed. */
void dock_view_resized(struct view *view);
/* Its name, type or parent changed: into the dock or out of it. */
void dock_view_changed(struct view *view);
/* After a reload has set view.dock_order anew. */
void dock_config_changed(struct server *server);
/* Forgets the output; the next dock_arrange() picks one. */
void dock_output_gone(struct output *output);
bool dock_contains(double lx, double ly);
void dock_state(FILE *f);

/* ---- fifo.c --------------------------------------------------------------- */

/* wp_fifo_v1, which SDL 3 needs for Wayland. */
void fifo_init(struct server *server);

/* ---- sizegrid.c ----------------------------------------------------------- */

/* mwc_size_grid_v1, mwc's own: a terminal's cells, so that a resize ends on them. */
void size_grid_init(struct server *server);

/* ---- shmalloc.c ----------------------------------------------------------- */

/* Buffers in memfds, not in /dev/shm, which may be too small for them. */
struct wlr_allocator *shm_allocator_create(void);

#endif
