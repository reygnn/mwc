/*
 * Simulated mouse and keyboard for the headless tests. Reads one command per
 * line from stdin and answers "ok" once mwc has processed it:
 *
 *   move X Y           absolute pointer position
 *   glide X Y N        N steps from where the pointer is to X Y, all sent at once,
 *                      as a fast mouse does
 *   down|up|click B    B is left, middle, right, side, extra, forward or back
 *   dclick B           a double click, both clicks sent at once
 *   key COMBO          press and release, e.g. "alt+F4", "shift+Escape", "q"
 *   press KEY          press a key and keep it down, until vinput goes
 *   lift KEY           let a pressed key go up again
 *   hold|release MOD   keep alt, ctrl, shift or super down across commands
 *   caps on|off        lock or unlock Caps
 *   group N            lock layout group N, counting from 0, of the LAYOUTS given
 *   wheel N            turn the wheel N steps
 *   scroll DX DY       scroll with two fingers, the axes not 0 in one frame: a 0 would
 *                      be a scroll stop
 *
 * Usage: vinput WIDTH HEIGHT [LAYOUTS]: the size of the headless output, and the XKB
 * layouts of its keymap, default "us" (e.g. "us,ru" for a second group). Key names
 * stand for keys where the us layout has them, whatever the group.
 *
 * With wlroots' virtual pointer and the virtual keyboard, as mwc and sway offer them,
 * vinput sends its own keymap and modifiers. KWin has neither, but KDE's fake input:
 * there keys go through KWin's own keymap, which must have the LAYOUTS (vinput checks;
 * KWIN_XKB_DEFAULT_KEYMAP=1 and XKB_DEFAULT_LAYOUT give them to KWin). Caps is a key
 * there, pressed when KWin's keystate says the lock is not as asked; "group" asks KWin
 * over D-Bus (dbus-send). A wheel step arrives as a plain axis, without a source or a
 * discrete step, a scroll without the finger source.
 *
 * Mutter has none of these: vinput goes through its RemoteDesktop session and libei
 * (vinput-mutter.c), with its own keymap again, locked for as long as it runs. A
 * second vinput meanwhile takes that one and checks the LAYOUTS: Mutter's keymap is one
 * for all sessions, and a new one would remake the first vinput's keyboard, losing the
 * key in flight. There "ok" means Mutter's main thread
 * has taken each event; an event Mutter drops gives an error after 5 seconds. So the
 * steps of a glide and the clicks of a dclick arrive one by one. A scroll comes from a
 * wheel there, without a stop: a client of wl_seat 8 or later gets DX DY as the axis
 * values, an older one a wheel step for every 10 they add up to.
 */
#define _GNU_SOURCE
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include "fake-input-client.h"
#include "keystate-client.h"
#include "vinput-mutter.h"
#include "virtual-keyboard-unstable-v1-client.h"
#include "wlr-virtual-pointer-unstable-v1-client.h"

/* Modifier masks of the standard "us" keymap compiled below. */
#define MASK_SHIFT 1u
#define MASK_CTRL 4u
#define MASK_ALT 8u
#define MASK_SUPER 64u

static struct wl_display *display;
static struct wl_seat *seat;
static struct zwp_virtual_keyboard_manager_v1 *kb_manager;
static struct zwlr_virtual_pointer_manager_v1 *ptr_manager;
static struct zwp_virtual_keyboard_v1 *keyboard;
static struct zwlr_virtual_pointer_v1 *pointer;
static struct org_kde_kwin_fake_input *fake; /* KWin's, set if vinput uses it */
static uint32_t fake_name;
static struct org_kde_kwin_keystate *keystate;
static bool caps_locked; /* as KWin's keystate last told */
static bool mutter; /* through vinput-mutter.c */
static const char *mutter_error; /* the first of the command */
static unsigned layout_count; /* of the keymap vinput sends */

static void mutter_did(const char *error)
{
	if (error && !mutter_error)
		mutter_error = error;
}
static uint32_t held_mods;
static int width, height;

