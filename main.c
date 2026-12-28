/* omar - the Helwan text editor.  GTK3 + GtkSourceView, plain C.
 *
 *   omar [FILE[:LINE]]...
 *
 * Tabs, syntax colouring, search and replace (also ignoring Arabic diacritics), encodings (UTF-8, UTF-16,
 * Windows-1256, ISO-8859-6 ...), atomic saves, recovery after a crash, reload when a file changes on disk, and
 * saving protected files with administrator rights (through nema-admin).
 */
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>

#include "core.h"
#include "encoding.h"
#include "features.h"
#include "ide.h"
#include "lsp.h"
#include "smart.h"
#include <glib/gi18n.h>
#include <locale.h>

#define APP_ID  "org.helwan.Omar"
#define VERSION "0.0.1"


typedef struct Doc {
    GtkWidget *box, *infobox, *scroller, *tab, *label, *closebtn;
    GtkSourceView *view;
    GtkSourceBuffer *buf;
    GtkSourceFile *file;
    GtkSourceSearchContext *search;
    char *recovery_id;
    gunichar typed;
    char *wrap_text;
    gboolean composing;
    int untitled;
    gboolean loading, is_new, readonly_shown, ext_prompt, indent_set, words_on;
    GtkWidget *map;
    const GtkSourceEncoding *save_enc;
    GtkSourceNewlineType save_nl;
    gboolean nl_set, ec_trim;
} Doc;

static struct {
    GtkApplication *app;
    GtkWidget *win, *notebook, *find_bar, *replace_row, *find_entry, *replace_entry, *count_label;
    GtkWidget *chk_case, *chk_word, *chk_regex, *chk_ara;
    GtkWidget *st_pos, *st_enc, *st_nl, *st_lang, *st_msg;
    GtkSourceSearchSettings *ss;
    GtkCssProvider *css;
    GKeyFile *cfg;
    char *font;
    int font_pt, tab_width, dir;
    gboolean dark, wrap, lines, hl_line, ws, spaces, sidebar, minimap, autopair, complete, hidden;
    GtkWidget *sidebar_box, *st_indent, *paned, *tree, *results_box, *results_view, *results_label, *root_label;
    GtkTreeStore *tree_store;
    GtkListStore *results_store;
    char *root;
    GPtrArray *files;
    char *files_base;
    GObject *words;
    GHashTable *wordset;
    gint64 words_time;
    gboolean words_dirty;
    GQueue *closed;
    guint grep_idle;
    int untitled_counter, recovery_counter;
    guint autosave_id, msg_id;
    gboolean quitting;
} A;

static Doc *cur_doc(void);
static void update_status(void);
static void update_title(void);
static void doc_update_label(Doc *d);
static Doc *doc_open_file(GFile *f, int line, gboolean focus);
static void session_save(void);
static gboolean on_view_key(GtkWidget *w, GdkEventKey *e, Doc *d);
static void on_preedit(GtkTextView *v, const char *preedit, Doc *d);
static void on_inserted(GtkTextBuffer *tb, GtkTextIter *loc, const char *text, int len, Doc *d);
static void doc_detect_indent(Doc *d);
static void indent_apply(Doc *d, gboolean spaces, int width);
static void project_open(const char *dir);
static void sidebar_apply(void);
static void tree_rebuild(void);
static void on_indent_click(GtkButton *b, gpointer u);
static void recent_add(GFile *f);
static gboolean on_window_key(GtkWidget *w, GdkEventKey *e, gpointer u);
static void on_count_changed(GObject *o, GParamSpec *p, gpointer u);
static void on_mark_set(GtkTextBuffer *b, GtkTextIter *it, GtkTextMark *m, gpointer u);

/* ------------------------------------------------------------------ settings ---- */

static char *cfg_path(void) { char *d = hel_config_dir(), *p = g_build_filename(d, "settings.ini", NULL); g_free(d); return p; }

static void cfg_load(void)
{
    A.cfg = g_key_file_new();
    char *p = cfg_path();
    g_key_file_load_from_file(A.cfg, p, G_KEY_FILE_NONE, NULL);
    g_free(p);
#define GB(k, d) (g_key_file_has_key(A.cfg, "editor", k, NULL) ? g_key_file_get_boolean(A.cfg, "editor", k, NULL) : (d))
#define GI(k, d) (g_key_file_has_key(A.cfg, "editor", k, NULL) ? g_key_file_get_integer(A.cfg, "editor", k, NULL) : (d))
    A.font = g_key_file_has_key(A.cfg, "editor", "font", NULL) ? g_key_file_get_string(A.cfg, "editor", "font", NULL) : g_strdup("Monospace");
    A.font_pt = GI("size", 12);
    A.tab_width = GI("tab_width", 4);
    A.dir = GI("direction", 0);
    A.dark = GB("dark", FALSE);
    A.wrap = GB("wrap", FALSE);
    A.lines = GB("line_numbers", TRUE);
    A.hl_line = GB("highlight_line", TRUE);
    A.ws = GB("whitespace", FALSE);
    A.spaces = GB("spaces", TRUE);
    A.sidebar = GB("sidebar", TRUE);
    A.minimap = GB("minimap", FALSE);
    A.autopair = GB("autopair", TRUE);
    A.complete = GB("complete", TRUE);
    A.hidden = GB("hidden", FALSE);
    if (A.font_pt < 6) A.font_pt = 6;
    if (A.font_pt > 72) A.font_pt = 72;
    if (A.tab_width < 1 || A.tab_width > 16) A.tab_width = 4;
}

static void cfg_save(void)
{
    g_key_file_set_string(A.cfg, "editor", "font", A.font);
    g_key_file_set_integer(A.cfg, "editor", "size", A.font_pt);
    g_key_file_set_integer(A.cfg, "editor", "tab_width", A.tab_width);
    g_key_file_set_integer(A.cfg, "editor", "direction", A.dir);
    g_key_file_set_boolean(A.cfg, "editor", "dark", A.dark);
    g_key_file_set_boolean(A.cfg, "editor", "wrap", A.wrap);
    g_key_file_set_boolean(A.cfg, "editor", "line_numbers", A.lines);
    g_key_file_set_boolean(A.cfg, "editor", "highlight_line", A.hl_line);
    g_key_file_set_boolean(A.cfg, "editor", "whitespace", A.ws);
    g_key_file_set_boolean(A.cfg, "editor", "spaces", A.spaces);
    g_key_file_set_boolean(A.cfg, "editor", "sidebar", A.sidebar);
    g_key_file_set_boolean(A.cfg, "editor", "minimap", A.minimap);
    g_key_file_set_boolean(A.cfg, "editor", "autopair", A.autopair);
    g_key_file_set_boolean(A.cfg, "editor", "complete", A.complete);
    g_key_file_set_boolean(A.cfg, "editor", "hidden", A.hidden);
    if (A.root) g_key_file_set_string(A.cfg, "session", "folder", A.root);
    else g_key_file_remove_key(A.cfg, "session", "folder", NULL);
    char *dir = hel_config_dir(), *p = cfg_path();
    g_mkdir_with_parents(dir, 0700);
    g_key_file_save_to_file(A.cfg, p, NULL);
    g_free(dir);
    g_free(p);
}

static void apply_css(void)
{
    PangoFontDescription *fd = pango_font_description_from_string(A.font);
    const char *fam = pango_font_description_get_family(fd);
    char *css = g_strdup_printf("textview.hel-text { font-family: \"%s\", monospace; font-size: %dpt; }", fam ? fam : "Monospace", A.font_pt);
    gtk_css_provider_load_from_data(A.css, css, -1, NULL);
    g_free(css);
    pango_font_description_free(fd);
}

static void apply_view(Doc *d)
{
    GtkSourceView *v = d->view;
    gtk_source_view_set_show_line_numbers(v, A.lines);
    gtk_source_view_set_highlight_current_line(v, A.hl_line);
    if (!d->indent_set) {
        gtk_source_view_set_tab_width(v, (guint)A.tab_width);
        gtk_source_view_set_indent_width(v, -1);
        gtk_source_view_set_insert_spaces_instead_of_tabs(v, A.spaces);
    }
    if (d->map) gtk_widget_set_visible(d->map, A.minimap);
    if (A.words) {
        GtkSourceCompletion *comp = gtk_source_view_get_completion(v);
        if (A.complete && !d->words_on) { gtk_source_completion_add_provider(comp, GTK_SOURCE_COMPLETION_PROVIDER(A.words), NULL); d->words_on = TRUE; }
        else if (!A.complete && d->words_on) { gtk_source_completion_remove_provider(comp, GTK_SOURCE_COMPLETION_PROVIDER(A.words), NULL); d->words_on = FALSE; }
    }
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(v), A.wrap ? GTK_WRAP_WORD_CHAR : GTK_WRAP_NONE);
    GtkSourceSpaceDrawer *sd = gtk_source_view_get_space_drawer(v);
    gtk_source_space_drawer_set_types_for_locations(sd, GTK_SOURCE_SPACE_LOCATION_ALL,
                                                    A.ws ? (GTK_SOURCE_SPACE_TYPE_SPACE | GTK_SOURCE_SPACE_TYPE_TAB) : GTK_SOURCE_SPACE_TYPE_NONE);
    gtk_source_space_drawer_set_enable_matrix(sd, A.ws);
    gtk_widget_set_direction(GTK_WIDGET(v), A.dir == 1 ? GTK_TEXT_DIR_LTR : A.dir == 2 ? GTK_TEXT_DIR_RTL : gtk_widget_get_default_direction());
    GtkSourceStyleSchemeManager *sm = gtk_source_style_scheme_manager_get_default();
    GtkSourceStyleScheme *sc = gtk_source_style_scheme_manager_get_scheme(sm, A.dark ? "oblivion" : "classic");
    if (sc) gtk_source_buffer_set_style_scheme(d->buf, sc);
}

static void for_each_doc(void (*fn)(Doc *))
{
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    for (int i = 0; i < n; i++) {
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        if (d) fn(d);
    }
}

static char *system_theme;      /* the GTK theme the desktop gave us */

static gboolean system_is_dark(void)
{
    gboolean prefer = FALSE;
    char *name = NULL;
    g_object_get(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", &prefer, "gtk-theme-name", &name, NULL);
    char *low = name ? g_ascii_strdown(name, -1) : NULL;
    gboolean dark = prefer || (low && g_str_has_suffix(low, "-dark"));
    g_free(low);
    g_free(name);
    return dark;
}

/* The theme covers the whole window (menus, sidebar, tabs, dialogs, terminal), not only the text. */
static void apply_theme(void)
{
    GtkSettings *s = gtk_settings_get_default();
    if (!system_theme) g_object_get(s, "gtk-theme-name", &system_theme, NULL);
    char *name = g_strdup(system_theme);
    gsize n = name ? strlen(name) : 0;
    if (!A.dark && n > 5 && !g_ascii_strcasecmp(name + n - 5, "-dark")) name[n - 5] = '\0';   /* "Light" on a dark desktop */
    g_object_set(s, "gtk-theme-name", name, "gtk-application-prefer-dark-theme", A.dark, NULL);
    g_free(name);
    omar_features_apply(A.dark);
}

static void apply_all(void) { apply_theme(); apply_css(); for_each_doc(apply_view); }

/* ------------------------------------------------------------------ completion: words from every open tab ---- */

#define HEL_TYPE_WORDS (hel_words_get_type())
typedef struct { GObject parent; } HelWords;
typedef struct { GObjectClass parent; } HelWordsClass;
static GType hel_words_get_type(void);

static gboolean is_word_char(gunichar c) { return hel_is_word_char(c); }

static void words_rebuild(void)
{
    if (A.wordset) g_hash_table_destroy(A.wordset);
    A.wordset = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    for (int i = 0; i < n; i++) {
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        if (!d) continue;
        GtkTextIter s, e;
        gtk_text_buffer_get_start_iter(GTK_TEXT_BUFFER(d->buf), &s);
        e = s;
        gtk_text_iter_forward_chars(&e, 1000000);   /* a very big file: its first million characters */
        char *t = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(d->buf), &s, &e, TRUE);
        const char *p = t, *ws = NULL;
        glong len = 0;
        for (;; p = g_utf8_next_char(p)) {
            gunichar c = *p ? g_utf8_get_char(p) : 0;
            if (c && is_word_char(c)) { if (!ws) { ws = p; len = 0; } len++; continue; }
            if (ws && len <= 60 && (len >= 3 || (len == 2 && g_unichar_iswide(g_utf8_get_char(ws))))) {
                char *w = g_strndup(ws, (gsize)(p - ws));
                g_hash_table_add(A.wordset, w);   /* a repeated key is freed by the table itself */
            }
            ws = NULL;
            if (!c) break;
        }
        g_free(t);
    }
    A.words_time = g_get_monotonic_time();
    A.words_dirty = FALSE;
}

static int word_cmp(gconstpointer a, gconstpointer b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int dl = (int)(g_utf8_strlen(x, -1) - g_utf8_strlen(y, -1));
    return dl ? dl : g_utf8_collate(x, y);
}

static void words_populate(GtkSourceCompletionProvider *prov, GtkSourceCompletionContext *ctx)
{
    GtkTextIter end, start;
    GList *props = NULL;
    if (gtk_source_completion_context_get_iter(ctx, &end)) {
        start = end;
        while (gtk_text_iter_backward_char(&start)) {
            if (!is_word_char(gtk_text_iter_get_char(&start))) { gtk_text_iter_forward_char(&start); break; }
        }
        char *prefix = gtk_text_iter_get_text(&start, &end);
        if (g_utf8_strlen(prefix, -1) >= 2 || g_unichar_iswide(g_utf8_get_char(prefix))) {
            if (!A.wordset || (A.words_dirty && g_get_monotonic_time() - A.words_time > 800000)) words_rebuild();
            GPtrArray *hits = g_ptr_array_new();
            char *pf = g_utf8_casefold(prefix, -1);
            GHashTableIter it;
            gpointer k;
            g_hash_table_iter_init(&it, A.wordset);
            while (g_hash_table_iter_next(&it, &k, NULL)) {
                const char *w = k;
                if (!strcmp(w, prefix)) continue;
                char *wf = g_utf8_casefold(w, -1);
                if (g_str_has_prefix(wf, pf)) g_ptr_array_add(hits, (gpointer)w);
                g_free(wf);
            }
            g_ptr_array_sort(hits, word_cmp);
            for (guint i = 0; i < hits->len && i < 40; i++) {
                const char *w = g_ptr_array_index(hits, i);
                props = g_list_append(props, g_object_new(GTK_SOURCE_TYPE_COMPLETION_ITEM, "label", w, "text", w, NULL));
            }
            g_ptr_array_free(hits, TRUE);
            g_free(pf);
        }
        g_free(prefix);
    }
    gtk_source_completion_context_add_proposals(ctx, prov, props, TRUE);
    g_list_free_full(props, g_object_unref);
}

static gchar *words_get_name(GtkSourceCompletionProvider *p) { (void)p; return g_strdup(_("Words")); }
static gboolean words_match(GtkSourceCompletionProvider *p, GtkSourceCompletionContext *c) { (void)p; (void)c; return TRUE; }
static GtkSourceCompletionActivation words_activation(GtkSourceCompletionProvider *p) { (void)p; return GTK_SOURCE_COMPLETION_ACTIVATION_INTERACTIVE | GTK_SOURCE_COMPLETION_ACTIVATION_USER_REQUESTED; }
static gint words_priority(GtkSourceCompletionProvider *p) { (void)p; return 0; }

static void hel_words_iface_init(GtkSourceCompletionProviderIface *iface)
{
    iface->get_name = words_get_name;
    iface->populate = words_populate;
    iface->match = words_match;
    iface->get_activation = words_activation;
    iface->get_priority = words_priority;
}
static void hel_words_init(HelWords *w) { (void)w; }
static void hel_words_class_init(HelWordsClass *k) { (void)k; }
G_DEFINE_TYPE_WITH_CODE(HelWords, hel_words, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE(GTK_SOURCE_TYPE_COMPLETION_PROVIDER, hel_words_iface_init))

static void on_buffer_changed(GtkTextBuffer *b, gpointer u) { (void)b; (void)u; A.words_dirty = TRUE; }


/* ------------------------------------------------------------------ small helpers ---- */

static gboolean flash_clear(gpointer u)
{
    (void)u;
    gtk_label_set_text(GTK_LABEL(A.st_msg), "");
    A.msg_id = 0;
    return G_SOURCE_REMOVE;
}

static void flash(const char *msg)
{
    gtk_label_set_text(GTK_LABEL(A.st_msg), msg);
    if (A.msg_id) g_source_remove(A.msg_id);
    A.msg_id = g_timeout_add_seconds(5, flash_clear, NULL);
}

static int ask(GtkMessageType type, const char *text, const char *detail, const char *b1, int r1, const char *b2, int r2, const char *b3, int r3)
{
    GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, type, GTK_BUTTONS_NONE, "%s", text);
    if (detail) gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", detail);
    if (b1) gtk_dialog_add_button(GTK_DIALOG(dlg), b1, r1);
    if (b2) gtk_dialog_add_button(GTK_DIALOG(dlg), b2, r2);
    if (b3) gtk_dialog_add_button(GTK_DIALOG(dlg), b3, r3);
    int r = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    return r;
}

static void error_box(const char *text, const char *detail) { ask(GTK_MESSAGE_ERROR, text, detail, _("Close"), GTK_RESPONSE_CLOSE, NULL, 0, NULL, 0); }

static char *doc_name(Doc *d)
{
    GFile *f = gtk_source_file_get_location(d->file);
    if (f) return g_file_get_basename(f);
    return g_strdup_printf("%s %d", _("Untitled"), d->untitled);
}

static char *doc_path(Doc *d)
{
    GFile *f = gtk_source_file_get_location(d->file);
    return f ? g_file_get_path(f) : NULL;
}

static gboolean doc_modified(Doc *d) { return gtk_text_buffer_get_modified(GTK_TEXT_BUFFER(d->buf)); }

static gboolean i_am_root(void) { return geteuid() == 0; }

/* ------------------------------------------------------------------ recovery after a crash ---- */

static char *rec_file(Doc *d, const char *ext)
{
    char *dir = hel_cache_dir(), *sub = g_build_filename(dir, "recovery", NULL), *p = g_strdup_printf("%s/%s.%s", sub, d->recovery_id, ext);
    g_free(dir);
    g_free(sub);
    return p;
}

static void rec_remove(Doc *d)
{
    if (!d->recovery_id) return;
    char *a = rec_file(d, "txt"), *b = rec_file(d, "meta");
    g_remove(a);
    g_remove(b);
    g_free(a);
    g_free(b);
}

static void rec_write(Doc *d)
{
    if (!doc_modified(d) || d->loading) return;
    if (!d->recovery_id) d->recovery_id = g_strdup_printf("%d-%ld-%d", (int)getpid(), (long)time(NULL), ++A.recovery_counter);
    char *dir = hel_cache_dir(), *sub = g_build_filename(dir, "recovery", NULL);
    g_mkdir_with_parents(sub, 0700);
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(GTK_TEXT_BUFFER(d->buf), &s, &e);
    char *text = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(d->buf), &s, &e, TRUE);
    char *txt = rec_file(d, "txt"), *meta = rec_file(d, "meta");
    g_file_set_contents(txt, text, -1, NULL);
    GKeyFile *kf = g_key_file_new();
    char *path = doc_path(d);
    g_key_file_set_string(kf, "doc", "path", path ? path : "");
    g_key_file_set_integer(kf, "doc", "untitled", d->untitled);
    GtkTextIter ins;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(d->buf), &ins, gtk_text_buffer_get_insert(GTK_TEXT_BUFFER(d->buf)));
    g_key_file_set_integer(kf, "doc", "offset", gtk_text_iter_get_offset(&ins));
    char *data = g_key_file_to_data(kf, NULL, NULL);
    g_file_set_contents(meta, data, -1, NULL);
    g_free(data);
    g_key_file_free(kf);
    g_free(path);
    g_free(txt);
    g_free(meta);
    g_free(text);
    g_free(dir);
    g_free(sub);
}

