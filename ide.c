#include "ide.h"
#include "lsp.h"
#include <glib/gi18n.h>
#include <string.h>
#include <glib/gstdio.h>

static GtkWindow *win;
static OmarViewFn cur_view;
static OmarPathFn cur_path;
static OmarOpenFn open_at;
static void (*say)(const char *);

/* ---------------------------------------------------------------- which server ---- */
static const struct { const char *lang, *id, *cmd; } SERVERS[] = {
    { "c", "c", "clangd" }, { "chdr", "c", "clangd" }, { "cpp", "cpp", "clangd" }, { "cpphdr", "cpp", "clangd" }, { "objc", "objective-c", "clangd" },
    { "python3", "python", "pylsp" }, { "python3", "python", "pyright-langserver --stdio" },
    { "python", "python", "pylsp" }, { "python", "python", "pyright-langserver --stdio" },
    { "rust", "rust", "rust-analyzer" }, { "go", "go", "gopls" },
    { "js", "javascript", "typescript-language-server --stdio" },
    { "typescript", "typescript", "typescript-language-server --stdio" }, { "omar-typescript", "typescript", "typescript-language-server --stdio" },
    { "java", "java", "jdtls" }, { "sh", "shellscript", "bash-language-server start" }, { "lua", "lua", "lua-language-server" },
    { "ruby", "ruby", "solargraph stdio" }, { "php", "php", "intelephense --stdio" },
    { "dart", "dart", "dart language-server" }, { "omar-dart", "dart", "dart language-server" },
    { "omar-zig", "zig", "zls" }, { "haskell", "haskell", "haskell-language-server-wrapper --lsp" }, { "ocaml", "ocaml", "ocamllsp" },
    { "kotlin", "kotlin", "kotlin-language-server" },
};

/* the server for this buffer, started and up to date; NULL with *why set when there is none */
static OmarLsp *server_for(GtkTextBuffer *b, GtkSourceFile *file, char **uri, char **why)
{
    GtkSourceLanguage *lang = gtk_source_buffer_get_language(GTK_SOURCE_BUFFER(b));
    GFile *f = file ? gtk_source_file_get_location(file) : NULL;
    char *path = f ? g_file_get_path(f) : NULL;
    OmarLsp *l = NULL;
    const char *wanted = NULL;
    for (guint i = 0; lang && path && !l && i < G_N_ELEMENTS(SERVERS); i++) {
        if (strcmp(SERVERS[i].lang, gtk_source_language_get_id(lang))) continue;
        if (!wanted) wanted = SERVERS[i].cmd;
        char **argv = g_strsplit(SERVERS[i].cmd, " ", -1), *prog = g_find_program_in_path(argv[0]);
        if (prog) {
            char *dir = g_path_get_dirname(path), *root = omar_project_root(dir);
            l = omar_lsp_get((const char *const *)argv, root);
            if (l) {
                *uri = g_filename_to_uri(path, NULL, NULL);
                GtkTextIter s, e;
                gtk_text_buffer_get_bounds(b, &s, &e);
                char *text = gtk_text_buffer_get_text(b, &s, &e, TRUE);
                omar_lsp_sync(l, *uri, SERVERS[i].id, text);
                g_free(text);
            }
            g_free(root); g_free(dir); g_free(prog);
        }
        g_strfreev(argv);
    }
    if (!l && why) *why = !path ? g_strdup(_("Save the file first.")) : wanted ? g_strdup_printf("%s: %s", _("Install the language server"), wanted)
                                                                              : g_strdup(_("No language server is known for this language."));
    g_free(path);
    return l;
}

static char *position_params(const char *uri, const GtkTextIter *at)
{
    GtkTextIter start = *at;
    gtk_text_iter_set_line_offset(&start, 0);
    char *head = gtk_text_iter_get_text(&start, at), *u = oj_quote(uri);
    char *p = g_strdup_printf("{\"textDocument\":{\"uri\":%s},\"position\":{\"line\":%d,\"character\":%d}}",
                              u, gtk_text_iter_get_line(at), omar_utf16_len(head, head + strlen(head)));
    g_free(u); g_free(head);
    return p;
}

