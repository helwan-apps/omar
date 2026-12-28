/* Terminal and Run, split view, Git, command palette, symbols, printing, spell checking. */
#include "features.h"
#include "smart.h"
#include <vte/vte.h>
#include <gspell/gspell.h>
#include <glib/gi18n.h>
#include <string.h>
#include <unistd.h>

static GtkWindow *win;
static OmarViewFn cur_view;
static OmarPathFn cur_path;
static GtkWidget *menubar, *hpane, *vpane, *term, *term_box, *split;
static GtkSourceView *split_of;
static GKeyFile *config;
static void (*config_save)(void);
static gboolean dark_theme;

#define TERM_PT_DEFAULT 11
static int term_pt = TERM_PT_DEFAULT;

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
/* The shell starts in the background: a command sent before it is there would be lost, so it waits. */
static gboolean shell_ready;
static char *pending;
static gboolean (*save_current)(void);

static void term_send(const char *line)
{
    if (shell_ready) vte_terminal_feed_child(VTE_TERMINAL(term), line, -1);
    else { g_free(pending); pending = g_strdup(line); }
}

static void on_spawned(VteTerminal *t, GPid pid, GError *error, gpointer u)
{
    if (error) { vte_terminal_feed(t, error->message, -1); g_clear_pointer(&pending, g_free); return; }
    shell_ready = TRUE;
    if (pending) { term_send(pending); g_clear_pointer(&pending, g_free); }
}

void omar_features_set_save(gboolean (*save)(void)) { save_current = save; }

static void spawn_shell(void)
{
    shell_ready = FALSE;
    char *path = cur_path(), *dir = path ? g_path_get_dirname(path) : g_strdup(g_get_home_dir());
    char *shell = vte_get_user_shell();
    char *argv[] = { shell ? shell : "/bin/sh", NULL };
    vte_terminal_spawn_async(VTE_TERMINAL(term), VTE_PTY_DEFAULT, dir, argv, NULL, G_SPAWN_DEFAULT,
                             NULL, NULL, NULL, -1, NULL, on_spawned, NULL);
    g_free(shell); g_free(dir); g_free(path);
}

static void on_shell_exit(VteTerminal *t, int status, gpointer u) { gtk_widget_hide(term_box); spawn_shell(); }

static void term_apply(void)
{
    if (!term) return;
    static const char *light[16] = { "#171421", "#c01c28", "#1e7b45", "#8f5a00", "#12488b", "#813d9c", "#0f6f86", "#5e5c64",
                                     "#3d3846", "#a51d2d", "#17663a", "#7a4c00", "#1a5fb4", "#613583", "#0b5c70", "#241f31" };
    GdkRGBA fg, bg, pal[16];
    gdk_rgba_parse(&fg, dark_theme ? "#d3d7cf" : "#171421");
    gdk_rgba_parse(&bg, dark_theme ? "#1e1e1e" : "#ffffff");
    for (int i = 0; i < 16; i++) gdk_rgba_parse(&pal[i], light[i]);
    vte_terminal_set_colors(VTE_TERMINAL(term), &fg, &bg, dark_theme ? NULL : pal, dark_theme ? 0 : 16);

    char *family = config ? g_key_file_get_string(config, "editor", "font", NULL) : NULL;
    PangoFontDescription *fd = pango_font_description_new();
    pango_font_description_set_family(fd, family ? family : "Monospace");
    pango_font_description_set_size(fd, term_pt * PANGO_SCALE);
    vte_terminal_set_font(VTE_TERMINAL(term), fd);
    pango_font_description_free(fd);
    g_free(family);
}

static void term_set_size(int pt)
{
    term_pt = CLAMP(pt, 6, 72);
    if (config) g_key_file_set_integer(config, "editor", "term_size", term_pt);
    if (config_save) config_save();
    term_apply();
}
static void act_term_bigger(void)  { term_set_size(term_pt + 1); }
static void act_term_smaller(void) { term_set_size(term_pt - 1); }
static void act_term_reset(void)   { term_set_size(TERM_PT_DEFAULT); }