static gboolean autosave_tick(gpointer u)
{
    (void)u;
    for_each_doc(rec_write);
    return G_SOURCE_CONTINUE;
}

/* ------------------------------------------------------------------ info bars ---- */

typedef struct { Doc *d; void (*fn)(Doc *); const char *kind; } BarCtx;

static void bar_response(GtkInfoBar *bar, int resp, BarCtx *c)
{
    Doc *d = c->d;
    void (*fn)(Doc *) = c->fn;
    if (!strcmp(c->kind, "ext")) d->ext_prompt = FALSE;
    gtk_widget_destroy(GTK_WIDGET(bar));
    if (resp == 1 && fn) fn(d);
}

static void bar_clear(Doc *d, const char *kind)
{
    GList *kids = gtk_container_get_children(GTK_CONTAINER(d->infobox));
    for (GList *k = kids; k; k = k->next) {
        const char *kk = g_object_get_data(G_OBJECT(k->data), "kind");
        if (kk && !strcmp(kk, kind)) gtk_widget_destroy(GTK_WIDGET(k->data));
    }
    g_list_free(kids);
}

static void bar_show(Doc *d, GtkMessageType type, const char *kind, const char *text, const char *btn, void (*fn)(Doc *))
{
    bar_clear(d, kind);
    GtkWidget *bar = gtk_info_bar_new();
    gtk_info_bar_set_message_type(GTK_INFO_BAR(bar), type);
    gtk_info_bar_set_show_close_button(GTK_INFO_BAR(bar), TRUE);
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_widget_set_halign(l, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(gtk_info_bar_get_content_area(GTK_INFO_BAR(bar))), l, TRUE, TRUE, 0);
    if (btn) gtk_info_bar_add_button(GTK_INFO_BAR(bar), btn, 1);
    BarCtx *c = g_new0(BarCtx, 1);
    c->d = d; c->fn = fn; c->kind = kind;
    g_object_set_data_full(G_OBJECT(bar), "ctx", c, g_free);
    g_object_set_data(G_OBJECT(bar), "kind", (gpointer)kind);
    g_signal_connect(bar, "response", G_CALLBACK(bar_response), c);
    gtk_box_pack_start(GTK_BOX(d->infobox), bar, FALSE, FALSE, 0);
    gtk_widget_show_all(bar);
}

/* ------------------------------------------------------------------ documents ---- */

static Doc *cur_doc(void)
{
    if (!A.notebook) return NULL;   /* the window is closing */
    int i = gtk_notebook_get_current_page(GTK_NOTEBOOK(A.notebook));
    if (i < 0) return NULL;
    return g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
}

static void doc_update_label(Doc *d)
{
    char *n = doc_name(d), *t = g_strdup_printf("%s%s", doc_modified(d) ? "\xE2\x97\x8F " : "", n);
    gtk_label_set_text(GTK_LABEL(d->label), t);
    char *p = doc_path(d);
    gtk_widget_set_tooltip_text(d->tab, p ? p : n);
    g_free(p); g_free(n); g_free(t);
}

static void update_title(void)
{
    Doc *d = cur_doc();
    if (!d) { gtk_window_set_title(GTK_WINDOW(A.win), "Omar"); return; }
    char *n = doc_name(d), *t = g_strdup_printf("%s%s - Omar", doc_modified(d) ? "\xE2\x97\x8F " : "", n);
    gtk_window_set_title(GTK_WINDOW(A.win), t);
    g_free(n); g_free(t);
}

static void update_status(void)
{
    Doc *d = cur_doc();
    if (!d) return;
    GtkTextIter it, a, b;
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    gtk_text_buffer_get_iter_at_mark(tb, &it, gtk_text_buffer_get_insert(tb));
    int line = gtk_text_iter_get_line(&it) + 1, col = (int)gtk_source_view_get_visual_column(d->view, &it) + 1;
    char *pos;
    if (gtk_text_buffer_get_selection_bounds(tb, &a, &b))
        pos = g_strdup_printf("%s %d, %s %d  (%d)", _("Ln"), line, _("Col"), col, gtk_text_iter_get_offset(&b) - gtk_text_iter_get_offset(&a));
    else
        pos = g_strdup_printf("%s %d, %s %d", _("Ln"), line, _("Col"), col);
    gtk_button_set_label(GTK_BUTTON(A.st_pos), pos);
    g_free(pos);
    const GtkSourceEncoding *enc = d->save_enc ? d->save_enc : gtk_source_file_get_encoding(d->file);
    gtk_button_set_label(GTK_BUTTON(A.st_enc), enc ? gtk_source_encoding_get_charset(enc) : "UTF-8");
    GtkSourceNewlineType nl = d->nl_set ? d->save_nl : gtk_source_file_get_newline_type(d->file);
    gtk_button_set_label(GTK_BUTTON(A.st_nl), nl == GTK_SOURCE_NEWLINE_TYPE_CR_LF ? "CRLF" : nl == GTK_SOURCE_NEWLINE_TYPE_CR ? "CR" : "LF");
    {
        char *ind = gtk_source_view_get_insert_spaces_instead_of_tabs(d->view) ? g_strdup_printf("%s: %u", _("Spaces"), gtk_source_view_get_tab_width(d->view)) : g_strdup_printf("%s: %u", _("Tabs"), gtk_source_view_get_tab_width(d->view));
        gtk_button_set_label(GTK_BUTTON(A.st_indent), ind);
        g_free(ind);
    }
    GtkSourceLanguage *l = gtk_source_buffer_get_language(d->buf);
    gtk_button_set_label(GTK_BUTTON(A.st_lang), l ? gtk_source_language_get_name(l) : _("Plain Text"));
}

/* Omar's own definitions ("omar-*") fill the gaps; where GtkSourceView has the same language, its own wins. */
static GtkSourceLanguage *lang_system_twin(GtkSourceLanguageManager *lm, GtkSourceLanguage *mine)
{
    if (!g_str_has_prefix(gtk_source_language_get_id(mine), "omar-")) return NULL;
    for (const gchar *const *id = gtk_source_language_manager_get_language_ids(lm); id && *id; id++) {
        if (g_str_has_prefix(*id, "omar-")) continue;
        GtkSourceLanguage *l = gtk_source_language_manager_get_language(lm, *id);
        if (l && !g_ascii_strcasecmp(gtk_source_language_get_name(l), gtk_source_language_get_name(mine))) return l;
    }
    return NULL;
}

/* Must run before the language manager is first used. Order: the user's own, the system's, Omar's. */
static void lang_paths_init(void)
{
    GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
    GPtrArray *dirs = g_ptr_array_new_with_free_func(g_free);
    char *cd = hel_config_dir();
    g_ptr_array_add(dirs, g_build_filename(cd, "language-specs", NULL));
    g_free(cd);
    for (const gchar *const *p = gtk_source_language_manager_get_search_path(lm); p && *p; p++)
        g_ptr_array_add(dirs, g_strdup(*p));
    char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe) {   /* running from the build folder */
        char *here = g_path_get_dirname(exe);
        g_ptr_array_add(dirs, g_build_filename(here, "data", "language-specs", NULL));
        g_free(here);
        g_free(exe);
    }
    g_ptr_array_add(dirs, g_strdup(OMAR_LANGDIR));
    g_ptr_array_add(dirs, NULL);
    gtk_source_language_manager_set_search_path(lm, (gchar **)dirs->pdata);
    g_ptr_array_free(dirs, TRUE);
}

static void doc_guess_language(Doc *d)
{
    GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
    char *name = NULL;
    GFile *f = gtk_source_file_get_location(d->file);
    if (f) name = g_file_get_basename(f);
    GtkSourceLanguage *l = gtk_source_language_manager_guess_language(lm, name, NULL);
    if (!l && name) {   /* GtkSourceView does not match the names Makefile / makefile / PKGBUILD: say so ourselves */
        static const struct { const char *name, *id; } known[] = {
            { "Makefile", "makefile" }, { "makefile", "makefile" }, { "PKGBUILD", "sh" }, { ".bash_profile", "sh" }, { ".zshrc", "sh" },
            { ".profile", "sh" }, { ".xinitrc", "sh" }, { "APKBUILD", "sh" }, { NULL, NULL } };
        for (int i = 0; known[i].name; i++)
            if (!strcmp(name, known[i].name)) l = gtk_source_language_manager_get_language(lm, known[i].id);
        if (!l && g_str_has_suffix(name, ".install")) l = gtk_source_language_manager_get_language(lm, "sh");
        if (!l && (g_str_has_suffix(name, ".vue") || g_str_has_suffix(name, ".svelte") || g_str_has_suffix(name, ".astro")))
            l = gtk_source_language_manager_get_language(lm, "html");
    }
    if (!l) {   /* a script: look at the "#!" line */
        GtkTextIter s, e;
        gtk_text_buffer_get_start_iter(GTK_TEXT_BUFFER(d->buf), &s);
        e = s;
        gtk_text_iter_forward_to_line_end(&e);
        char *first = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(d->buf), &s, &e, TRUE);
        if (g_str_has_prefix(first, "#!")) {
            const char *id = strstr(first, "python") ? "python3" : strstr(first, "bash") || strstr(first, "/sh") ? "sh" : strstr(first, "perl") ? "perl" : strstr(first, "ruby") ? "ruby" : NULL;
            if (id) l = gtk_source_language_manager_get_language(lm, id);
        }
        g_free(first);
    }
    if (l && !g_strcmp0(gtk_source_language_get_id(l), "python")) {   /* *.py means Python 3 today */
        GtkSourceLanguage *p3 = gtk_source_language_manager_get_language(lm, "python3");
        if (p3) l = p3;
    }
    if (l) {
        GtkSourceLanguage *twin = lang_system_twin(lm, l);
        if (twin) l = twin;
    }
    gtk_source_buffer_set_language(d->buf, l);
    g_free(name);
}

static void on_modified_changed(GtkTextBuffer *b, Doc *d)
{
    (void)b;
    doc_update_label(d);
    if (d == cur_doc()) update_title();
    if (!doc_modified(d)) rec_remove(d);
}

static void on_cursor_moved(GObject *o, GParamSpec *p, Doc *d) { (void)o; (void)p; if (d == cur_doc()) update_status(); }

static gboolean doc_close(Doc *d);
static void on_close_clicked(GtkButton *b, Doc *d) { (void)b; doc_close(d); }

static void on_drop(GtkWidget *w, GdkDragContext *ctx, int x, int y, GtkSelectionData *sd, guint info, guint time, gpointer u)
{
    (void)w; (void)x; (void)y; (void)info; (void)u;
    gchar **uris = gtk_selection_data_get_uris(sd);
    if (!uris) return;
    for (int i = 0; uris[i]; i++) { GFile *f = g_file_new_for_uri(uris[i]); doc_open_file(f, 0, TRUE); g_object_unref(f); }
    g_strfreev(uris);
    g_signal_stop_emission_by_name(w, "drag-data-received");
    gtk_drag_finish(ctx, TRUE, FALSE, time);
}

static Doc *doc_new(void)
{
    Doc *d = g_new0(Doc, 1);
    d->buf = gtk_source_buffer_new(NULL);
    gtk_source_buffer_set_highlight_matching_brackets(d->buf, TRUE);
    gtk_source_buffer_set_implicit_trailing_newline(d->buf, TRUE);
    d->file = gtk_source_file_new();
    d->view = GTK_SOURCE_VIEW(gtk_source_view_new_with_buffer(d->buf));
    gtk_style_context_add_class(gtk_widget_get_style_context(GTK_WIDGET(d->view)), "hel-text");
    gtk_source_view_set_auto_indent(d->view, TRUE);
    gtk_source_view_set_indent_on_tab(d->view, TRUE);
    gtk_source_view_set_smart_backspace(d->view, TRUE);
    gtk_source_view_set_smart_home_end(d->view, GTK_SOURCE_SMART_HOME_END_BEFORE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(d->view), 6);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(d->view), 6);
    gtk_drag_dest_add_uri_targets(GTK_WIDGET(d->view));
    g_signal_connect(d->view, "drag-data-received", G_CALLBACK(on_drop), NULL);
    d->search = gtk_source_search_context_new(d->buf, A.ss);
    omar_ide_attach(d->view, d->file);
    gtk_source_search_context_set_highlight(d->search, FALSE);
    g_signal_connect(d->search, "notify::occurrences-count", G_CALLBACK(on_count_changed), NULL);
    g_signal_connect(d->buf, "mark-set", G_CALLBACK(on_mark_set), NULL);

    g_signal_connect(d->view, "key-press-event", G_CALLBACK(on_view_key), d);
    g_signal_connect(d->view, "preedit-changed", G_CALLBACK(on_preedit), d);
    g_signal_connect_after(d->buf, "insert-text", G_CALLBACK(on_inserted), d);
    d->scroller = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(d->scroller), GTK_WIDGET(d->view));
    d->map = gtk_source_map_new();
    gtk_source_map_set_view(GTK_SOURCE_MAP(d->map), d->view);
    gtk_widget_set_size_request(d->map, 110, -1);
    gtk_widget_set_no_show_all(d->map, TRUE);
    GtkWidget *hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(hb), d->scroller, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), d->map, FALSE, FALSE, 0);
    d->infobox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    d->box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(d->box), d->infobox, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(d->box), hb, TRUE, TRUE, 0);
    g_signal_connect(d->buf, "changed", G_CALLBACK(on_buffer_changed), NULL);

    d->tab = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    d->label = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(d->label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_width_chars(GTK_LABEL(d->label), 10);
    gtk_label_set_max_width_chars(GTK_LABEL(d->label), 28);
    d->closebtn = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_MENU);
    gtk_button_set_relief(GTK_BUTTON(d->closebtn), GTK_RELIEF_NONE);
    gtk_widget_set_focus_on_click(d->closebtn, FALSE);
    g_signal_connect(d->closebtn, "clicked", G_CALLBACK(on_close_clicked), d);
    gtk_box_pack_start(GTK_BOX(d->tab), d->label, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(d->tab), d->closebtn, FALSE, FALSE, 0);
    gtk_widget_show_all(d->tab);

    g_signal_connect(d->buf, "modified-changed", G_CALLBACK(on_modified_changed), d);
    g_signal_connect(d->buf, "notify::cursor-position", G_CALLBACK(on_cursor_moved), d);
    g_object_set_data(G_OBJECT(d->box), "doc", d);
    apply_view(d);
    gtk_widget_show_all(d->box);
    int idx = gtk_notebook_append_page(GTK_NOTEBOOK(A.notebook), d->box, d->tab);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(A.notebook), d->box, TRUE);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(A.notebook), idx);
    g_object_set_data(G_OBJECT(d->box), "omar-doc", d);
    return d;
}

static void goto_line(Doc *d, int line)
{
    if (line <= 0) return;
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_line(GTK_TEXT_BUFFER(d->buf), &it, line - 1);
    gtk_text_buffer_place_cursor(GTK_TEXT_BUFFER(d->buf), &it);
    gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(d->view), &it, 0.1, TRUE, 0.0, 0.3);
}

static GSList *enc_list(const GtkSourceEncoding *force, const char *detected)
{
    GSList *l = NULL;
    if (force) return g_slist_append(l, (gpointer)force);
    const char *cs[] = { detected, "UTF-8", "WINDOWS-1252", "ISO-8859-15" };
    for (guint i = 0; i < G_N_ELEMENTS(cs); i++) {
        if (!cs[i]) continue;
        const GtkSourceEncoding *e = !strcmp(cs[i], "UTF-8") ? gtk_source_encoding_get_utf8() : gtk_source_encoding_get_from_charset(cs[i]);
        if (e && !g_slist_find(l, e)) l = g_slist_append(l, (gpointer)e);
    }
    return l;
}

static void open_as_admin_clicked(Doc *d);

typedef struct { Doc *d; int line, offset; GtkSourceFileLoader *loader; } LoadCtx;

static void doc_editorconfig(Doc *d)
{
    char *p = doc_path(d);
    if (!p) return;
    OmarEditorConfig c;
    omar_editorconfig(p, &c);
    if (c.spaces >= 0 || c.width > 0)
        indent_apply(d, c.spaces >= 0 ? c.spaces : gtk_source_view_get_insert_spaces_instead_of_tabs(d->view),
                     c.width > 0 ? c.width : (int)gtk_source_view_get_tab_width(d->view));
    d->ec_trim = c.trim == 1;
    gtk_source_buffer_set_implicit_trailing_newline(d->buf, c.final_newline != 0);
    g_free(p);
}

static void ec_trim_buffer(Doc *d)
{
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    gtk_text_buffer_begin_user_action(tb);
    for (int i = 0; i < gtk_text_buffer_get_line_count(tb); i++) {
        GtkTextIter s, e;
        gtk_text_buffer_get_iter_at_line(tb, &e, i);
        if (!gtk_text_iter_ends_line(&e)) gtk_text_iter_forward_to_line_end(&e);
        s = e;
        while (!gtk_text_iter_starts_line(&s)) {
            gtk_text_iter_backward_char(&s);
            gunichar c = gtk_text_iter_get_char(&s);
            if (c != ' ' && c != '\t') { gtk_text_iter_forward_char(&s); break; }
        }
        if (!gtk_text_iter_equal(&s, &e)) gtk_text_buffer_delete(tb, &s, &e);
    }
    gtk_text_buffer_end_user_action(tb);
}

static void load_done(GObject *src, GAsyncResult *res, gpointer ud)
{
    LoadCtx *c = ud;
    Doc *d = c->d;
    GError *err = NULL;
    gtk_source_file_loader_load_finish(GTK_SOURCE_FILE_LOADER(src), res, &err);
    d->loading = FALSE;
    gtk_text_view_set_editable(GTK_TEXT_VIEW(d->view), TRUE);
    if (err) {
        char *m = g_strdup_printf("%s: %s", _("Could not open the file"), err->message);
        bar_show(d, GTK_MESSAGE_ERROR, "load", m, NULL, NULL);
        g_free(m);
        g_error_free(err);
    } else {
        bar_clear(d, "load");
        doc_guess_language(d);
        doc_detect_indent(d);
        doc_editorconfig(d);
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(GTK_TEXT_BUFFER(d->buf), &end);
        if (gtk_text_iter_get_offset(&end) > 8 * 1024 * 1024) {
            gtk_source_buffer_set_highlight_syntax(d->buf, FALSE);
            flash(_("Large file: colouring is off"));
        }
        if (c->offset >= 0) {
            GtkTextIter it;
            gtk_text_buffer_get_iter_at_offset(GTK_TEXT_BUFFER(d->buf), &it, c->offset);
            gtk_text_buffer_place_cursor(GTK_TEXT_BUFFER(d->buf), &it);
            gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(d->view), &it, 0.1, TRUE, 0.0, 0.3);
        } else {
            GtkTextIter s;
            gtk_text_buffer_get_start_iter(GTK_TEXT_BUFFER(d->buf), &s);
            gtk_text_buffer_place_cursor(GTK_TEXT_BUFFER(d->buf), &s);
            goto_line(d, c->line);
        }
        if (gtk_source_file_is_readonly(d->file) && !i_am_root() && g_find_program_in_path("nema-admin"))
            bar_show(d, GTK_MESSAGE_INFO, "ro", _("This file is read-only for you. Saving will ask for administrator rights."),
                     _("Edit as Administrator"), open_as_admin_clicked);
    }
    doc_update_label(d);
    if (d == cur_doc()) { update_title(); update_status(); }
    g_object_unref(c->loader);
    g_free(c);
}

