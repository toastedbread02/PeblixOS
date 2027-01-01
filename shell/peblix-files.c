/* peblix-files: the file manager. Browse, open, new folder, rename, trash. */
#include <gtk/gtk.h>
#include <glib/gstdio.h>

enum { COL_NAME, COL_ICON, COL_DIR, N_COLS };

static GtkWidget *window, *view, *back_button, *delete_button;
static GtkListStore *store;
static GFile *folder;
static GFileMonitor *monitor;
static GList *history;

static const char *css =
	"headerbar { background: #5f8f99; color: #fffdfa; border: none; box-shadow: none; min-height: 34px; padding: 0 6px; }"
	"headerbar button { color: #fffdfa; background: none; border: none; box-shadow: none; min-height: 24px; min-width: 24px; }"
	"window, iconview { background: #fffdfa; color: #2b3438; }"
	"#bar { padding: 8px; }"
	"#bar button { background: #f2f0ec; border: none; box-shadow: none; border-radius: 10px; padding: 4px 12px; }"
	"#bar button:hover { background: #d4f4f6; }"
	"iconview:selected { background: #b2e6eb; border-radius: 10px; color: #2b3438; }";

static void error(const char *message) {
	GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL,
		GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", message);
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

static GFile *trash_folder(void) {
	char *path = g_build_filename(g_get_user_data_dir(), "Trash", "files", NULL);
	g_mkdir_with_parents(path, 0700);
	GFile *f = g_file_new_for_path(path);
	g_free(path);
	return f;
}

static gboolean in_trash(void) {
	GFile *trash = trash_folder();
	gboolean yes = g_file_equal(folder, trash) || g_file_has_prefix(folder, trash);
	g_object_unref(trash);
	return yes;
}

static void reload(void) {
	gtk_list_store_clear(store);
	GFileEnumerator *e = g_file_enumerate_children(folder,
		"standard::display-name,standard::name,standard::type,standard::icon,standard::is-hidden",
		G_FILE_QUERY_INFO_NONE, NULL, NULL);
	if (!e) return;
	GtkIconTheme *theme = gtk_icon_theme_get_default();
	GFileInfo *info;
	while ((info = g_file_enumerator_next_file(e, NULL, NULL))) {
		if (!g_file_info_get_is_hidden(info)) {
			GtkIconInfo *icon_info = gtk_icon_theme_lookup_by_gicon(theme,
				g_file_info_get_icon(info), 48, GTK_ICON_LOOKUP_FORCE_SIZE);
			GdkPixbuf *icon = icon_info ? gtk_icon_info_load_icon(icon_info, NULL) : NULL;
			gtk_list_store_insert_with_values(store, NULL, -1,
				COL_NAME, g_file_info_get_name(info), COL_ICON, icon,
				COL_DIR, g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY, -1);
			g_clear_object(&icon);
			g_clear_object(&icon_info);
		}
		g_object_unref(info);
	}
	g_object_unref(e);
}

static void changed(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent event, gpointer data) {
	if (event != G_FILE_MONITOR_EVENT_CHANGED) reload();
}

static void show(GFile *next) { /* takes a reference */
	g_set_object(&folder, next);
	g_object_unref(next);
	g_clear_object(&monitor);
	monitor = g_file_monitor_directory(folder, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL);
	if (monitor) g_signal_connect(monitor, "changed", G_CALLBACK(changed), NULL);
	char *name = g_file_get_basename(folder);
	gtk_window_set_title(GTK_WINDOW(window), in_trash() ? "Trash" : name);
	g_free(name);
	gtk_button_set_label(GTK_BUTTON(delete_button), in_trash() ? "Delete forever" : "Move to Trash");
	gtk_widget_set_sensitive(back_button, history != NULL);
	reload();
}

static void go(GFile *next) {
	history = g_list_prepend(history, g_object_ref(folder));
	show(next);
}

static void back(void) {
	if (!history) return;
	GFile *previous = history->data;
	history = g_list_delete_link(history, history);
	show(previous);
}

static void up(void) {
	GFile *parent = g_file_get_parent(folder);
	if (parent) go(parent);
}

static void home(void) { go(g_file_new_for_path(g_get_home_dir())); }
static void trash(void) { go(trash_folder()); }

/* the selected entry, or NULL */
static GFile *selected(gboolean *is_dir) {
	GList *items = gtk_icon_view_get_selected_items(GTK_ICON_VIEW(view));
	GFile *file = NULL;
	GtkTreeIter it;
	if (items && gtk_tree_model_get_iter(GTK_TREE_MODEL(store), &it, items->data)) {
		char *name;
		gtk_tree_model_get(GTK_TREE_MODEL(store), &it, COL_NAME, &name, COL_DIR, is_dir, -1);
		file = g_file_get_child(folder, name);
		g_free(name);
	}
	g_list_free_full(items, (GDestroyNotify)gtk_tree_path_free);
	return file;
}

static void activated(GtkIconView *v, GtkTreePath *path, gpointer data) {
	gboolean is_dir;
	GFile *file = selected(&is_dir);
	if (!file) return;
	if (is_dir) {
		go(file);
		return;
	}
	char *p = g_file_get_path(file);
	char *type = g_content_type_guess(p, NULL, 0, NULL);
	guchar head[512];
	gsize n = 0;
	FILE *f = g_fopen(p, "rb");
	if (f) { n = fread(head, 1, sizeof(head), f); fclose(f); }
	if (f && !memchr(head, 0, n)) { /* no NUL bytes: treat as text */
		char *argv[] = {"foot", "-e", "nano", p, NULL};
		g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
	} else {
		error("PeblixOS has no app for this kind of file yet.");
	}
	g_free(type);
	g_free(p);
	g_object_unref(file);
}

/* asks for a file name; returns NULL if cancelled */
static char *ask_name(const char *title, const char *initial) {
	GtkWidget *d = gtk_dialog_new_with_buttons(title, GTK_WINDOW(window),
		GTK_DIALOG_MODAL | GTK_DIALOG_USE_HEADER_BAR,
		"OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
	GtkWidget *entry = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(entry), initial);
	gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
	g_object_set(entry, "margin", 16, "width-chars", 28, NULL);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(d))), entry);
	gtk_widget_show_all(d);
	char *name = NULL;
	if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) name = g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));
	gtk_widget_destroy(d);
	if (name && (!*name || strchr(name, '/'))) {
		error("A name can't be empty or contain /");
		g_clear_pointer(&name, g_free);
	}
	return name;
}