/* ---------------------------------------------------------------- go to definition, and back ---- */
typedef struct { char *path; int line; } Place;
static GQueue back = G_QUEUE_INIT;

static void place_column(GtkSourceView *v, int line, int units)
{
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    GtkTextIter it, end;
    gtk_text_buffer_get_iter_at_line(b, &it, line);
    end = it;
    if (!gtk_text_iter_ends_line(&end)) gtk_text_iter_forward_to_line_end(&end);
    char *text = gtk_text_iter_get_text(&it, &end);
    gtk_text_iter_forward_chars(&it, omar_utf16_to_chars(text, units));
    g_free(text);
    gtk_text_buffer_place_cursor(b, &it);
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(v), gtk_text_buffer_get_insert(b), 0, TRUE, 0, 0.3);
    gtk_widget_grab_focus(GTK_WIDGET(v));
}

static void on_definition(const Oj *r, gpointer user)
{
    Place *from = user;
    const Oj *one = r && r->type == OJ_ARRAY ? oj_at(r, 0) : r;
    const char *uri = oj_str(oj_get(one, "uri"));
    const Oj *range = oj_get(one, "range");
    if (!uri) { uri = oj_str(oj_get(one, "targetUri")); range = oj_get(one, "targetSelectionRange"); }
    char *path = uri ? g_filename_from_uri(uri, NULL, NULL) : NULL;
    const Oj *start = oj_get(range, "start");
    if (path && start) {
        int line = (int)oj_num(oj_get(start, "line"), 0), col = (int)oj_num(oj_get(start, "character"), 0);
        GtkSourceView *v = open_at(path, line + 1);
        if (v) place_column(v, line, col);
        g_queue_push_head(&back, from);
    } else {
        say(_("No definition found."));
        g_free(from->path); g_free(from);
    }
    g_free(path);
}

/* the file of each view, so that the buffer can be matched to its path */
static GtkSourceFile *file_of(GtkSourceView *v) { return g_object_get_data(G_OBJECT(gtk_text_view_get_buffer(GTK_TEXT_VIEW(v))), "omar-file"); }

static void act_definition(void)
{
    GtkSourceView *v = cur_view();
    if (!v) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    char *uri = NULL, *why = NULL;
    OmarLsp *l = server_for(b, file_of(v), &uri, &why);
    if (!l) { say(why); g_free(why); return; }
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_mark(b, &at, gtk_text_buffer_get_insert(b));
    Place *from = g_new(Place, 1);
    from->path = cur_path();
    from->line = gtk_text_iter_get_line(&at) + 1;
    char *p = position_params(uri, &at);
    say(_("Looking for the definition..."));
    omar_lsp_request(l, "textDocument/definition", p, on_definition, from);
    g_free(p); g_free(uri);
}

static void act_back(void)
{
    Place *p = g_queue_pop_head(&back);
    if (!p) return;
    if (p->path) open_at(p->path, p->line);
    g_free(p->path); g_free(p);
}

/* ---------------------------------------------------------------- completion ---- */
typedef struct { GObject parent; } OmarSmart;
typedef struct { GObjectClass parent; } OmarSmartClass;
static GType omar_smart_get_type(void);

typedef struct {
    GtkSourceCompletionProvider *prov;
    GtkSourceCompletionContext *ctx;   /* NULL once answered or given up */
    char *prefix;
    gulong cancel;
    guint timeout;
} Ask;

static void finish(Ask *a, GList *items)
{
    if (!a->ctx) return;
    g_signal_handler_disconnect(a->ctx, a->cancel);
    gtk_source_completion_context_add_proposals(a->ctx, a->prov, items, TRUE);
    g_clear_object(&a->ctx);
}

static void on_cancelled(GtkSourceCompletionContext *c, Ask *a)
{
    g_signal_handler_disconnect(c, a->cancel);
    g_clear_object(&a->ctx);
}

static gboolean on_slow(gpointer user) { Ask *a = user; a->timeout = 0; finish(a, NULL); return G_SOURCE_REMOVE; }