/* Ctrl+wheel over the terminal */
static gboolean on_term_scroll(GtkWidget *w, GdkEventScroll *e, gpointer u)
{
    if (!(e->state & GDK_CONTROL_MASK)) return FALSE;
    if (e->direction == GDK_SCROLL_UP || (e->direction == GDK_SCROLL_SMOOTH && e->delta_y < 0)) act_term_bigger();
    else if (e->direction == GDK_SCROLL_DOWN || (e->direction == GDK_SCROLL_SMOOTH && e->delta_y > 0)) act_term_smaller();
    return TRUE;
}

void omar_features_config(GKeyFile *cfg, void (*save)(void))
{
    config = cfg; config_save = save;
    if (g_key_file_has_key(cfg, "editor", "term_size", NULL))
        term_pt = CLAMP(g_key_file_get_integer(cfg, "editor", "term_size", NULL), 6, 72);
}

void omar_features_apply(gboolean dark)
{
    dark_theme = dark;
    term_apply();
}

static void term_show(void)
{
    if (!term) {
        term = vte_terminal_new();
        term_box = gtk_scrolled_window_new(NULL, NULL);
        gtk_container_add(GTK_CONTAINER(term_box), term);
        gtk_widget_set_size_request(term_box, -1, 180);
        gtk_paned_pack2(GTK_PANED(vpane), term_box, FALSE, FALSE);
        g_signal_connect(term, "child-exited", G_CALLBACK(on_shell_exit), NULL);
        g_signal_connect(term, "scroll-event", G_CALLBACK(on_term_scroll), NULL);
        term_apply();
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

/* {f} is the file; a command that compiles puts the program in a temporary place. */
#define OUT "{o}"        /* replaced here, not by the shell: fish has no $$ */
static const struct { const char *ext, *cmd; } RUN[] = {
    { ".py", "python3 {f}" },       { ".sh", "bash {f}" },           { ".zsh", "zsh {f}" },          { ".fish", "fish {f}" },
    { ".js", "node {f}" },          { ".mjs", "node {f}" },          { ".ts", "npx tsx {f}" },       { ".go", "go run {f}" },
    { ".c", "gcc -Wall {f} -o " OUT " && " OUT },                    { ".cpp", "g++ -Wall {f} -o " OUT " && " OUT },
    { ".cc", "g++ -Wall {f} -o " OUT " && " OUT },                   { ".cxx", "g++ -Wall {f} -o " OUT " && " OUT },
    { ".rs", "rustc {f} -o " OUT " && " OUT },                       { ".java", "java {f}" },
    { ".kts", "kotlinc -script {f}" },                               { ".scala", "scala {f}" },
    { ".rb", "ruby {f}" },          { ".pl", "perl {f}" },           { ".raku", "raku {f}" },        { ".php", "php {f}" },
    { ".lua", "lua {f}" },          { ".r", "Rscript {f}" },         { ".R", "Rscript {f}" },        { ".jl", "julia {f}" },
    { ".swift", "swift {f}" },      { ".dart", "dart run {f}" },     { ".cs", "dotnet run {f}" },    { ".fsx", "dotnet fsi {f}" },
    { ".hs", "runghc {f}" },        { ".ml", "ocaml {f}" },          { ".ex", "elixir {f}" },        { ".exs", "elixir {f}" },
    { ".erl", "escript {f}" },      { ".clj", "clojure -M {f}" },    { ".lisp", "sbcl --script {f}" },
    { ".scm", "guile {f}" },        { ".rkt", "racket {f}" },        { ".tcl", "tclsh {f}" },        { ".groovy", "groovy {f}" },
    { ".zig", "zig run {f}" },      { ".nim", "nim r {f}" },         { ".v", "v run {f}" },          { ".cr", "crystal run {f}" },
    { ".d", "dmd -run {f}" },       { ".odin", "odin run {f} -file" },                               { ".ps1", "pwsh -File {f}" },
    { ".pas", "fpc {f} -o" OUT " && " OUT },                         { ".f90", "gfortran {f} -o " OUT " && " OUT },
    { ".adb", "gnatmake {f} -o " OUT " && " OUT },     { ".cob", "cobc -x {f} -o " OUT " && " OUT },
    { ".vala", "vala {f}" },        { ".mojo", "mojo {f}" },         { ".gleam", "gleam run" },
    { "Makefile", "make" },         { "makefile", "make" },
};

static char *replace(const char *text, const char *what, const char *with)
{
    char **parts = g_strsplit(text, what, -1), *out = g_strjoinv(with, parts);
    g_strfreev(parts);
    return out;
}

static void run_in_terminal(const char *dir, const char *cmd)
{
    term_show();
    char *qd = g_shell_quote(dir), *line = g_strdup_printf("cd %s && %s\n", qd, cmd);
    term_send(line);
    g_free(line); g_free(qd);
    gtk_widget_grab_focus(term);
}

/* a language Omar does not know: ask for its command once, keep it by extension in ~/.config/omar/run.ini */
static char *user_command(const char *path)
{
    const char *slash = strrchr(path, '/'), *ext = strrchr(slash ? slash : path, '.');
    if (!ext || !ext[1]) return NULL;
    char *dir = g_build_filename(g_get_user_config_dir(), "omar", NULL), *ini = g_build_filename(dir, "run.ini", NULL);
    GKeyFile *k = g_key_file_new();
    g_key_file_load_from_file(k, ini, G_KEY_FILE_KEEP_COMMENTS, NULL);
    char *cmd = g_key_file_get_string(k, "run", ext + 1, NULL);
    if (!cmd) {
        GtkWidget *d = gtk_dialog_new_with_buttons(_("How do you run this kind of file?"), win, GTK_DIALOG_MODAL,
                                                   _("Cancel"), GTK_RESPONSE_CANCEL, _("Save"), GTK_RESPONSE_ACCEPT, NULL);
        GtkWidget *label = gtk_label_new(ext), *en = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(en), "xyz {f}");
        gtk_entry_set_activates_default(GTK_ENTRY(en), TRUE);
        gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_ACCEPT);
        GtkBox *box = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d)));
        gtk_box_pack_start(box, label, FALSE, FALSE, 6);
        gtk_box_pack_start(box, en, FALSE, FALSE, 6);
        gtk_widget_show_all(d);
        if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT && *gtk_entry_get_text(GTK_ENTRY(en))) {
            const char *t = gtk_entry_get_text(GTK_ENTRY(en));
            cmd = strstr(t, "{f}") ? g_strdup(t) : g_strdup_printf("%s {f}", t);
            g_key_file_set_string(k, "run", ext + 1, cmd);
            g_mkdir_with_parents(dir, 0700);
            g_key_file_save_to_file(k, ini, NULL);
        }
        gtk_widget_destroy(d);
    }
    g_key_file_free(k);
    g_free(ini); g_free(dir);
    return cmd;
}