static const char *file_charset(GFile *f)
{
    char *data = NULL;
    gsize len = 0;
    if (!g_file_load_contents(f, NULL, &data, &len, NULL, NULL)) return NULL;
    const char *cs = omar_detect_charset(data, len);
    g_free(data);
    return cs;
}

static void doc_load(Doc *d, int line, const GtkSourceEncoding *force, int keep_offset)
{
    GFile *loc = gtk_source_file_get_location(d->file);
    const char *detected = !force && loc ? file_charset(loc) : NULL;
    LoadCtx *c = g_new0(LoadCtx, 1);
    c->d = d; c->line = line; c->offset = keep_offset;
    c->loader = gtk_source_file_loader_new(d->buf, d->file);
    GSList *cands = enc_list(force, detected);
    gtk_source_file_loader_set_candidate_encodings(c->loader, cands);
    g_slist_free(cands);
    d->loading = TRUE;
    d->save_enc = NULL;
    d->nl_set = FALSE;
    gtk_text_view_set_editable(GTK_TEXT_VIEW(d->view), FALSE);
    gtk_source_file_loader_load_async(c->loader, G_PRIORITY_DEFAULT, NULL, NULL, NULL, NULL, load_done, c);
}

static Doc *find_open(GFile *f)
{
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    for (int i = 0; i < n; i++) {
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        GFile *l = d ? gtk_source_file_get_location(d->file) : NULL;
        if (l && g_file_equal(l, f)) return d;
    }
    return NULL;
}

static Doc *doc_open_file(GFile *f, int line, gboolean focus)
{
    (void)focus;
    if (f) {
        Doc *e = find_open(f);
        if (e) {
            int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
            for (int i = 0; i < n; i++)
                if (gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i) == e->box) gtk_notebook_set_current_page(GTK_NOTEBOOK(A.notebook), i);
            goto_line(e, line);
            return e;
        }
    }
    /* the only tab is an untouched empty one: reuse it */
    Doc *only = NULL;
    if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook)) == 1 && f) {
        only = cur_doc();
        if (only && (doc_modified(only) || gtk_source_file_get_location(only->file))) only = NULL;
        if (only) { GtkTextIter s, e; gtk_text_buffer_get_bounds(GTK_TEXT_BUFFER(only->buf), &s, &e); if (!gtk_text_iter_equal(&s, &e)) only = NULL; }
    }
    Doc *d = only ? only : doc_new();
    if (!f) d->untitled = ++A.untitled_counter;
    else {
        gtk_source_file_set_location(d->file, f);
        if (g_file_query_exists(f, NULL)) { recent_add(f); doc_load(d, line, NULL, -1); }
        else { d->is_new = TRUE; doc_guess_language(d); }
    }
    doc_update_label(d);
    update_title();
    update_status();
    gtk_widget_grab_focus(GTK_WIDGET(d->view));
    if (f) session_save();
    return d;
}

/* ------------------------------------------------------------------ saving ---- */

typedef struct { gboolean ok; GError *err; GMainLoop *loop; } SaveRes;

static void save_cb(GObject *src, GAsyncResult *res, gpointer ud)
{
    SaveRes *r = ud;
    r->ok = gtk_source_file_saver_save_finish(GTK_SOURCE_FILE_SAVER(src), res, &r->err);
    g_main_loop_quit(r->loop);
}

static gboolean save_run(Doc *d, GFile *target, gboolean ignore_mtime, GError **err)
{
    GtkSourceFileSaver *s = target ? gtk_source_file_saver_new_with_target(d->buf, d->file, target) : gtk_source_file_saver_new(d->buf, d->file);
    const GtkSourceEncoding *enc = d->save_enc ? d->save_enc : gtk_source_file_get_encoding(d->file);
    gtk_source_file_saver_set_encoding(s, enc ? enc : gtk_source_encoding_get_utf8());
    if (d->nl_set) gtk_source_file_saver_set_newline_type(s, d->save_nl);
    gtk_source_file_saver_set_flags(s, ignore_mtime ? GTK_SOURCE_FILE_SAVER_FLAGS_IGNORE_MODIFICATION_TIME : GTK_SOURCE_FILE_SAVER_FLAGS_NONE);
    SaveRes r = { FALSE, NULL, g_main_loop_new(NULL, FALSE) };
    gtk_source_file_saver_save_async(s, G_PRIORITY_DEFAULT, NULL, NULL, NULL, NULL, save_cb, &r);
    g_main_loop_run(r.loop);
    g_main_loop_unref(r.loop);
    g_object_unref(s);
    if (!r.ok) { g_propagate_error(err, r.err); return FALSE; }
    return TRUE;
}

static GFile *choose_save(Doc *d)
{
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("Save As"), GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SAVE,
                                                 _("Cancel"), GTK_RESPONSE_CANCEL, _("Save"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    GFile *loc = gtk_source_file_get_location(d->file);
    if (loc) gtk_file_chooser_set_file(GTK_FILE_CHOOSER(dlg), loc, NULL);
    else {
        char *n = doc_name(d);
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), n);
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), g_get_home_dir());
        g_free(n);
    }
    GFile *out = NULL;
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) out = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dlg));
    gtk_widget_destroy(dlg);
    return out;
}

static void doc_reload_keep(Doc *d) { GtkTextIter it; GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf); gtk_text_buffer_get_iter_at_mark(tb, &it, gtk_text_buffer_get_insert(tb)); doc_load(d, 0, NULL, gtk_text_iter_get_offset(&it)); }

static void proc_done(GObject *o, GAsyncResult *r, gpointer u)
{
    g_subprocess_wait_finish(G_SUBPROCESS(o), r, NULL);
    g_main_loop_quit(u);
}

/* A protected file: write the text to a temporary file as you, then copy it over the target with administrator
 * rights (nema-admin -> pkexec cp). The copy keeps the owner and permissions of the existing file. */
static gboolean doc_save_admin(Doc *d)
{
    char *path = doc_path(d), *prog = g_find_program_in_path("nema-admin");
    if (!path || !prog) { g_free(path); g_free(prog); error_box(_("Cannot save with administrator rights"), _("nema-admin was not found.")); return FALSE; }
    g_free(prog);
    char *cd = hel_cache_dir(), *tdir = g_build_filename(cd, "tmp", NULL);
    g_mkdir_with_parents(tdir, 0700);
    char *tmp = g_strdup_printf("%s/%d-%ld.save", tdir, (int)getpid(), (long)time(NULL));
    GFile *tf = g_file_new_for_path(tmp);
    GError *err = NULL;
    gboolean was_modified = doc_modified(d);
    GFile *orig = g_object_ref(gtk_source_file_get_location(d->file));
    gboolean ok = save_run(d, tf, TRUE, &err);
    gtk_source_file_set_location(d->file, orig);   /* saving to the temporary file must not move the document there */
    g_object_unref(orig);
    gtk_text_buffer_set_modified(GTK_TEXT_BUFFER(d->buf), was_modified);
    if (ok) {
        char *argv[] = { "nema-admin", "run", "cp", "--", tmp, path, NULL };
        GSubprocess *sp = g_subprocess_newv((const char *const *)argv, G_SUBPROCESS_FLAGS_NONE, &err);
        if (sp) {
            GMainLoop *loop = g_main_loop_new(NULL, FALSE);
            g_subprocess_wait_async(sp, NULL, proc_done, loop);
            g_main_loop_run(loop);
            g_main_loop_unref(loop);
            ok = g_subprocess_get_if_exited(sp) && g_subprocess_get_exit_status(sp) == 0;
            if (!ok) {
                int st = g_subprocess_get_if_exited(sp) ? g_subprocess_get_exit_status(sp) : -1;
                error_box(_("Could not save with administrator rights"),
                          st == 126 || st == 127 ? _("The administrator password was not given.") : _("The copy failed."));
            }
            g_object_unref(sp);
        } else ok = FALSE;
    }
    if (err) { error_box(_("Could not save"), err->message); g_error_free(err); }
    g_remove(tmp);
    g_object_unref(tf);
    g_free(tmp); g_free(tdir); g_free(cd);
    if (ok) {
        gtk_text_buffer_set_modified(GTK_TEXT_BUFFER(d->buf), FALSE);
        d->is_new = FALSE;
        doc_reload_keep(d);   /* refresh what is known about the file on disk */
        flash(_("Saved with administrator rights"));
    }
    g_free(path);
    return ok;
}

static gboolean doc_save(Doc *d, gboolean as)
{
    GFile *old = gtk_source_file_get_location(d->file) ? g_object_ref(gtk_source_file_get_location(d->file)) : NULL;
    if (as || !old) {
        GFile *t = choose_save(d);
        if (!t) { if (old) g_object_unref(old); return FALSE; }
        gtk_source_file_set_location(d->file, t);
        g_object_unref(t);
    }
    doc_editorconfig(d);   /* a new or renamed file may fall under other rules */
    if (d->ec_trim) ec_trim_buffer(d);
    gboolean ignore = FALSE, done = FALSE, result = FALSE;
    while (!done) {
        GError *err = NULL;
        if (save_run(d, NULL, ignore, &err)) { result = TRUE; break; }
        if (g_error_matches(err, GTK_SOURCE_FILE_SAVER_ERROR, GTK_SOURCE_FILE_SAVER_ERROR_EXTERNALLY_MODIFIED)) {
            int r = ask(GTK_MESSAGE_WARNING, _("The file changed on disk"),
                        _("Someone else changed it after you opened it. Overwrite it with your text?"),
                        _("Cancel"), GTK_RESPONSE_CANCEL, _("Overwrite"), GTK_RESPONSE_YES, NULL, 0);
            if (r == GTK_RESPONSE_YES) { ignore = TRUE; g_error_free(err); continue; }
        } else if (g_error_matches(err, GTK_SOURCE_FILE_SAVER_ERROR, GTK_SOURCE_FILE_SAVER_ERROR_INVALID_CHARS)) {
            int r = ask(GTK_MESSAGE_WARNING, _("Some characters do not exist in this encoding"),
                        _("Save as UTF-8 instead? UTF-8 holds every character."),
                        _("Cancel"), GTK_RESPONSE_CANCEL, "UTF-8", GTK_RESPONSE_YES, NULL, 0);
            if (r == GTK_RESPONSE_YES) { d->save_enc = gtk_source_encoding_get_utf8(); g_error_free(err); continue; }
        } else if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED) && !i_am_root() && g_find_program_in_path("nema-admin")) {
            int r = ask(GTK_MESSAGE_QUESTION, _("You do not have permission to write this file"),
                        _("Save it with administrator rights?"),
                        _("Cancel"), GTK_RESPONSE_CANCEL, _("Save as Administrator"), GTK_RESPONSE_YES, NULL, 0);
            g_error_free(err);
            if (r == GTK_RESPONSE_YES) { result = doc_save_admin(d); }
            if (!result && old) gtk_source_file_set_location(d->file, old);
            if (old) g_object_unref(old);
            return result;
        } else {
            error_box(_("Could not save the file"), err->message);
        }
        g_error_free(err);
        break;
    }
    if (!result && old) gtk_source_file_set_location(d->file, old);
    if (old) g_object_unref(old);
    if (result) {
        d->is_new = FALSE;
        d->save_enc = NULL;
        d->nl_set = FALSE;
        if (!gtk_source_buffer_get_language(d->buf)) doc_guess_language(d);
        rec_remove(d);
        doc_update_label(d);
        update_title();
        update_status();
        session_save();
        flash(_("Saved"));
    }
    return result;
}

/* ------------------------------------------------------------------ closing and quitting ---- */

static gboolean doc_close(Doc *d)
{
    if (doc_modified(d)) {
        char *n = doc_name(d), *q = g_strdup_printf(_("Save changes to \"%s\"?"), n);
        int r = ask(GTK_MESSAGE_WARNING, q, _("Your changes are lost if you do not save them."),
                    _("Discard"), GTK_RESPONSE_REJECT, _("Cancel"), GTK_RESPONSE_CANCEL, _("Save"), GTK_RESPONSE_ACCEPT);
        g_free(n);
        g_free(q);
        if (r == GTK_RESPONSE_CANCEL || r == GTK_RESPONSE_DELETE_EVENT) return FALSE;
        if (r == GTK_RESPONSE_ACCEPT && !doc_save(d, FALSE)) return FALSE;
    }
    rec_remove(d);
    if (!A.quitting) { char *cp = doc_path(d); if (cp && g_file_test(cp, G_FILE_TEST_EXISTS)) { g_queue_push_head(A.closed, cp); while (g_queue_get_length(A.closed) > 12) g_free(g_queue_pop_tail(A.closed)); } else g_free(cp); }
    A.words_dirty = TRUE;
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    gtk_notebook_remove_page(GTK_NOTEBOOK(A.notebook), gtk_notebook_page_num(GTK_NOTEBOOK(A.notebook), d->box));
    g_free(d->recovery_id);
    g_free(d->wrap_text);
    g_object_unref(d->file);
    g_object_unref(d->search);
    g_free(d);
    if (!A.quitting) {
        session_save();
        if (n == 1) doc_open_file(NULL, 0, TRUE);
    }
    update_title();
    update_status();
    return TRUE;
}

static gboolean do_quit(void)
{
    A.quitting = TRUE;
    session_save();
    int w, h;
    gtk_window_get_size(GTK_WINDOW(A.win), &w, &h);
    g_key_file_set_integer(A.cfg, "window", "width", w);
    g_key_file_set_integer(A.cfg, "window", "height", h);
    while (gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook)) > 0) {
        int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), n - 1)), "doc");
        if (!doc_close(d)) { A.quitting = FALSE; return FALSE; }
    }
    cfg_save();
    return TRUE;
}

static gboolean on_delete(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; return !do_quit(); }

/* ------------------------------------------------------------------ session, external changes ---- */

static void session_save(void)
{
    if (A.quitting && !A.cfg) return;
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    for (int i = 0; i < n; i++) {
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        char *p = d ? doc_path(d) : NULL;
        if (p) g_ptr_array_add(files, p);
    }
    g_key_file_set_string_list(A.cfg, "session", "files", (const char *const *)files->pdata, files->len);
    g_ptr_array_free(files, TRUE);
    cfg_save();
}

static void doc_check_external(Doc *d)
{
    if (d->loading || d->is_new || !gtk_source_file_get_location(d->file)) return;
    gtk_source_file_check_file_on_disk(d->file);
    if (gtk_source_file_is_deleted(d->file)) return;
    if (!gtk_source_file_is_externally_modified(d->file)) return;
    if (!doc_modified(d)) { doc_reload_keep(d); flash(_("The file changed on disk and was reloaded")); return; }
    if (d->ext_prompt) return;
    d->ext_prompt = TRUE;
    bar_show(d, GTK_MESSAGE_WARNING, "ext", _("This file changed on disk."), _("Reload (lose my changes)"), doc_reload_keep);
}

static void open_as_admin_clicked(Doc *d)
{
    char *p = doc_path(d);
    if (!p) return;
    char *argv[] = { "nema-admin", "edit", p, NULL };
    GError *err = NULL;
    if (g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &err)) {
        if (!doc_modified(d)) doc_close(d);
    } else { error_box(_("Could not start nema-admin"), err->message); g_error_free(err); }
    g_free(p);
}

static gboolean on_focus_in(GtkWidget *w, GdkEvent *e, gpointer u)
{
    (void)w; (void)e; (void)u;
    Doc *d = cur_doc();
    if (d) doc_check_external(d);
    return FALSE;
}

/* an idle callback must say "do not run me again" */
static gboolean update_status_idle(gpointer u) { (void)u; update_status(); return G_SOURCE_REMOVE; }

static void on_switch_page(GtkNotebook *nb, GtkWidget *page, guint n, gpointer u)
{
    (void)nb; (void)n; (void)u;
    Doc *d = g_object_get_data(G_OBJECT(page), "doc");
    if (!d) return;
    gtk_window_set_title(GTK_WINDOW(A.win), "Omar");
    char *nm = doc_name(d), *t = g_strdup_printf("%s%s - Omar", doc_modified(d) ? "\xE2\x97\x8F " : "", nm);
    gtk_window_set_title(GTK_WINDOW(A.win), t);
    g_free(nm); g_free(t);
    g_idle_add(update_status_idle, NULL);
    doc_check_external(d);
}

static void do_open_dialog(void)
{
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("Open"), GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_OPEN,
                                                 _("Cancel"), GTK_RESPONSE_CANCEL, _("Open"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dlg), TRUE);
    Doc *c = cur_doc();
    GFile *loc = c ? gtk_source_file_get_location(c->file) : NULL;
    if (loc) { GFile *parent = g_file_get_parent(loc); if (parent) { gtk_file_chooser_set_current_folder_file(GTK_FILE_CHOOSER(dlg), parent, NULL); g_object_unref(parent); } }
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        GSList *files = gtk_file_chooser_get_files(GTK_FILE_CHOOSER(dlg));
        for (GSList *l = files; l; l = l->next) doc_open_file(l->data, 0, TRUE);
        g_slist_free_full(files, g_object_unref);
    }
    gtk_widget_destroy(dlg);
}

/* ------------------------------------------------------------------ search and replace ---- */

static gboolean search_internal_regex(void)
{
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_ara)) && !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_regex));
}

static void search_apply(void)
{
    const char *t = gtk_entry_get_text(GTK_ENTRY(A.find_entry));
    gboolean rx = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_regex));
    gtk_source_search_settings_set_case_sensitive(A.ss, gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_case)));
    gtk_source_search_settings_set_at_word_boundaries(A.ss, gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_word)));
    if (!t[0]) { gtk_source_search_settings_set_regex_enabled(A.ss, FALSE); gtk_source_search_settings_set_search_text(A.ss, NULL); }
    else if (search_internal_regex()) {
        char *p = hel_arabic_pattern(t);
        gtk_source_search_settings_set_regex_enabled(A.ss, TRUE);
        gtk_source_search_settings_set_search_text(A.ss, p);
        g_free(p);
    } else {
        gtk_source_search_settings_set_regex_enabled(A.ss, rx);
        gtk_source_search_settings_set_search_text(A.ss, t);
    }
    Doc *d = cur_doc();
    GError *e = d && rx && t[0] ? gtk_source_search_context_get_regex_error(d->search) : NULL;
    GtkStyleContext *sc = gtk_widget_get_style_context(A.find_entry);
    if (e) { gtk_style_context_add_class(sc, "error"); g_error_free(e); } else gtk_style_context_remove_class(sc, "error");
}

