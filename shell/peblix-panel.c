/* peblix-panel: floating top bar, or the dock when run as "peblix-panel dock". A layer-shell client drawing with cairo into shared memory. */
#define _GNU_SOURCE
#include <cairo.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include "layer-shell.h"
#include "choices.h"

#define HEIGHT 52 /* panel: 40 px bar + room for its shadow */
#define DOCK_H 90
#define ICON 56
#define STEP 68 /* icon + gap */

/* dock entries; only things that really exist go here */
static const struct { const char *cmd, *glyph; } apps[] = {{"foot", ">_"}, {"peblix-files", NULL}, {"peblix-settings", ""},
	{"peblix-launcher", "::"}, {"peblix-monitor", "~"}}; /* NULL = folder, "" = gear, "::" = grid, "~" = graph */
#define APPS ((int)(sizeof(apps) / sizeof(apps[0])))
static int wallpaper, dock, welcome, height = HEIGHT, hover = -1;

/* first-run setup screen */
#define CARD_W 520
#define CARD_H 500
static int page, chosen[2] = {0, 0}; /* time zone, keyboard */
/* use the chosen time zone, if any; returns when it changed */
static long load_zone(void) {
	char zone[64];
	long changed = load("timezone", zone, sizeof(zone));
	if (changed) { setenv("TZ", zone, 1); tzset(); }
	return changed;
}

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct zwlr_layer_shell_v1 *shell;
static struct wl_surface *surface;
static struct wl_pointer *pointer;
static int width, running = 1;
static double px, py;

static void draw(void);

/* changes whenever a setting this program shows changes */
static long stamp(void) {
	static const char *names[] = {"theme", "accent", "wallpaper", "timezone", "clock"};
	char value[256];
	long sum = 0;
	for (int i = 0; i < 5; i++) sum = sum * 31 + load(names[i], value, sizeof(value));
	return sum;
}

static void colour(cairo_t *c, unsigned rgb) {
	cairo_set_source_rgb(c, (rgb >> 16) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0);
}

static void rounded(cairo_t *c, double x, double y, double w, double h, double r) {
	cairo_new_sub_path(c);
	cairo_arc(c, x + w - r, y + r, r, -1.5708, 0);
	cairo_arc(c, x + w - r, y + h - r, r, 0, 1.5708);
	cairo_arc(c, x + r, y + h - r, r, 1.5708, 3.1416);
	cairo_arc(c, x + r, y + r, r, 3.1416, 4.7124);
	cairo_close_path(c);
}

static void card(cairo_t *c, double w, double h, double r) {
	for (int i = 6; i > 0; i--) { /* soft shadow: stacked faint outlines */
		rounded(c, 6 - i, 8 - i, w + 2 * i, h + 2 * i, r + i);
		cairo_set_source_rgba(c, 0.15, 0.2, 0.25, 0.018);
		cairo_fill(c);
	}
	rounded(c, 6, 4, w, h, r);
	colour(c, theme().card);
	cairo_fill(c);
}

static void label(cairo_t *c, double x, double y, double size, const char *s) {
	cairo_set_font_size(c, size);
	colour(c, theme().fg);
	cairo_move_to(c, x, y);
	cairo_show_text(c, s);
}

static void pill(cairo_t *c, double x, double y, double w, unsigned fill, const char *s) {
	rounded(c, x, y, w, 40, 14);
	colour(c, fill);
	cairo_fill(c);
	label(c, x + 18, y + 26, 15, s);
}

static void draw_welcome(cairo_t *c) {
	static const char *titles[] = {"Welcome to PeblixOS", "Time zone", "Keyboard", "Getting around"};
	label(c, 36, 62, 26, titles[page]);
	if (page == 0) {
		label(c, 36, 120, 15, "Let's set up a few things. It takes a minute.");
		label(c, 36, 150, 15, "On the live USB, choices last until you shut down.");
	} else if (page == 1 || page == 2) {
		for (int i = 0; i < CHOICES; i++) {
			int on = i == chosen[page - 1];
			pill(c, 36, 90 + i * 48, CARD_W - 72, on ? theme().accent : theme().muted,
				page == 1 ? zones[i] : layouts[i].name);
		}
	} else {
		const char *tips[] = {"Drag a title bar to move a window.", "Drag any edge to resize it.",
			"Alt (Option) + drag moves from anywhere.", "Alt + Return opens a terminal.",
			"Ctrl + Alt + Backspace leaves the desktop."};
		for (int i = 0; i < 5; i++) label(c, 36, 120 + i * 34, 15, tips[i]);
	}
	if (page > 0) pill(c, 36, CARD_H - 72, 110, theme().muted, "Back");
	pill(c, CARD_W - 156, CARD_H - 72, 120, theme().accent, page == 3 ? "Start" : "Next");
}

