#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#include "linux_input.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NC_MAX_INPUT_FDS 64
#define NC_ABS_AXIS_CAP 64
#define NC_ABS_DEADZONE 4096

static volatile sig_atomic_t g_nc_linux_signal_received = 0;
static struct sigaction g_nc_prev_int;
static struct sigaction g_nc_prev_term;
static bool g_nc_installed_int = false;
static bool g_nc_installed_term = false;

static void nc_linux_handle_signal(int signo) {
	(void)signo;
	g_nc_linux_signal_received = 1;
}

void nc_linux_install_signal_handlers(void) {
	struct sigaction action;
	g_nc_linux_signal_received = 0;
	memset(&action, 0, sizeof(action));
	action.sa_handler = nc_linux_handle_signal;
	sigemptyset(&action.sa_mask);
	action.sa_flags = 0;

	if (!g_nc_installed_int && sigaction(SIGINT, &action, &g_nc_prev_int) == 0) {
		g_nc_installed_int = true;
	}
	if (!g_nc_installed_term && sigaction(SIGTERM, &action, &g_nc_prev_term) == 0) {
		g_nc_installed_term = true;
	}
}

void nc_linux_restore_signal_handlers(void) {
	if (g_nc_installed_int) {
		sigaction(SIGINT, &g_nc_prev_int, NULL);
		g_nc_installed_int = false;
	}
	if (g_nc_installed_term) {
		sigaction(SIGTERM, &g_nc_prev_term, NULL);
		g_nc_installed_term = false;
	}
}

bool nc_linux_signal_received(void) {
	return g_nc_linux_signal_received != 0;
}

typedef struct NcInputDeviceState {
	int fd;
	double rel_dx;
	double rel_dy;
	int abs_baseline[NC_ABS_AXIS_CAP];
	bool abs_has_baseline[NC_ABS_AXIS_CAP];
} NcInputDeviceState;

struct NcLinuxInputWatchStorage {
	NcInputDeviceState devices[NC_MAX_INPUT_FDS];
	struct pollfd pfds[NC_MAX_INPUT_FDS];
	int count;
};

static bool nc_is_event_node(const char *name) {
	if (strncmp(name, "event", 5) != 0 || name[5] == '\0') {
		return false;
	}
	for (const char *p = name + 5; *p != '\0'; p++) {
		if (*p < '0' || *p > '9') {
			return false;
		}
	}
	return true;
}

NcLinuxInputWatch nc_linux_input_watch_open(void) {
	NcLinuxInputWatch watch = calloc(1, sizeof(*watch));
	if (watch == NULL) {
		return NULL;
	}
	for (int i = 0; i < NC_MAX_INPUT_FDS; i++) {
		watch->devices[i].fd = -1;
		watch->pfds[i].fd = -1;
	}

	DIR *dir = opendir("/dev/input");
	if (dir == NULL) {
		return watch;
	}

	struct dirent *entry = NULL;
	while ((entry = readdir(dir)) != NULL && watch->count < NC_MAX_INPUT_FDS) {
		if (!nc_is_event_node(entry->d_name)) {
			continue;
		}
		char path[128];
		int written = snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
		if (written <= 0 || (size_t)written >= sizeof(path)) {
			continue;
		}
		int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) {
			continue;
		}
		int idx = watch->count++;
		watch->devices[idx].fd = fd;
		watch->pfds[idx].fd = fd;
		watch->pfds[idx].events = POLLIN;
	}

	closedir(dir);
	return watch;
}

void nc_linux_input_watch_close(NcLinuxInputWatch watch) {
	if (watch == NULL) {
		return;
	}
	for (int i = 0; i < watch->count; i++) {
		if (watch->devices[i].fd >= 0) {
			close(watch->devices[i].fd);
			watch->devices[i].fd = -1;
			watch->pfds[i].fd = -1;
		}
	}
	free(watch);
}