static void update_count(void)
{
    Doc *d = cur_doc();
    if (!d || !gtk_widget_get_visible(A.find_bar)) return;
    const char *t = gtk_source_search_settings_get_search_text(A.ss);
    if (!t || !t[0]) { gtk_label_set_text(GTK_LABEL(A.count_label), ""); return; }
    int total = gtk_source_search_context_get_occurrences_count(d->search);
    char *m;
    if (total < 0) m = g_strdup("...");
    else if (total == 0) m = g_strdup(_("No results"));
    else {
        GtkTextIter s, e;
        int pos = gtk_text_buffer_get_selection_bounds(GTK_TEXT_BUFFER(d->buf), &s, &e) ? gtk_source_search_context_get_occurrence_position(d->search, &s, &e) : 0;
        m = pos > 0 ? g_strdup_printf(_("%d of %d"), pos, total) : g_strdup_printf(_("%d results"), total);
    }
    gtk_label_set_text(GTK_LABEL(A.count_label), m);
    g_free(m);
}

static void on_count_changed(GObject *o, GParamSpec *p, gpointer u) { (void)o; (void)p; (void)u; update_count(); }
static void on_mark_set(GtkTextBuffer *b, GtkTextIter *it, GtkTextMark *m, gpointer u) { (void)b; (void)it; (void)u; if (m == gtk_text_buffer_get_insert(b) || m == gtk_text_buffer_get_selection_bound(b)) update_count(); }

typedef struct { Doc *d; gboolean backward; } StepCtx;

static void step_done(GObject *src, GAsyncResult *res, gpointer ud)
{
    StepCtx *c = ud;
    GtkSourceSearchContext *sc = GTK_SOURCE_SEARCH_CONTEXT(src);
    GtkTextIter s, e;
    gboolean wrapped = FALSE;
    GError *err = NULL;
    gboolean found = c->backward ? gtk_source_search_context_backward_finish(sc, res, &s, &e, &wrapped, &err)
                                 : gtk_source_search_context_forward_finish(sc, res, &s, &e, &wrapped, &err);
    if (err) g_error_free(err);
    if (found && c->d == cur_doc()) {
        GtkTextBuffer *tb = GTK_TEXT_BUFFER(c->d->buf);
        if (c->backward) gtk_text_buffer_select_range(tb, &s, &e); else gtk_text_buffer_select_range(tb, &e, &s);
        gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(c->d->view), gtk_text_buffer_get_insert(tb), 0.1, FALSE, 0, 0);
        if (wrapped) flash(_("Search wrapped around"));
    } else if (!found) flash(_("Not found"));
    update_count();
    g_free(c);
}

static void search_step(gboolean backward, gboolean from_start)
{
    Doc *d = cur_doc();
    const char *t = gtk_source_search_settings_get_search_text(A.ss);
    if (!d || !t || !t[0]) return;
    GtkTextIter a, b;
    gtk_text_buffer_get_selection_bounds(GTK_TEXT_BUFFER(d->buf), &a, &b);
    StepCtx *c = g_new0(StepCtx, 1);
    c->d = d; c->backward = backward;
    if (backward) gtk_source_search_context_backward_async(d->search, &a, NULL, step_done, c);
    else gtk_source_search_context_forward_async(d->search, from_start ? &a : &b, NULL, step_done, c);
}

static void on_find_changed(GtkEditable *e, gpointer u) { (void)e; (void)u; search_apply(); search_step(FALSE, TRUE); update_count(); }
static void on_find_option(GtkToggleButton *b, gpointer u) { (void)b; (void)u; search_apply(); search_step(FALSE, TRUE); update_count(); }
static void on_next(GtkWidget *w, gpointer u) { (void)w; (void)u; search_step(FALSE, FALSE); }
static void on_prev(GtkWidget *w, gpointer u) { (void)w; (void)u; search_step(TRUE, FALSE); }

static void find_hide(void)
{
    gtk_widget_hide(A.find_bar);
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    for (int i = 0; i < n; i++) {
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        if (d) gtk_source_search_context_set_highlight(d->search, FALSE);
    }
    Doc *d = cur_doc();
    if (d) gtk_widget_grab_focus(GTK_WIDGET(d->view));
}

static void find_show(gboolean replace)
{
    Doc *d = cur_doc();
    if (!d) return;
    GtkTextIter s, e;
    if (gtk_text_buffer_get_selection_bounds(GTK_TEXT_BUFFER(d->buf), &s, &e) && gtk_text_iter_get_line(&s) == gtk_text_iter_get_line(&e)
        && gtk_text_iter_get_offset(&e) - gtk_text_iter_get_offset(&s) < 200) {
        char *sel = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(d->buf), &s, &e, TRUE);
        gtk_entry_set_text(GTK_ENTRY(A.find_entry), sel);
        g_free(sel);
    }
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    for (int i = 0; i < n; i++) {
        Doc *x = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        if (x) gtk_source_search_context_set_highlight(x->search, TRUE);
    }
    gtk_widget_show(A.find_bar);
    gtk_widget_set_visible(A.replace_row, replace);
    gtk_widget_grab_focus(A.find_entry);
    gtk_editable_select_region(GTK_EDITABLE(A.find_entry), 0, -1);
    search_apply();
    update_count();
}

static gboolean on_find_key(GtkWidget *w, GdkEventKey *e, gpointer u)
{
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Escape) { find_hide(); return TRUE; }
    if ((e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) && (e->state & GDK_SHIFT_MASK)) { search_step(TRUE, FALSE); return TRUE; }
    return FALSE;
}

static char *replacement_text(void)
{
    const char *r = gtk_entry_get_text(GTK_ENTRY(A.replace_entry));
    if (!search_internal_regex()) return g_strdup(r);
    GString *o = g_string_new(NULL);
    for (const char *p = r; *p; p++) { if (*p == '\\') g_string_append_c(o, '\\'); g_string_append_c(o, *p); }   /* the pattern is ours: keep the text literal */
    return g_string_free(o, FALSE);
}

static void on_replace(GtkWidget *w, gpointer u)
{
    (void)w; (void)u;
    Doc *d = cur_doc();
    if (!d) return;
    GtkTextIter s, e;
    if (gtk_text_buffer_get_selection_bounds(GTK_TEXT_BUFFER(d->buf), &s, &e) && gtk_source_search_context_get_occurrence_position(d->search, &s, &e) > 0) {
        char *r = replacement_text();
        GError *err = NULL;
        gtk_source_search_context_replace(d->search, &s, &e, r, -1, &err);
        if (err) { flash(err->message); g_error_free(err); }
        g_free(r);
    }
    search_step(FALSE, FALSE);
}

static void on_replace_all(GtkWidget *w, gpointer u)
{
    (void)w; (void)u;
    Doc *d = cur_doc();
    const char *t = gtk_source_search_settings_get_search_text(A.ss);
    if (!d || !t || !t[0]) return;
    char *r = replacement_text();
    GError *err = NULL;
    guint n = gtk_source_search_context_replace_all(d->search, r, -1, &err);
    g_free(r);
    if (err) { flash(err->message); g_error_free(err); return; }
    char *m = g_strdup_printf(_("Replaced %u"), n);
    flash(m);
    g_free(m);
}

/* ------------------------------------------------------------------ edit actions ---- */

#define ACT(name) static void name(GtkMenuItem *mi, gpointer u) { (void)mi; (void)u; Doc *d = cur_doc(); if (!d) return;
#define END }

ACT(act_new) (void)d; doc_open_file(NULL, 0, TRUE); END
ACT(act_open) (void)d; do_open_dialog(); END
ACT(act_save) doc_save(d, FALSE); END
ACT(act_save_as) doc_save(d, TRUE); END
ACT(act_close) doc_close(d); END
ACT(act_quit) (void)d; if (do_quit()) g_application_quit(G_APPLICATION(A.app)); END
ACT(act_reload)
    if (!gtk_source_file_get_location(d->file) || d->is_new) return;
    if (doc_modified(d) && ask(GTK_MESSAGE_QUESTION, _("Reload and lose your changes?"), NULL, _("Cancel"), GTK_RESPONSE_CANCEL, _("Reload"), GTK_RESPONSE_YES, NULL, 0) != GTK_RESPONSE_YES) return;
    doc_reload_keep(d);
END
ACT(act_undo) if (gtk_source_buffer_can_undo(d->buf)) gtk_source_buffer_undo(d->buf); END
ACT(act_redo) if (gtk_source_buffer_can_redo(d->buf)) gtk_source_buffer_redo(d->buf); END
ACT(act_cut) gtk_text_buffer_cut_clipboard(GTK_TEXT_BUFFER(d->buf), gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), TRUE); END
ACT(act_copy) gtk_text_buffer_copy_clipboard(GTK_TEXT_BUFFER(d->buf), gtk_clipboard_get(GDK_SELECTION_CLIPBOARD)); END
ACT(act_paste) gtk_text_buffer_paste_clipboard(GTK_TEXT_BUFFER(d->buf), gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), NULL, TRUE); END
ACT(act_select_all) GtkTextIter s, e; gtk_text_buffer_get_bounds(GTK_TEXT_BUFFER(d->buf), &s, &e); gtk_text_buffer_select_range(GTK_TEXT_BUFFER(d->buf), &s, &e); END
ACT(act_find) find_show(FALSE); END
ACT(act_replace) find_show(TRUE); END
ACT(act_next) if (!gtk_widget_get_visible(A.find_bar)) find_show(FALSE); else search_step(FALSE, FALSE); END
ACT(act_prev) if (!gtk_widget_get_visible(A.find_bar)) find_show(FALSE); else search_step(TRUE, FALSE); END

static void line_range(Doc *d, GtkTextIter *s, GtkTextIter *e)
{
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    gtk_text_buffer_get_selection_bounds(tb, s, e);
    gtk_text_iter_set_line_offset(s, 0);
    if (gtk_text_iter_starts_line(e) && gtk_text_iter_compare(s, e) < 0) gtk_text_iter_backward_char(e);   /* a selection that ends at a line start excludes that line */
    if (!gtk_text_iter_ends_line(e)) gtk_text_iter_forward_to_line_end(e);
}

ACT(act_dup_line)
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    GtkTextIter s, e;
    line_range(d, &s, &e);
    char *txt = gtk_text_buffer_get_text(tb, &s, &e, TRUE);
    gtk_text_buffer_begin_user_action(tb);
    gtk_text_buffer_insert(tb, &e, "\n", 1);
    gtk_text_buffer_insert(tb, &e, txt, -1);
    gtk_text_buffer_end_user_action(tb);
    g_free(txt);
END

ACT(act_del_line)
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    GtkTextIter s, e;
    line_range(d, &s, &e);
    if (!gtk_text_iter_forward_char(&e) && gtk_text_iter_get_line(&s) > 0) gtk_text_iter_backward_char(&s);   /* the last line: take the newline before it */
    gtk_text_buffer_delete(tb, &s, &e);
END

ACT(act_comment)
    GtkSourceLanguage *l = gtk_source_buffer_get_language(d->buf);
    const char *prefix = l ? gtk_source_language_get_metadata(l, "line-comment-start") : NULL;
    if (!prefix) { flash(_("This language has no line comment")); return; }
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    GtkTextIter s, e;
    line_range(d, &s, &e);
    char *txt = gtk_text_buffer_get_text(tb, &s, &e, TRUE);
    gboolean on;
    char *out = hel_toggle_comment(txt, prefix, &on);
    int start_line = gtk_text_iter_get_line(&s);
    gtk_text_buffer_begin_user_action(tb);
    gtk_text_buffer_delete(tb, &s, &e);
    gtk_text_buffer_insert(tb, &s, out, -1);
    gtk_text_buffer_end_user_action(tb);
    GtkTextIter a, b;
    gtk_text_buffer_get_iter_at_line(tb, &a, start_line);
    b = s;
    gtk_text_buffer_select_range(tb, &b, &a);
    g_free(txt);
    g_free(out);
END

ACT(act_trim)
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    int n = gtk_text_buffer_get_line_count(tb), removed = 0;
    gtk_text_buffer_begin_user_action(tb);
    for (int i = 0; i < n; i++) {
        GtkTextIter e, s;
        gtk_text_buffer_get_iter_at_line(tb, &e, i);
        if (!gtk_text_iter_ends_line(&e)) gtk_text_iter_forward_to_line_end(&e);
        s = e;
        while (!gtk_text_iter_starts_line(&s)) {
            GtkTextIter p = s;
            gtk_text_iter_backward_char(&p);
            gunichar c = gtk_text_iter_get_char(&p);
            if (c != ' ' && c != '\t') break;
            s = p;
        }
        if (!gtk_text_iter_equal(&s, &e)) { removed += gtk_text_iter_get_offset(&e) - gtk_text_iter_get_offset(&s); gtk_text_buffer_delete(tb, &s, &e); }
    }
    gtk_text_buffer_end_user_action(tb);
    char *m = g_strdup_printf(_("Trimmed %d characters"), removed);
    flash(m);
    g_free(m);
END

ACT(act_goto)
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Go to line"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
                                                 _("Cancel"), GTK_RESPONSE_CANCEL, _("Go"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget *spin = gtk_spin_button_new_with_range(1, gtk_text_buffer_get_line_count(GTK_TEXT_BUFFER(d->buf)), 1);
    gtk_entry_set_activates_default(GTK_ENTRY(spin), TRUE);
    gtk_container_set_border_width(GTK_CONTAINER(spin), 12);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), spin, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) { gtk_spin_button_update(GTK_SPIN_BUTTON(spin)); goto_line(d, gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(spin))); gtk_widget_grab_focus(GTK_WIDGET(d->view)); }
    gtk_widget_destroy(dlg);
END

ACT(act_next_tab) (void)d; gtk_notebook_next_page(GTK_NOTEBOOK(A.notebook)); END
ACT(act_prev_tab) (void)d; gtk_notebook_prev_page(GTK_NOTEBOOK(A.notebook)); END
ACT(act_zoom_in) (void)d; if (A.font_pt < 72) A.font_pt++; apply_css(); cfg_save(); END
ACT(act_zoom_out) (void)d; if (A.font_pt > 6) A.font_pt--; apply_css(); cfg_save(); END
ACT(act_zoom_reset) (void)d; A.font_pt = 12; apply_css(); cfg_save(); END

ACT(act_font)
    char *desc = g_strdup_printf("%s %d", A.font, A.font_pt);
    GtkWidget *dlg = gtk_font_chooser_dialog_new(_("Font"), GTK_WINDOW(A.win));
    gtk_font_chooser_set_font(GTK_FONT_CHOOSER(dlg), desc);
    g_free(desc);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        PangoFontDescription *fd = gtk_font_chooser_get_font_desc(GTK_FONT_CHOOSER(dlg));
        const char *fam = fd ? pango_font_description_get_family(fd) : NULL;
        if (fam) { g_free(A.font); A.font = g_strdup(fam); }
        if (fd && pango_font_description_get_size(fd) > 0) A.font_pt = pango_font_description_get_size(fd) / PANGO_SCALE;
        apply_css();
        cfg_save();
        omar_features_apply(A.dark);
    }
    gtk_widget_destroy(dlg);
END

static void tog(GtkCheckMenuItem *mi, gpointer u)
{
    gboolean v = gtk_check_menu_item_get_active(mi);
    switch (GPOINTER_TO_INT(u)) {
    case 0: A.wrap = v; break;
    case 1: A.lines = v; break;
    case 2: A.hl_line = v; break;
    case 3: A.ws = v; break;
    case 4: A.spaces = v; break;
    case 5: A.sidebar = v; sidebar_apply(); break;
    case 6: A.minimap = v; break;
    case 7: A.autopair = v; break;
    case 8: A.complete = v; break;
    case 9: A.hidden = v; tree_rebuild(); break;
    }
    apply_all();
    cfg_save();
}

static void radio(GtkCheckMenuItem *mi, gpointer u)
{
    if (!gtk_check_menu_item_get_active(mi)) return;
    int v = GPOINTER_TO_INT(u);
    if (v >= 1000) A.dark = v == 1001;
    else if (v >= 100) A.dir = v - 100;
    else A.tab_width = v;
    apply_all();
    cfg_save();
}

/* ------------------------------------------------------------------ status bar menus ---- */

static const struct { const char *cs, *group; } ENC[] = {
    { "UTF-8", N_("Unicode") },
    { "UTF-16", N_("Unicode") },
    { "WINDOWS-1252", N_("Western") },
    { "ISO-8859-1", N_("Western") },
    { "ISO-8859-15", N_("Western") },
    { "WINDOWS-1250", N_("Central European") },
    { "ISO-8859-2", N_("Central European") },
    { "WINDOWS-1251", N_("Cyrillic") },
    { "KOI8-R", N_("Cyrillic") },
    { "KOI8-U", N_("Cyrillic") },
    { "IBM866", N_("Cyrillic") },
    { "WINDOWS-1253", N_("Greek") },
    { "WINDOWS-1254", N_("Turkish") },
    { "WINDOWS-1255", N_("Hebrew") },
    { "WINDOWS-1256", N_("Arabic") },
    { "ISO-8859-6", N_("Arabic") },
    { "WINDOWS-1257", N_("Baltic") },
    { "WINDOWS-1258", N_("Vietnamese") },
    { "TIS-620", N_("Thai") },
    { "SHIFT_JIS", N_("Japanese") },
    { "EUC-JP", N_("Japanese") },
    { "ISO-2022-JP", N_("Japanese") },
    { "GB18030", N_("Chinese, simplified") },
    { "GBK", N_("Chinese, simplified") },
    { "BIG5", N_("Chinese, traditional") },
    { "EUC-KR", N_("Korean") },
    { "UHC", N_("Korean") },
};

static const GtkSourceEncoding *enc_by_cs(const char *cs) { return !strcmp(cs, "UTF-8") ? gtk_source_encoding_get_utf8() : gtk_source_encoding_get_from_charset(cs); }

static void enc_reload(GtkMenuItem *mi, gpointer u)
{
    (void)mi;
    Doc *d = cur_doc();
    if (!d || !gtk_source_file_get_location(d->file) || d->is_new) return;
    if (doc_modified(d) && ask(GTK_MESSAGE_QUESTION, _("Reload and lose your changes?"), NULL, _("Cancel"), GTK_RESPONSE_CANCEL, _("Reload"), GTK_RESPONSE_YES, NULL, 0) != GTK_RESPONSE_YES) return;
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(d->buf), &it, gtk_text_buffer_get_insert(GTK_TEXT_BUFFER(d->buf)));
    doc_load(d, 0, enc_by_cs(u), gtk_text_iter_get_offset(&it));
}

static void enc_save(GtkMenuItem *mi, gpointer u)
{
    (void)mi;
    Doc *d = cur_doc();
    if (!d) return;
    d->save_enc = enc_by_cs(u);
    gtk_text_buffer_set_modified(GTK_TEXT_BUFFER(d->buf), TRUE);
    update_status();
}

static void popup_below(GtkWidget *menu, GtkWidget *w)
{
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_widget(GTK_MENU(menu), w, GDK_GRAVITY_NORTH_WEST, GDK_GRAVITY_SOUTH_WEST, NULL);
}

static void enc_menu(GtkWidget *top, const char *title, GCallback cb)
{
    GtkWidget *item = gtk_menu_item_new_with_label(title), *m = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), m);
    for (guint i = 0; i < G_N_ELEMENTS(ENC); i++) {
        if (!enc_by_cs(ENC[i].cs)) continue;   /* this GtkSourceView does not know it */
        char *label = g_strdup_printf("%s (%s)", _(ENC[i].group), ENC[i].cs);
        GtkWidget *it = gtk_menu_item_new_with_label(label);
        g_signal_connect(it, "activate", cb, (gpointer)ENC[i].cs);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
        g_free(label);
    }
    gtk_menu_shell_append(GTK_MENU_SHELL(top), item);
}

