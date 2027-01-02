/* peblix-monitor: CPU, memory, disk and processes, refreshed every 2 seconds. */
#define _GNU_SOURCE
#include <signal.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "ui.h"

enum { COL_NAME, COL_PID, COL_CPU, COL_MEM, N_COLS };

static GtkWidget *window, *view, *bars[3];
static GtkListStore *store;
static GHashTable *last_ticks; /* pid -> CPU ticks at the previous refresh */
static unsigned long long last_total, last_idle;

static void set_bar(int i, double fraction, char *label) {
	gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bars[i]), CLAMP(fraction, 0, 1));
	gtk_progress_bar_set_text(GTK_PROGRESS_BAR(bars[i]), label);
	g_free(label);
}

static gboolean refresh(gpointer data) {
	unsigned long long v[8] = {0}, total = 0;
	FILE *f = fopen("/proc/stat", "r");
	if (f) {
		if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) < 4) v[0] = 0;
		fclose(f);
	}
	for (int i = 0; i < 8; i++) total += v[i];
	unsigned long long idle = v[3] + v[4], span = total - last_total;
	double cpu = span ? 1.0 - (double)(idle - last_idle) / span : 0;
	set_bar(0, cpu, g_strdup_printf("Processor  %.0f%%", cpu * 100));

	long long mem_total = 1, mem_free = 0, kb;
	char line[256];
	f = fopen("/proc/meminfo", "r");
	while (f && fgets(line, sizeof(line), f)) {
		if (sscanf(line, "MemTotal: %lld", &kb) == 1) mem_total = kb;
		if (sscanf(line, "MemAvailable: %lld", &kb) == 1) mem_free = kb;
	}
	if (f) fclose(f);
	set_bar(1, 1.0 - (double)mem_free / mem_total,
		g_strdup_printf("Memory  %.0f of %.0f MB", (mem_total - mem_free) / 1024.0, mem_total / 1024.0));
	struct statvfs d = {0};
	if (!statvfs("/", &d) && d.f_blocks)
		set_bar(2, 1.0 - (double)d.f_bavail / d.f_blocks,
			g_strdup_printf("Disk  %.1f GB free", d.f_bavail * (double)d.f_frsize / 1e9));

	/* remember the selected process so the refresh doesn't drop it */
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view));
	GtkTreeModel *model;
	GtkTreeIter it;
	int selected = 0;
	if (gtk_tree_selection_get_selected(selection, &model, &it)) gtk_tree_model_get(model, &it, COL_PID, &selected, -1);
	double scroll = gtk_adjustment_get_value(gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view)));
	gtk_list_store_clear(store);
	GHashTable *now = g_hash_table_new(NULL, NULL);
	GDir *proc = g_dir_open("/proc", 0, NULL);
	const char *entry;
	long page = sysconf(_SC_PAGESIZE);
	while (proc && (entry = g_dir_read_name(proc))) {
		int pid = atoi(entry);
		if (pid <= 0) continue;
		char *path = g_strdup_printf("/proc/%d/stat", pid), *text = NULL;
		if (g_file_get_contents(path, &text, NULL, NULL)) {
			char *open = strchr(text, '('), *close = strrchr(text, ')');
			unsigned long user, sys;
			long rss;
			if (open && close && sscanf(close + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %*d %*d %*u %*u %ld",
					&user, &sys, &rss) == 3 && rss > 0) { /* rss 0 = kernel thread */
				*close = 0;
				unsigned long ticks = user + sys;
				gpointer before;
				double share = 0;
				if (span && g_hash_table_lookup_extended(last_ticks, GINT_TO_POINTER(pid), NULL, &before))
					share = 100.0 * (ticks - GPOINTER_TO_SIZE(before)) / span;
				g_hash_table_insert(now, GINT_TO_POINTER(pid), GSIZE_TO_POINTER(ticks));
				gtk_list_store_insert_with_values(store, &it, -1, COL_NAME, open + 1, COL_PID, pid,
					COL_CPU, (int)(share + 0.5), COL_MEM, (int)(rss * page / 1048576), -1);
				if (pid == selected) gtk_tree_selection_select_iter(selection, &it);
			}
		}
		g_free(text);
		g_free(path);
	}
	if (proc) g_dir_close(proc);
	gtk_adjustment_set_value(gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view)), scroll);
	g_hash_table_destroy(last_ticks);
	last_ticks = now;
	last_total = total;
	last_idle = idle;
	return G_SOURCE_CONTINUE;
}

static void end_process(GtkButton *b, gpointer data) {
	GtkTreeModel *model;
	GtkTreeIter it;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), &model, &it)) return;
	int pid;
	char *name;
	gtk_tree_model_get(model, &it, COL_PID, &pid, COL_NAME, &name, -1);
	GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
		GTK_BUTTONS_OK_CANCEL, "End “%s”? Unsaved work in it will be lost.", name);
	int answer = gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
	if (answer == GTK_RESPONSE_OK && kill(pid, SIGTERM) != 0) {
		d = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
			GTK_BUTTONS_CLOSE, "You can't end this process.");
		gtk_dialog_run(GTK_DIALOG(d));
		gtk_widget_destroy(d);
	}
	g_free(name);
}

int main(int argc, char **argv) {
	gtk_init(&argc, &argv);
	ui_init();
	window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_default_size(GTK_WINDOW(window), 520, 440);
	GtkWidget *header = gtk_header_bar_new();
	gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
	gtk_header_bar_set_title(GTK_HEADER_BAR(header), "System Monitor");
	gtk_window_set_titlebar(GTK_WINDOW(window), header);
	g_signal_connect(window, "destroy", gtk_main_quit, NULL);

	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
	g_object_set(box, "margin", 12, NULL);
	gtk_container_add(GTK_CONTAINER(window), box);
	for (int i = 0; i < 3; i++) {
		bars[i] = gtk_progress_bar_new();
		gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(bars[i]), TRUE);
		gtk_box_pack_start(GTK_BOX(box), bars[i], FALSE, FALSE, 0);
	}
	store = gtk_list_store_new(N_COLS, G_TYPE_STRING, G_TYPE_INT, G_TYPE_INT, G_TYPE_INT);
	gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(store), COL_MEM, GTK_SORT_DESCENDING);
	view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
	const char *titles[] = {"Process", "ID", "CPU %", "Memory MB"};
	for (int i = 0; i < N_COLS; i++) {
		GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(titles[i],
			gtk_cell_renderer_text_new(), "text", i, NULL);
		gtk_tree_view_column_set_sort_column_id(column, i);
		gtk_tree_view_column_set_expand(column, i == COL_NAME);
		gtk_tree_view_append_column(GTK_TREE_VIEW(view), column);
	}
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	GtkWidget *end = gtk_button_new_with_label("End process");
	gtk_widget_set_halign(end, GTK_ALIGN_END);
	g_signal_connect(end, "clicked", G_CALLBACK(end_process), NULL);
	gtk_box_pack_start(GTK_BOX(box), end, FALSE, FALSE, 0);

	last_ticks = g_hash_table_new(NULL, NULL);
	refresh(NULL);
	g_timeout_add_seconds(2, refresh, NULL);
	gtk_widget_show_all(window);
	gtk_main();
	return 0;
}
