/* Shared look of the GTK apps. Re-applied when the theme or accent changes. */
#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include "choices.h"

static GtkCssProvider *provider;

static void apply_theme(void) {
	struct colors c = theme();
	g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", c.dark, NULL);
	char *css = g_strdup_printf(
		"headerbar { background: #5f8f99; color: #fffdfa; border: none; box-shadow: none; min-height: 34px; padding: 0 6px; }"
		"headerbar:backdrop { background: #3f5d63; }"
		"headerbar button { color: #fffdfa; background: none; border: none; box-shadow: none; min-height: 24px; min-width: 24px; }"
		"window, iconview, list, row, stacksidebar, entry, treeview.view { background: #%06x; color: #%06x; }"
		"label, radiobutton, checkbutton { color: #%06x; }"
		"button, #bar button { background: #%06x; color: #%06x; border: none; box-shadow: none; text-shadow: none; border-radius: 10px; padding: 4px 12px; }"
		"button:hover, #bar button:hover { background: #%06x; color: #2b3438; }"
		"button.paper:checked, button.suggested { background: #%06x; color: #2b3438; }"
		"button:checked label, button:hover label { color: #2b3438; }"
		"#bar { padding: 8px; }"
		"row:selected, iconview:selected { background: #%06x; color: #2b3438; border-radius: 10px; }"
		"row:selected label { color: #2b3438; }"
		"radio:checked, check:checked, switch:checked, scale highlight { background: #%06x; color: #2b3438; border-color: #%06x; }",
		c.card, c.fg, c.fg, c.muted, c.fg, c.soft, c.accent, c.accent, c.accent, c.accent);
	gtk_css_provider_load_from_data(provider, css, -1, NULL);
	g_free(css);
}

static void config_changed(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent e, gpointer data) {
	apply_theme();
}

static void ui_init(void) {
	provider = gtk_css_provider_new();
	gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
		GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	char *dir = g_build_filename(g_get_home_dir(), ".config", "peblix", NULL);
	g_mkdir_with_parents(dir, 0755);
	GFile *f = g_file_new_for_path(dir);
	GFileMonitor *monitor = g_file_monitor_directory(f, G_FILE_MONITOR_NONE, NULL, NULL); /* lives as long as the app */
	if (monitor) g_signal_connect(monitor, "changed", G_CALLBACK(config_changed), NULL);
	g_object_unref(f);
	g_free(dir);
	apply_theme();
}