static void new_folder(void) {
	char *name = ask_name("New folder", "New folder");
	if (!name) return;
	GFile *child = g_file_get_child(folder, name);
	GError *err = NULL;
	if (!g_file_make_directory(child, NULL, &err)) { error(err->message); g_error_free(err); }
	g_object_unref(child);
	g_free(name);
	reload();
}

static void rename_selected(void) {
	gboolean is_dir;
	GFile *file = selected(&is_dir);
	if (!file) return;
	char *old = g_file_get_basename(file), *name = ask_name("Rename", old);
	if (name && strcmp(name, old)) {
		GFile *target = g_file_get_child(folder, name);
		GError *err = NULL;
		/* no OVERWRITE flag: an existing file is never replaced */
		if (!g_file_move(file, target, G_FILE_COPY_NONE, NULL, NULL, NULL, &err)) { error(err->message); g_error_free(err); }
		g_object_unref(target);
		reload();
	}
	g_free(name);
	g_free(old);
	g_object_unref(file);
}

/* permanent delete; does not follow symlinks */
static gboolean remove_tree(GFile *file, GError **err) {
	if (g_file_query_file_type(file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_DIRECTORY) {
		GFileEnumerator *e = g_file_enumerate_children(file, "standard::name",
			G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, err);
		if (!e) return FALSE;
		GFileInfo *info;
		gboolean ok = TRUE;
		while (ok && (info = g_file_enumerator_next_file(e, NULL, NULL))) {
			GFile *child = g_file_get_child(file, g_file_info_get_name(info));
			ok = remove_tree(child, err);
			g_object_unref(child);
			g_object_unref(info);
		}
		g_object_unref(e);
		if (!ok) return FALSE;
	}
	return g_file_delete(file, NULL, err);
}

static void delete_selected(void) {
	gboolean is_dir;
	GFile *file = selected(&is_dir);
	if (!file) return;
	GError *err = NULL;
	if (!in_trash()) {
		g_file_trash(file, NULL, &err);
	} else {
		char *name = g_file_get_basename(file);
		GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
			GTK_BUTTONS_OK_CANCEL, "Delete “%s” forever?", name);
		if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) remove_tree(file, &err);
		gtk_widget_destroy(d);
		g_free(name);
	}
	if (err) { error(err->message); g_error_free(err); }
	g_object_unref(file);
	reload();
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer data) {
	gboolean ctrl = e->state & GDK_CONTROL_MASK;
	if (e->keyval == GDK_KEY_Delete) delete_selected();
	else if (e->keyval == GDK_KEY_F2) rename_selected();
	else if (e->keyval == GDK_KEY_BackSpace) up();
	else if (ctrl && (e->keyval == GDK_KEY_N || e->keyval == GDK_KEY_n)) new_folder();
	else return FALSE;
	return TRUE;
}