static int by_sort_text(gconstpointer a, gconstpointer b)
{
    const Oj *x = *(Oj *const *)a, *y = *(Oj *const *)b;
    const char *s = oj_str(oj_get(x, "sortText")), *t = oj_str(oj_get(y, "sortText"));
    return g_strcmp0(s ? s : oj_str(oj_get(x, "label")), t ? t : oj_str(oj_get(y, "label")));
}

static void on_completion(const Oj *r, gpointer user)
{
    Ask *a = user;
    const Oj *list = r && r->type == OJ_OBJECT ? oj_get(r, "items") : r;
    GList *items = NULL;
    if (a->ctx && oj_len(list)) {
        GPtrArray *hits = g_ptr_array_new();
        char *pf = g_utf8_casefold(a->prefix, -1);
        for (guint i = 0; i < oj_len(list); i++) {
            Oj *it = oj_at(list, i);
            const char *name = oj_str(oj_get(it, "filterText"));
            if (!name) name = oj_str(oj_get(it, "label"));
            if (!name) continue;
            char *n = g_utf8_casefold(name, -1);
            if (g_str_has_prefix(n, pf)) g_ptr_array_add(hits, it);
            g_free(n);
        }
        g_ptr_array_sort(hits, by_sort_text);
        for (guint i = 0; i < hits->len && i < 60; i++) {
            const Oj *it = g_ptr_array_index(hits, i);
            const char *label = oj_str(oj_get(it, "label")), *text = oj_str(oj_get(oj_get(it, "textEdit"), "newText"));
            if (!text) text = oj_str(oj_get(it, "insertText"));
            if (!label) continue;
            if (oj_num(oj_get(it, "insertTextFormat"), 1) == 2) text = NULL;   /* a snippet: take the plain name */
            if (!text) { const char *ft = oj_str(oj_get(it, "filterText")); text = ft ? ft : label; }
            items = g_list_prepend(items, g_object_new(GTK_SOURCE_TYPE_COMPLETION_ITEM, "label", label, "text", text,
                                                       "info", oj_str(oj_get(it, "detail")), NULL));
        }
        items = g_list_reverse(items);
        g_free(pf);
        g_ptr_array_free(hits, TRUE);
    }
    finish(a, items);
    g_list_free_full(items, g_object_unref);
    if (a->timeout) g_source_remove(a->timeout);
    g_free(a->prefix);
    g_free(a);
}

static gboolean word_start(const GtkTextIter *at, GtkTextIter *start)
{
    *start = *at;
    while (gtk_text_iter_backward_char(start)) {
        gunichar c = gtk_text_iter_get_char(start);
        if (!g_unichar_isalnum(c) && c != '_' && !g_unichar_ismark(c)) { gtk_text_iter_forward_char(start); break; }
    }
    return TRUE;
}

static void smart_populate(GtkSourceCompletionProvider *prov, GtkSourceCompletionContext *ctx)
{
    GtkTextIter at, start;
    char *uri = NULL;
    OmarLsp *l = NULL;
    if (gtk_source_completion_context_get_iter(ctx, &at)) {
        GtkTextBuffer *b = gtk_text_iter_get_buffer(&at);
        l = server_for(b, g_object_get_data(G_OBJECT(b), "omar-file"), &uri, NULL);
    }
    if (!l) { gtk_source_completion_context_add_proposals(ctx, prov, NULL, TRUE); return; }
    word_start(&at, &start);
    Ask *a = g_new0(Ask, 1);
    a->prov = prov;
    a->ctx = g_object_ref(ctx);
    a->prefix = gtk_text_iter_get_text(&start, &at);
    a->cancel = g_signal_connect(ctx, "cancelled", G_CALLBACK(on_cancelled), a);
    a->timeout = g_timeout_add_seconds(4, on_slow, a);
    char *p = position_params(uri, &at);
    omar_lsp_request(l, "textDocument/completion", p, on_completion, a);
    g_free(p); g_free(uri);
}