static void on_enc_click(GtkButton *b, gpointer u)
{
    (void)u;
    GtkWidget *m = gtk_menu_new();
    enc_menu(m, _("Reload the file as:"), G_CALLBACK(enc_reload));
    enc_menu(m, _("Save the file as:"), G_CALLBACK(enc_save));
    popup_below(m, GTK_WIDGET(b));
}

static void nl_set(GtkMenuItem *mi, gpointer u)
{
    (void)mi;
    Doc *d = cur_doc();
    if (!d) return;
    d->save_nl = (GtkSourceNewlineType)GPOINTER_TO_INT(u);
    d->nl_set = TRUE;
    gtk_text_buffer_set_modified(GTK_TEXT_BUFFER(d->buf), TRUE);
    update_status();
}

static void on_nl_click(GtkButton *b, gpointer u)
{
    (void)u;
    GtkWidget *m = gtk_menu_new();
    static const struct { const char *l; GtkSourceNewlineType t; } NL[] = { { "LF (Linux)", GTK_SOURCE_NEWLINE_TYPE_LF }, { "CRLF (Windows)", GTK_SOURCE_NEWLINE_TYPE_CR_LF }, { "CR (old Mac)", GTK_SOURCE_NEWLINE_TYPE_CR } };
    for (int i = 0; i < 3; i++) {
        GtkWidget *it = gtk_menu_item_new_with_label(NL[i].l);
        g_signal_connect(it, "activate", G_CALLBACK(nl_set), GINT_TO_POINTER(NL[i].t));
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
    }
    popup_below(m, GTK_WIDGET(b));
}

static void lang_set(GtkMenuItem *mi, gpointer u)
{
    (void)mi;
    Doc *d = cur_doc();
    if (!d) return;
    gtk_source_buffer_set_language(d->buf, u);
    gtk_source_buffer_set_highlight_syntax(d->buf, u != NULL);
    update_status();
}

static gint lang_cmp(gconstpointer a, gconstpointer b) { return g_utf8_collate(gtk_source_language_get_name((GtkSourceLanguage *)a), gtk_source_language_get_name((GtkSourceLanguage *)b)); }

static void on_lang_click(GtkButton *b, gpointer u)
{
    (void)u;
    GtkWidget *m = gtk_menu_new();
    GtkWidget *pt = gtk_menu_item_new_with_label(_("Plain Text"));
    g_signal_connect(pt, "activate", G_CALLBACK(lang_set), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), pt);
    GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
    GList *langs = NULL;
    for (const gchar *const *id = gtk_source_language_manager_get_language_ids(lm); id && *id; id++) {
        GtkSourceLanguage *l = gtk_source_language_manager_get_language(lm, *id);
        if (l && !gtk_source_language_get_hidden(l) && !lang_system_twin(lm, l)) langs = g_list_prepend(langs, l);
    }
    langs = g_list_sort(langs, lang_cmp);
    for (GList *k = langs; k; k = k->next) {
        GtkWidget *it = gtk_menu_item_new_with_label(gtk_source_language_get_name(k->data));
        g_signal_connect(it, "activate", G_CALLBACK(lang_set), k->data);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
    }
    g_list_free(langs);
    popup_below(m, GTK_WIDGET(b));
}

/* ------------------------------------------------------------------ typing helpers: pairs, indentation ---- */

/* The key press is never swallowed for a typed character: the input method (IBus, Fcitx, dead keys) sees it
 * first. Pairing happens only when exactly that character then reaches the buffer. */
static gboolean on_view_key(GtkWidget *w, GdkEventKey *e, Doc *d)
{
    (void)w;
    d->typed = 0;
    g_clear_pointer(&d->wrap_text, g_free);
    if (!A.autopair || d->composing || (e->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_MOD4_MASK))) return FALSE;
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    GtkTextIter s, en;
    gboolean sel = gtk_text_buffer_get_selection_bounds(tb, &s, &en);
    if (e->keyval == GDK_KEY_BackSpace) {
        if (sel) return FALSE;
        GtkTextIter a = s, b = s;
        if (!gtk_text_iter_backward_char(&a) || gtk_text_iter_is_end(&b)) return FALSE;
        if (!hel_autopair_backspace(gtk_text_iter_get_char(&a), gtk_text_iter_get_char(&b))) return FALSE;
        gtk_text_iter_forward_char(&b);
        gtk_text_buffer_begin_user_action(tb);
        gtk_text_buffer_delete(tb, &a, &b);
        gtk_text_buffer_end_user_action(tb);
        return TRUE;
    }
    gunichar typed = gdk_keyval_to_unicode(e->keyval);
    if (typed < 32 || typed == 127) return FALSE;
    d->typed = typed;
    if (sel) d->wrap_text = gtk_text_buffer_get_text(tb, &s, &en, TRUE);
    return FALSE;
}

static void on_preedit(GtkTextView *v, const char *preedit, Doc *d) { (void)v; d->composing = preedit && *preedit; }

static void on_inserted(GtkTextBuffer *tb, GtkTextIter *loc, const char *text, int len, Doc *d)
{
    gunichar typed = d->typed;
    if (!typed || g_utf8_strlen(text, len) != 1 || g_utf8_get_char(text) != typed) return;
    d->typed = 0;
    char *wrapped = d->wrap_text;
    d->wrap_text = NULL;

    GtkTextIter at = *loc, before = *loc, it;
    gtk_text_iter_backward_char(&before);             /* the character just typed */
    GtkTextIter pi = before;
    gunichar prev = gtk_text_iter_backward_char(&pi) ? gtk_text_iter_get_char(&pi) : 0;
    gunichar next = gtk_text_iter_is_end(&at) ? 0 : gtk_text_iter_get_char(&at);
    gunichar cl = 0;
    HelPair r = hel_autopair(typed, prev, next, wrapped != NULL, gtk_source_buffer_get_language(d->buf) != NULL, &cl);
    char c[8] = { 0 };
    g_unichar_to_utf8(cl, c);
    int pos = gtk_text_iter_get_offset(&at);

    if (r == HEL_PAIR_INSERT) {
        gtk_text_buffer_insert(tb, &at, c, -1);
        gtk_text_buffer_get_iter_at_offset(tb, &it, pos);
        gtk_text_buffer_place_cursor(tb, &it);
    } else if (r == HEL_PAIR_SKIP) {
        gtk_text_buffer_delete(tb, &before, &at);      /* keep the closer that was already there */
        gtk_text_buffer_get_iter_at_offset(tb, &it, pos);
        gtk_text_buffer_place_cursor(tb, &it);
    } else if (r == HEL_PAIR_WRAP) {
        char *rest = g_strconcat(wrapped, c, NULL);
        gtk_text_buffer_insert(tb, &at, rest, -1);
        GtkTextIter a, b;
        gtk_text_buffer_get_iter_at_offset(tb, &a, pos);
        gtk_text_buffer_get_iter_at_offset(tb, &b, pos + (int)g_utf8_strlen(wrapped, -1));
        gtk_text_buffer_select_range(tb, &b, &a);
        g_free(rest);
    }
    gtk_text_buffer_get_iter_at_mark(tb, loc, gtk_text_buffer_get_insert(tb));   /* the signal's iterator must stay valid */
    g_free(wrapped);
}

static void indent_apply(Doc *d, gboolean spaces, int width)
{
    d->indent_set = TRUE;
    gtk_source_view_set_insert_spaces_instead_of_tabs(d->view, spaces);
    if (width > 0) { gtk_source_view_set_tab_width(d->view, (guint)width); gtk_source_view_set_indent_width(d->view, -1); }
    update_status();
}

static void doc_detect_indent(Doc *d)
{
    GtkSourceLanguage *l = gtk_source_buffer_get_language(d->buf);
    const char *id = l ? gtk_source_language_get_id(l) : NULL;
    if (id && (!strcmp(id, "makefile") || !strcmp(id, "automake") || !strcmp(id, "go"))) { indent_apply(d, FALSE, 0); return; }   /* these need real tabs */
    GtkTextIter s, e;
    gtk_text_buffer_get_start_iter(GTK_TEXT_BUFFER(d->buf), &s);
    e = s;
    gtk_text_iter_forward_chars(&e, 60000);
    char *t = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(d->buf), &s, &e, TRUE);
    gboolean sp = A.spaces;
    int w = A.tab_width;
    if (hel_detect_indent(t, &sp, &w)) indent_apply(d, sp, sp ? w : 0);
    g_free(t);
}

static void on_indent_pick(GtkMenuItem *mi, gpointer u)
{
    (void)mi;
    Doc *d = cur_doc();
    int v = GPOINTER_TO_INT(u);
    if (d) indent_apply(d, v != 0, v);
}

static void on_indent_click(GtkButton *b, gpointer u)
{
    (void)u;
    GtkWidget *m = gtk_menu_new();
    static const int V[] = { 0, 2, 4, 8 };
    for (int i = 0; i < 8; i++) {
        char *l = V[i] ? g_strdup_printf("%s: %d", _("Spaces"), V[i]) : g_strdup(_("Tabs"));
        GtkWidget *it = gtk_menu_item_new_with_label(l);
        g_signal_connect(it, "activate", G_CALLBACK(on_indent_pick), GINT_TO_POINTER(V[i]));
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
        g_free(l);
    }
    popup_below(m, GTK_WIDGET(b));
}

/* ------------------------------------------------------------------ text tools ---- */

static void replace_selection_with(Doc *d, GtkTextIter *s, GtkTextIter *e, const char *out)
{
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    int so = gtk_text_iter_get_offset(s);
    gtk_text_buffer_begin_user_action(tb);
    gtk_text_buffer_delete(tb, s, e);
    gtk_text_buffer_insert(tb, s, out, -1);
    gtk_text_buffer_end_user_action(tb);
    GtkTextIter a, b;
    gtk_text_buffer_get_iter_at_offset(tb, &a, so);
    gtk_text_buffer_get_iter_at_offset(tb, &b, so + (int)g_utf8_strlen(out, -1));
    gtk_text_buffer_select_range(tb, &b, &a);
}

static gboolean tool_range(Doc *d, GtkTextIter *s, GtkTextIter *e, gboolean lines, gboolean whole_if_none)
{
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    if (gtk_text_buffer_get_selection_bounds(tb, s, e)) { if (lines) line_range(d, s, e); return TRUE; }
    if (whole_if_none) { gtk_text_buffer_get_bounds(tb, s, e); return TRUE; }
    flash(_("Select some text first"));
    return FALSE;
}

typedef char *(*ToolFn)(const char *);
static char *tool_upper(const char *t) { return g_utf8_strup(t, -1); }
static char *tool_lower(const char *t) { return g_utf8_strdown(t, -1); }
static char *tool_sort_asc(const char *t) { return hel_sort_lines(t, FALSE, TRUE); }
static char *tool_sort_desc(const char *t) { return hel_sort_lines(t, TRUE, TRUE); }

static void run_tool(ToolFn fn, gboolean lines, gboolean whole_if_none)
{
    Doc *d = cur_doc();
    GtkTextIter s, e;
    if (!d || !tool_range(d, &s, &e, lines, whole_if_none)) return;
    char *t = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(d->buf), &s, &e, TRUE), *out = fn(t);
    if (strcmp(t, out)) replace_selection_with(d, &s, &e, out);
    g_free(t);
    g_free(out);
}

#define TOOL(name, fn, lines, whole) static void name(GtkMenuItem *mi, gpointer u) { (void)mi; (void)u; run_tool(fn, lines, whole); }
TOOL(act_upper, tool_upper, FALSE, FALSE)
TOOL(act_lower, tool_lower, FALSE, FALSE)
TOOL(act_sort_asc, tool_sort_asc, TRUE, TRUE)
TOOL(act_sort_desc, tool_sort_desc, TRUE, TRUE)
TOOL(act_unique, hel_unique_lines, TRUE, TRUE)
TOOL(act_join, hel_join_lines, TRUE, FALSE)

ACT(act_next_occ)
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    GtkTextIter s, e, ms, me;
    if (!gtk_text_buffer_get_selection_bounds(tb, &s, &e)) {   /* nothing selected: take the word under the cursor */
        gtk_text_buffer_get_iter_at_mark(tb, &s, gtk_text_buffer_get_insert(tb));
        e = s;
        if (!gtk_text_iter_starts_word(&s)) gtk_text_iter_backward_word_start(&s);
        if (!gtk_text_iter_ends_word(&e)) gtk_text_iter_forward_word_end(&e);
        gtk_text_buffer_select_range(tb, &e, &s);
        return;
    }
    char *t = gtk_text_buffer_get_text(tb, &s, &e, TRUE);
    GtkTextIter from = e;
    gboolean found = gtk_text_iter_forward_search(&from, t, 0, &ms, &me, NULL);
    if (!found) { gtk_text_buffer_get_start_iter(tb, &from); found = gtk_text_iter_forward_search(&from, t, 0, &ms, &me, NULL); }
    if (found) {
        gtk_text_buffer_select_range(tb, &me, &ms);
        gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(d->view), gtk_text_buffer_get_insert(tb), 0.1, FALSE, 0, 0);
    }
    g_free(t);
END

/* ------------------------------------------------------------------ the project folder ---- */

enum { T_NAME, T_PATH, T_DIR, T_LOADED };

static gboolean ignored_dir(const char *n)
{
    static const char *skip[] = { ".git", ".svn", ".hg", "node_modules", "__pycache__", ".mypy_cache", ".pytest_cache", ".cache", NULL };
    for (int i = 0; skip[i]; i++) if (!strcmp(n, skip[i])) return TRUE;
    return FALSE;
}

typedef struct { char *name; gboolean dir; } Entry;

static int entry_cmp(gconstpointer a, gconstpointer b)
{
    const Entry *x = *(Entry *const *)a, *y = *(Entry *const *)b;
    if (x->dir != y->dir) return x->dir ? -1 : 1;
    return g_utf8_collate(x->name, y->name);
}

static void tree_fill(GtkTreeIter *parent, const char *path)
{
    GDir *gd = g_dir_open(path, 0, NULL);
    if (!gd) return;
    GPtrArray *v = g_ptr_array_new();
    const char *n;
    while ((n = g_dir_read_name(gd))) {
        if (n[0] == '.' && !A.hidden) continue;
        char *full = g_build_filename(path, n, NULL);
        gboolean dir = g_file_test(full, G_FILE_TEST_IS_DIR);
        g_free(full);
        if (dir && ignored_dir(n)) continue;
        Entry *en = g_new(Entry, 1);
        en->name = g_strdup(n);
        en->dir = dir;
        g_ptr_array_add(v, en);
    }
    g_dir_close(gd);
    g_ptr_array_sort(v, entry_cmp);
    for (guint i = 0; i < v->len; i++) {
        Entry *en = g_ptr_array_index(v, i);
        char *full = g_build_filename(path, en->name, NULL);
        GtkTreeIter it, kid;
        gtk_tree_store_append(A.tree_store, &it, parent);
        gtk_tree_store_set(A.tree_store, &it, T_NAME, en->name, T_PATH, full, T_DIR, en->dir, T_LOADED, FALSE, -1);
        if (en->dir) gtk_tree_store_append(A.tree_store, &kid, &it);   /* a placeholder, replaced when the folder opens */
        g_free(full);
        g_free(en->name);
        g_free(en);
    }
    g_ptr_array_free(v, TRUE);
}

static void on_row_expanded(GtkTreeView *tv, GtkTreeIter *it, GtkTreePath *p, gpointer u)
{
    (void)tv; (void)p; (void)u;
    gboolean loaded;
    char *path;
    gtk_tree_model_get(GTK_TREE_MODEL(A.tree_store), it, T_LOADED, &loaded, T_PATH, &path, -1);
    if (!loaded) {
        GtkTreeIter kid;
        while (gtk_tree_model_iter_children(GTK_TREE_MODEL(A.tree_store), &kid, it)) gtk_tree_store_remove(A.tree_store, &kid);
        tree_fill(it, path);
        gtk_tree_store_set(A.tree_store, it, T_LOADED, TRUE, -1);
    }
    g_free(path);
}

static void files_forget(void) { if (A.files) { g_ptr_array_free(A.files, TRUE); A.files = NULL; } g_free(A.files_base); A.files_base = NULL; }

static void tree_rebuild(void)
{
    gtk_tree_store_clear(A.tree_store);
    if (!A.root) { gtk_label_set_text(GTK_LABEL(A.root_label), _("No folder open")); return; }
    char *b = g_path_get_basename(A.root);
    gtk_label_set_text(GTK_LABEL(A.root_label), b);
    gtk_widget_set_tooltip_text(A.root_label, A.root);
    g_free(b);
    tree_fill(NULL, A.root);
}

static void sidebar_apply(void) { gtk_widget_set_visible(A.sidebar_box, A.sidebar); }

static void project_open(const char *dir)
{
    char *real = g_canonicalize_filename(dir, NULL);
    if (!g_file_test(real, G_FILE_TEST_IS_DIR)) { g_free(real); return; }
    g_free(A.root);
    A.root = real;
    files_forget();
    tree_rebuild();
    A.sidebar = TRUE;
    sidebar_apply();
    session_save();
}

static void on_tree_activated(GtkTreeView *tv, GtkTreePath *p, GtkTreeViewColumn *c, gpointer u)
{
    (void)c; (void)u;
    GtkTreeIter it;
    if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(A.tree_store), &it, p)) return;
    gboolean dir;
    char *path;
    gtk_tree_model_get(GTK_TREE_MODEL(A.tree_store), &it, T_DIR, &dir, T_PATH, &path, -1);
    if (!path) return;
    if (dir) { if (gtk_tree_view_row_expanded(tv, p)) gtk_tree_view_collapse_row(tv, p); else gtk_tree_view_expand_row(tv, p, FALSE); }
    else { GFile *f = g_file_new_for_path(path); doc_open_file(f, 0, TRUE); g_object_unref(f); }
    g_free(path);
}

static char *tree_selected_path(void)
{
    GtkTreeModel *m;
    GtkTreeIter it;
    char *path = NULL;
    if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.tree)), &m, &it)) gtk_tree_model_get(m, &it, T_PATH, &path, -1);
    return path;
}

static char *ask_name(const char *title, const char *initial)
{
    GtkWidget *d = gtk_dialog_new_with_buttons(title, GTK_WINDOW(A.win), GTK_DIALOG_MODAL, _("Cancel"), GTK_RESPONSE_CANCEL, _("OK"), GTK_RESPONSE_ACCEPT, NULL);
    GtkWidget *en = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(en), initial);
    gtk_entry_set_activates_default(GTK_ENTRY(en), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_ACCEPT);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), en, FALSE, FALSE, 8);
    gtk_widget_show_all(d);
    char *r = NULL;
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        const char *t = gtk_entry_get_text(GTK_ENTRY(en));
        if (*t && !strchr(t, '/') && strcmp(t, ".") && strcmp(t, "..")) r = g_strdup(t);
        else error_box(_("This name cannot be used."), NULL);
    }
    gtk_widget_destroy(d);
    return r;
}

/* open tabs follow a renamed file or folder */
static void docs_moved(const char *from, const char *to)
{
    gsize n = strlen(from);
    for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook)); i++) {
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "omar-doc");
        char *p = d ? doc_path(d) : NULL;
        if (p && !strncmp(p, from, n) && (!p[n] || p[n] == '/')) {
            char *np = g_strconcat(to, p + n, NULL);
            GFile *f = g_file_new_for_path(np);
            gtk_source_file_set_location(d->file, f);
            doc_update_label(d);
            g_object_unref(f); g_free(np);
        }
        g_free(p);
    }
    update_title();
}

