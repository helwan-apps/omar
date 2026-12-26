/* Terminal and Run, split view, Git, command palette, symbols, printing, spell checking. */
#include "features.h"
#include <vte/vte.h>
#include <gspell/gspell.h>
#include <glib/gi18n.h>
#include <string.h>

static GtkWindow *win;
static OmarViewFn cur_view;
static OmarPathFn cur_path;
static GtkWidget *menubar, *hpane, *vpane, *term, *term_box, *split;
static GtkSourceView *split_of;

GtkWidget *omar_layout(GtkWidget *notebook)
{
    vpane = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    hpane = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_pack1(GTK_PANED(hpane), notebook, TRUE, FALSE);
    gtk_paned_pack1(GTK_PANED(vpane), hpane, TRUE, FALSE);
    return vpane;
}

static void message(const char *text)
{
    GtkWidget *d = gtk_message_dialog_new(win, GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_CLOSE, "%s", text);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

/* ---------------------------------------------------------------- terminal ---- */
static void spawn_shell(void)
{
    char *path = cur_path(), *dir = path ? g_path_get_dirname(path) : g_strdup(g_get_home_dir());
    char *shell = vte_get_user_shell();
    char *argv[] = { shell ? shell : "/bin/sh", NULL };
    vte_terminal_spawn_async(VTE_TERMINAL(term), VTE_PTY_DEFAULT, dir, argv, NULL, G_SPAWN_DEFAULT,
                             NULL, NULL, NULL, -1, NULL, NULL, NULL);
    g_free(shell); g_free(dir); g_free(path);
}

static void on_shell_exit(VteTerminal *t, int status, gpointer u) { gtk_widget_hide(term_box); spawn_shell(); }

static void term_show(void)
{
    if (!term) {
        term = vte_terminal_new();
        term_box = gtk_scrolled_window_new(NULL, NULL);
        gtk_container_add(GTK_CONTAINER(term_box), term);
        gtk_widget_set_size_request(term_box, -1, 180);
        gtk_paned_pack2(GTK_PANED(vpane), term_box, FALSE, FALSE);
        g_signal_connect(term, "child-exited", G_CALLBACK(on_shell_exit), NULL);
        spawn_shell();
    }
    gtk_widget_show_all(term_box);
}

static void act_terminal(void)
{
    if (term_box && gtk_widget_get_visible(term_box)) {
        gtk_widget_hide(term_box);
        if (cur_view()) gtk_widget_grab_focus(GTK_WIDGET(cur_view()));
    } else { term_show(); gtk_widget_grab_focus(term); }
}

static void act_run(void)
{
    char *path = cur_path();
    if (!path) { message(_("Save the file first.")); return; }
    char *q = g_shell_quote(path), *dir = g_path_get_dirname(path), *qd = g_shell_quote(dir), *cmd = NULL;
    if (g_str_has_suffix(path, ".py")) cmd = g_strdup_printf("python3 %s", q);
    else if (g_str_has_suffix(path, ".sh")) cmd = g_strdup_printf("bash %s", q);
    else if (g_str_has_suffix(path, ".go")) cmd = g_strdup_printf("go run %s", q);
    else if (g_str_has_suffix(path, ".js")) cmd = g_strdup_printf("node %s", q);
    else if (g_str_has_suffix(path, ".c")) cmd = g_strdup_printf("gcc -Wall %s -o /tmp/omar-run-$$ && /tmp/omar-run-$$", q);
    else if (g_str_has_suffix(path, "Makefile")) cmd = g_strdup("make");
    if (cmd) {
        term_show();
        char *line = g_strdup_printf("cd %s && %s\n", qd, cmd);   /* runs the file as saved on disk */
        vte_terminal_feed_child(VTE_TERMINAL(term), line, -1);
        g_free(line);
        gtk_widget_grab_focus(term);
    } else message(_("Run does not know this kind of file."));
    g_free(cmd); g_free(qd); g_free(dir); g_free(q); g_free(path);
}

/* Ctrl+C and friends belong to the terminal while it has the focus, not to the menus. */
static gboolean on_key(GtkWidget *w, GdkEventKey *e, gpointer u)
{
    if (!term || !gtk_widget_has_focus(term)) return FALSE;
    if ((e->state & GDK_CONTROL_MASK) && e->keyval == GDK_KEY_grave) return FALSE;
    gtk_widget_event(term, (GdkEvent *)e);
    return TRUE;
}

/* ---------------------------------------------------------------- split view ---- */
static void unsplit(void)
{
    if (!split) return;
    g_signal_handlers_disconnect_by_func(split_of, G_CALLBACK(unsplit), NULL);
    GtkWidget *s = split;
    split = NULL;
    gtk_widget_destroy(s);
}

/* Shows the current document beside the tabs; then switch tabs to see two files. */
static void act_split(void)
{
    if (split) { unsplit(); return; }
    split_of = cur_view();
    if (!split_of) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(split_of));
    GtkWidget *v = gtk_source_view_new_with_buffer(GTK_SOURCE_BUFFER(b));
    gtk_source_view_set_show_line_numbers(GTK_SOURCE_VIEW(v), TRUE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(v), TRUE);
    split = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(split), v);
    gtk_paned_pack2(GTK_PANED(hpane), split, TRUE, FALSE);
    gtk_paned_set_position(GTK_PANED(hpane), gtk_widget_get_allocated_width(hpane) / 2);
    g_signal_connect_swapped(split_of, "destroy", G_CALLBACK(unsplit), NULL);
    gtk_widget_show_all(split);
}