static gchar *smart_name(GtkSourceCompletionProvider *p) { return g_strdup(_("Smart")); }
static gint smart_priority(GtkSourceCompletionProvider *p) { return 10; }
static GtkSourceCompletionActivation smart_activation(GtkSourceCompletionProvider *p)
{
    return GTK_SOURCE_COMPLETION_ACTIVATION_INTERACTIVE | GTK_SOURCE_COMPLETION_ACTIVATION_USER_REQUESTED;
}
static gboolean smart_match(GtkSourceCompletionProvider *p, GtkSourceCompletionContext *ctx)
{
    GtkTextIter at;
    if (!gtk_source_completion_context_get_iter(ctx, &at)) return FALSE;
    if (gtk_source_completion_context_get_activation(ctx) & GTK_SOURCE_COMPLETION_ACTIVATION_USER_REQUESTED) return TRUE;
    if (!gtk_text_iter_backward_char(&at)) return FALSE;
    gunichar c = gtk_text_iter_get_char(&at);
    return g_unichar_isalnum(c) || c == '_' || c == '.' || c == '>' || c == ':';
}
static gboolean smart_start(GtkSourceCompletionProvider *p, GtkSourceCompletionContext *ctx, GtkSourceCompletionProposal *prop, GtkTextIter *iter)
{
    GtkTextIter at;
    return gtk_source_completion_context_get_iter(ctx, &at) && word_start(&at, iter);
}
static void smart_iface(GtkSourceCompletionProviderIface *i)
{
    i->get_name = smart_name;
    i->get_priority = smart_priority;
    i->get_activation = smart_activation;
    i->match = smart_match;
    i->populate = smart_populate;
    i->get_start_iter = smart_start;
}
static void omar_smart_init(OmarSmart *s) { }
static void omar_smart_class_init(OmarSmartClass *k) { }
G_DEFINE_TYPE_WITH_CODE(OmarSmart, omar_smart, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE(GTK_SOURCE_TYPE_COMPLETION_PROVIDER, smart_iface))

/* ---------------------------------------------------------------- folding ---- */
static GtkTextTag *fold_tag(GtkTextBuffer *b)
{
    GtkTextTag *t = gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(b), "omar-fold");
    return t ? t : gtk_text_buffer_create_tag(b, "omar-fold", "invisible", TRUE, NULL);
}

static int indent_of(int line, gpointer user)
{
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_line(user, &it, line);
    int n = 0;
    while (!gtk_text_iter_ends_line(&it)) {
        gunichar c = gtk_text_iter_get_char(&it);
        if (c == ' ') n++;
        else if (c == '\t') n += 8 - n % 8;
        else return n;
        if (!gtk_text_iter_forward_char(&it)) break;
    }
    return -1;
}

static gboolean is_folded(GtkTextBuffer *b, int line)
{
    if (line + 1 >= gtk_text_buffer_get_line_count(b)) return FALSE;
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_line(b, &it, line + 1);
    return gtk_text_iter_has_tag(&it, fold_tag(b));
}

/* shows the hidden block that holds (or starts at) this position */
static void reveal(GtkTextBuffer *b, GtkTextIter at)
{
    GtkTextTag *t = fold_tag(b);
    if (!gtk_text_iter_has_tag(&at, t)) return;
    GtkTextIter s = at, e = at;
    if (!gtk_text_iter_starts_tag(&s, t)) gtk_text_iter_backward_to_tag_toggle(&s, t);
    gtk_text_iter_forward_to_tag_toggle(&e, t);
    gtk_text_buffer_remove_tag(b, t, &s, &e);
}