/* 4 new file, 5 new folder, 6 rename, 7 trash */
static void tree_change(int what, const char *sel)
{
    if (!A.root) return;
    GError *err = NULL;
    if (what == 4 || what == 5) {
        char *dir = !sel ? g_strdup(A.root) : g_file_test(sel, G_FILE_TEST_IS_DIR) ? g_strdup(sel) : g_path_get_dirname(sel);
        char *name = ask_name(what == 4 ? _("New file") : _("New folder"), "");
        if (name) {
            char *p = g_build_filename(dir, name, NULL);
            GFile *f = g_file_new_for_path(p);
            if (what == 5) g_file_make_directory(f, NULL, &err);
            else {
                GFileOutputStream *o = g_file_create(f, G_FILE_CREATE_NONE, NULL, &err);
                if (o) { g_object_unref(o); doc_open_file(f, 0, TRUE); }
            }
            g_object_unref(f); g_free(p); g_free(name);
        }
        g_free(dir);
    } else if (sel && what == 6) {
        char *old = g_path_get_basename(sel), *name = ask_name(_("Rename"), old);
        if (name && strcmp(name, old)) {
            char *dir = g_path_get_dirname(sel), *np = g_build_filename(dir, name, NULL);
            GFile *a = g_file_new_for_path(sel), *b = g_file_new_for_path(np);
            if (g_file_move(a, b, G_FILE_COPY_NONE, NULL, NULL, NULL, &err)) docs_moved(sel, np);
            g_object_unref(a); g_object_unref(b); g_free(np); g_free(dir);
        }
        g_free(name); g_free(old);
    } else if (sel && what == 7) {
        if (ask(GTK_MESSAGE_QUESTION, _("Move to the trash?"), sel, _("Cancel"), GTK_RESPONSE_CANCEL, _("Move to Trash"), GTK_RESPONSE_YES, NULL, 0) == GTK_RESPONSE_YES) {
            GFile *f = g_file_new_for_path(sel);
            g_file_trash(f, NULL, &err);
            g_object_unref(f);
        }
    }
    if (err) { error_box(_("The operation failed."), err->message); g_error_free(err); }
    files_forget();
    tree_rebuild();
}

static void tree_act(GtkMenuItem *mi, gpointer u)
{
    (void)mi;
    int what = GPOINTER_TO_INT(u);
    char *p = tree_selected_path();
    if (what == 3) { tree_rebuild(); g_free(p); return; }
    if (what >= 4) { tree_change(what, p); g_free(p); return; }
    if (!p) return;
    if (what == 0) { GFile *f = g_file_new_for_path(p); if (!g_file_test(p, G_FILE_TEST_IS_DIR)) doc_open_file(f, 0, TRUE); g_object_unref(f); }
    else if (what == 1) gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), p, -1);
    else if (what == 2) {
        char *dir = g_file_test(p, G_FILE_TEST_IS_DIR) ? g_strdup(p) : g_path_get_dirname(p);
        char *argv[] = { "nema-open", "files", dir, NULL };
        g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL);
        g_free(dir);
    }
    g_free(p);
}

static gboolean on_tree_button(GtkWidget *w, GdkEventButton *e, gpointer u)
{
    (void)u;
    if (e->button != 3) return FALSE;
    GtkTreePath *tp = NULL;
    if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), (int)e->x, (int)e->y, &tp, NULL, NULL, NULL)) {
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(w), tp, NULL, FALSE);
        gtk_tree_path_free(tp);
    }
    GtkWidget *m = gtk_menu_new();
    static const char *en[] = { N_("Open"), N_("Copy path"), N_("Show in Nema Files"), N_("Refresh"),
                                N_("New file"), N_("New folder"), N_("Rename"), N_("Move to Trash") };
    for (int i = 0; i < 4; i++) {
        if (i == 2 && !g_find_program_in_path("nema-open")) continue;
        GtkWidget *it = gtk_menu_item_new_with_label(_(en[i]));
        g_signal_connect(it, "activate", G_CALLBACK(tree_act), GINT_TO_POINTER(i));
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
    }
    gtk_widget_show_all(m);
    gtk_menu_popup_at_pointer(GTK_MENU(m), (GdkEvent *)e);
    return TRUE;
}

/* every file below a folder (relative paths); hidden folders and the usual build clutter are left out */
static void scan_dir(const char *base, const char *rel, GPtrArray *out, int depth)
{
    if (depth > 12 || out->len >= 30000) return;
    char *dir = rel[0] ? g_build_filename(base, rel, NULL) : g_strdup(base);
    GDir *gd = g_dir_open(dir, 0, NULL);
    g_free(dir);
    if (!gd) return;
    const char *n;
    while ((n = g_dir_read_name(gd)) && out->len < 30000) {
        char *r = rel[0] ? g_build_filename(rel, n, NULL) : g_strdup(n);
        char *full = g_build_filename(base, r, NULL);
        if (g_file_test(full, G_FILE_TEST_IS_DIR)) {
            if (n[0] != '.' && !ignored_dir(n)) scan_dir(base, r, out, depth + 1);
            g_free(r);
        } else if (g_file_test(full, G_FILE_TEST_IS_REGULAR)) g_ptr_array_add(out, r);
        else g_free(r);
        g_free(full);
    }
    g_dir_close(gd);
}

static char *search_base(void)
{
    if (A.root) return g_strdup(A.root);
    Doc *d = cur_doc();
    char *p = d ? doc_path(d) : NULL;
    if (p) { char *dir = g_path_get_dirname(p); g_free(p); return dir; }
    return g_strdup(g_get_home_dir());
}

static GPtrArray *project_files(const char *base)
{
    if (A.files && !g_strcmp0(A.files_base, base)) return A.files;
    files_forget();
    A.files = g_ptr_array_new_with_free_func(g_free);
    A.files_base = g_strdup(base);
    scan_dir(base, "", A.files, 0);
    return A.files;
}

/* ---- Ctrl+P: go to a file by typing part of its name ---- */

typedef struct { GtkWidget *entry, *view; GtkListStore *store; char *base; GPtrArray *files; } QO;
typedef struct { int score; const char *path; } Scored;
static int scored_cmp(const void *a, const void *b) { const Scored *x = a, *y = b; return y->score != x->score ? y->score - x->score : (int)strlen(x->path) - (int)strlen(y->path); }

static void qo_refilter(GtkEditable *ed, QO *q)
{
    const char *query = gtk_entry_get_text(GTK_ENTRY(q->entry));
    GArray *hits = g_array_new(FALSE, FALSE, sizeof(Scored));
    for (guint i = 0; i < q->files->len; i++) {
        const char *p = g_ptr_array_index(q->files, i);
        int sc = hel_fuzzy_score(query, p);
        if (sc >= 0) { Scored s = { sc, p }; g_array_append_val(hits, s); }
    }
    qsort(hits->data, hits->len, sizeof(Scored), scored_cmp);
    gtk_list_store_clear(q->store);
    for (guint i = 0; i < hits->len && i < 60; i++) {
        const char *p = g_array_index(hits, Scored, i).path;
        char *base = g_path_get_basename(p), *dir = g_path_get_dirname(p);
        GtkTreeIter it;
        gtk_list_store_append(q->store, &it);
        gtk_list_store_set(q->store, &it, 0, base, 1, strcmp(dir, ".") ? dir : "", 2, p, -1);
        g_free(base);
        g_free(dir);
    }
    GtkTreeIter first;
    if (gtk_tree_model_get_iter_first(GTK_TREE_MODEL(q->store), &first)) gtk_tree_selection_select_iter(gtk_tree_view_get_selection(GTK_TREE_VIEW(q->view)), &first);
    g_array_free(hits, TRUE);
    (void)ed;
}

static gboolean qo_key(GtkWidget *w, GdkEventKey *e, QO *q)
{
    (void)w;
    if (e->keyval != GDK_KEY_Down && e->keyval != GDK_KEY_Up) return FALSE;
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(q->view));
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &m, &it)) return TRUE;
    if (e->keyval == GDK_KEY_Down ? gtk_tree_model_iter_next(m, &it) : gtk_tree_model_iter_previous(m, &it)) {
        gtk_tree_selection_select_iter(sel, &it);
        GtkTreePath *p = gtk_tree_model_get_path(m, &it);
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(q->view), p, NULL, FALSE, 0, 0);
        gtk_tree_path_free(p);
    }
    return TRUE;
}

static void qo_row(GtkTreeView *tv, GtkTreePath *p, GtkTreeViewColumn *c, GtkDialog *dlg) { (void)tv; (void)p; (void)c; gtk_dialog_response(dlg, GTK_RESPONSE_ACCEPT); }

ACT(act_quick_open)
    (void)d;
    QO q = { 0 };
    q.base = search_base();
    q.files = project_files(q.base);
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Go to file"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL, NULL, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 600, 420);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    q.entry = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(q.entry), _("Type part of a file name"));
    gtk_entry_set_activates_default(GTK_ENTRY(q.entry), FALSE);
    q.store = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
    q.view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(q.store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(q.view), FALSE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(q.view), gtk_tree_view_column_new_with_attributes("", gtk_cell_renderer_text_new(), "text", 0, NULL));
    GtkCellRenderer *dim = gtk_cell_renderer_text_new();
    g_object_set(dim, "foreground", "#888888", NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(q.view), gtk_tree_view_column_new_with_attributes("", dim, "text", 1, NULL));
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(sc), q.view);
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    gtk_box_pack_start(GTK_BOX(box), q.entry, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(box), sc, TRUE, TRUE, 0);
    g_signal_connect(q.entry, "changed", G_CALLBACK(qo_refilter), &q);
    g_signal_connect(q.entry, "key-press-event", G_CALLBACK(qo_key), &q);
    g_signal_connect_swapped(q.entry, "activate", G_CALLBACK(gtk_dialog_response), dlg);
    g_object_set_data(G_OBJECT(dlg), "resp", GINT_TO_POINTER(GTK_RESPONSE_ACCEPT));
    g_signal_connect(q.entry, "activate", G_CALLBACK(gtk_widget_grab_focus), NULL);
    g_signal_connect(q.view, "row-activated", G_CALLBACK(qo_row), dlg);
    gtk_widget_show_all(dlg);
    qo_refilter(NULL, &q);
    int r = gtk_dialog_run(GTK_DIALOG(dlg));
    GtkTreeModel *m;
    GtkTreeIter it;
    char *rel = NULL;
    if (r != GTK_RESPONSE_DELETE_EVENT && r != GTK_RESPONSE_CANCEL && gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(q.view)), &m, &it)) gtk_tree_model_get(m, &it, 2, &rel, -1);
    gtk_widget_destroy(dlg);
    if (rel) { char *full = g_build_filename(q.base, rel, NULL); GFile *f = g_file_new_for_path(full); doc_open_file(f, 0, TRUE); g_object_unref(f); g_free(full); g_free(rel); }
    g_free(q.base);
END

/* ---- Ctrl+Shift+F: search every file of the folder ---- */

typedef struct { GRegex *re; GPtrArray *files; char *base; guint i; int hits, with_hits; } Grep;
static Grep *G;

static void grep_stop(void)
{
    if (A.grep_idle) { g_source_remove(A.grep_idle); A.grep_idle = 0; }
    if (G) { g_regex_unref(G->re); g_free(G->base); g_free(G); G = NULL; }
}

typedef struct { const char *rel, *full; int n; } HitCtx;

static void on_grep_hit(int line, int col, const char *text, gpointer u)
{
    (void)col;
    HitCtx *c = u;
    char *t = g_strstrip(g_strdup(text));
    if (g_utf8_strlen(t, -1) > 160) { *g_utf8_offset_to_pointer(t, 160) = 0; }
    GtkTreeIter it;
    gtk_list_store_append(A.results_store, &it);
    gtk_list_store_set(A.results_store, &it, 0, c->rel, 1, line, 2, t, 3, c->full, -1);
    g_free(t);
    c->n++;
}

static gboolean grep_step(gpointer u)
{
    (void)u;
    if (!G) return G_SOURCE_REMOVE;
    for (int k = 0; k < 30 && G->i < G->files->len; k++, G->i++) {
        const char *rel = g_ptr_array_index(G->files, G->i);
        char *full = g_build_filename(G->base, rel, NULL), *content = NULL;
        gsize len = 0;
        GStatBuf st;
        if (g_stat(full, &st) == 0 && st.st_size <= 2 * 1024 * 1024 && g_file_get_contents(full, &content, &len, NULL)) {
            char *text = omar_to_utf8(content, len);
            if (text) {
                HitCtx c = { rel, full, 0 };
                hel_grep(text, G->re, 200, on_grep_hit, &c);
                if (c.n) { G->hits += c.n; G->with_hits++; }
                g_free(text);
            }
            g_free(content);
        }
        g_free(full);
        if (G->hits >= 3000) { G->i = G->files->len; break; }
    }
    char *m;
    if (G->i >= G->files->len) {
        m = g_strdup_printf(G->hits >= 3000 ? _("%d results (stopped at the limit) in %d files") : _("%d results in %d files"), G->hits, G->with_hits);
        gtk_label_set_text(GTK_LABEL(A.results_label), m);
        g_free(m);
        A.grep_idle = 0;
        return G_SOURCE_REMOVE;
    }
    m = g_strdup_printf(_("Searching... %u of %u files, %d results"), G->i, G->files->len, G->hits);
    gtk_label_set_text(GTK_LABEL(A.results_label), m);
    g_free(m);
    return G_SOURCE_CONTINUE;
}

static void grep_start(const char *query, gboolean cs, gboolean rx, gboolean ara)
{
    grep_stop();
    char *pat = rx ? g_strdup(query) : ara ? hel_arabic_pattern(query) : hel_regex_escape(query);
    GError *err = NULL;
    GRegex *re = g_regex_new(pat, (cs ? 0 : G_REGEX_CASELESS) | G_REGEX_OPTIMIZE, 0, &err);
    g_free(pat);
    if (!re) { error_box(_("The search pattern is not valid"), err ? err->message : ""); if (err) g_error_free(err); return; }
    G = g_new0(Grep, 1);
    G->re = re;
    G->base = search_base();
    G->files = project_files(G->base);
    gtk_list_store_clear(A.results_store);
    gtk_widget_show(A.results_box);
    A.grep_idle = g_idle_add(grep_step, NULL);
}

ACT(act_find_in_files)
    GtkTextIter s, e;
    char *pre = NULL;
    if (gtk_text_buffer_get_selection_bounds(GTK_TEXT_BUFFER(d->buf), &s, &e) && gtk_text_iter_get_line(&s) == gtk_text_iter_get_line(&e)) pre = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(d->buf), &s, &e, TRUE);
    char *base = search_base();
    char *title = g_strdup_printf("%s - %s", _("Find in files"), base);
    GtkWidget *dlg = gtk_dialog_new_with_buttons(title, GTK_WINDOW(A.win), GTK_DIALOG_MODAL, _("Cancel"), GTK_RESPONSE_CANCEL, _("Search"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    GtkWidget *en = gtk_entry_new(), *cs = gtk_check_button_new_with_label(_("Match case")), *rx = gtk_check_button_new_with_label(_("Regular expression")),
              *ar = gtk_check_button_new_with_label(_("Ignore Arabic diacritics"));
    gtk_entry_set_activates_default(GTK_ENTRY(en), TRUE);
    gtk_widget_set_size_request(en, 380, -1);
    if (pre) gtk_entry_set_text(GTK_ENTRY(en), pre);
    gtk_box_pack_start(GTK_BOX(box), en, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(box), cs, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), rx, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), ar, FALSE, FALSE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT && *gtk_entry_get_text(GTK_ENTRY(en)))
        grep_start(gtk_entry_get_text(GTK_ENTRY(en)), gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(cs)), gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(rx)), gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ar)));
    gtk_widget_destroy(dlg);
    g_free(pre); g_free(base); g_free(title);
END

static void on_result_activated(GtkTreeView *tv, GtkTreePath *p, GtkTreeViewColumn *c, gpointer u)
{
    (void)tv; (void)c; (void)u;
    GtkTreeIter it;
    if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(A.results_store), &it, p)) return;
    char *full;
    int line;
    gtk_tree_model_get(GTK_TREE_MODEL(A.results_store), &it, 1, &line, 3, &full, -1);
    GFile *f = g_file_new_for_path(full);
    doc_open_file(f, line, TRUE);
    g_object_unref(f);
    g_free(full);
}

static void on_results_close(GtkWidget *w, gpointer u) { (void)w; (void)u; grep_stop(); gtk_widget_hide(A.results_box); }

/* ------------------------------------------------------------------ files: recent, closed, all ---- */

static void recent_add(GFile *f)
{
    char *uri = g_file_get_uri(f);
    GtkRecentData rd;
    memset(&rd, 0, sizeof rd);
    rd.mime_type = "text/plain";
    rd.app_name = "omar";
    rd.app_exec = "omar %u";
    gtk_recent_manager_add_full(gtk_recent_manager_get_default(), uri, &rd);
    g_free(uri);
}

static void on_recent(GtkRecentChooser *rc, gpointer u)
{
    (void)u;
    char *uri = gtk_recent_chooser_get_current_uri(rc);
    if (!uri) return;
    GFile *f = g_file_new_for_uri(uri);
    doc_open_file(f, 0, TRUE);
    g_object_unref(f);
    g_free(uri);
}

static GtkWidget *recent_menu(void)
{
    GtkWidget *rm = gtk_recent_chooser_menu_new();
    GtkRecentFilter *flt = gtk_recent_filter_new();
    gtk_recent_filter_add_application(flt, "omar");
    gtk_recent_chooser_add_filter(GTK_RECENT_CHOOSER(rm), flt);
    gtk_recent_chooser_set_show_not_found(GTK_RECENT_CHOOSER(rm), FALSE);
    gtk_recent_chooser_set_limit(GTK_RECENT_CHOOSER(rm), 12);
    gtk_recent_chooser_set_sort_type(GTK_RECENT_CHOOSER(rm), GTK_RECENT_SORT_MRU);
    g_signal_connect(rm, "item-activated", G_CALLBACK(on_recent), NULL);
    return rm;
}

ACT(act_reopen)
    (void)d;
    char *p = g_queue_pop_head(A.closed);
    if (!p) { flash(_("No closed tab to reopen")); return; }
    GFile *f = g_file_new_for_path(p);
    doc_open_file(f, 0, TRUE);
    g_object_unref(f);
    g_free(p);
END

ACT(act_save_all)
    (void)d;
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook)), saved = 0;
    for (int i = 0; i < n; i++) {
        Doc *x = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        if (x && doc_modified(x) && gtk_source_file_get_location(x->file) && doc_save(x, FALSE)) saved++;
    }
    char *m = g_strdup_printf(_("Saved %d files"), saved);
    flash(m);
    g_free(m);
END

ACT(act_open_folder)
    (void)d;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("Open Folder"), GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
                                                 _("Cancel"), GTK_RESPONSE_CANCEL, _("Open"), GTK_RESPONSE_ACCEPT, NULL);
    if (A.root) gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), A.root);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) { char *p = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg)); project_open(p); g_free(p); }
    gtk_widget_destroy(dlg);
END

ACT(act_close_folder) (void)d; g_free(A.root); A.root = NULL; files_forget(); tree_rebuild(); session_save(); END

ACT(act_show_in_files)
    char *p = doc_path(d);
    if (!p) return;
    char *dir = g_path_get_dirname(p);
    char *argv[] = { "nema-open", "files", dir, NULL };
    g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL);
    g_free(dir);
    g_free(p);