/* ---------------------------------------------------------------- picker: palette and symbols ---- */
static gboolean row_matches(GtkListBoxRow *row, gpointer entry)
{
    char *a = g_utf8_casefold(gtk_label_get_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(row)))), -1);
    char *b = g_utf8_casefold(gtk_entry_get_text(GTK_ENTRY(entry)), -1);
    gboolean ok = strstr(a, b) != NULL;
    g_free(a); g_free(b);
    return ok;
}
static void on_filter(GtkEditable *e, GtkListBox *list) { gtk_list_box_invalidate_filter(list); }
static void on_row(GtkListBox *l, GtkListBoxRow *row, GtkDialog *d) { gtk_dialog_response(d, gtk_list_box_row_get_index(row)); }
static void on_enter(GtkEntry *e, GtkListBox *list)
{
    GList *rows = gtk_container_get_children(GTK_CONTAINER(list));
    for (GList *i = rows; i; i = i->next)
        if (row_matches(i->data, e)) { g_signal_emit_by_name(list, "row-activated", i->data); break; }
    g_list_free(rows);
}

static int pick(const char *title, GPtrArray *names)
{
    GtkWidget *d = gtk_dialog_new_with_buttons(title, win, GTK_DIALOG_MODAL, NULL, NULL);
    gtk_window_set_default_size(GTK_WINDOW(d), 480, 400);
    GtkWidget *e = gtk_search_entry_new(), *list = gtk_list_box_new(), *sc = gtk_scrolled_window_new(NULL, NULL);
    for (guint i = 0; i < names->len; i++) {
        GtkWidget *l = gtk_label_new(g_ptr_array_index(names, i));
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_list_box_insert(GTK_LIST_BOX(list), l, -1);
    }
    gtk_list_box_set_filter_func(GTK_LIST_BOX(list), row_matches, e, NULL);
    g_signal_connect(e, "changed", G_CALLBACK(on_filter), list);
    g_signal_connect(e, "activate", G_CALLBACK(on_enter), list);
    g_signal_connect(list, "row-activated", G_CALLBACK(on_row), d);
    gtk_container_add(GTK_CONTAINER(sc), list);
    GtkBox *box = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d)));
    gtk_box_pack_start(box, e, FALSE, FALSE, 0);
    gtk_box_pack_start(box, sc, TRUE, TRUE, 0);
    gtk_widget_show_all(d);
    int r = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    return r;   /* negative: closed */
}

static void collect(GtkWidget *menu, GPtrArray *names, GPtrArray *items)
{
    GList *kids = gtk_container_get_children(GTK_CONTAINER(menu));
    for (GList *i = kids; i; i = i->next) {
        GtkMenuItem *m = GTK_MENU_ITEM(i->data);
        GtkWidget *sub = gtk_menu_item_get_submenu(m);
        const char *label = gtk_menu_item_get_label(m);
        if (sub) collect(sub, names, items);
        else if (label && *label && gtk_widget_get_sensitive(i->data)) {
            g_ptr_array_add(names, (gpointer)label);
            g_ptr_array_add(items, m);
        }
    }
    g_list_free(kids);
}

