/* Choices shared by the setup screen and Settings, saved as files in ~/.config/peblix/. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *zones[] = {"Europe/Zurich", "Europe/London", "America/New_York",
	"America/Los_Angeles", "Asia/Tokyo", "UTC"};
static const struct { const char *name, *xkb; } layouts[] = {{"US English", "us"},
	{"Swiss German", "ch"}, {"Swiss German (Mac)", "ch de_mac"}, {"Swiss French", "ch fr"},
	{"German", "de"}, {"British English", "gb"}};
#define CHOICES 6
/* the first one is the default */
static const struct { const char *name, *path; } wallpapers[] = {
	{"Hills", "/usr/share/peblix/wallpaper.png"},
	{"Circles", "/usr/share/peblix/wallpaper-circles.png"}};
#define WALLPAPERS 2

/* light/dark theme and accent colour, as 0xrrggbb */
struct colors { unsigned card, fg, muted, accent, soft; int dark; };
static const struct { const char *name; unsigned accent, soft; } accents[] = {
	{"Cyan", 0x78cdd6, 0xd4f4f6}, {"Lavender", 0xa9a3f2, 0xe4e2fd},
	{"Rose", 0xee9bb3, 0xfbe0e8}, {"Sage", 0x9ccc9a, 0xe0f1df}};
#define ACCENTS 4

static void config_path(char *out, size_t n, const char *name) {
	snprintf(out, n, "%s/.config/peblix/%s", getenv("HOME"), name);
}

/* first line of a setting into out; returns the file's change time, 0 if unset */
static long load(const char *name, char *out, int n) {
	char path[512];
	struct stat st = {0};
	out[0] = 0;
	config_path(path, sizeof(path), name);
	FILE *f = fopen(path, "r");
	if (!f) return 0;
	if (fgets(out, n, f)) {
		for (char *p = out; *p; p++) if (*p == '\n') *p = 0;
		fstat(fileno(f), &st);
	}
	fclose(f);
	return st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000;
}

static void save(const char *name, const char *value) {
	char path[512];
	snprintf(path, sizeof(path), "%s/.config", getenv("HOME"));
	mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/.config/peblix", getenv("HOME"));
	mkdir(path, 0755);
	config_path(path, sizeof(path), name);
	FILE *f = fopen(path, "w");
	if (f) { fprintf(f, "%s\n", value); fclose(f); }
	/* the compositor re-reads keyboard, mouse and display settings on SIGHUP */
	const char *wm = getenv("PEBLIX_WM_PID");
	if (wm && atoi(wm) > 1) kill(atoi(wm), SIGHUP);
}

static struct colors theme(void) {
	char value[32];
	load("theme", value, sizeof(value));
	struct colors c = {0xfffdfa, 0x2b3438, 0xf2f0ec, accents[0].accent, accents[0].soft, 0};
	if (!strcmp(value, "dark")) { c.card = 0x232a2f; c.fg = 0xe8eef0; c.muted = 0x323b41; c.dark = 1; }
	load("accent", value, sizeof(value));
	for (int i = 0; i < ACCENTS; i++)
		if (!strcmp(value, accents[i].name)) { c.accent = accents[i].accent; c.soft = accents[i].soft; }
	return c;
}