void nc_linux_input_watch_drain(NcLinuxInputWatch watch) {
	if (watch == NULL) {
		return;
	}
	struct input_event events[32];
	for (int i = 0; i < watch->count; i++) {
		NcInputDeviceState *dev = &watch->devices[i];
		if (dev->fd < 0) {
			continue;
		}
		dev->rel_dx = 0.0;
		dev->rel_dy = 0.0;
		for (;;) {
			ssize_t n = read(dev->fd, events, sizeof(events));
			if (n <= 0) {
				break;
			}
			size_t count = (size_t)n / sizeof(events[0]);
			for (size_t k = 0; k < count; k++) {
				if (events[k].type == EV_ABS && events[k].code < NC_ABS_AXIS_CAP) {
					dev->abs_baseline[events[k].code] = events[k].value;
					dev->abs_has_baseline[events[k].code] = true;
				}
			}
		}
	}
}

static bool nc_process_device_events(NcInputDeviceState *dev, double threshold_sq) {
	struct input_event events[32];
	bool woke = false;

	for (;;) {
		ssize_t n = read(dev->fd, events, sizeof(events));
		if (n <= 0) {
			if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
				close(dev->fd);
				dev->fd = -1;
			}
			break;
		}
		size_t count = (size_t)n / sizeof(events[0]);
		for (size_t k = 0; k < count; k++) {
			const struct input_event *ev = &events[k];
			if (ev->type == EV_KEY && ev->value == 1) {
				woke = true;
			} else if (ev->type == EV_REL) {
				if (ev->code == REL_X) {
					dev->rel_dx += (double)ev->value;
				} else if (ev->code == REL_Y) {
					dev->rel_dy += (double)ev->value;
				} else if (ev->value != 0) {
					woke = true;
				}
				if ((dev->rel_dx * dev->rel_dx + dev->rel_dy * dev->rel_dy) >= threshold_sq) {
					woke = true;
				}
			} else if (ev->type == EV_ABS) {
				if (ev->code == ABS_MT_TRACKING_ID && ev->value >= 0) {
					woke = true;
				} else if (ev->code < NC_ABS_AXIS_CAP) {
					if (!dev->abs_has_baseline[ev->code]) {
						dev->abs_baseline[ev->code] = ev->value;
						dev->abs_has_baseline[ev->code] = true;
					} else {
						long long delta = (long long)ev->value - (long long)dev->abs_baseline[ev->code];
						if (delta < 0) {
							delta = -delta;
						}
						if (delta >= NC_ABS_DEADZONE) {
							woke = true;
						}
					}
				}
			}
		}
	}
	return woke;
}