END

static gboolean on_window_key(GtkWidget *w, GdkEventKey *e, gpointer u)
{
    (void)w; (void)u;
    if ((e->state & GDK_MOD1_MASK) && !(e->state & GDK_CONTROL_MASK) && e->keyval >= GDK_KEY_1 && e->keyval <= GDK_KEY_9) {
        int n = (int)(e->keyval - GDK_KEY_1);
        if (n < gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook))) { gtk_notebook_set_current_page(GTK_NOTEBOOK(A.notebook), n); return TRUE; }
    }
    return FALSE;
}

/* ------------------------------------------------------------------ menus and window ---- */

static GtkAccelGroup *ACC;

/* only closed or unmodified files, only valid UTF-8 (other encodings are left untouched) */
ACT(act_replace_in_files)
    (void)d;
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Replace in files"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL, _("Cancel"), GTK_RESPONSE_CANCEL, _("Replace"), GTK_RESPONSE_ACCEPT, NULL);
    GtkBox *box = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg)));
    GtkWidget *a = gtk_entry_new(), *b = gtk_entry_new(), *cs = gtk_check_button_new_with_label(_("Match case")), *rx = gtk_check_button_new_with_label(_("Regular expression"));
    gtk_entry_set_placeholder_text(GTK_ENTRY(a), _("Find"));
    gtk_entry_set_placeholder_text(GTK_ENTRY(b), _("Replace with"));
    GtkWidget *w[] = { a, b, cs, rx };
    for (int i = 0; i < 4; i++) gtk_box_pack_start(box, w[i], FALSE, FALSE, 3);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT && *gtk_entry_get_text(GTK_ENTRY(a))) {
        const char *find = gtk_entry_get_text(GTK_ENTRY(a)), *with = gtk_entry_get_text(GTK_ENTRY(b));
        gboolean regex = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(rx));
        char *pat = regex ? g_strdup(find) : g_regex_escape_string(find, -1);
        GError *err = NULL;
        GRegex *re = g_regex_new(pat, G_REGEX_MULTILINE | (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(cs)) ? 0 : G_REGEX_CASELESS), 0, &err);
        if (!re) { error_box(_("Wrong regular expression"), err->message); g_error_free(err); }
        else {
            char *base = search_base();
            files_forget();
            GPtrArray *files = project_files(base), *paths = g_ptr_array_new_with_free_func(g_free);
            for (guint i = 0; i < files->len; i++) {
                char *p = g_build_filename(base, g_ptr_array_index(files, i), NULL), *t = NULL;
                gsize len = 0;
                GStatBuf st;
                GFile *f = g_file_new_for_path(p);
                Doc *open = find_open(f);
                if (!(open && doc_modified(open)) && !g_stat(p, &st) && st.st_size <= 2 * 1024 * 1024
                    && g_file_get_contents(p, &t, &len, NULL) && g_utf8_validate(t, len, NULL) && g_regex_match(re, t, 0, NULL))
                    g_ptr_array_add(paths, g_strdup(p));
                g_object_unref(f); g_free(t); g_free(p);
            }
            char *q = g_strdup_printf(_("Change %u files? This cannot be undone for closed files."), paths->len);
            if (paths->len && ask(GTK_MESSAGE_WARNING, q, base, _("Cancel"), GTK_RESPONSE_CANCEL, _("Replace"), GTK_RESPONSE_YES, NULL, 0) == GTK_RESPONSE_YES)
                for (guint i = 0; i < paths->len; i++) {
                    const char *p = g_ptr_array_index(paths, i);
                    char *t = NULL;
                    if (!g_file_get_contents(p, &t, NULL, NULL)) continue;
                    char *out = regex ? g_regex_replace(re, t, -1, 0, with, 0, NULL) : g_regex_replace_literal(re, t, -1, 0, with, 0, NULL);
                    GFile *f = g_file_new_for_path(p);
                    /* replace_contents keeps permissions and follows links */
                    if (out && !g_file_replace_contents(f, out, strlen(out), NULL, FALSE, G_FILE_CREATE_NONE, NULL, NULL, NULL)) error_box(_("The operation failed."), p);
                    g_object_unref(f); g_free(out); g_free(t);
                }
            else if (!paths->len) flash(_("Nothing found."));
            g_free(q); g_free(base); g_ptr_array_free(paths, TRUE); g_regex_unref(re);
        }
        g_free(pat);
    }
    gtk_widget_destroy(dlg);
END

static GtkWidget *mi(GtkWidget *menu, const char *label, guint key, GdkModifierType mod, GCallback cb, gpointer data)
{
    GtkWidget *it = gtk_menu_item_new_with_label(label);
    if (key) gtk_widget_add_accelerator(it, "activate", ACC, key, mod, GTK_ACCEL_VISIBLE);
    g_signal_connect(it, "activate", cb, data);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    return it;
}

static GtkWidget *mcheck(GtkWidget *menu, const char *label, gboolean on, int id)
{
    GtkWidget *it = gtk_check_menu_item_new_with_label(label);
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), on);
    g_signal_connect(it, "toggled", G_CALLBACK(tog), GINT_TO_POINTER(id));
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    return it;
}

static void mradio(GtkWidget *menu, GSList **grp, const char *label, gboolean on, int id)
{
    GtkWidget *it = gtk_radio_menu_item_new_with_label(*grp, label);
    *grp = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(it));
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), on);
    g_signal_connect(it, "toggled", G_CALLBACK(radio), GINT_TO_POINTER(id));
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
}

static GtkWidget *sub(GtkWidget *bar, const char *label)
{
    GtkWidget *it = gtk_menu_item_new_with_label(label), *m = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it), m);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), it);
    return m;
}

static void sep(GtkWidget *m) { gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new()); }

static void act_about(GtkMenuItem *m, gpointer u)
{
    (void)m; (void)u;
    static const char *authors[] = { "Saeed Badreldin (sma Coding Channel)", "helwanlinux@gmail.com", NULL };
    char *comments = g_strdup_printf("%s\n%s: Helwan Linux\n%s\nGTK %u.%u.%u", _("The Helwan text and code editor"), _("Distribution"),
                                     "https://github.com/helwan-linux", gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
    gtk_show_about_dialog(GTK_WINDOW(A.win), "program-name", "Omar", "version", VERSION, "logo-icon-name", "omar",
                          "comments", comments, "authors", authors, "website", "https://helwan-linux.github.io/helwanlinux/",
                          "website-label", _("Helwan Linux website"), NULL);
    g_free(comments);
}

#define C GDK_CONTROL_MASK
#define S GDK_SHIFT_MASK

static GtkWidget *build_menus(void)
{
    GtkWidget *bar = gtk_menu_bar_new(), *m;
    m = sub(bar, _("File"));
    mi(m, _("New"), GDK_KEY_n, C, G_CALLBACK(act_new), NULL);
    mi(m, _("Open..."), GDK_KEY_o, C, G_CALLBACK(act_open), NULL);
    mi(m, _("Open Folder..."), GDK_KEY_o, C | S, G_CALLBACK(act_open_folder), NULL);
    mi(m, _("Close Folder"), 0, 0, G_CALLBACK(act_close_folder), NULL);
    {
        GtkWidget *ri = gtk_menu_item_new_with_label(_("Open Recent"));
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(ri), recent_menu());
        gtk_menu_shell_append(GTK_MENU_SHELL(m), ri);
    }
    mi(m, _("Reopen Closed Tab"), GDK_KEY_t, C | S, G_CALLBACK(act_reopen), NULL);
    mi(m, _("Save"), GDK_KEY_s, C, G_CALLBACK(act_save), NULL);
    mi(m, _("Save As..."), GDK_KEY_s, C | S, G_CALLBACK(act_save_as), NULL);
    mi(m, _("Save All"), GDK_KEY_s, C | GDK_MOD1_MASK, G_CALLBACK(act_save_all), NULL);
    mi(m, _("Reload from disk"), 0, 0, G_CALLBACK(act_reload), NULL);
    if (g_find_program_in_path("nema-open")) mi(m, _("Show in Nema Files"), 0, 0, G_CALLBACK(act_show_in_files), NULL);
    sep(m);
    mi(m, _("Close tab"), GDK_KEY_w, C, G_CALLBACK(act_close), NULL);
    mi(m, _("Quit"), GDK_KEY_q, C, G_CALLBACK(act_quit), NULL);

    m = sub(bar, _("Edit"));
    mi(m, _("Undo"), 0, 0, G_CALLBACK(act_undo), NULL);
    mi(m, _("Redo"), GDK_KEY_y, C, G_CALLBACK(act_redo), NULL);
    sep(m);
    mi(m, _("Cut"), 0, 0, G_CALLBACK(act_cut), NULL);
    mi(m, _("Copy"), 0, 0, G_CALLBACK(act_copy), NULL);
    mi(m, _("Paste"), 0, 0, G_CALLBACK(act_paste), NULL);
    mi(m, _("Select all"), 0, 0, G_CALLBACK(act_select_all), NULL);
    sep(m);
    mi(m, _("Duplicate line"), GDK_KEY_d, C | S, G_CALLBACK(act_dup_line), NULL);
    mi(m, _("Delete line"), GDK_KEY_k, C | S, G_CALLBACK(act_del_line), NULL);
    mi(m, _("Toggle comment"), GDK_KEY_slash, C, G_CALLBACK(act_comment), NULL);
    mi(m, _("Trim trailing spaces"), 0, 0, G_CALLBACK(act_trim), NULL);
    mi(m, _("Select next occurrence"), GDK_KEY_d, C, G_CALLBACK(act_next_occ), NULL);
    {
        GtkWidget *sm = sub(m, _("Selection"));
        mi(sm, _("Uppercase"), 0, 0, G_CALLBACK(act_upper), NULL);
        mi(sm, _("Lowercase"), 0, 0, G_CALLBACK(act_lower), NULL);
        sep(sm);
        mi(sm, _("Sort lines A to Z"), 0, 0, G_CALLBACK(act_sort_asc), NULL);
        mi(sm, _("Sort lines Z to A"), 0, 0, G_CALLBACK(act_sort_desc), NULL);
        mi(sm, _("Remove duplicate lines"), 0, 0, G_CALLBACK(act_unique), NULL);
        mi(sm, _("Join lines"), GDK_KEY_j, C, G_CALLBACK(act_join), NULL);
    }

    m = sub(bar, _("Search"));
    mi(m, _("Go to file..."), GDK_KEY_p, C, G_CALLBACK(act_quick_open), NULL);
    mi(m, _("Find in files..."), GDK_KEY_f, C | S, G_CALLBACK(act_find_in_files), NULL);
    mi(m, _("Replace in files..."), GDK_KEY_h, C | S, G_CALLBACK(act_replace_in_files), NULL);
    sep(m);
    mi(m, _("Find..."), GDK_KEY_f, C, G_CALLBACK(act_find), NULL);
    mi(m, _("Find next"), GDK_KEY_F3, 0, G_CALLBACK(act_next), NULL);
    mi(m, _("Find previous"), GDK_KEY_F3, S, G_CALLBACK(act_prev), NULL);
    mi(m, _("Replace..."), GDK_KEY_h, C, G_CALLBACK(act_replace), NULL);
    sep(m);
    mi(m, _("Go to line..."), GDK_KEY_g, C, G_CALLBACK(act_goto), NULL);

    m = sub(bar, _("View"));
    {
        GtkWidget *si = mcheck(m, _("Sidebar"), A.sidebar, 5);
        gtk_widget_add_accelerator(si, "activate", ACC, GDK_KEY_F9, 0, GTK_ACCEL_VISIBLE);
    }
    mcheck(m, _("Minimap"), A.minimap, 6);
    mcheck(m, _("Auto-close brackets and quotes"), A.autopair, 7);
    mcheck(m, _("Auto-complete words"), A.complete, 8);
    mcheck(m, _("Show hidden files in the sidebar"), A.hidden, 9);
    sep(m);
    mcheck(m, _("Word wrap"), A.wrap, 0);
    mcheck(m, _("Line numbers"), A.lines, 1);
    mcheck(m, _("Highlight current line"), A.hl_line, 2);
    mcheck(m, _("Show spaces and tabs"), A.ws, 3);
    sep(m);
    mi(m, _("Zoom in"), GDK_KEY_equal, C, G_CALLBACK(act_zoom_in), NULL);
    mi(m, _("Zoom out"), GDK_KEY_minus, C, G_CALLBACK(act_zoom_out), NULL);
    mi(m, _("Reset zoom"), GDK_KEY_0, C, G_CALLBACK(act_zoom_reset), NULL);
    mi(m, _("Font..."), 0, 0, G_CALLBACK(act_font), NULL);
    sep(m);
    GtkWidget *tm = sub(m, _("Tab width")), *thm = sub(m, _("Theme")), *dm = sub(m, _("Text direction"));
    GSList *g1 = NULL, *g2 = NULL, *g3 = NULL;
    mradio(tm, &g1, "2", A.tab_width == 2, 2);
    mradio(tm, &g1, "4", A.tab_width == 4, 4);
    mradio(tm, &g1, "8", A.tab_width == 8, 8);
    mcheck(m, _("Insert spaces instead of tabs"), A.spaces, 4);
    mradio(thm, &g2, _("Light"), !A.dark, 1000);
    mradio(thm, &g2, _("Dark"), A.dark, 1001);
    mradio(dm, &g3, _("Automatic"), A.dir == 0, 100);
    mradio(dm, &g3, _("Left to right"), A.dir == 1, 101);
    mradio(dm, &g3, _("Right to left"), A.dir == 2, 102);
    sep(m);
    mi(m, _("Next tab"), GDK_KEY_Page_Down, C, G_CALLBACK(act_next_tab), NULL);
    mi(m, _("Previous tab"), GDK_KEY_Page_Up, C, G_CALLBACK(act_prev_tab), NULL);

    return bar;
}

static const struct { const char *keys, *what; } SHORTCUTS[] = {   /* keys NULL: a heading */
    { NULL, N_("Files and tabs") },
    { "Ctrl+N", N_("New file") },
    { "Ctrl+O", N_("Open a file") },
    { "Ctrl+Shift+O", N_("Open a folder") },
    { "Ctrl+S", N_("Save") },
    { "Ctrl+Shift+S", N_("Save as") },
    { "Ctrl+Alt+S", N_("Save all") },
    { "Ctrl+W", N_("Close tab") },
    { "Ctrl+Shift+T", N_("Reopen closed tab") },
    { "Ctrl+PageUp / PageDown", N_("Previous or next tab") },
    { "Alt+1 ... Alt+9", N_("Switch to tab 1 to 9") },
    { "Ctrl+Alt+P", N_("Print or save as PDF") },
    { "Ctrl+Q", N_("Quit") },
    { NULL, N_("Editing") },
    { "Ctrl+Z / Ctrl+Y", N_("Undo or redo") },
    { "Ctrl+X / C / V", N_("Cut, copy, paste") },
    { "Ctrl+A", N_("Select all") },
    { "Ctrl+D", N_("Select the word, then the next one") },
    { "Ctrl+Shift+D", N_("Duplicate line") },
    { "Ctrl+Shift+K", N_("Delete line") },
    { "Alt+Up / Down", N_("Move line") },
    { "Ctrl+J", N_("Join lines") },
    { "Ctrl+/", N_("Comment or uncomment") },
    { "Ctrl+Space", N_("Show suggestions") },
    { "F7", N_("Spell checking") },
    { NULL, N_("Search and go") },
    { "Ctrl+F", N_("Find") },
    { "Ctrl+H", N_("Replace") },
    { "F3 / Shift+F3", N_("Find next or previous") },
    { "Ctrl+P", N_("Go to file") },
    { "Ctrl+Shift+F", N_("Find in files") },
    { "Ctrl+G", N_("Go to line") },
    { "Ctrl+Shift+M", N_("Go to symbol") },
    { "Ctrl+Shift+P", N_("Command palette") },
    { NULL, N_("Code") },
    { "F5 or Ctrl+Enter", N_("Run the project") },
    { "Shift+F5 or Ctrl+Shift+Enter", N_("Run this file only") },
    { "F12", N_("Go to definition") },
    { "Alt+Left", N_("Go back") },
    { "Ctrl+Shift+[", N_("Fold or unfold block") },
    { "Ctrl+Alt+[", N_("Fold all") },
    { "Ctrl+Shift+]", N_("Unfold all") },
    { NULL, N_("Terminal") },
    { "Ctrl+`", N_("Show or hide the terminal") },
    { "Ctrl+Alt+=", N_("Bigger terminal font") },
    { "Ctrl+Alt+-", N_("Smaller terminal font") },
    { "Ctrl+Alt+0", N_("Normal terminal font") },
    { "Ctrl+Shift+C / V", N_("Copy or paste in the terminal") },
    { NULL, N_("View") },
    { "Ctrl+= / Ctrl+-", N_("Zoom the editor") },
    { "Ctrl+0", N_("Normal zoom") },
    { "F8", N_("Split view") },
    { "F9", N_("Sidebar") },
    { "F1", N_("This list") },
};

static void act_shortcuts(GtkMenuItem *item, gpointer u)
{
    (void)item; (void)u;
    GtkWidget *d = gtk_dialog_new_with_buttons(_("Keyboard Shortcuts"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL, _("Close"), GTK_RESPONSE_CLOSE, NULL);
    gtk_window_set_default_size(GTK_WINDOW(d), 560, 520);
    GtkWidget *grid = gtk_grid_new(), *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 24);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_container_set_border_width(GTK_CONTAINER(grid), 16);
    for (int i = 0; i < (int)G_N_ELEMENTS(SHORTCUTS); i++) {
        GtkWidget *what = gtk_label_new(NULL);
        gtk_widget_set_halign(what, GTK_ALIGN_START);
        if (!SHORTCUTS[i].keys) {
            char *m = g_markup_printf_escaped("<b>%s</b>", _(SHORTCUTS[i].what));
            gtk_label_set_markup(GTK_LABEL(what), m);
            g_free(m);
            gtk_widget_set_margin_top(what, 10);
            gtk_grid_attach(GTK_GRID(grid), what, 0, i, 2, 1);
            continue;
        }
        GtkWidget *keys = gtk_label_new(SHORTCUTS[i].keys);
        gtk_widget_set_halign(keys, GTK_ALIGN_START);
        gtk_widget_set_direction(keys, GTK_TEXT_DIR_LTR);
        gtk_label_set_text(GTK_LABEL(what), _(SHORTCUTS[i].what));
        gtk_grid_attach(GTK_GRID(grid), what, 0, i, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), keys, 1, i, 1, 1);
    }
    gtk_container_add(GTK_CONTAINER(sc), grid);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), sc, TRUE, TRUE, 0);
    gtk_widget_show_all(d);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

/* added after "Tools", and pushed to the far end of the menu bar */
static void add_help_menu(GtkWidget *bar)
{
    GtkWidget *m = sub(bar, _("Help"));
    mi(m, _("Keyboard Shortcuts"), GDK_KEY_F1, 0, G_CALLBACK(act_shortcuts), NULL);
    mi(m, _("About Omar"), 0, 0, G_CALLBACK(act_about), NULL);
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_menu_item_set_right_justified(GTK_MENU_ITEM(gtk_menu_get_attach_widget(GTK_MENU(m))), TRUE);
    G_GNUC_END_IGNORE_DEPRECATIONS
}

static GtkWidget *flat(const char *label, GCallback cb)
{
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    gtk_widget_set_focus_on_click(b, FALSE);
    if (cb) g_signal_connect(b, "clicked", cb, NULL);
    return b;
}