static void run(gboolean project)
{
    if (save_current && !save_current()) return;   /* run what is on the screen; FALSE: not saved */
    char *path = cur_path();
    if (!path) { message(_("Save the file first.")); return; }
    char *q = g_shell_quote(path), *dir = g_path_get_dirname(path), *cmd = NULL, *root = NULL;
    if (project && (cmd = omar_project_command(dir, &root))) {
        run_in_terminal(root, cmd);
        g_free(cmd); g_free(root); g_free(dir); g_free(q); g_free(path);
        return;
    }
    for (guint i = 0; i < G_N_ELEMENTS(RUN) && !cmd; i++)
        if (g_str_has_suffix(path, RUN[i].ext)) {
            char *prog = g_strdup_printf("%s/omar-run-%d", g_get_tmp_dir(), (int)getpid()), *qp = g_shell_quote(prog);
            char *step = replace(RUN[i].cmd, "{o}", qp);
            cmd = replace(step, "{f}", q);
            g_free(step); g_free(qp); g_free(prog);
        }
    if (!cmd) {
        char *own = user_command(path);
        if (own) cmd = replace(own, "{f}", q);
        g_free(own);
    }
    if (cmd) run_in_terminal(dir, cmd);
    else message(_("Run does not know this kind of file."));
    g_free(cmd); g_free(dir); g_free(q); g_free(path);
}

