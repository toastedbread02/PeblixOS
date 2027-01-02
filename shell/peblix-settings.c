/* peblix-settings. Every control here does something real; changes apply immediately. */
#define _GNU_SOURCE
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include "ui.h"

static GtkWidget *window, *stack;

/* ---- small helpers ---- */

static GtkWidget *page(const char *id, const char *title) {
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
	g_object_set(box, "margin", 20, NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), box);
	gtk_stack_add_titled(GTK_STACK(stack), scroll, id, title);
	return box;
}

static GtkWidget *add(GtkWidget *box, GtkWidget *w) {
	gtk_box_pack_start(GTK_BOX(box), w, FALSE, FALSE, 0);
	return w;
}

static GtkWidget *text(GtkWidget *box, const char *s) {
	GtkWidget *label = gtk_label_new(s);
	gtk_label_set_xalign(GTK_LABEL(label), 0);
	gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
	return add(box, label);
}

static GtkWidget *button(GtkWidget *box, const char *label, GCallback action, gpointer data) {
	GtkWidget *b = gtk_button_new_with_label(label);
	gtk_widget_set_halign(b, GTK_ALIGN_START);
	g_signal_connect(b, "clicked", action, data);
	return add(box, b);
}

static gboolean confirm(const char *question) {
	GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL,
		GTK_MESSAGE_QUESTION, GTK_BUTTONS_OK_CANCEL, "%s", question);
	gboolean yes = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK;
	gtk_widget_destroy(d);
	return yes;
}

static void run(const char *command) { g_spawn_command_line_async(command, NULL); }

/* a group of radio buttons that save `setting` */
static void chose(GtkToggleButton *b, gpointer setting) {
	if (gtk_toggle_button_get_active(b)) save(setting, g_object_get_data(G_OBJECT(b), "value"));
}

static GtkWidget *option(GtkWidget *box, GtkWidget *group, const char *setting,
		const char *label, const char *value, const char *fallback) {
	char saved[256];
	if (!load(setting, saved, sizeof(saved))) g_strlcpy(saved, fallback, sizeof(saved));
	GtkWidget *b = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(group), label);
	g_object_set_data_full(G_OBJECT(b), "value", g_strdup(value), g_free);
	add(box, b);
	if (!strcmp(value, saved)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), TRUE);
	g_signal_connect(b, "toggled", G_CALLBACK(chose), (gpointer)setting);
	return group ? group : b;
}

static void flipped(GtkToggleButton *b, gpointer setting) {
	save(setting, gtk_toggle_button_get_active(b) ? "1" : "0");
}

static void check(GtkWidget *box, const char *setting, const char *label) {
	char saved[8];
	load(setting, saved, sizeof(saved));
	GtkWidget *b = gtk_check_button_new_with_label(label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), !strcmp(saved, "1"));
	g_signal_connect(b, "toggled", G_CALLBACK(flipped), (gpointer)setting);
	add(box, b);
}

/* ---- appearance ---- */

/* terminals pick this up when they are opened */
static void write_terminal_colours(void) {
	struct colors c = theme();
	char *dir = g_build_filename(g_get_home_dir(), ".config", "foot", NULL);
	g_mkdir_with_parents(dir, 0755);
	char *path = g_build_filename(dir, "foot.ini", NULL);
	char *ini = g_strdup_printf("include=/etc/xdg/foot/foot.ini\n[colors]\nbackground=%06x\nforeground=%06x\n", c.card, c.fg);
	g_file_set_contents(path, ini, -1, NULL);
	g_free(ini);
	g_free(path);
	g_free(dir);
}

static void themed(GtkToggleButton *b, gpointer data) {
	if (!gtk_toggle_button_get_active(b)) return;
	write_terminal_colours();
	apply_theme();
}

