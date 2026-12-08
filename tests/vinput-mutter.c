/*
 * vinput's input into Mutter, which has no Wayland protocol for it: a RemoteDesktop
 * session on the session bus takes vinput's keymap and its layout group, and its
 * libei connection the pointer and the keyboard. Mutter takes input in a thread of its
 * own, so a Wayland roundtrip doesn't wait for it: each event waits for a user active
 * watch of Mutter's IdleMonitor, which fires as Mutter's main thread takes the event,
 * just before it goes to the Wayland client.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <libei.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <systemd/sd-bus.h>
#include <time.h>
#include <unistd.h>
#include "vinput-mutter.h"

#define RD_NAME "org.gnome.Mutter.RemoteDesktop"
#define RD_SESSION RD_NAME ".Session"
#define IDLE_NAME "org.gnome.Mutter.IdleMonitor"
#define IDLE_PATH "/org/gnome/Mutter/IdleMonitor/Core"
#define LOCK_MASK 2u /* Lock is the second modifier of every XKB keymap */
#define WAIT_MS 5000

static sd_bus *bus;
static char *session;
static struct ei *ei;
static struct ei_device *pointer, *buttons, *wheel, *keyboard;
static uint32_t sequence;
static bool mods_known;
static uint32_t mods_locked;
static uint32_t watch_fired;
static const char *broken; /* why the connection to Mutter ended */

static void die(const char *what, int r, const sd_bus_error *error)
{
	fprintf(stderr, "vinput: %s: %s\n", what,
		error && error->message ? error->message : strerror(-r));
	exit(1);
}

bool mutter_offered(void)
{
	sd_bus_error error = SD_BUS_ERROR_NULL;
	sd_bus_message *reply = NULL;
	int has = 0;
	if (!bus && sd_bus_open_user(&bus) < 0)
		return false;
	if (sd_bus_call_method(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
			"org.freedesktop.DBus", "NameHasOwner", &error, &reply, "s",
			RD_NAME) >= 0)
		sd_bus_message_read(reply, "b", &has);
	sd_bus_message_unref(reply);
	sd_bus_error_free(&error);
	return has;
}

static int on_watch_fired(sd_bus_message *m, void *data, sd_bus_error *error)
{
	uint32_t id;
	if (sd_bus_message_read(m, "u", &id) >= 0)
		watch_fired = id;
	return 0;
}

static void keep_device(struct ei_device *device)
{
	if (ei_device_has_capability(device, EI_DEVICE_CAP_POINTER_ABSOLUTE) && !pointer)
		pointer = ei_device_ref(device);
	if (ei_device_has_capability(device, EI_DEVICE_CAP_BUTTON) && !buttons)
		buttons = ei_device_ref(device);
	if (ei_device_has_capability(device, EI_DEVICE_CAP_SCROLL) && !wheel)
		wheel = ei_device_ref(device);
	if (ei_device_has_capability(device, EI_DEVICE_CAP_KEYBOARD) && !keyboard)
		keyboard = ei_device_ref(device);
}

static void drop_device(struct ei_device **kept, struct ei_device *device)
{
	if (*kept == device) {
		ei_device_unref(*kept);
		*kept = NULL;
	}
}

static void ei_events(void)
{
	struct ei_event *e;
	ei_dispatch(ei);
	while ((e = ei_get_event(ei))) {
		struct ei_device *device = ei_event_get_device(e);
		switch (ei_event_get_type(e)) {
		case EI_EVENT_SEAT_ADDED:
			ei_seat_bind_capabilities(ei_event_get_seat(e),
				EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_BUTTON,
				EI_DEVICE_CAP_SCROLL, EI_DEVICE_CAP_KEYBOARD, NULL);
			break;
		case EI_EVENT_DEVICE_RESUMED:
			ei_device_start_emulating(device, ++sequence);
			keep_device(device);
			break;
		case EI_EVENT_DEVICE_PAUSED:
		case EI_EVENT_DEVICE_REMOVED:
			drop_device(&pointer, device);
			drop_device(&buttons, device);
			drop_device(&wheel, device);
			drop_device(&keyboard, device);
			break;
		case EI_EVENT_KEYBOARD_MODIFIERS:
			mods_known = true;
			mods_locked = ei_event_keyboard_get_xkb_mods_locked(e);
			break;
		case EI_EVENT_DISCONNECT:
			broken = "Mutter ended the libei connection";
			break;
		default:
			break;
		}
		ei_event_unref(e);
	}
}