static GtkWidget *toggle_btn(const char *label, const char *tip)
{
    GtkWidget *b = gtk_toggle_button_new_with_label(label);
    gtk_widget_set_tooltip_text(b, tip);
    gtk_widget_set_focus_on_click(b, FALSE);
    g_signal_connect(b, "toggled", G_CALLBACK(on_find_option), NULL);
    return b;
}

static void on_find_close(GtkWidget *w, gpointer u) { (void)w; (void)u; find_hide(); }

static void tree_icon_cell(GtkTreeViewColumn *col, GtkCellRenderer *r, GtkTreeModel *m, GtkTreeIter *it, gpointer u)
{
    (void)col; (void)u;
    gboolean dir;
    gtk_tree_model_get(m, it, T_DIR, &dir, -1);
    g_object_set(r, "icon-name", dir ? "folder" : "text-x-generic", NULL);
}

static void build_side_panels(GtkWidget *vbox, GtkWidget *right)
{
    /* the results of "Find in files", under the tabs */
    A.results_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4), *rclose = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_relief(GTK_BUTTON(rclose), GTK_RELIEF_NONE);
    g_signal_connect(rclose, "clicked", G_CALLBACK(on_results_close), NULL);
    A.results_label = gtk_label_new("");
    gtk_widget_set_halign(A.results_label, GTK_ALIGN_START);
    gtk_widget_set_margin_start(A.results_label, 8);
    gtk_box_pack_start(GTK_BOX(head), A.results_label, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(head), rclose, FALSE, FALSE, 0);
    A.results_store = gtk_list_store_new(4, G_TYPE_STRING, G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING);
    A.results_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(A.results_store));
    static const char *en[] = { N_("File"), N_("Line"), N_("Text") };
    for (int i = 0; i < 3; i++) {
        GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(_(en[i]), gtk_cell_renderer_text_new(), "text", i, NULL);
        gtk_tree_view_column_set_resizable(c, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(A.results_view), c);
    }
    g_signal_connect(A.results_view, "row-activated", G_CALLBACK(on_result_activated), NULL);
    GtkWidget *rs = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_size_request(rs, -1, 170);
    gtk_container_add(GTK_CONTAINER(rs), A.results_view);
    gtk_box_pack_start(GTK_BOX(A.results_box), head, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.results_box), rs, TRUE, TRUE, 0);
    gtk_widget_show_all(A.results_box);          /* its children must be visible for when the box itself is shown */
    gtk_widget_set_no_show_all(A.results_box, TRUE);
    gtk_box_pack_start(GTK_BOX(right), A.results_box, FALSE, FALSE, 0);

    /* the folder on the left */
    A.sidebar_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    A.root_label = gtk_label_new("");
    gtk_widget_set_halign(A.root_label, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(A.root_label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_margin_start(A.root_label, 8);
    gtk_widget_set_margin_top(A.root_label, 6);
    gtk_widget_set_margin_bottom(A.root_label, 6);
    A.tree_store = gtk_tree_store_new(4, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_BOOLEAN, G_TYPE_BOOLEAN);
    A.tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(A.tree_store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(A.tree), FALSE);
    GtkTreeViewColumn *col = gtk_tree_view_column_new();
    GtkCellRenderer *ic = gtk_cell_renderer_pixbuf_new(), *tx = gtk_cell_renderer_text_new();
    gtk_tree_view_column_pack_start(col, ic, FALSE);
    gtk_tree_view_column_pack_start(col, tx, TRUE);
    gtk_tree_view_column_set_cell_data_func(col, ic, tree_icon_cell, NULL, NULL);
    gtk_tree_view_column_add_attribute(col, tx, "text", T_NAME);
    gtk_tree_view_append_column(GTK_TREE_VIEW(A.tree), col);
    g_signal_connect(A.tree, "row-expanded", G_CALLBACK(on_row_expanded), NULL);
    g_signal_connect(A.tree, "row-activated", G_CALLBACK(on_tree_activated), NULL);
    g_signal_connect(A.tree, "button-press-event", G_CALLBACK(on_tree_button), NULL);
    GtkWidget *ts = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(ts), A.tree);
    gtk_box_pack_start(GTK_BOX(A.sidebar_box), A.root_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.sidebar_box), ts, TRUE, TRUE, 0);
    A.paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_pack1(GTK_PANED(A.paned), A.sidebar_box, FALSE, FALSE);
    gtk_paned_pack2(GTK_PANED(A.paned), right, TRUE, FALSE);
    gtk_paned_set_position(GTK_PANED(A.paned), 230);
    gtk_box_pack_start(GTK_BOX(vbox), A.paned, TRUE, TRUE, 0);
}

static GtkSourceView *feature_view(void) { Doc *d = cur_doc(); return d ? d->view : NULL; }
static char *feature_path(void) { Doc *d = cur_doc(); return d ? doc_path(d) : NULL; }

static GtkSourceView *feature_open(const char *path, int line)
{
    GFile *f = g_file_new_for_path(path);
    Doc *d = doc_open_file(f, line, TRUE);
    g_object_unref(f);
    return d ? d->view : NULL;
}

/* before a run: every changed file that has a name, and the current one even without */
static gboolean feature_save(void)
{
    Doc *d = cur_doc();
    if (!d) return FALSE;
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook));
    for (int i = 0; i < n; i++) {
        Doc *o = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(A.notebook), i)), "doc");
        if (o && o != d && gtk_source_file_get_location(o->file) && doc_modified(o) && !doc_save(o, FALSE)) return FALSE;
    }
    if (d->is_new || !gtk_source_file_get_location(d->file) || doc_modified(d)) return doc_save(d, FALSE);
    return TRUE;
}

static void build_window(GApplication *app)
{
    lang_paths_init();
    if (!g_key_file_has_key(A.cfg, "editor", "dark", NULL)) A.dark = system_is_dark();   /* first start: follow the desktop */
    omar_features_config(A.cfg, cfg_save);
    apply_theme();
    A.win = gtk_application_window_new(GTK_APPLICATION(app));
    A.closed = g_queue_new();
    A.words = g_object_new(HEL_TYPE_WORDS, NULL);
    int w = g_key_file_has_key(A.cfg, "window", "width", NULL) ? g_key_file_get_integer(A.cfg, "window", "width", NULL) : 900;
    int h = g_key_file_has_key(A.cfg, "window", "height", NULL) ? g_key_file_get_integer(A.cfg, "window", "height", NULL) : 640;
    gtk_window_set_default_size(GTK_WINDOW(A.win), w < 300 ? 900 : w, h < 200 ? 640 : h);
    gtk_window_set_icon_name(GTK_WINDOW(A.win), "accessories-text-editor");
    A.css = gtk_css_provider_new();
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(A.css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    apply_css();
    A.ss = gtk_source_search_settings_new();
    gtk_source_search_settings_set_wrap_around(A.ss, TRUE);

    ACC = gtk_accel_group_new();
    gtk_window_add_accel_group(GTK_WINDOW(A.win), ACC);
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(A.win), vbox);
    GtkWidget *bar = build_menus();
    omar_features_menu(bar, GTK_WINDOW(A.win), ACC, feature_view, feature_path);
    omar_features_set_save(feature_save);
    omar_ide_menu(bar, GTK_WINDOW(A.win), ACC, feature_view, feature_path, feature_open, flash);
    add_help_menu(bar);
    gtk_box_pack_start(GTK_BOX(vbox), bar, FALSE, FALSE, 0);
    A.notebook = gtk_notebook_new();
    g_signal_connect(A.notebook, "destroy", G_CALLBACK(gtk_widget_destroyed), &A.notebook);
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(A.notebook), TRUE);
    g_signal_connect(A.notebook, "switch-page", G_CALLBACK(on_switch_page), NULL);
    GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(right), omar_layout(A.notebook), TRUE, TRUE, 0);
    build_side_panels(vbox, right);

    A.find_bar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(A.find_bar), 4);
    GtkWidget *r1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    A.find_entry = gtk_search_entry_new();
    gtk_widget_set_size_request(A.find_entry, 260, -1);
    g_signal_connect(A.find_entry, "changed", G_CALLBACK(on_find_changed), NULL);
    g_signal_connect(A.find_entry, "activate", G_CALLBACK(on_next), NULL);
    g_signal_connect(A.find_entry, "key-press-event", G_CALLBACK(on_find_key), NULL);
    GtkWidget *prev = gtk_button_new_from_icon_name("go-up-symbolic", GTK_ICON_SIZE_BUTTON), *next = gtk_button_new_from_icon_name("go-down-symbolic", GTK_ICON_SIZE_BUTTON);
    g_signal_connect(prev, "clicked", G_CALLBACK(on_prev), NULL);
    g_signal_connect(next, "clicked", G_CALLBACK(on_next), NULL);
    A.chk_case = toggle_btn("Aa", _("Match case"));
    A.chk_word = toggle_btn(_("Word"), _("Whole words"));
    A.chk_regex = toggle_btn(".*", _("Regular expression"));
    A.chk_ara = toggle_btn("\xD8\xA7\xD9\x8B", _("Ignore Arabic diacritics and alef/ya forms"));
    A.count_label = gtk_label_new("");
    GtkWidget *close = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
    g_signal_connect(close, "clicked", G_CALLBACK(on_find_close), NULL);
    gtk_box_pack_start(GTK_BOX(r1), A.find_entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(r1), prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(r1), next, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(r1), A.chk_case, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(r1), A.chk_word, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(r1), A.chk_regex, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(r1), A.chk_ara, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(r1), A.count_label, TRUE, TRUE, 8);
    gtk_box_pack_end(GTK_BOX(r1), close, FALSE, FALSE, 0);
    A.replace_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    A.replace_entry = gtk_entry_new();
    gtk_widget_set_size_request(A.replace_entry, 260, -1);
    gtk_entry_set_placeholder_text(GTK_ENTRY(A.replace_entry), _("Replace with"));
    g_signal_connect(A.replace_entry, "key-press-event", G_CALLBACK(on_find_key), NULL);
    GtkWidget *rb = gtk_button_new_with_label(_("Replace")), *ra = gtk_button_new_with_label(_("Replace all"));
    g_signal_connect(rb, "clicked", G_CALLBACK(on_replace), NULL);
    g_signal_connect(ra, "clicked", G_CALLBACK(on_replace_all), NULL);
    gtk_box_pack_start(GTK_BOX(A.replace_row), A.replace_entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.replace_row), rb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.replace_row), ra, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.find_bar), r1, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.find_bar), A.replace_row, FALSE, FALSE, 0);
    gtk_widget_show_all(A.find_bar);
    gtk_widget_set_no_show_all(A.find_bar, TRUE);
    gtk_widget_hide(A.find_bar);
    gtk_box_pack_start(GTK_BOX(right), A.find_bar, FALSE, FALSE, 0);

    GtkWidget *st = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    A.st_msg = gtk_label_new("");
    gtk_widget_set_halign(A.st_msg, GTK_ALIGN_START);
    gtk_widget_set_margin_start(A.st_msg, 8);
    A.st_pos = flat("", G_CALLBACK(act_goto));
    A.st_enc = flat("UTF-8", G_CALLBACK(on_enc_click));
    A.st_indent = flat("", G_CALLBACK(on_indent_click));
    A.st_nl = flat("LF", G_CALLBACK(on_nl_click));
    A.st_lang = flat(_("Plain Text"), G_CALLBACK(on_lang_click));
    gtk_box_pack_start(GTK_BOX(st), A.st_msg, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(st), A.st_lang, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(st), A.st_nl, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(st), A.st_indent, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(st), A.st_enc, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(st), A.st_pos, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), st, FALSE, FALSE, 0);

    g_signal_connect(A.win, "delete-event", G_CALLBACK(on_delete), NULL);
    g_signal_connect(A.win, "focus-in-event", G_CALLBACK(on_focus_in), NULL);
    g_signal_connect(A.win, "key-press-event", G_CALLBACK(on_window_key), NULL);
    gtk_widget_show_all(vbox);
    gtk_widget_hide(A.find_bar);
    gtk_widget_hide(A.results_box);
    sidebar_apply();
    tree_rebuild();
    const char *as = g_getenv("OMAR_AUTOSAVE");   /* seconds; a test hook */
    A.autosave_id = g_timeout_add_seconds(as && atoi(as) > 0 ? (guint)atoi(as) : 15, autosave_tick, NULL);
}

/* ------------------------------------------------------------------ recovery offer, command line ---- */

static void recovery_offer(void)
{
    char *cd = hel_cache_dir(), *dir = g_build_filename(cd, "recovery", NULL);
    GDir *gd = g_dir_open(dir, 0, NULL);
    GPtrArray *ids = g_ptr_array_new_with_free_func(g_free);
    const char *n;
    while (gd && (n = g_dir_read_name(gd))) if (g_str_has_suffix(n, ".meta")) g_ptr_array_add(ids, g_strndup(n, strlen(n) - 5));
    if (gd) g_dir_close(gd);
    if (ids->len) {
        const char *mode = g_getenv("OMAR_RESTORE");
        int r = mode ? (!strcmp(mode, "yes") ? GTK_RESPONSE_ACCEPT : GTK_RESPONSE_REJECT)
                     : ask(GTK_MESSAGE_QUESTION, _("Unsaved work was found"),
                           _("Omar closed unexpectedly last time. Restore your unsaved documents?"),
                           _("Discard"), GTK_RESPONSE_REJECT, _("Restore"), GTK_RESPONSE_ACCEPT, NULL, 0);
        int restored = 0;
        for (guint i = 0; i < ids->len; i++) {
            const char *id = g_ptr_array_index(ids, i);
            char *meta = g_strdup_printf("%s/%s.meta", dir, id), *txt = g_strdup_printf("%s/%s.txt", dir, id), *text = NULL;
            GKeyFile *kf = g_key_file_new();
            if (r == GTK_RESPONSE_ACCEPT && g_key_file_load_from_file(kf, meta, G_KEY_FILE_NONE, NULL) && g_file_get_contents(txt, &text, NULL, NULL)) {
                Doc *d = doc_new();
                d->recovery_id = g_strdup(id);
                char *path = g_key_file_get_string(kf, "doc", "path", NULL);
                if (path && *path) { GFile *f = g_file_new_for_path(path); gtk_source_file_set_location(d->file, f); g_object_unref(f); d->is_new = !g_file_test(path, G_FILE_TEST_EXISTS); }
                else d->untitled = ++A.untitled_counter;
                g_free(path);
                gtk_source_buffer_begin_not_undoable_action(d->buf);
                gtk_text_buffer_set_text(GTK_TEXT_BUFFER(d->buf), text, -1);
                gtk_source_buffer_end_not_undoable_action(d->buf);
                gtk_text_buffer_set_modified(GTK_TEXT_BUFFER(d->buf), TRUE);
                GtkTextIter it;
                gtk_text_buffer_get_iter_at_offset(GTK_TEXT_BUFFER(d->buf), &it, g_key_file_get_integer(kf, "doc", "offset", NULL));
                gtk_text_buffer_place_cursor(GTK_TEXT_BUFFER(d->buf), &it);
                doc_guess_language(d);
                doc_update_label(d);
                restored++;
            } else if (r != GTK_RESPONSE_ACCEPT) { g_remove(meta); g_remove(txt); }
            g_key_file_free(kf);
            g_free(text); g_free(meta); g_free(txt);
        }
        if (restored) { char *m = g_strdup_printf(_("Restored %d unsaved documents"), restored); flash(m); g_free(m); }
    }
    g_ptr_array_free(ids, TRUE);
    g_free(dir);
    g_free(cd);
}

static void session_restore(void)
{
    gsize n = 0;
    char **files = g_key_file_get_string_list(A.cfg, "session", "files", &n, NULL);
    for (gsize i = 0; files && i < n; i++) {
        if (!g_file_test(files[i], G_FILE_TEST_IS_REGULAR)) continue;
        GFile *f = g_file_new_for_path(files[i]);
        doc_open_file(f, 0, FALSE);
        g_object_unref(f);
    }
    g_strfreev(files);
}

static int on_command_line(GApplication *app, GApplicationCommandLine *cl, gpointer u)
{
    (void)u;
    gchar **argv = g_application_command_line_get_arguments(cl, NULL);
    for (int i = 1; argv[i]; i++) {
        if (!strcmp(argv[i], "--version")) { g_application_command_line_print(cl, "omar %s\n", VERSION); g_strfreev(argv); return 0; }
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            g_application_command_line_print(cl, "%s\n", _("Usage: omar [FILE[:LINE]]...\n       omar +LINE FILE"));
            g_strfreev(argv);
            return 0;
        }
    }
    gboolean first = A.win == NULL;
    if (first) build_window(app);
    int opened = 0, pending = 0;
    for (int i = 1; argv[i]; i++) {
        const char *a = argv[i];
        if (a[0] == '+' && a[1] && strspn(a + 1, "0123456789") == strlen(a + 1)) { pending = atoi(a + 1); continue; }
        char *path;
        int line;
        hel_parse_arg(a, &path, &line);
        if (!line) line = pending;
        pending = 0;
        GFile *f = g_application_command_line_create_file_for_arg(cl, path);
        char *fp = g_file_get_path(f);
        if (fp && g_file_test(fp, G_FILE_TEST_IS_DIR)) { project_open(fp); opened++; }   /* "omar DIR" opens a project folder */
        else { doc_open_file(f, line, TRUE); opened++; }
        g_free(fp);
        g_object_unref(f);
        g_free(path);
    }
    if (first) {
        recovery_offer();
        if (!opened && gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook)) == 0) session_restore();
        if (!A.root) {
            char *fo = g_key_file_get_string(A.cfg, "session", "folder", NULL);
            if (fo && g_file_test(fo, G_FILE_TEST_IS_DIR)) project_open(fo);
            g_free(fo);
        }
        if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(A.notebook)) == 0) doc_open_file(NULL, 0, TRUE);
    } else if (!opened) doc_open_file(NULL, 0, TRUE);
    gtk_window_present(GTK_WINDOW(A.win));
    update_title();
    update_status();
    g_strfreev(argv);
    return 0;
}

/* settings, session and unsaved work from the time the editor was called omar */
static void move_old_dirs(void)
{
    const char *base[] = { g_get_user_config_dir(), g_get_user_cache_dir() };
    for (int i = 0; i < 2; i++) {
        char *old = g_build_filename(base[i], "hel-edit", NULL), *now = g_build_filename(base[i], "omar", NULL);
        if (g_file_test(old, G_FILE_TEST_IS_DIR) && !g_file_test(now, G_FILE_TEST_EXISTS)) g_rename(old, now);
        g_free(old);
        g_free(now);
    }
}

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    const char *nema = g_getenv("NEMA_LANG");
    if (nema && *nema) g_setenv("LANGUAGE", nema, TRUE);
    bindtextdomain("omar", LOCALEDIR);
    bind_textdomain_codeset("omar", "UTF-8");
    textdomain("omar");
    move_old_dirs();
    cfg_load();
    A.app = gtk_application_new(APP_ID, G_APPLICATION_HANDLES_COMMAND_LINE | (g_getenv("OMAR_NEW_INSTANCE") ? G_APPLICATION_NON_UNIQUE : 0));
    g_signal_connect(A.app, "command-line", G_CALLBACK(on_command_line), NULL);
    int rc = g_application_run(G_APPLICATION(A.app), argc, argv);
    omar_lsp_shutdown();
    g_object_unref(A.app);
    return rc;
}