static GtkWidget *button(GtkWidget *bar, const char *label, GCallback action) {
	GtkWidget *b = gtk_button_new_with_label(label);
	g_signal_connect(b, "clicked", action, NULL);
	gtk_box_pack_start(GTK_BOX(bar), b, FALSE, FALSE, 0);
	return b;
}

static int by_kind_then_name(GtkTreeModel *m, GtkTreeIter *a, GtkTreeIter *b, gpointer data) {
	char *na, *nb;
	gboolean da, db;
	gtk_tree_model_get(m, a, COL_NAME, &na, COL_DIR, &da, -1);
	gtk_tree_model_get(m, b, COL_NAME, &nb, COL_DIR, &db, -1);
	int result = da != db ? db - da : g_utf8_collate(na ? na : "", nb ? nb : "");
	g_free(na);
	g_free(nb);
	return result;
}

int main(int argc, char **argv) {
	gtk_init(&argc, &argv);
	GtkCssProvider *provider = gtk_css_provider_new();
	gtk_css_provider_load_from_data(provider, css, -1, NULL);
	gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
		GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

	window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_default_size(GTK_WINDOW(window), 640, 420);
	GtkWidget *header = gtk_header_bar_new();
	gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
	gtk_window_set_titlebar(GTK_WINDOW(window), header);
	g_signal_connect(window, "destroy", gtk_main_quit, NULL);
	g_signal_connect(window, "key-press-event", G_CALLBACK(key), NULL);

	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_widget_set_name(bar, "bar");
	back_button = button(bar, "Back", G_CALLBACK(back));
	button(bar, "Up", G_CALLBACK(up));
	button(bar, "Home", G_CALLBACK(home));
	button(bar, "Trash", G_CALLBACK(trash));
	button(bar, "New folder", G_CALLBACK(new_folder));
	button(bar, "Rename", G_CALLBACK(rename_selected));
	delete_button = button(bar, "Move to Trash", G_CALLBACK(delete_selected));
	gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);

	store = gtk_list_store_new(N_COLS, G_TYPE_STRING, GDK_TYPE_PIXBUF, G_TYPE_BOOLEAN);
	gtk_tree_sortable_set_default_sort_func(GTK_TREE_SORTABLE(store), by_kind_then_name, NULL, NULL);
	gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(store),
		GTK_TREE_SORTABLE_DEFAULT_SORT_COLUMN_ID, GTK_SORT_ASCENDING);
	view = gtk_icon_view_new_with_model(GTK_TREE_MODEL(store));
	gtk_icon_view_set_text_column(GTK_ICON_VIEW(view), COL_NAME);
	gtk_icon_view_set_pixbuf_column(GTK_ICON_VIEW(view), COL_ICON);
	gtk_icon_view_set_item_width(GTK_ICON_VIEW(view), 96);
	g_signal_connect(view, "item-activated", G_CALLBACK(activated), NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	gtk_container_add(GTK_CONTAINER(window), box);

	folder = g_file_new_for_path(g_get_home_dir());
	show(g_object_ref(folder));
	gtk_widget_show_all(window);
	gtk_widget_grab_focus(view);
	gtk_main();
	return 0;
}
