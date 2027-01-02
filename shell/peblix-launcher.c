/* peblix-launcher: type to search, Enter or click to open, Esc to close. */
#define _GNU_SOURCE
#include <gio/gdesktopappinfo.h>
#include "ui.h"

static GtkWidget *window, *search, *list;

static void launch(GtkListBox *box, GtkListBoxRow *row, gpointer data) {
	if (!row) return;
	GDesktopAppInfo *app = g_object_get_data(G_OBJECT(row), "app");
	if (g_desktop_app_info_get_boolean(app, "Terminal")) {
		char *argv[] = {"foot", "-e", (char *)g_app_info_get_executable(G_APP_INFO(app)), NULL};
		g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
	} else {
		g_app_info_launch(G_APP_INFO(app), NULL, NULL, NULL);
	}
	gtk_widget_destroy(window);
}

static gboolean matches(GtkListBoxRow *row, gpointer data) {
	GAppInfo *app = g_object_get_data(G_OBJECT(row), "app");
	char *name = g_utf8_strdown(g_app_info_get_name(app), -1);
	char *want = g_utf8_strdown(gtk_entry_get_text(GTK_ENTRY(search)), -1);
	gboolean yes = strstr(name, want) != NULL;
	g_free(name);
	g_free(want);
	return yes;
}

static void first(GtkEntry *entry, gpointer data) { /* Enter opens the first match */
	GList *rows = gtk_container_get_children(GTK_CONTAINER(list));
	for (GList *l = rows; l; l = l->next)
		if (matches(l->data, NULL)) { launch(NULL, l->data, NULL); break; }
	g_list_free(rows);
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer data) {
	if (e->keyval != GDK_KEY_Escape) return FALSE;
	gtk_widget_destroy(window);
	return TRUE;
}

static int by_name(gconstpointer a, gconstpointer b) {
	return g_utf8_collate(g_app_info_get_name((GAppInfo *)a), g_app_info_get_name((GAppInfo *)b));
}

int main(int argc, char **argv) {
	gtk_init(&argc, &argv);
	ui_init();
	window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_default_size(GTK_WINDOW(window), 360, 420);
	GtkWidget *header = gtk_header_bar_new();
	gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
	gtk_header_bar_set_title(GTK_HEADER_BAR(header), "Apps");
	gtk_window_set_titlebar(GTK_WINDOW(window), header);
	g_signal_connect(window, "destroy", gtk_main_quit, NULL);
	g_signal_connect(window, "key-press-event", G_CALLBACK(key), NULL);

	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
	g_object_set(box, "margin", 10, NULL);
	gtk_container_add(GTK_CONTAINER(window), box);
	search = gtk_search_entry_new();
	list = gtk_list_box_new();
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), list);
	gtk_box_pack_start(GTK_BOX(box), search, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);

	GList *apps = g_list_sort(g_app_info_get_all(), by_name);
	for (GList *l = apps; l; l = l->next) {
		GAppInfo *app = l->data;
		const char *id = g_app_info_get_id(app);
		/* foot ships three entries of its own; ours is "Terminal" */
		if (!g_app_info_should_show(app) || !id || g_str_has_prefix(id, "foot")) continue;
		GtkWidget *row = gtk_list_box_row_new();
		GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
		g_object_set(line, "margin", 6, NULL);
		GIcon *icon = g_app_info_get_icon(app);
		GtkWidget *image = icon ? gtk_image_new_from_gicon(icon, GTK_ICON_SIZE_DND)
			: gtk_image_new_from_icon_name("application-x-executable", GTK_ICON_SIZE_DND);
		gtk_box_pack_start(GTK_BOX(line), image, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(line), gtk_label_new(g_app_info_get_name(app)), FALSE, FALSE, 0);
		gtk_container_add(GTK_CONTAINER(row), line);
		g_object_set_data_full(G_OBJECT(row), "app", g_object_ref(app), g_object_unref);
		gtk_container_add(GTK_CONTAINER(list), row);
	}
	g_list_free_full(apps, g_object_unref);

	gtk_list_box_set_filter_func(GTK_LIST_BOX(list), matches, NULL, NULL);
	g_signal_connect_swapped(search, "search-changed", G_CALLBACK(gtk_list_box_invalidate_filter), list);
	g_signal_connect(search, "activate", G_CALLBACK(first), NULL);
	g_signal_connect(list, "row-activated", G_CALLBACK(launch), NULL);
	gtk_widget_show_all(window);
	gtk_widget_grab_focus(search);
	gtk_main();
	return 0;
}