static void click_welcome(void) {
	if ((page == 1 || page == 2) && px >= 36 && px < CARD_W - 36 && py >= 90 && py < 90 + CHOICES * 48) {
		chosen[page - 1] = (py - 90) / 48;
	} else if (py >= CARD_H - 72 && py < CARD_H - 32 && px >= CARD_W - 156 && px < CARD_W - 36) {
		if (page == 1) save("timezone", zones[chosen[0]]);
		if (page == 2) save("keyboard", layouts[chosen[1]].xkb);
		if (page == 3) { save("setup-done", "1"); running = 0; return; }
		page++;
	} else if (page > 0 && py >= CARD_H - 72 && py < CARD_H - 32 && px >= 36 && px < 146) {
		page--;
	} else {
		return;
	}
	draw();
}

/* which dock icon is under the pointer, or -1 */
static int hit(void) {
	for (int i = 0; i < APPS; i++) {
		double x = 18 + i * STEP;
		if (px >= x && px < x + ICON && py >= 14 && py < 14 + ICON) return i;
	}
	return -1;
}

static void text(cairo_t *c, double x, const char *s) {
	colour(c, theme().fg);
	cairo_move_to(c, x, 29);
	cairo_show_text(c, s);
}

static void release(void *data, struct wl_buffer *buffer) { wl_buffer_destroy(buffer); }
static const struct wl_buffer_listener buffer_listener = {release};

/* fit: the whole picture, same proportions. Leftover strips continue its edge colours. */
static void draw_wallpaper(cairo_t *c) {
	cairo_surface_t *image = NULL;
	char chosen_path[256];
	load("wallpaper", chosen_path, sizeof(chosen_path));
	image = cairo_image_surface_create_from_png(chosen_path[0] ? chosen_path : wallpapers[0].path);
	double w = cairo_image_surface_get_width(image), h = cairo_image_surface_get_height(image);
	if (w > 0 && h > 0) {
		double scale = width / w < height / h ? width / w : height / h;
		cairo_translate(c, (width - w * scale) / 2, height - h * scale);
		cairo_scale(c, scale, scale);
		cairo_set_source_surface(c, image, 0, 0);
		cairo_pattern_set_extend(cairo_get_source(c), CAIRO_EXTEND_PAD);
		cairo_paint(c);
	}
	cairo_surface_destroy(image);
}

static void draw(void) {
	if (width <= 0) return;
	int stride = width * 4, size = stride * height;
	int fd = memfd_create("peblix-panel", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, size) < 0) return;
	void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (data == MAP_FAILED) { close(fd); return; }
	cairo_surface_t *image = cairo_image_surface_create_for_data(data, CAIRO_FORMAT_ARGB32, width, height, stride);
	cairo_t *c = cairo_create(image);

	cairo_select_font_face(c, "Pebble Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	if (!wallpaper) card(c, width - 12, height - 12, welcome || dock ? 24 : 14);
	if (wallpaper) {
		draw_wallpaper(c);
	} else if (welcome) {
		draw_welcome(c);
	} else if (dock) {
		cairo_set_font_size(c, 22);
		for (int i = 0; i < APPS; i++) {
			double x = 18 + i * STEP;
			rounded(c, x, 14, ICON, ICON, 16);
			colour(c, i == hover ? theme().accent : theme().soft);
			cairo_fill(c);
			colour(c, 0x2b3438);
			if (apps[i].glyph && !apps[i].glyph[0]) { /* gear */
				for (int t = 0; t < 8; t++) {
					cairo_save(c);
					cairo_translate(c, x + 28, 42);
					cairo_rotate(c, t * 0.7854);
					cairo_rectangle(c, -4, -18, 8, 9);
					cairo_restore(c);
				}
				cairo_fill(c);
				cairo_arc(c, x + 28, 42, 12, 0, 6.2832);
				cairo_new_sub_path(c);
				cairo_arc_negative(c, x + 28, 42, 5, 6.2832, 0);
				cairo_fill(c);
			} else if (apps[i].glyph && apps[i].glyph[0] == ':') { /* app grid */
				for (int k = 0; k < 9; k++) rounded(c, x + 13 + k % 3 * 11, 27 + k / 3 * 11, 8, 8, 2), cairo_fill(c);
			} else if (apps[i].glyph && apps[i].glyph[0] == '~') { /* graph */
				static const int h[] = {14, 26, 20, 32};
				for (int k = 0; k < 4; k++) rounded(c, x + 11 + k * 9, 58 - h[k], 6, h[k], 2), cairo_fill(c);
			} else if (apps[i].glyph) {
				cairo_move_to(c, x + 14, 50);
				cairo_show_text(c, apps[i].glyph);
			} else {
				rounded(c, x + 12, 26, 16, 10, 3); /* folder tab */
				cairo_fill(c);
				rounded(c, x + 12, 31, 32, 24, 4);
				cairo_fill(c);
			}
		}
	} else {
		cairo_set_font_size(c, 15);
		text(c, 24, "PeblixOS");
		char clock[32];
		load_zone();
		time_t now = time(NULL);
		char format[32], hours[8];
		load("clock", hours, sizeof(hours));
		snprintf(format, sizeof(format), "%%a %%-d %%b  %s", !strcmp(hours, "12") ? "%-I:%M %p" : "%H:%M");
		strftime(clock, sizeof(clock), format, localtime(&now));
		cairo_text_extents_t ext;
		cairo_text_extents(c, clock, &ext);
		text(c, width - 24 - ext.x_advance, clock);
	}

	cairo_destroy(c);
	cairo_surface_destroy(image);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	munmap(data, size);
	wl_buffer_add_listener(buffer, &buffer_listener, NULL);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage_buffer(surface, 0, 0, width, height);
	wl_surface_commit(surface);
}