static const struct {
	const char *name;
	uint32_t code;
} keys[] = {
	{ "Tab", KEY_TAB }, { "Escape", KEY_ESC }, { "space", KEY_SPACE },
	{ "Return", KEY_ENTER }, { "BackSpace", KEY_BACKSPACE },
	{ "Left", KEY_LEFT }, { "Right", KEY_RIGHT }, { "Up", KEY_UP },
	{ "Down", KEY_DOWN }, { "Print", KEY_SYSRQ },
	{ "Prior", KEY_PAGEUP }, { "Next", KEY_PAGEDOWN }, { "Home", KEY_HOME },
	{ "End", KEY_END }, { "Delete", KEY_DELETE }, { "KP_Enter", KEY_KPENTER },
	{ "slash", KEY_SLASH }, { "semicolon", KEY_SEMICOLON }, { "minus", KEY_MINUS },
	{ "period", KEY_DOT }, { "apostrophe", KEY_APOSTROPHE },
	{ "F1", KEY_F1 }, { "F2", KEY_F2 }, { "F3", KEY_F3 }, { "F4", KEY_F4 },
	{ "F5", KEY_F5 }, { "F6", KEY_F6 }, { "F7", KEY_F7 }, { "F8", KEY_F8 },
	{ "F9", KEY_F9 }, { "F10", KEY_F10 }, { "F11", KEY_F11 }, { "F12", KEY_F12 },
	{ "Insert", KEY_INSERT }, { "Menu", KEY_COMPOSE }, { "equal", KEY_EQUAL },
	{ "grave", KEY_GRAVE }, { "bracketleft", KEY_LEFTBRACE },
	{ "bracketright", KEY_RIGHTBRACE }, { "backslash", KEY_BACKSLASH },
	{ "comma", KEY_COMMA }, { "less", KEY_102ND },
	/* Plain keys: Compose or AltGr where a layout puts them there. */
	{ "Control_R", KEY_RIGHTCTRL }, { "Alt_R", KEY_RIGHTALT },
	/* The keypad by its NumLock keysyms. */
	{ "KP_0", KEY_KP0 }, { "KP_1", KEY_KP1 }, { "KP_2", KEY_KP2 }, { "KP_3", KEY_KP3 },
	{ "KP_4", KEY_KP4 }, { "KP_5", KEY_KP5 }, { "KP_6", KEY_KP6 }, { "KP_7", KEY_KP7 },
	{ "KP_8", KEY_KP8 }, { "KP_9", KEY_KP9 }, { "KP_Decimal", KEY_KPDOT },
	{ "KP_Add", KEY_KPPLUS }, { "KP_Subtract", KEY_KPMINUS },
	{ "KP_Multiply", KEY_KPASTERISK }, { "KP_Divide", KEY_KPSLASH },
	{ "1", KEY_1 }, { "2", KEY_2 }, { "3", KEY_3 }, { "4", KEY_4 }, { "5", KEY_5 },
	{ "6", KEY_6 }, { "7", KEY_7 }, { "8", KEY_8 }, { "9", KEY_9 }, { "0", KEY_0 },
	{ "a", KEY_A }, { "b", KEY_B }, { "c", KEY_C }, { "d", KEY_D },
	{ "e", KEY_E }, { "f", KEY_F }, { "g", KEY_G }, { "h", KEY_H },
	{ "i", KEY_I }, { "j", KEY_J }, { "k", KEY_K }, { "l", KEY_L },
	{ "m", KEY_M }, { "n", KEY_N }, { "o", KEY_O }, { "p", KEY_P },
	{ "q", KEY_Q }, { "r", KEY_R }, { "s", KEY_S }, { "t", KEY_T },
	{ "u", KEY_U }, { "v", KEY_V }, { "w", KEY_W }, { "x", KEY_X },
	{ "y", KEY_Y }, { "z", KEY_Z },
};

static const struct {
	const char *name;
	uint32_t code, mask;
} mods[] = {
	{ "alt", KEY_LEFTALT, MASK_ALT },
	{ "ctrl", KEY_LEFTCTRL, MASK_CTRL },
	{ "shift", KEY_LEFTSHIFT, MASK_SHIFT },
	{ "super", KEY_LEFTMETA, MASK_SUPER },
};