static void fold(GtkTextBuffer *b, int line)
{
    int end = omar_fold_end(gtk_text_buffer_get_line_count(b), line, indent_of, b);
    if (end < 0) return;
    GtkTextIter s, e, cur;
    gtk_text_buffer_get_iter_at_line(b, &s, line + 1);
    if (end + 1 < gtk_text_buffer_get_line_count(b)) gtk_text_buffer_get_iter_at_line(b, &e, end + 1);
    else gtk_text_buffer_get_end_iter(b, &e);
    gtk_text_buffer_get_iter_at_mark(b, &cur, gtk_text_buffer_get_insert(b));
    if (gtk_text_iter_in_range(&cur, &s, &e) || gtk_text_iter_equal(&cur, &e)) {
        GtkTextIter head;
        gtk_text_buffer_get_iter_at_line(b, &head, line);
        if (!gtk_text_iter_ends_line(&head)) gtk_text_iter_forward_to_line_end(&head);
        gtk_text_buffer_place_cursor(b, &head);
        gtk_text_buffer_get_iter_at_line(b, &s, line + 1);
        if (end + 1 < gtk_text_buffer_get_line_count(b)) gtk_text_buffer_get_iter_at_line(b, &e, end + 1);
        else gtk_text_buffer_get_end_iter(b, &e);
    }
    gtk_text_buffer_apply_tag(b, fold_tag(b), &s, &e);
}

static void toggle(GtkTextBuffer *b, int line)
{
    if (is_folded(b, line)) {
        GtkTextIter it;
        gtk_text_buffer_get_iter_at_line(b, &it, line + 1);
        reveal(b, it);
    } else fold(b, line);
}

/* Toggles the block that starts on the cursor's line, or else the one around it. */
static void act_fold(void)
{
    GtkSourceView *v = cur_view();
    if (!v) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark(b, &it, gtk_text_buffer_get_insert(b));
    int line = gtk_text_iter_get_line(&it), n = gtk_text_buffer_get_line_count(b);
    for (int i = line; i >= 0; i--)
        if (omar_fold_starts(n, i, indent_of, b) && (i == line || omar_fold_end(n, i, indent_of, b) >= line)) { toggle(b, i); return; }
}

static void act_fold_all(void)
{
    GtkSourceView *v = cur_view();
    if (!v) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    int n = gtk_text_buffer_get_line_count(b);
    for (int i = 0; i < n; i++)   /* the outermost blocks */
        if (indent_of(i, b) == 0 && omar_fold_starts(n, i, indent_of, b)) fold(b, i);
}

static void act_unfold_all(void)
{
    GtkSourceView *v = cur_view();
    if (!v) return;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(b, &s, &e);
    gtk_text_buffer_remove_tag(b, fold_tag(b), &s, &e);
}

/* a search or a jump that lands in a folded block opens it */
static void on_cursor(GtkTextBuffer *b, GParamSpec *p, gpointer u)
{
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark(b, &it, gtk_text_buffer_get_insert(b));
    reveal(b, it);
}

/* the little triangles beside the line numbers */
static void on_marker(GtkSourceGutterRenderer *r, GtkTextIter *start, GtkTextIter *end, GtkSourceGutterRendererState state, gpointer u)
{
    GtkTextBuffer *b = gtk_text_iter_get_buffer(start);
    int line = gtk_text_iter_get_line(start);
    const char *mark = is_folded(b, line) ? "\xE2\x96\xB8" : omar_fold_starts(gtk_text_buffer_get_line_count(b), line, indent_of, b) ? "\xE2\x96\xBE" : "";
    gtk_source_gutter_renderer_text_set_text(GTK_SOURCE_GUTTER_RENDERER_TEXT(r), mark, -1);
}
static gboolean on_can_click(GtkSourceGutterRenderer *r, GtkTextIter *it, GdkRectangle *area, GdkEvent *e, gpointer u) { return TRUE; }
static void on_click(GtkSourceGutterRenderer *r, GtkTextIter *it, GdkRectangle *area, GdkEvent *e, gpointer u)
{
    toggle(gtk_text_iter_get_buffer(it), gtk_text_iter_get_line(it));
    gtk_source_gutter_renderer_queue_draw(r);
}

static void forget(gpointer data)   /* a tab was closed */
{
    GtkSourceFile *file = data;
    GFile *f = gtk_source_file_get_location(file);
    char *uri = f ? g_file_get_uri(f) : NULL;
    if (uri) omar_lsp_close(uri);
    g_free(uri);
    g_object_unref(file);
}