static void pick_picture(GtkButton *b, gpointer data) {
	/* not GtkFileChooserDialog: it picks its own size, bigger than the screen */
	GtkWidget *dialog = gtk_dialog_new_with_buttons("Choose a picture", GTK_WINDOW(window), GTK_DIALOG_MODAL,
		"Cancel", GTK_RESPONSE_CANCEL, "Use", GTK_RESPONSE_ACCEPT, NULL);
	GtkWidget *chooser = gtk_file_chooser_widget_new(GTK_FILE_CHOOSER_ACTION_OPEN);
	gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser), g_get_home_dir());
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), chooser, TRUE, TRUE, 0);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 640, 440);
	gtk_widget_show_all(dialog);
	GtkFileFilter *filter = gtk_file_filter_new();
	gtk_file_filter_add_pixbuf_formats(filter);
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
		char *source = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
		GError *err = NULL;
		GdkPixbuf *picture = gdk_pixbuf_new_from_file(source, &err);
		if (picture) { /* keep our own PNG copy, so it survives the original moving */
			char *copy = g_build_filename(g_get_home_dir(), ".config", "peblix", "custom.png", NULL);
			if (gdk_pixbuf_save(picture, copy, "png", &err, NULL)) save("wallpaper", copy);
			g_free(copy);
			g_object_unref(picture);
		}
		if (err) { confirm(err->message); g_error_free(err); }
		g_free(source);
	}
	gtk_widget_destroy(dialog);
}

static void paper_chosen(GtkButton *b, gpointer path) { save("wallpaper", path); }

static void appearance(void) {
	GtkWidget *box = page("appearance", "Appearance"), *group = NULL;
	text(box, "Mode");
	const char *modes[][2] = {{"Light", "light"}, {"Dark", "dark"}};
	for (int i = 0; i < 2; i++) {
		group = option(box, group, "theme", modes[i][0], modes[i][1], "light");
	}
	for (GSList *l = gtk_radio_button_get_group(GTK_RADIO_BUTTON(group)); l; l = l->next)
		g_signal_connect_after(l->data, "toggled", G_CALLBACK(themed), NULL);
	text(box, "Accent colour");
	group = NULL;
	for (int i = 0; i < ACCENTS; i++) group = option(box, group, "accent", accents[i].name, accents[i].name, "Cyan");
	for (GSList *l = gtk_radio_button_get_group(GTK_RADIO_BUTTON(group)); l; l = l->next)
		g_signal_connect_after(l->data, "toggled", G_CALLBACK(themed), NULL);

	text(box, "Wallpaper");
	GtkWidget *row = add(box, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12));
	for (int i = 0; i < WALLPAPERS; i++) {
		GtkWidget *b = gtk_button_new();
		GdkPixbuf *thumb = gdk_pixbuf_new_from_file_at_scale(wallpapers[i].path, 150, 90, TRUE, NULL);
		GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
		add(content, gtk_image_new_from_pixbuf(thumb));
		add(content, gtk_label_new(wallpapers[i].name));
		gtk_container_add(GTK_CONTAINER(b), content);
		g_signal_connect(b, "clicked", G_CALLBACK(paper_chosen), (gpointer)wallpapers[i].path);
		add(row, b);
		g_clear_object(&thumb);
	}
	button(box, "Choose your own picture…", G_CALLBACK(pick_picture), NULL);
}

/* ---- display ---- */

static void mode_chosen(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
	if (row) save("mode", gtk_label_get_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(row)))));
}

static void display(void) {
	GtkWidget *box = page("display", "Display");
	text(box, "Resolution");
	GtkWidget *list = add(box, gtk_list_box_new());
	char path[512], line[32], saved[32], seen[4096] = " ";
	load("mode", saved, sizeof(saved));
	config_path(path, sizeof(path), "modes");
	FILE *f = fopen(path, "r");
	while (f && fgets(line, sizeof(line), f)) {
		g_strstrip(line);
		char *key = g_strdup_printf(" %s ", line);
		if (!strstr(seen, key) && strlen(seen) + strlen(key) < sizeof(seen)) {
			strcat(seen, line);
			strcat(seen, " ");
			GtkWidget *label = gtk_label_new(line);
			gtk_label_set_xalign(GTK_LABEL(label), 0);
			gtk_container_add(GTK_CONTAINER(list), label);
			if (!strcmp(line, saved))
				gtk_list_box_select_row(GTK_LIST_BOX(list), GTK_LIST_BOX_ROW(gtk_widget_get_parent(label)));
		}
		g_free(key);
	}
	if (f) fclose(f);
	else text(box, "This screen reports no selectable resolutions.");
	g_signal_connect(list, "row-selected", G_CALLBACK(mode_chosen), NULL);
}