static uint32_t now_msec(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static uint32_t seat_caps;

static void seat_capabilities(void *data, struct wl_seat *s, uint32_t caps)
{
	seat_caps = caps;
}

static void seat_name(void *data, struct wl_seat *s, const char *name)
{
}

static const struct wl_seat_listener seat_listener = {
	.capabilities = seat_capabilities,
	.name = seat_name,
};

static void registry_global(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version)
{
	if (strcmp(interface, wl_seat_interface.name) == 0)
	{
		seat = wl_registry_bind(registry, name, &wl_seat_interface,
			version < 3 ? version : 3);
		wl_seat_add_listener(seat, &seat_listener, NULL);
	}
	else if (strcmp(interface,
			zwp_virtual_keyboard_manager_v1_interface.name) == 0)
		kb_manager = wl_registry_bind(registry, name,
			&zwp_virtual_keyboard_manager_v1_interface, 1);
	else if (strcmp(interface,
			zwlr_virtual_pointer_manager_v1_interface.name) == 0)
		ptr_manager = wl_registry_bind(registry, name,
			&zwlr_virtual_pointer_manager_v1_interface, 1);
	else if (strcmp(interface, org_kde_kwin_fake_input_interface.name) == 0 &&
			version >= 4) /* keyboard_key */
		fake_name = name;
	else if (strcmp(interface, org_kde_kwin_keystate_interface.name) == 0)
		keystate = wl_registry_bind(registry, name, &org_kde_kwin_keystate_interface, 1);
}

static void registry_global_remove(void *data, struct wl_registry *registry,
	uint32_t name)
{
}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static const char *layouts = "us";

static struct xkb_keymap *compile_layouts(struct xkb_context *ctx)
{
	struct xkb_rule_names names = { .layout = layouts };
	struct xkb_keymap *map = xkb_keymap_new_from_names(ctx, &names,
		XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (!map) {
		fprintf(stderr, "vinput: cannot compile the keymap\n");
		exit(1);
	}
	return map;
}

static char *kwin_keymap;

static void kb_keymap(void *data, struct wl_keyboard *k, uint32_t format, int32_t fd,
	uint32_t size)
{
	if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
		if (map != MAP_FAILED) {
			kwin_keymap = strndup(map, size);
			munmap(map, size);
		}
	}
	close(fd);
}

static void kb_enter(void *data, struct wl_keyboard *k, uint32_t serial,
	struct wl_surface *surface, struct wl_array *keys)
{
}

static void kb_leave(void *data, struct wl_keyboard *k, uint32_t serial,
	struct wl_surface *surface)
{
}

static void kb_key(void *data, struct wl_keyboard *k, uint32_t serial, uint32_t time,
	uint32_t key, uint32_t state)
{
}

static void kb_modifiers(void *data, struct wl_keyboard *k, uint32_t serial,
	uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group)
{
}

static void kb_repeat_info(void *data, struct wl_keyboard *k, int32_t rate, int32_t delay)
{
}

static const struct wl_keyboard_listener kb_listener = {
	.keymap = kb_keymap, .enter = kb_enter, .leave = kb_leave, .key = kb_key,
	.modifiers = kb_modifiers, .repeat_info = kb_repeat_info,
};

/* The keymap vinput's keys go through when not its own must have the LAYOUTS, in
 * their order. */
static void check_layouts(const char *text, const char *whose, const char *hint)
{
	struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *theirs = text ? xkb_keymap_new_from_string(ctx, text,
		XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
	if (!theirs) {
		fprintf(stderr, "vinput: no keymap from %s\n", whose);
		exit(1);
	}
	struct xkb_keymap *ours = compile_layouts(ctx);
	xkb_layout_index_t n = xkb_keymap_num_layouts(ours);
	bool same = xkb_keymap_num_layouts(theirs) == n;
	for (xkb_layout_index_t i = 0; same && i < n; i++) {
		const char *a = xkb_keymap_layout_get_name(ours, i);
		const char *b = xkb_keymap_layout_get_name(theirs, i);
		same = a && b && strcmp(a, b) == 0;
	}
	if (!same) {
		fprintf(stderr, "vinput: %s keymap has other layouts than %s, %s\n", whose,
			layouts, hint);
		exit(1);
	}
	xkb_keymap_unref(theirs);
	xkb_keymap_unref(ours);
	xkb_context_unref(ctx);
}

/* KWin's keymap, as every client gets it. */
static void check_kwin_keymap(void)
{
	if (!(seat_caps & WL_SEAT_CAPABILITY_KEYBOARD) || wl_seat_get_version(seat) < 3) {
		fprintf(stderr, "vinput: KWin's seat has no keyboard\n");
		exit(1);
	}
	struct wl_keyboard *kb = wl_seat_get_keyboard(seat);
	wl_keyboard_add_listener(kb, &kb_listener, NULL);
	wl_display_roundtrip(display);
	wl_keyboard_release(kb);
	check_layouts(kwin_keymap, "KWin's",
		"see KWIN_XKB_DEFAULT_KEYMAP and XKB_DEFAULT_LAYOUT");
	free(kwin_keymap);
}

/* A virtual keyboard must upload its keymap before the first key. */
static char *keymap_text(void)
{
	struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *map = compile_layouts(ctx);
	char *text = xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1);
	layout_count = xkb_keymap_num_layouts(map);
	xkb_keymap_unref(map);
	xkb_context_unref(ctx);
	return text;
}

static void send_keymap(void)
{
	char *text = keymap_text();
	size_t size = strlen(text) + 1;
	int fd = memfd_create("vinput-keymap", MFD_CLOEXEC);
	if (fd < 0 || write(fd, text, size) != (ssize_t)size) {
		perror("vinput: keymap");
		exit(1);
	}
	zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1,
		fd, size);
	close(fd);
	free(text);
}