static void act_palette(void)
{
    GPtrArray *names = g_ptr_array_new(), *items = g_ptr_array_new();
    collect(menubar, names, items);
    int r = pick(_("Command Palette"), names);
    if (r >= 0) gtk_menu_item_activate(g_ptr_array_index(items, r));
    g_ptr_array_free(names, TRUE); g_ptr_array_free(items, TRUE);
}

/* A line-based guess at definitions; not a parser. */
static void act_symbols(void)
{
    GtkSourceView *v = cur_view();
    if (!v) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(b, &s, &e);
    char *text = gtk_text_buffer_get_text(b, &s, &e, TRUE);
    char **lines = g_strsplit(text, "\n", -1);
    GRegex *re = g_regex_new("^\\s*(def |class |func |function |fn |struct |enum |impl |#{1,6} )|"
                             "^(?!(if|for|while|switch|else|return)\\b)[A-Za-z_][\\w \\*]*[ \\*]\\**\\w+\\s*\\([^;]*$", 0, 0, NULL);
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    GArray *at = g_array_new(FALSE, FALSE, sizeof(int));
    for (int i = 0; lines[i]; i++)
        if (g_regex_match(re, lines[i], 0, NULL)) {
            g_ptr_array_add(names, g_strdup_printf("%d:  %s", i + 1, g_strstrip(lines[i])));
            g_array_append_val(at, i);
        }
    int r = pick(_("Go to Symbol"), names);
    if (r >= 0) {
        gtk_text_buffer_get_iter_at_line(b, &s, g_array_index(at, int, r));
        gtk_text_buffer_place_cursor(b, &s);
        gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(v), gtk_text_buffer_get_insert(b), 0, TRUE, 0, 0.3);
    }
    g_array_free(at, TRUE); g_ptr_array_free(names, TRUE);
    g_regex_unref(re); g_strfreev(lines); g_free(text);
}

/* ---------------------------------------------------------------- git ---- */
static char *git_diff(void)
{
    char *path = cur_path(), *out = NULL;
    if (!path) return NULL;
    char *dir = g_path_get_dirname(path);
    char *argv[] = { "git", "-C", dir, "diff", "--no-color", "--no-ext-diff", "-U0", "--", path, NULL };
    int status = 0;
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, &status, NULL) || status != 0)
        g_clear_pointer(&out, g_free);
    g_free(dir); g_free(path);
    return out;
}

static void act_git_marks(void)
{
    GtkSourceView *v = cur_view();
    if (!v) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    GtkTextTag *tag = gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(b), "omar-git");
    if (!tag) {
        GdkRGBA c = { 0.2, 0.7, 0.3, 0.25 };
        tag = gtk_text_buffer_create_tag(b, "omar-git", "paragraph-background-rgba", &c, NULL);
    }
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(b, &s, &e);
    gtk_text_buffer_remove_tag(b, tag, &s, &e);
    char *out = git_diff();
    if (!out || !*out) { message(_("No saved changes, or the file is not tracked by Git.")); g_free(out); return; }
    char **lines = g_strsplit(out, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        if (!g_str_has_prefix(lines[i], "@@ ")) continue;
        const char *plus = strchr(lines[i], '+');
        if (!plus) continue;
        char *end;
        int first = (int)g_ascii_strtoll(plus + 1, &end, 10);
        int count = *end == ',' ? (int)g_ascii_strtoll(end + 1, NULL, 10) : 1;
        gtk_text_buffer_get_iter_at_line(b, &s, MAX(first - 1, 0));
        e = s;
        gtk_text_iter_forward_lines(&e, MAX(count, 1));
        gtk_text_buffer_apply_tag(b, tag, &s, &e);
    }
    g_strfreev(lines); g_free(out);
}

static void act_git_diff(void)
{
    char *out = git_diff();
    if (!out || !*out) { message(_("No saved changes, or the file is not tracked by Git.")); g_free(out); return; }
    GtkWidget *d = gtk_dialog_new_with_buttons(_("Git Changes"), win, GTK_DIALOG_MODAL, _("Close"), GTK_RESPONSE_CLOSE, NULL);
    gtk_window_set_default_size(GTK_WINDOW(d), 700, 500);
    GtkSourceBuffer *b = gtk_source_buffer_new_with_language(gtk_source_language_manager_get_language(gtk_source_language_manager_get_default(), "diff"));
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(b), out, -1);
    GtkWidget *v = gtk_source_view_new_with_buffer(b), *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(v), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(v), TRUE);
    gtk_container_add(GTK_CONTAINER(sc), v);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), sc, TRUE, TRUE, 0);
    gtk_widget_show_all(d);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    g_object_unref(b); g_free(out);
}