bool nc_linux_input_watch_poll_activity(NcLinuxInputWatch watch, int timeout_ms, double move_threshold_px) {
	if (g_nc_linux_signal_received != 0) {
		return false;
	}
	int clamped_timeout = timeout_ms < 0 ? 0 : timeout_ms;
	if (watch == NULL || watch->count == 0) {
		(void)poll(NULL, 0, clamped_timeout);
		return false;
	}

	int ready = poll(watch->pfds, (nfds_t)watch->count, clamped_timeout);
	if (ready <= 0) {
		return false;
	}

	double threshold = move_threshold_px >= 1.0 ? move_threshold_px : 1.0;
	double threshold_sq = threshold * threshold;
	bool woke = false;

	for (int i = 0; i < watch->count; i++) {
		short revents = watch->pfds[i].revents;
		if (revents == 0) {
			continue;
		}
		if ((revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
			if (watch->devices[i].fd >= 0) {
				close(watch->devices[i].fd);
				watch->devices[i].fd = -1;
			}
			watch->pfds[i].fd = -1;
			continue;
		}
		if ((revents & POLLIN) != 0 && watch->devices[i].fd >= 0) {
			if (nc_process_device_events(&watch->devices[i], threshold_sq)) {
				woke = true;
			}
			if (watch->devices[i].fd < 0) {
				watch->pfds[i].fd = -1;
			}
		}
	}
	return woke;
}

/* --- Gamescope / X11 black overlay + GAMESCOPE_INPUT_COUNTER watcher --- */

struct NcGamescopeOverlayStorage {
	Display *display;
	Window window;
	Pixmap cursor_pixmap;
	Cursor empty_cursor;
	Atom input_counter_atom;
	bool has_input_counter;
	unsigned long armed_input_counter;
	bool has_armed_pointer;
	int armed_x;
	int armed_y;
};

static bool nc_read_root_cardinal(Display *display, Atom atom, unsigned long *out_value) {
	if (display == NULL || atom == None || out_value == NULL) {
		return false;
	}
	Atom actual_type = None;
	int actual_format = 0;
	unsigned long nitems = 0;
	unsigned long bytes_after = 0;
	unsigned char *prop = NULL;
	int status = XGetWindowProperty(
		display,
		DefaultRootWindow(display),
		atom,
		0L,
		1L,
		False,
		XA_CARDINAL,
		&actual_type,
		&actual_format,
		&nitems,
		&bytes_after,
		&prop
	);
	bool ok = false;
	if (status == Success && prop != NULL) {
		if (actual_type == XA_CARDINAL && actual_format == 32 && nitems >= 1) {
			*out_value = *(const unsigned long *)prop;
			ok = true;
		}
		XFree(prop);
	}
	return ok;
}

static Display *nc_open_gamescope_display(void) {
	const char *env_display = getenv("DISPLAY");
	if (env_display != NULL && env_display[0] != '\0') {
		Display *d = XOpenDisplay(env_display);
		if (d != NULL) {
			return d;
		}
	}
	struct stat st;
	if (stat("/tmp/.X11-unix/X0", &st) == 0) {
		return XOpenDisplay(":0");
	}
	return NULL;
}

NcGamescopeOverlay nc_gamescope_overlay_open(void) {
	Display *display = nc_open_gamescope_display();
	if (display == NULL) {
		return NULL;
	}
	NcGamescopeOverlay overlay = calloc(1, sizeof(*overlay));
	if (overlay == NULL) {
		XCloseDisplay(display);
		return NULL;
	}
	overlay->display = display;

	int screen = DefaultScreen(display);
	Window root = RootWindow(display, screen);
	unsigned int width = (unsigned int)DisplayWidth(display, screen);
	unsigned int height = (unsigned int)DisplayHeight(display, screen);
	overlay->window = XCreateSimpleWindow(
		display,
		root,
		0,
		0,
		width > 0 ? width : 1280U,
		height > 0 ? height : 800U,
		0,
		0,
		BlackPixel(display, screen)
	);

	XStoreName(display, overlay->window, "Night Curtain");
	XClassHint class_hint;
	class_hint.res_name = (char *)"night-curtain";
	class_hint.res_class = (char *)"night-curtain";
	XSetClassHint(display, overlay->window, &class_hint);

	Atom wm_state = XInternAtom(display, "_NET_WM_STATE", False);
	Atom fullscreen = XInternAtom(display, "_NET_WM_STATE_FULLSCREEN", False);
	XChangeProperty(
		display,
		overlay->window,
		wm_state,
		XA_ATOM,
		32,
		PropModeReplace,
		(const unsigned char *)&fullscreen,
		1
	);

	/* Mark as a Gamescope external overlay so it sits above Game Mode UI and
	 * absorbs stray wake touches instead of clicking Steam underneath. */
	Atom external_overlay = XInternAtom(display, "GAMESCOPE_EXTERNAL_OVERLAY", False);
	unsigned long one = 1UL;
	XChangeProperty(
		display,
		overlay->window,
		external_overlay,
		XA_CARDINAL,
		32,
		PropModeReplace,
		(const unsigned char *)&one,
		1
	);

	overlay->input_counter_atom = XInternAtom(display, "GAMESCOPE_INPUT_COUNTER", True);

	XSelectInput(
		display,
		overlay->window,
		ExposureMask | ButtonPressMask | KeyPressMask | PointerMotionMask
	);

	char blank_bits = 0;
	overlay->cursor_pixmap = XCreateBitmapFromData(display, overlay->window, &blank_bits, 1, 1);
	XColor black;
	memset(&black, 0, sizeof(black));
	overlay->empty_cursor = XCreatePixmapCursor(
		display,
		overlay->cursor_pixmap,
		overlay->cursor_pixmap,
		&black,
		&black,
		0,
		0
	);
	XDefineCursor(display, overlay->window, overlay->empty_cursor);

	XMapRaised(display, overlay->window);
	XClearWindow(display, overlay->window);
	XFlush(display);
	return overlay;
}

void nc_gamescope_overlay_close(NcGamescopeOverlay overlay) {
	if (overlay == NULL) {
		return;
	}
	if (overlay->display != NULL) {
		if (overlay->empty_cursor != None) {
			XFreeCursor(overlay->display, overlay->empty_cursor);
		}
		if (overlay->cursor_pixmap != None) {
			XFreePixmap(overlay->display, overlay->cursor_pixmap);
		}
		if (overlay->window != None) {
			XDestroyWindow(overlay->display, overlay->window);
		}
		XFlush(overlay->display);
		XCloseDisplay(overlay->display);
		overlay->display = NULL;
	}
	free(overlay);
}

void nc_gamescope_overlay_arm(NcGamescopeOverlay overlay) {
	if (overlay == NULL || overlay->display == NULL) {
		return;
	}
	while (XPending(overlay->display) > 0) {
		XEvent ev;
		XNextEvent(overlay->display, &ev);
		if (ev.type == Expose) {
			XClearWindow(overlay->display, overlay->window);
		}
	}
	XFlush(overlay->display);

	overlay->has_armed_pointer = false;
	Window root_ret = None;
	Window child_ret = None;
	int root_x = 0;
	int root_y = 0;
	int win_x = 0;
	int win_y = 0;
	unsigned int mask_ret = 0;
	if (XQueryPointer(overlay->display, overlay->window, &root_ret, &child_ret, &root_x, &root_y, &win_x, &win_y, &mask_ret)) {
		overlay->armed_x = root_x;
		overlay->armed_y = root_y;
		overlay->has_armed_pointer = true;
	}

	unsigned long counter = 0;
	overlay->has_input_counter = nc_read_root_cardinal(overlay->display, overlay->input_counter_atom, &counter);
	overlay->armed_input_counter = counter;
}

bool nc_gamescope_overlay_poll_activity(NcGamescopeOverlay overlay, double move_threshold_px) {
	if (overlay == NULL || overlay->display == NULL) {
		return false;
	}
	double threshold = move_threshold_px >= 1.0 ? move_threshold_px : 1.0;
	double threshold_sq = threshold * threshold;
	bool woke = false;

	while (XPending(overlay->display) > 0) {
		XEvent ev;
		XNextEvent(overlay->display, &ev);
		if (ev.type == ButtonPress || ev.type == KeyPress) {
			woke = true;
		} else if (ev.type == MotionNotify) {
			if (!overlay->has_armed_pointer) {
				overlay->armed_x = ev.xmotion.x_root;
				overlay->armed_y = ev.xmotion.y_root;
				overlay->has_armed_pointer = true;
			} else {
				double dx = (double)(ev.xmotion.x_root - overlay->armed_x);
				double dy = (double)(ev.xmotion.y_root - overlay->armed_y);
				if ((dx * dx + dy * dy) >= threshold_sq) {
					woke = true;
				}
			}
		} else if (ev.type == Expose) {
			XClearWindow(overlay->display, overlay->window);
			XFlush(overlay->display);
		}
	}

	if (!woke && overlay->has_input_counter) {
		unsigned long current = 0;
		if (nc_read_root_cardinal(overlay->display, overlay->input_counter_atom, &current)) {
			if (current != overlay->armed_input_counter) {
				woke = true;
			}
		}
	}
	return woke;
}