static void act_run(void)      { run(TRUE); }
static void act_run_file(void) { run(FALSE); }

static void act_debug(void)
{
    if (save_current && !save_current()) return;
    char *path = cur_path();
    if (!path) { message(_("Save the file first.")); return; }
    char *q = g_shell_quote(path), *dir = g_path_get_dirname(path), *cmd = NULL;
    if (g_str_has_suffix(path, ".py")) cmd = g_strdup_printf("python3 -m pdb %s", q);
    else if (g_str_has_suffix(path, ".c") || g_str_has_suffix(path, ".cpp")) {
        char *out = g_strdup_printf("%s/omar-debug-%d", g_get_tmp_dir(), (int)getpid()), *o = g_shell_quote(out);
        cmd = g_strdup_printf("%s -g -O0 %s -o %s && gdb %s", g_str_has_suffix(path, ".c") ? "cc" : "c++", q, o, o);
        g_free(o); g_free(out);
    }
    if (cmd) run_in_terminal(dir, cmd);
    else message(_("Debugging works with C, C++ and Python files."));
    g_free(cmd); g_free(q); g_free(dir); g_free(path);
}

/* plugins: an executable in ~/.config/omar/tools gets the selection (or the file) on stdin, its output replaces it */
static void run_plugin(GtkMenuItem *item, gpointer u)
{
    GtkSourceView *v = cur_view();
    if (!v) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    GtkTextIter s, e;
    if (!gtk_text_buffer_get_selection_bounds(b, &s, &e)) gtk_text_buffer_get_bounds(b, &s, &e);
    char *in = gtk_text_buffer_get_text(b, &s, &e, TRUE), *out = NULL, *errs = NULL;
    GError *err = NULL;
    GSubprocessLauncher *l = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE);
    GSubprocess *p = g_subprocess_launcher_spawn(l, &err, "timeout", "10", (const char *)u, NULL);
    if (p && g_subprocess_communicate_utf8(p, in, NULL, &out, &errs, &err) && g_subprocess_get_successful(p) && out) {
        if (strcmp(in, out)) {
            gtk_text_buffer_begin_user_action(b);
            gtk_text_buffer_delete(b, &s, &e);
            gtk_text_buffer_insert(b, &s, out, -1);
            gtk_text_buffer_end_user_action(b);
        }
    } else message(err ? err->message : errs && *errs ? errs : _("The tool failed."));
    g_clear_error(&err);
    g_clear_object(&p); g_object_unref(l);
    g_free(in); g_free(out); g_free(errs);
}

static void plugin_menu(GtkWidget *menu)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "omar", "tools", NULL);
    GDir *d = g_dir_open(dir, 0, NULL);
    const char *n;
    while (d && (n = g_dir_read_name(d))) {
        char *p = g_build_filename(dir, n, NULL);
        if (g_file_test(p, G_FILE_TEST_IS_EXECUTABLE) && !g_file_test(p, G_FILE_TEST_IS_DIR)) {
            GtkWidget *it = gtk_menu_item_new_with_label(n);
            g_signal_connect_data(it, "activate", G_CALLBACK(run_plugin), p, (GClosureNotify)g_free, 0);
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
        } else g_free(p);
    }
    if (d) g_dir_close(d);
    g_free(dir);
}