static void configure(void *data, struct zwlr_layer_surface_v1 *ls, uint32_t serial, uint32_t w, uint32_t h) {
	width = w;
	if (wallpaper) height = h;
	zwlr_layer_surface_v1_ack_configure(ls, serial);
	draw();
}
static void closed(void *data, struct zwlr_layer_surface_v1 *ls) { running = 0; }
static const struct zwlr_layer_surface_v1_listener layer_listener = {configure, closed};

static void point(wl_fixed_t x, wl_fixed_t y) {
	px = wl_fixed_to_double(x); py = wl_fixed_to_double(y);
	if (dock && hit() != hover) { hover = hit(); draw(); }
}
static void enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
	point(x, y);
}
static void leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
	if (hover >= 0) { hover = -1; draw(); }
}
static void motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
	point(x, y);
}
static void button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t b, uint32_t state) {
	if (welcome && b == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_PRESSED) click_welcome();
	int i = dock ? hit() : -1;
	if (i >= 0 && b == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_PRESSED && fork() == 0) {
		signal(SIGCHLD, SIG_DFL);
		execlp(apps[i].cmd, apps[i].cmd, (char *)NULL);
		_exit(127);
	}
}
static void axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t a, wl_fixed_t v) {}
/* seat is bound at version 1, so these five events are all that can arrive */
static const struct wl_pointer_listener pointer_listener = {
	.enter = enter, .leave = leave, .motion = motion, .button = button, .axis = axis};

static void global(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version) {
	if (!strcmp(iface, wl_compositor_interface.name)) compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
	else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	else if (!strcmp(iface, wl_seat_interface.name)) seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
	else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name)) shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 1);
}
static void global_remove(void *data, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

int main(int argc, char **argv) {
	dock = argc > 1 && !strcmp(argv[1], "dock");
	welcome = argc > 1 && !strcmp(argv[1], "welcome");
	wallpaper = argc > 1 && !strcmp(argv[1], "wallpaper");
	if (dock) { height = DOCK_H; }
	if (welcome) { height = CARD_H; }
	signal(SIGCHLD, SIG_IGN);
	struct wl_display *display = wl_display_connect(NULL);
	if (!display) return 1;
	wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (!compositor || !shm || !seat || !shell) return 1;

	pointer = wl_seat_get_pointer(seat);
	wl_pointer_add_listener(pointer, &pointer_listener, NULL);
	surface = wl_compositor_create_surface(compositor);
	struct zwlr_layer_surface_v1 *ls = zwlr_layer_shell_v1_get_layer_surface(shell, surface, NULL,
		wallpaper ? ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND : ZWLR_LAYER_SHELL_V1_LAYER_TOP, "peblix-panel");
	if (wallpaper) {
		zwlr_layer_surface_v1_set_anchor(ls, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
			ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
	} else if (welcome) { /* no anchors = centred */
		zwlr_layer_surface_v1_set_size(ls, CARD_W, CARD_H);
	} else if (dock) {
		zwlr_layer_surface_v1_set_anchor(ls, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
		zwlr_layer_surface_v1_set_size(ls, 36 + APPS * STEP - (STEP - ICON), DOCK_H);
		zwlr_layer_surface_v1_set_margin(ls, 0, 0, 6, 0);
	} else {
		zwlr_layer_surface_v1_set_anchor(ls, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
			ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
		zwlr_layer_surface_v1_set_size(ls, 0, HEIGHT);
		zwlr_layer_surface_v1_set_margin(ls, 4, 6, 0, 6);
	}
	zwlr_layer_surface_v1_set_exclusive_zone(ls, wallpaper ? -1 : welcome ? 0 : height);
	zwlr_layer_surface_v1_add_listener(ls, &layer_listener, NULL);
	wl_surface_commit(surface);

	struct pollfd fd = {wl_display_get_fd(display), POLLIN, 0};
	time_t minute = time(NULL) / 60;
	long seen = stamp();
	while (running) {
		wl_display_flush(display);
		if (poll(&fd, 1, 1000) > 0 && wl_display_dispatch(display) < 0) break;
		if (stamp() != seen || (!welcome && !wallpaper && !dock && time(NULL) / 60 != minute)) {
			seen = stamp(); minute = time(NULL) / 60; draw();
		}
	}
	return 0;
}