static int64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Takes what Mutter sends until done() or WAIT_MS. */
static bool wait_until(bool (*done)(void))
{
	int64_t end = now_ms() + WAIT_MS;
	while (!done() && !broken) {
		int r;
		while ((r = sd_bus_process(bus, NULL)) > 0)
			;
		if (r < 0) {
			broken = "the session bus is gone";
			break;
		}
		ei_events();
		if (done() || broken)
			break;
		int64_t left = end - now_ms();
		if (left <= 0)
			return false;
		struct pollfd fds[] = {
			{ .fd = sd_bus_get_fd(bus), .events = sd_bus_get_events(bus) },
			{ .fd = ei_get_fd(ei), .events = POLLIN },
		};
		poll(fds, 2, left);
	}
	return done();
}

static bool devices_ready(void)
{
	return pointer && buttons && wheel && keyboard && mods_known;
}

static void append_u(sd_bus_message *m, const char *key, uint32_t value)
{
	sd_bus_message_append(m, "{sv}", key, "u", value);
}

/* Mutter's answer to SetKeymap while another session holds the lock. */
#define LOCKED "Keymap locked by other owner"

/* False if another session has locked its keymap. */
static bool set_keymap(const char *keymap)
{
	size_t size = strlen(keymap) + 1;
	/* Mutter takes only a sealed file. */
	int fd = memfd_create("vinput-keymap", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (fd < 0 || write(fd, keymap, size) != (ssize_t)size ||
			fcntl(fd, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SHRINK) < 0)
		die("keymap", -errno, NULL);
	sd_bus_message *m = NULL, *reply = NULL;
	sd_bus_error error = SD_BUS_ERROR_NULL;
	int r = sd_bus_message_new_method_call(bus, &m, RD_NAME, session, RD_SESSION,
		"SetKeymap");
	if (r >= 0) {
		sd_bus_message_open_container(m, 'a', "{sv}");
		append_u(m, "keymap-type", 0);       /* XKB */
		append_u(m, "xkb-keymap-format", 1); /* XKB_TEXT_V1 */
		sd_bus_message_append(m, "{sv}", "xkb-keymap", "h", fd);
		/* Nobody else changes it under the tests. */
		sd_bus_message_append(m, "{sv}", "lock-keymap", "b", 1);
		sd_bus_message_close_container(m);
		r = sd_bus_call(bus, m, 0, &error, &reply);
	}
	bool locked = r < 0 && error.message && strcmp(error.message, LOCKED) == 0;
	if (r < 0 && !locked)
		die("Mutter took no keymap", r, &error);
	sd_bus_error_free(&error);
	close(fd);
	sd_bus_message_unref(m);
	sd_bus_message_unref(reply);
	return !locked;
}

/* The keymap Mutter gave the libei keyboard, NUL-terminated. */
static char *keyboard_keymap(void)
{
	struct ei_keymap *map = ei_device_keyboard_get_keymap(keyboard);
	if (!map || ei_keymap_get_type(map) != EI_KEYMAP_TYPE_XKB)
		return NULL;
	size_t size = ei_keymap_get_size(map);
	char *text = mmap(NULL, size, PROT_READ, MAP_PRIVATE, ei_keymap_get_fd(map), 0);
	if (text == MAP_FAILED)
		return NULL;
	char *copy = strndup(text, size);
	munmap(text, size);
	return copy;
}

static void call_session(const char *method)
{
	sd_bus_error error = SD_BUS_ERROR_NULL;
	int r = sd_bus_call_method(bus, RD_NAME, session, RD_SESSION, method, &error,
		NULL, "");
	if (r < 0)
		die(method, r, &error);
}

char *mutter_start(const char *keymap)
{
	sd_bus_error error = SD_BUS_ERROR_NULL;
	sd_bus_message *reply = NULL;
	const char *path;
	int r = sd_bus_call_method(bus, RD_NAME, "/org/gnome/Mutter/RemoteDesktop", RD_NAME,
		"CreateSession", &error, &reply, "");
	if (r < 0 || sd_bus_message_read(reply, "o", &path) < 0)
		die("no RemoteDesktop session", r, &error);
	session = strdup(path);
	sd_bus_message_unref(reply);
	reply = NULL;

	/* Mutter remakes the keyboard of a libei client for a new keymap: first the
	 * keymap, then the connection. */
	call_session("Start");
	bool own = set_keymap(keymap);
	int fd = -1;
	r = sd_bus_call_method(bus, RD_NAME, session, RD_SESSION, "ConnectToEIS", &error,
		&reply, "a{sv}", 0);
	if (r < 0 || sd_bus_message_read(reply, "h", &fd) < 0 ||
			(fd = fcntl(fd, F_DUPFD_CLOEXEC, 3)) < 0)
		die("no libei connection", r, &error);
	sd_bus_message_unref(reply);

	r = sd_bus_match_signal(bus, NULL, IDLE_NAME, IDLE_PATH, IDLE_NAME, "WatchFired",
		on_watch_fired, NULL);
	if (r < 0)
		die("no IdleMonitor", r, NULL);
	ei = ei_new_sender(NULL);
	ei_configure_name(ei, "vinput");
	if (ei_setup_backend_fd(ei, fd) < 0)
		die("libei", -EINVAL, NULL);
	if (!wait_until(devices_ready)) {
		fprintf(stderr, "vinput: Mutter gave no pointer and keyboard%s%s\n",
			broken ? ": " : "", broken ? broken : "");
		exit(1);
	}
	return own ? NULL : keyboard_keymap();
}

static uint32_t watch;

static bool watch_done(void)
{
	return watch_fired == watch;
}

/* Before an event: the watch fires with the first event Mutter takes after it. */
static const char *add_watch(void)
{
	sd_bus_error error = SD_BUS_ERROR_NULL;
	sd_bus_message *reply = NULL;
	int r = sd_bus_call_method(bus, IDLE_NAME, IDLE_PATH, IDLE_NAME,
		"AddUserActiveWatch", &error, &reply, "");
	if (r < 0 || sd_bus_message_read(reply, "u", &watch) < 0) {
		sd_bus_error_free(&error);
		sd_bus_message_unref(reply);
		return "no IdleMonitor watch";
	}
	sd_bus_message_unref(reply);
	return NULL;
}

static const char *sent(struct ei_device *device)
{
	ei_device_frame(device, ei_now(ei));
	if (!wait_until(watch_done))
		return broken ? broken : "Mutter didn't take the event";
	return NULL;
}

const char *mutter_motion(double x, double y)
{
	const char *error = add_watch();
	if (error)
		return error;
	ei_device_pointer_motion_absolute(pointer, x, y);
	return sent(pointer);
}

const char *mutter_button(uint32_t button, bool pressed)
{
	const char *error = add_watch();
	if (error)
		return error;
	ei_device_button_button(buttons, button, pressed);
	return sent(buttons);
}

const char *mutter_key(uint32_t code, bool pressed)
{
	const char *error = add_watch();
	if (error)
		return error;
	ei_device_keyboard_key(keyboard, code, pressed);
	return sent(keyboard);
}

const char *mutter_wheel(int steps)
{
	const char *error = add_watch();
	if (error)
		return error;
	ei_device_scroll_discrete(wheel, 0, 120 * steps);
	return sent(wheel);
}

const char *mutter_scroll(double dx, double dy)
{
	const char *error = add_watch();
	if (error)
		return error;
	ei_device_scroll_delta(wheel, dx, dy);
	return sent(wheel);
}

static bool caps_wanted;

static bool caps_done(void)
{
	return !!(mods_locked & LOCK_MASK) == caps_wanted;
}

/* Mutter tells the lock to libei clients: the key only when it is not as asked. */
const char *mutter_caps(bool on)
{
	caps_wanted = on;
	if (caps_done())
		return NULL;
	const char *error = mutter_key(KEY_CAPSLOCK, true);
	if (!error)
		error = mutter_key(KEY_CAPSLOCK, false);
	if (!error && !wait_until(caps_done))
		error = "Mutter's Caps lock didn't change";
	return error;
}

/* Mutter answers once the group is in effect. */
const char *mutter_group(uint32_t group)
{
	sd_bus_error error = SD_BUS_ERROR_NULL;
	int r = sd_bus_call_method(bus, RD_NAME, session, RD_SESSION,
		"SetKeymapLayoutIndex", &error, NULL, "u", group);
	sd_bus_error_free(&error);
	return r < 0 ? "Mutter set no group" : NULL;
}