/* Ctrl+C and friends belong to the terminal while it has the focus, not to the menus. */
static gboolean on_key(GtkWidget *w, GdkEventKey *e, gpointer u)
{
    GdkModifierType mod = e->state & gtk_accelerator_get_default_mod_mask();
    if (g_getenv("OMAR_DEBUG_KEYS")) g_printerr("key %s, modifiers 0x%x\n", gdk_keyval_name(e->keyval), (unsigned)mod);
    /* handled here, not left to the menu accelerators, so that they work wherever the focus is */
    if (e->keyval == GDK_KEY_F5 && !(mod & ~GDK_SHIFT_MASK)) { run(!(mod & GDK_SHIFT_MASK)); return TRUE; }
    /* Ctrl+Enter does the same, for keyboards where F5 never arrives */
    if ((e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) && (mod & GDK_CONTROL_MASK) && !(mod & GDK_MOD1_MASK)) {
        run(!(mod & GDK_SHIFT_MASK));
        return TRUE;
    }
    /* the key as printed on it: the right Alt (AltGr) turns "=" into another character and is not reported as Alt */
    guint base = 0;
    gdk_keymap_translate_keyboard_state(gdk_keymap_get_for_display(gtk_widget_get_display(w)), e->hardware_keycode, 0, e->group, &base, NULL, NULL, NULL);
    gboolean altgr = !(mod & GDK_SHIFT_MASK) && e->keyval != base && (base == GDK_KEY_equal || base == GDK_KEY_minus || base == GDK_KEY_0);
    if ((mod & GDK_CONTROL_MASK) && ((mod & GDK_MOD1_MASK) || altgr)) {
        switch (altgr ? base : e->keyval) {
        case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add: act_term_bigger(); return TRUE;
        case GDK_KEY_minus: case GDK_KEY_underscore: case GDK_KEY_KP_Subtract: act_term_smaller(); return TRUE;
        case GDK_KEY_0: case GDK_KEY_KP_0: act_term_reset(); return TRUE;
        }
    }
    if (!term || !gtk_widget_has_focus(term)) return FALSE;
    if ((e->state & GDK_CONTROL_MASK) && (e->state & GDK_SHIFT_MASK)) {
        if (e->keyval == GDK_KEY_C || e->keyval == GDK_KEY_c) { vte_terminal_copy_clipboard_format(VTE_TERMINAL(term), VTE_FORMAT_TEXT); return TRUE; }
        if (e->keyval == GDK_KEY_V || e->keyval == GDK_KEY_v) { vte_terminal_paste_clipboard(VTE_TERMINAL(term)); return TRUE; }
    }
    if (e->state & GDK_CONTROL_MASK) {
        if (e->keyval == GDK_KEY_grave) return FALSE;
        switch (e->keyval) {
        case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add: act_term_bigger(); return TRUE;
        case GDK_KEY_minus: case GDK_KEY_KP_Subtract: act_term_smaller(); return TRUE;
        case GDK_KEY_0: case GDK_KEY_KP_0: act_term_reset(); return TRUE;
        }
    }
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
    gtk_style_context_add_class(gtk_widget_get_style_context(v), "hel-text");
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
    GtkSourceStyleScheme *scheme = gtk_source_style_scheme_manager_get_scheme(gtk_source_style_scheme_manager_get_default(),
                                                                              dark_theme ? "oblivion" : "classic");
    if (scheme) gtk_source_buffer_set_style_scheme(b, scheme);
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
    add(m, acc, _("Terminal: bigger font"), GDK_KEY_equal, C | GDK_MOD1_MASK, G_CALLBACK(act_term_bigger));
    add(m, acc, _("Terminal: smaller font"), GDK_KEY_minus, C | GDK_MOD1_MASK, G_CALLBACK(act_term_smaller));
    add(m, acc, _("Terminal: reset font size"), GDK_KEY_0, C | GDK_MOD1_MASK, G_CALLBACK(act_term_reset));
    add(m, acc, _("Run"), GDK_KEY_F5, 0, G_CALLBACK(act_run));
    add(m, acc, _("Run File"), GDK_KEY_F5, GDK_SHIFT_MASK, G_CALLBACK(act_run_file));
    add(m, acc, _("Split View"), GDK_KEY_F8, 0, G_CALLBACK(act_split));
    add(m, acc, _("Mark Git Changes"), 0, 0, G_CALLBACK(act_git_marks));
    add(m, acc, _("Show Git Diff"), 0, 0, G_CALLBACK(act_git_diff));
    add(m, acc, _("Spell Checking"), GDK_KEY_F7, 0, G_CALLBACK(act_spell));
    add(m, acc, _("Print / PDF..."), GDK_KEY_p, C | GDK_MOD1_MASK, G_CALLBACK(act_print));
    add(m, acc, _("Debug"), GDK_KEY_F9, GDK_CONTROL_MASK, G_CALLBACK(act_debug));
    plugin_menu(m);
    g_signal_connect(w, "key-press-event", G_CALLBACK(on_key), NULL);
}