static void send_key(uint32_t code, bool pressed)
{
	uint32_t state = pressed ? WL_KEYBOARD_KEY_STATE_PRESSED :
		WL_KEYBOARD_KEY_STATE_RELEASED;
	if (mutter)
		mutter_did(mutter_key(code, pressed));
	else if (fake)
		org_kde_kwin_fake_input_keyboard_key(fake, code, state);
	else
		zwp_virtual_keyboard_v1_key(keyboard, now_msec(), code, state);
}

/* The compositor doesn't track modifiers of a virtual keyboard itself. */
static uint32_t locked_mods, locked_group;

static void set_mod(int idx, bool pressed)
{
	if (pressed)
		held_mods |= mods[idx].mask;
	else
		held_mods &= ~mods[idx].mask;
	send_key(mods[idx].code, pressed);
	/* KWin's and Mutter's keymap state makes the modifiers of the key itself. */
	if (!fake && !mutter)
		zwp_virtual_keyboard_v1_modifiers(keyboard, held_mods, 0, locked_mods,
			locked_group);
}

static int find_mod(const char *name)
{
	for (size_t i = 0; i < sizeof(mods) / sizeof(*mods); i++) {
		if (strcmp(mods[i].name, name) == 0)
			return i;
	}
	return -1;
}

static int find_key(const char *name, uint32_t *code)
{
	for (size_t i = 0; i < sizeof(keys) / sizeof(*keys); i++) {
		if (strcmp(keys[i].name, name) == 0) {
			*code = keys[i].code;
			return 0;
		}
	}
	return -1;
}

static const char *do_key(char *combo)
{
	int pressed[4], n = 0;
	char *last = strrchr(combo, '+');
	char *name = last ? last + 1 : combo;
	uint32_t code;
	if (find_key(name, &code) != 0)
		return "unknown key";
	if (last) {
		*last = '\0';
		char *save = NULL;
		for (char *m = strtok_r(combo, "+", &save); m;
				m = strtok_r(NULL, "+", &save)) {
			int idx = find_mod(m);
			if (idx < 0 || n == 4)
				return "unknown modifier";
			pressed[n++] = idx;
		}
	}
	for (int i = 0; i < n; i++)
		set_mod(pressed[i], true);
	send_key(code, true);
	send_key(code, false);
	for (int i = n - 1; i >= 0; i--)
		set_mod(pressed[i], false);
	return NULL;
}