void omar_ide_attach(GtkSourceView *view, GtkSourceFile *file)
{
    static GObject *smart;
    if (!smart) smart = g_object_new(omar_smart_get_type(), NULL);
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    g_object_set_data_full(G_OBJECT(b), "omar-file", g_object_ref(file), forget);
    gtk_source_completion_add_provider(gtk_source_view_get_completion(view), GTK_SOURCE_COMPLETION_PROVIDER(smart), NULL);
    g_signal_connect(b, "notify::cursor-position", G_CALLBACK(on_cursor), NULL);

    GtkSourceGutterRenderer *r = gtk_source_gutter_renderer_text_new();
    gtk_source_gutter_renderer_set_size(r, 14);
    g_signal_connect(r, "query-data", G_CALLBACK(on_marker), NULL);
    g_signal_connect(r, "query-activatable", G_CALLBACK(on_can_click), NULL);
    g_signal_connect(r, "activate", G_CALLBACK(on_click), NULL);
    gtk_source_gutter_insert(gtk_source_view_get_gutter(view, GTK_TEXT_WINDOW_LEFT), r, 0);
}

/* ---------------------------------------------------------------- the project's run command ---- */
static void act_run_command(void)
{
    char *path = cur_path();
    if (!path) { say(_("Save the file first.")); return; }
    char *dir = g_path_get_dirname(path), *root = NULL, *now = omar_project_command(dir, &root);
    if (!root) root = omar_project_root(dir);
    GtkWidget *d = gtk_dialog_new_with_buttons(_("Project run command"), win, GTK_DIALOG_MODAL,
                                               _("Cancel"), GTK_RESPONSE_CANCEL, _("Save"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_default_size(GTK_WINDOW(d), 460, -1);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_ACCEPT);
    GtkWidget *label = gtk_label_new(root), *entry = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    if (now) gtk_entry_set_text(GTK_ENTRY(entry), now);
    GtkBox *box = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d)));
    gtk_box_pack_start(box, label, FALSE, FALSE, 6);
    gtk_box_pack_start(box, entry, FALSE, FALSE, 6);
    gtk_widget_show_all(d);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *file = g_build_filename(root, ".omar-run", NULL), *text = g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));
        g_strstrip(text);
        if (!*text) g_remove(file);
        else if (!g_file_set_contents(file, text, -1, NULL)) say(_("Could not save the run command."));
        g_free(text); g_free(file);
    }
    gtk_widget_destroy(d);
    g_free(now); g_free(root); g_free(dir); g_free(path);
}

static void add(GtkWidget *menu, GtkAccelGroup *acc, const char *label, guint key, GdkModifierType mod, GCallback cb)
{
    GtkWidget *it = gtk_menu_item_new_with_label(label);
    if (key) gtk_widget_add_accelerator(it, "activate", acc, key, mod, GTK_ACCEL_VISIBLE);
    g_signal_connect(it, "activate", cb, NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
}

void omar_ide_menu(GtkWidget *bar, GtkWindow *w, GtkAccelGroup *acc, OmarViewFn view, OmarPathFn path, OmarOpenFn open, void (*message)(const char *))
{
    win = w; cur_view = view; cur_path = path; open_at = open; say = message;
    GtkWidget *top = gtk_menu_item_new_with_label(_("Code")), *m = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(top), m);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), top);
    add(m, acc, _("Go to definition"), GDK_KEY_F12, 0, G_CALLBACK(act_definition));
    add(m, acc, _("Go back"), GDK_KEY_Left, GDK_MOD1_MASK, G_CALLBACK(act_back));
    add(m, acc, _("Fold or unfold block"), GDK_KEY_braceleft, GDK_CONTROL_MASK | GDK_SHIFT_MASK, G_CALLBACK(act_fold));
    add(m, acc, _("Fold all"), GDK_KEY_bracketleft, GDK_CONTROL_MASK | GDK_MOD1_MASK, G_CALLBACK(act_fold_all));
    add(m, acc, _("Unfold all"), GDK_KEY_braceright, GDK_CONTROL_MASK | GDK_SHIFT_MASK, G_CALLBACK(act_unfold_all));
    add(m, acc, _("Project run command..."), 0, 0, G_CALLBACK(act_run_command));
}