/* ---- sound (ALSA mixer) ---- */

static int level = 60; /* volume to return to after unmuting */
static GtkWidget *mute_box;

static void set_volume(int percent) {
	char command[64];
	snprintf(command, sizeof(command), "amixer -q -M sset Peblix %d%%", percent);
	g_spawn_command_line_sync(command, NULL, NULL, NULL, NULL);
}

static void volume_changed(GtkRange *r, gpointer data) {
	level = (int)gtk_range_get_value(r);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(mute_box), FALSE);
	set_volume(level);
}

static void muted(GtkToggleButton *b, gpointer data) {
	set_volume(gtk_toggle_button_get_active(b) ? 0 : level);
}

static void test_sound(GtkButton *b, gpointer data) { run("timeout 1 speaker-test -t sine -f 523"); }

static char *read_volume(void) {
	char *out = NULL;
	int status = -1;
	g_spawn_command_line_sync("amixer -M sget Peblix", &out, NULL, &status, NULL);
	if (status == 0 && out && strstr(out, "%]")) return out;
	g_free(out);
	return NULL;
}

static void sound(void) {
	GtkWidget *box = page("sound", "Sound");
	char *out = read_volume();
	if (!out) { /* playing a moment of silence creates the control */
		g_spawn_command_line_sync("aplay -q -f cd -d 1 /dev/zero", NULL, NULL, NULL, NULL);
		run("amixer -q sset Master 100% unmute");
		set_volume(level);
		out = read_volume();
	}
	if (!out) {
		text(box, "No sound card was found.");
		return;
	}
	char *at = strstr(out, "%]");
	while (at > out && at[-1] != '[') at--;
	int percent = atoi(at);
	if (percent) level = percent;
	text(box, "Volume");
	GtkWidget *scale = add(box, gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1));
	gtk_range_set_value(GTK_RANGE(scale), percent);
	mute_box = add(box, gtk_check_button_new_with_label("Mute"));
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(mute_box), percent == 0);
	g_signal_connect(scale, "value-changed", G_CALLBACK(volume_changed), NULL);
	g_signal_connect(mute_box, "toggled", G_CALLBACK(muted), NULL);
	button(box, "Play test sound", G_CALLBACK(test_sound), NULL);
	g_free(out);
}

/* ---- keyboard and mouse ---- */

static void keyboard(void) {
	GtkWidget *box = page("keyboard", "Keyboard"), *group = NULL;
	text(box, "Layout");
	for (int i = 0; i < CHOICES; i++) group = option(box, group, "keyboard", layouts[i].name, layouts[i].xkb, "us");
	text(box, "Key repeat");
	group = NULL;
	const char *repeat[][2] = {{"Slow", "15 800"}, {"Normal", "25 600"}, {"Fast", "40 300"}, {"Off", "0 600"}};
	for (int i = 0; i < 4; i++) group = option(box, group, "repeat", repeat[i][0], repeat[i][1], "25 600");
	GtkWidget *entry = add(box, gtk_entry_new());
	gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Type here to try it");
}

static void mouse(void) {
	GtkWidget *box = page("mouse", "Mouse");
	check(box, "natural-scroll", "Natural scrolling (content follows your fingers)");
	check(box, "left-handed", "Left-handed (swap the buttons)");
}

/* ---- date and time ---- */

static void zone_chosen(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
	if (row) save("timezone", gtk_label_get_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(row)))));
}