/* ---------------------------------------------------------------- print / PDF ---- */
static gboolean on_paginate(GtkPrintOperation *op, GtkPrintContext *c, GtkSourcePrintCompositor *pc)
{
    if (!gtk_source_print_compositor_paginate(pc, c)) return FALSE;
    gtk_print_operation_set_n_pages(op, gtk_source_print_compositor_get_n_pages(pc));
    return TRUE;
}
static void on_draw(GtkPrintOperation *op, GtkPrintContext *c, int page, GtkSourcePrintCompositor *pc) { gtk_source_print_compositor_draw_page(pc, c, page); }

static void act_print(void)
{
    if (!cur_view()) return;
    GtkSourcePrintCompositor *pc = gtk_source_print_compositor_new_from_view(cur_view());
    gtk_source_print_compositor_set_wrap_mode(pc, GTK_WRAP_WORD_CHAR);
    GtkPrintOperation *op = gtk_print_operation_new();
    g_signal_connect(op, "paginate", G_CALLBACK(on_paginate), pc);
    g_signal_connect(op, "draw-page", G_CALLBACK(on_draw), pc);
    gtk_print_operation_run(op, GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG, win, NULL);   /* "Print to File" gives PDF */
    g_object_unref(op); g_object_unref(pc);
}

/* ---------------------------------------------------------------- spelling (right click: language) ---- */
static void act_spell(void)
{
    if (!cur_view()) return;
    GObject *v = G_OBJECT(cur_view());
    GspellTextView *g = gspell_text_view_get_from_gtk_text_view(GTK_TEXT_VIEW(v));
    if (!g_object_get_data(v, "omar-spell")) {
        gspell_text_view_basic_setup(g);
        g_object_set_data(v, "omar-spell", GINT_TO_POINTER(1));
    } else gspell_text_view_set_inline_spell_checking(g, !gspell_text_view_get_inline_spell_checking(g));
}

static void add(GtkWidget *menu, GtkAccelGroup *acc, const char *label, guint key, GdkModifierType mod, GCallback cb)
{
    GtkWidget *it = gtk_menu_item_new_with_label(label);
    if (key) gtk_widget_add_accelerator(it, "activate", acc, key, mod, GTK_ACCEL_VISIBLE);
    g_signal_connect(it, "activate", cb, NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
}

void omar_features_menu(GtkWidget *bar, GtkWindow *w, GtkAccelGroup *acc, OmarViewFn view, OmarPathFn path)
{
    menubar = bar; win = w; cur_view = view; cur_path = path;
    GtkWidget *top = gtk_menu_item_new_with_label(_("Tools")), *m = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(top), m);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), top);
    const GdkModifierType C = GDK_CONTROL_MASK, CS = GDK_CONTROL_MASK | GDK_SHIFT_MASK;
    add(m, acc, _("Command Palette"), GDK_KEY_p, CS, G_CALLBACK(act_palette));
    add(m, acc, _("Go to Symbol"), GDK_KEY_m, CS, G_CALLBACK(act_symbols));
    add(m, acc, _("Terminal"), GDK_KEY_grave, C, G_CALLBACK(act_terminal));
    add(m, acc, _("Run File"), GDK_KEY_F5, 0, G_CALLBACK(act_run));
    add(m, acc, _("Split View"), GDK_KEY_F8, 0, G_CALLBACK(act_split));
    add(m, acc, _("Mark Git Changes"), 0, 0, G_CALLBACK(act_git_marks));
    add(m, acc, _("Show Git Diff"), 0, 0, G_CALLBACK(act_git_diff));
    add(m, acc, _("Spell Checking"), GDK_KEY_F7, 0, G_CALLBACK(act_spell));
    add(m, acc, _("Print / PDF..."), GDK_KEY_p, C | GDK_MOD1_MASK, G_CALLBACK(act_print));
    g_signal_connect(w, "key-press-event", G_CALLBACK(on_key), NULL);
}