/* KWin ends each fake input request with a frame of its own. */
static void send_button(uint32_t button, uint32_t state)
{
	if (mutter) {
		mutter_did(mutter_button(button, state == WL_POINTER_BUTTON_STATE_PRESSED));
		return;
	}
	if (fake) {
		org_kde_kwin_fake_input_button(fake, button, state);
		return;
	}
	zwlr_virtual_pointer_v1_button(pointer, now_msec(), button, state);
	zwlr_virtual_pointer_v1_frame(pointer);
}

static const char *do_button(const char *name, bool press, bool release)
{
	uint32_t button;
	if (strcmp(name, "left") == 0)
		button = BTN_LEFT;
	else if (strcmp(name, "middle") == 0)
		button = BTN_MIDDLE;
	else if (strcmp(name, "right") == 0)
		button = BTN_RIGHT;
	else if (strcmp(name, "side") == 0)
		button = BTN_SIDE;
	else if (strcmp(name, "extra") == 0)
		button = BTN_EXTRA;
	else if (strcmp(name, "forward") == 0)
		button = BTN_FORWARD;
	else if (strcmp(name, "back") == 0)
		button = BTN_BACK;
	else
		return "unknown button";
	if (press)
		send_button(button, WL_POINTER_BUTTON_STATE_PRESSED);
	if (release)
		send_button(button, WL_POINTER_BUTTON_STATE_RELEASED);
	return NULL;
}

static int pointer_x, pointer_y;

static void move_to(int x, int y)
{
	/* A real mouse stops at the screen's edge, too. */
	x = x < 0 ? 0 : x >= width ? width - 1 : x;
	y = y < 0 ? 0 : y >= height ? height - 1 : y;
	pointer_x = x;
	pointer_y = y;
	/* Aim at the pixel centre: an exact X/width lands just below X after the
	 * compositor's floating-point mapping. KWin takes the position itself, in the
	 * layout, where vinput's output is the only one. */
	if (mutter) {
		mutter_did(mutter_motion(x + 0.5, y + 0.5));
		return;
	}
	if (fake) {
		org_kde_kwin_fake_input_pointer_motion_absolute(fake,
			wl_fixed_from_double(x + 0.5), wl_fixed_from_double(y + 0.5));
		return;
	}
	zwlr_virtual_pointer_v1_motion_absolute(pointer, now_msec(), 2 * x + 1, 2 * y + 1,
		2 * width, 2 * height);
	zwlr_virtual_pointer_v1_frame(pointer);
}

static void keystate_changed(void *data, struct org_kde_kwin_keystate *k, uint32_t key,
	uint32_t state)
{
	if (key == ORG_KDE_KWIN_KEYSTATE_KEY_CAPSLOCK)
		caps_locked = state == ORG_KDE_KWIN_KEYSTATE_STATE_LOCKED;
}

static const struct org_kde_kwin_keystate_listener keystate_listener = {
	.stateChanged = keystate_changed,
};

static void fetch_caps(void)
{
	org_kde_kwin_keystate_fetchStates(keystate);
	wl_display_roundtrip(display);
}

/* Under KWin the lock is KWin's, toggled by the key. */
static const char *kwin_caps(bool on)
{
	fetch_caps();
	if (caps_locked != on) {
		send_key(KEY_CAPSLOCK, true);
		send_key(KEY_CAPSLOCK, false);
		fetch_caps();
	}
	return caps_locked == on ? NULL : "KWin's Caps lock didn't change";
}