static gboolean zone_matches(GtkListBoxRow *row, gpointer entry) {
	char *zone = g_utf8_strdown(gtk_label_get_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(row)))), -1);
	char *want = g_utf8_strdown(gtk_entry_get_text(GTK_ENTRY(entry)), -1);
	gboolean yes = strstr(zone, want) != NULL;
	g_free(zone);
	g_free(want);
	return yes;
}

static int by_name(gconstpointer a, gconstpointer b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void date_time(void) {
	GtkWidget *box = page("time", "Date & Time"), *group = NULL;
	text(box, "Clock");
	group = option(box, group, "clock", "24-hour", "24", "24");
	option(box, group, "clock", "12-hour", "12", "24");
	text(box, "Time zone");
	GtkWidget *search = add(box, gtk_search_entry_new());
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_size_request(scroll, -1, 200);
	GtkWidget *list = gtk_list_box_new();
	gtk_container_add(GTK_CONTAINER(scroll), list);
	add(box, scroll);
	char saved[64], line[512], zone[64];
	if (!load("timezone", saved, sizeof(saved))) strcpy(saved, "Europe/Zurich");
	GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(names, g_strdup("UTC"));
	FILE *f = fopen("/usr/share/zoneinfo/zone1970.tab", "r");
	while (f && fgets(line, sizeof(line), f))
		if (line[0] != '#' && sscanf(line, "%*s %*s %63s", zone) == 1) g_ptr_array_add(names, g_strdup(zone));
	if (f) fclose(f);
	g_ptr_array_sort(names, by_name);
	for (guint i = 0; i < names->len; i++) {
		GtkWidget *label = gtk_label_new(names->pdata[i]);
		gtk_label_set_xalign(GTK_LABEL(label), 0);
		gtk_container_add(GTK_CONTAINER(list), label);
		if (!strcmp(names->pdata[i], saved))
			gtk_list_box_select_row(GTK_LIST_BOX(list), GTK_LIST_BOX_ROW(gtk_widget_get_parent(label)));
	}
	g_ptr_array_free(names, TRUE);
	gtk_list_box_set_filter_func(GTK_LIST_BOX(list), zone_matches, search, NULL);
	g_signal_connect_swapped(search, "search-changed", G_CALLBACK(gtk_list_box_invalidate_filter), list);
	g_signal_connect(list, "row-selected", G_CALLBACK(zone_chosen), NULL);
}

/* ---- general and about ---- */

static void setup_again(GtkButton *b, gpointer data) { run("peblix-panel welcome"); }

static void reset(GtkButton *b, gpointer data) {
	if (!confirm("Put every setting back to its default?")) return;
	const char *names[] = {"theme", "accent", "wallpaper", "custom.png", "timezone", "clock",
		"keyboard", "repeat", "natural-scroll", "left-handed", "mode"};
	char path[512];
	for (unsigned i = 0; i < G_N_ELEMENTS(names); i++) {
		config_path(path, sizeof(path), names[i]);
		g_remove(path);
	}
	write_terminal_colours();
	save("theme", "light"); /* also tells the compositor to re-read everything */
	gtk_widget_destroy(window); /* reopen to see the defaults */
}

static void power(GtkButton *b, gpointer command) {
	if (confirm("Are you sure? Unsaved work will be lost.")) run(command);
}

/* sudo checks the password for us */
static gboolean password_ok(const char *password) {
	GSubprocess *p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE,
		NULL, "sudo", "-k", "-S", "-p", "", "true", NULL);
	if (!p) return FALSE;
	char *line = g_strconcat(password, "\n", NULL);
	gboolean ok = g_subprocess_communicate_utf8(p, line, NULL, NULL, NULL, NULL) && g_subprocess_get_successful(p);
	g_free(line);
	g_object_unref(p);
	return ok;
}

static void factory_reset(GtkButton *b, gpointer data) {
	GtkWidget *d = gtk_dialog_new_with_buttons("Factory reset", GTK_WINDOW(window), GTK_DIALOG_MODAL,
		"Cancel", GTK_RESPONSE_CANCEL, "Continue", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
	GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(d)), *entry = gtk_entry_new();
	g_object_set(content, "margin", 12, "spacing", 8, NULL);
	gtk_entry_set_visibility(GTK_ENTRY(entry), FALSE);
	gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
	gtk_container_add(GTK_CONTAINER(content), gtk_label_new("Enter your password"));
	gtk_container_add(GTK_CONTAINER(content), entry);
	gtk_widget_show_all(d);
	int answer = gtk_dialog_run(GTK_DIALOG(d));
	gboolean ok = answer == GTK_RESPONSE_OK && password_ok(gtk_entry_get_text(GTK_ENTRY(entry)));
	gtk_widget_destroy(d);
	if (answer != GTK_RESPONSE_OK) return;
	if (!ok) {
		confirm("Wrong password. Nothing was changed.");
		return;
	}
	if (!confirm("Erase ALL your files and settings and restart? This cannot be undone.")) return;
	/* empty the home folder, then put the starter files back */
	run("sh -c 'find \"$HOME\" -mindepth 1 -delete; cp -a /etc/skel/. \"$HOME\"; systemctl reboot'");
}

static void general(void) {
	GtkWidget *box = page("general", "General");
	button(box, "Run setup again", G_CALLBACK(setup_again), NULL);
	button(box, "Reset all settings", G_CALLBACK(reset), NULL);
	button(box, "Factory reset…", G_CALLBACK(factory_reset), NULL);
	button(box, "Restart", G_CALLBACK(power), "systemctl reboot");
	button(box, "Shut down", G_CALLBACK(power), "systemctl poweroff");
}

/* the value after "key" on its line in a /proc file */
static char *proc_value(const char *file, const char *key) {
	char line[512];
	FILE *f = fopen(file, "r");
	char *result = NULL;
	while (f && !result && fgets(line, sizeof(line), f))
		if (g_str_has_prefix(line, key) && strchr(line, ':')) result = g_strstrip(g_strdup(strchr(line, ':') + 1));
	if (f) fclose(f);
	return result ? result : g_strdup("unknown");
}

static void about(void) {
	GtkWidget *box = page("about", "About");
	struct utsname u;
	struct statvfs disk = {0};
	uname(&u);
	statvfs("/", &disk);
	char *base = g_get_os_info("PRETTY_NAME"), *cpu = proc_value("/proc/cpuinfo", "model name");
	char *mem = proc_value("/proc/meminfo", "MemTotal");
	char *s = g_strdup_printf("PeblixOS\nBased on %s\nKernel %s\nProcessor: %s\nMemory: %.1f GB\nFree space: %.1f GB",
		base ? base : "Linux", u.release, cpu, atol(mem) / 1048576.0, disk.f_bavail * (double)disk.f_frsize / 1e9);
	text(box, s);
	g_free(s); g_free(base); g_free(cpu); g_free(mem);
}

int main(int argc, char **argv) {
	gtk_init(&argc, &argv);
	ui_init();
	window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(window), "Settings");
	gtk_window_set_default_size(GTK_WINDOW(window), 640, 460);
	GtkWidget *header = gtk_header_bar_new();
	gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
	gtk_header_bar_set_title(GTK_HEADER_BAR(header), "Settings");
	gtk_window_set_titlebar(GTK_WINDOW(window), header);
	g_signal_connect(window, "destroy", gtk_main_quit, NULL);

	GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	gtk_container_add(GTK_CONTAINER(window), row);
	GtkWidget *sidebar = gtk_stack_sidebar_new();
	stack = gtk_stack_new();
	gtk_stack_sidebar_set_stack(GTK_STACK_SIDEBAR(sidebar), GTK_STACK(stack));
	add(row, sidebar);
	gtk_box_pack_start(GTK_BOX(row), stack, TRUE, TRUE, 0);

	appearance();
	display();
	sound();
	keyboard();
	mouse();
	date_time();
	general();
	about();

	gtk_widget_show_all(window);
	if (argc > 1) gtk_stack_set_visible_child_name(GTK_STACK(stack), argv[1]);
	gtk_main();
	return 0;
}