/* The layout of KWin's keymap: setLayout answers once it is in effect. */
static const char *kwin_layout(long n)
{
	char arg[32];
	snprintf(arg, sizeof(arg), "uint32:%ld", n);
	int out[2];
	if (pipe(out) != 0)
		return "no pipe for dbus-send";
	pid_t pid = fork();
	if (pid == 0) {
		dup2(out[1], STDOUT_FILENO);
		close(out[0]);
		close(out[1]);
		execlp("dbus-send", "dbus-send", "--session", "--print-reply",
			"--dest=org.kde.keyboard", "/Layouts",
			"org.kde.KeyboardLayouts.setLayout", arg, (char *)NULL);
		_exit(127);
	}
	close(out[1]);
	char reply[256] = "";
	size_t got = 0;
	ssize_t r;
	while (pid > 0 && got < sizeof(reply) - 1 &&
			(r = read(out[0], reply + got, sizeof(reply) - 1 - got)) > 0)
		got += r;
	reply[got] = '\0';
	close(out[0]);
	int status;
	if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status) ||
			WEXITSTATUS(status) != 0)
		return "dbus-send to KWin failed";
	return strstr(reply, "boolean true") ? NULL : "KWin has no such group";
}

static const char *run_command(char *line)
{
	char *save = NULL;
	char *cmd = strtok_r(line, " \n", &save);
	char *a = cmd ? strtok_r(NULL, " \n", &save) : NULL;
	char *b = a ? strtok_r(NULL, " \n", &save) : NULL;
	if (!cmd)
		return "empty command";
	if (strcmp(cmd, "move") == 0 && a && b) {
		move_to(atoi(a), atoi(b));
		return NULL;
	}
	if (strcmp(cmd, "glide") == 0 && a && b) {
		char *c = strtok_r(NULL, " \n", &save);
		int n = c ? atoi(c) : 0;
		if (n < 1)
			return "glide needs a number of steps";
		int x0 = pointer_x, y0 = pointer_y, x1 = atoi(a), y1 = atoi(b);
		for (int i = 1; i <= n; i++)
			move_to(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n);
		return NULL;
	}
	if (!a)
		return "missing argument";
	if (strcmp(cmd, "down") == 0)
		return do_button(a, true, false);
	if (strcmp(cmd, "up") == 0)
		return do_button(a, false, true);
	if (strcmp(cmd, "click") == 0)
		return do_button(a, true, true);
	if (strcmp(cmd, "dclick") == 0) {
		const char *err = do_button(a, true, true);
		return err ? err : do_button(a, true, true);
	}
	if (strcmp(cmd, "key") == 0)
		return do_key(a);
	if (strcmp(cmd, "press") == 0 || strcmp(cmd, "lift") == 0) {
		uint32_t code;
		if (find_key(a, &code) != 0)
			return "unknown key";
		send_key(code, cmd[0] == 'p');
		return NULL;
	}
	if (strcmp(cmd, "wheel") == 0 && mutter)
		return mutter_wheel(atoi(a));
	if (strcmp(cmd, "wheel") == 0 && fake) {
		org_kde_kwin_fake_input_axis(fake, WL_POINTER_AXIS_VERTICAL_SCROLL,
			wl_fixed_from_int(15 * atoi(a)));
		return NULL;
	}
	if (strcmp(cmd, "wheel") == 0) {
		zwlr_virtual_pointer_v1_axis_source(pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
		zwlr_virtual_pointer_v1_axis_discrete(pointer, now_msec(),
			WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_int(15 * atoi(a)), atoi(a));
		zwlr_virtual_pointer_v1_frame(pointer);
		return NULL;
	}
	if (strcmp(cmd, "scroll") == 0 && a && b) {
		int dx = atoi(a), dy = atoi(b);
		uint32_t t = now_msec();
		if (!dx && !dy)
			return "scroll needs an axis not 0";
		if (mutter)
			return mutter_scroll(dx, dy);
		if (fake) {
			if (dy)
				org_kde_kwin_fake_input_axis(fake,
					WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_int(dy));
			if (dx)
				org_kde_kwin_fake_input_axis(fake,
					WL_POINTER_AXIS_HORIZONTAL_SCROLL, wl_fixed_from_int(dx));
			return NULL;
		}
		zwlr_virtual_pointer_v1_axis_source(pointer, WL_POINTER_AXIS_SOURCE_FINGER);
		if (dy)
			zwlr_virtual_pointer_v1_axis(pointer, t, WL_POINTER_AXIS_VERTICAL_SCROLL,
				wl_fixed_from_int(dy));
		if (dx)
			zwlr_virtual_pointer_v1_axis(pointer, t,
				WL_POINTER_AXIS_HORIZONTAL_SCROLL, wl_fixed_from_int(dx));
		zwlr_virtual_pointer_v1_frame(pointer);
		return NULL;
	}
	if (strcmp(cmd, "caps") == 0 && mutter)
		return mutter_caps(strcmp(a, "on") == 0);
	if (strcmp(cmd, "caps") == 0 && fake)
		return kwin_caps(strcmp(a, "on") == 0);
	if (strcmp(cmd, "caps") == 0) {
		locked_mods = strcmp(a, "on") == 0 ? 2 : 0; /* Lock is the second modifier */
		zwp_virtual_keyboard_v1_modifiers(keyboard, held_mods, 0, locked_mods,
			locked_group);
		return NULL;
	}
	if (strcmp(cmd, "group") == 0) {
		char *end;
		long n = strtol(a, &end, 10);
		if (*end || n < 0 || n > 3)
			return "group needs 0 to 3";
		if (mutter)
			return (unsigned)n < layout_count ? mutter_group(n) :
				"Mutter has no such group";
		if (fake)
			return kwin_layout(n);
		locked_group = n;
		zwp_virtual_keyboard_v1_modifiers(keyboard, held_mods, 0, locked_mods,
			locked_group);
		return NULL;
	}
	if (strcmp(cmd, "hold") == 0 || strcmp(cmd, "release") == 0) {
		int idx = find_mod(a);
		if (idx < 0)
			return "unknown modifier";
		set_mod(idx, cmd[0] == 'h');
		return NULL;
	}
	return "unknown command";
}

int main(int argc, char *argv[])
{
	if (argc != 3 && argc != 4) {
		fprintf(stderr, "usage: vinput WIDTH HEIGHT [LAYOUTS]\n");
		return 2;
	}
	width = atoi(argv[1]);
	height = atoi(argv[2]);
	if (argc == 4)
		layouts = argv[3];

	display = wl_display_connect(NULL);
	if (!display) {
		fprintf(stderr, "vinput: cannot connect to the compositor\n");
		return 1;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (seat && kb_manager && ptr_manager) {
		keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(
			kb_manager, seat);
		pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
			ptr_manager, seat);
		send_keymap();
		wl_display_roundtrip(display);
	} else if (seat && fake_name && keystate) {
		org_kde_kwin_keystate_add_listener(keystate, &keystate_listener, NULL);
		fake = wl_registry_bind(registry, fake_name,
			&org_kde_kwin_fake_input_interface, 4);
		org_kde_kwin_fake_input_authenticate(fake, "vinput", "tests");
		/* The device gives the seat its keyboard. */
		wl_display_roundtrip(display);
		check_kwin_keymap();
	} else if (mutter_offered()) {
		mutter = true;
		char *text = keymap_text();
		char *locked = mutter_start(text);
		free(text);
		if (locked)
			check_layouts(locked, "Mutter's locked",
				"which another vinput set");
		free(locked);
	} else {
		fprintf(stderr, "vinput: virtual input protocols are missing, "
			"is MWC_TEST_STATE set?\n");
		return 1;
	}

	char line[256];
	setvbuf(stdout, NULL, _IOLBF, 0);
	while (fgets(line, sizeof(line), stdin)) {
		mutter_error = NULL;
		const char *error = run_command(line);
		if (!error)
			error = mutter_error;
		if (wl_display_roundtrip(display) < 0) {
			/* Normal after a key that quits the compositor. */
			printf("gone\n");
			return 0;
		}
		if (error)
			printf("error: %s\n", error);
		else
			printf("ok\n");
	}
	return 0;
}
