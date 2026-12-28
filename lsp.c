#include "lsp.h"
#include <string.h>
#include <unistd.h>

typedef struct { OmarLspReply cb; gpointer user; } Wait;
typedef struct { int version; char *text; } Sent;

struct OmarLsp {             /* never freed: pending reads and writes may still point here */
    GSubprocess *proc;
    GOutputStream *in;
    GInputStream *out;
    GByteArray *buf;
    GQueue send, held;       /* held: until the server has answered "initialize" */
    GBytes *writing;
    GHashTable *waits, *docs;
    int next_id, starts;
    gboolean ready, dead;
};

static GHashTable *clients;
static OmarLspDiag diag_cb;
void omar_lsp_on_diagnostics(OmarLspDiag cb) { diag_cb = cb; }

static void pump(OmarLsp *l);

static void fail(OmarLsp *l)
{
    if (l->dead) return;
    l->dead = TRUE;
    GList *w = g_hash_table_get_values(l->waits);
    g_hash_table_steal_all(l->waits);
    for (GList *i = w; i; i = i->next) { Wait *x = i->data; if (x->cb) x->cb(NULL, x->user); g_free(x); }
    g_list_free(w);
}

static void wrote(GObject *src, GAsyncResult *res, gpointer user)
{
    OmarLsp *l = user;
    gboolean ok = g_output_stream_write_all_finish(G_OUTPUT_STREAM(src), res, NULL, NULL);
    g_clear_pointer(&l->writing, g_bytes_unref);
    if (!ok) fail(l); else pump(l);
}

static void pump(OmarLsp *l)
{
    if (l->writing || l->dead || g_queue_is_empty(&l->send)) return;
    l->writing = g_queue_pop_head(&l->send);
    gsize n;
    const void *d = g_bytes_get_data(l->writing, &n);
    g_output_stream_write_all_async(l->in, d, n, G_PRIORITY_DEFAULT, NULL, wrote, l);
}

static GBytes *frame(const char *json)
{
    char *m = g_strdup_printf("Content-Length: %" G_GSIZE_FORMAT "\r\n\r\n%s", strlen(json), json);
    return g_bytes_new_take(m, strlen(m));
}

static void post(OmarLsp *l, const char *json, gboolean now)
{
    g_queue_push_tail(now || l->ready ? &l->send : &l->held, frame(json));
    pump(l);
}

static void notify(OmarLsp *l, const char *method, const char *params)
{
    char *m = g_strdup_printf("{\"jsonrpc\":\"2.0\",\"method\":\"%s\",\"params\":%s}", method, params);
    post(l, m, FALSE);
    g_free(m);
}

static void request(OmarLsp *l, const char *method, const char *params, OmarLspReply cb, gpointer user, gboolean now)
{
    if (l->dead) { if (cb) cb(NULL, user); return; }
    Wait *w = g_new(Wait, 1);
    w->cb = cb; w->user = user;
    int id = ++l->next_id;
    g_hash_table_insert(l->waits, GINT_TO_POINTER(id), w);
    char *m = g_strdup_printf("{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"%s\",\"params\":%s}", id, method, params);
    post(l, m, now);
    g_free(m);
}

void omar_lsp_request(OmarLsp *l, const char *method, const char *params, OmarLspReply cb, gpointer user)
{
    request(l, method, params, cb, user, FALSE);
}

static void initialized(const Oj *result, gpointer user)
{
    OmarLsp *l = user;
    if (!result) return;
    char *m = g_strdup("{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}");
    post(l, m, TRUE);
    g_free(m);
    l->ready = TRUE;
    while (!g_queue_is_empty(&l->held)) g_queue_push_tail(&l->send, g_queue_pop_head(&l->held));
    pump(l);
}

static void incoming(OmarLsp *l, const Oj *msg)
{
    Oj *id = oj_get(msg, "id");
    const char *method = oj_str(oj_get(msg, "method"));
    if (method && !id && !strcmp(method, "textDocument/publishDiagnostics")) {
        const Oj *p = oj_get(msg, "params");
        const char *uri = oj_str(oj_get(p, "uri"));
        if (uri && diag_cb) diag_cb(uri, oj_get(p, "diagnostics"));
    } else if (method && id) {   /* the server asks us something: answer, or it may wait for ever */
        GString *r = g_string_new("null");
        if (!strcmp(method, "workspace/configuration")) {
            guint n = oj_len(oj_get(oj_get(msg, "params"), "items"));
            g_string_assign(r, "[");
            for (guint i = 0; i < n; i++) g_string_append(r, i ? ",null" : "null");
            g_string_append_c(r, ']');
        }
        char *idt = id->type == OJ_STRING ? oj_quote(id->str) : g_strdup_printf("%d", (int)id->num);
        char *m = g_strdup_printf("{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}", idt, r->str);
        post(l, m, TRUE);
        g_free(m); g_free(idt); g_string_free(r, TRUE);
    } else if (id) {
        gpointer key = GINT_TO_POINTER((int)oj_num(id, -1));
        Wait *w = g_hash_table_lookup(l->waits, key);
        if (!w) return;
        g_hash_table_steal(l->waits, key);
        if (w->cb) w->cb(oj_get(msg, "result"), w->user);
        g_free(w);
    }
}

static void got(GObject *src, GAsyncResult *res, gpointer user)
{
    OmarLsp *l = user;
    GBytes *b = g_input_stream_read_bytes_finish(G_INPUT_STREAM(src), res, NULL);
    gsize n = 0;
    const void *d = b ? g_bytes_get_data(b, &n) : NULL;
    if (!n) { if (b) g_bytes_unref(b); fail(l); return; }
    g_byte_array_append(l->buf, d, (guint)n);
    g_bytes_unref(b);
    char *body;
    gsize len;
    while ((body = omar_frame_take(l->buf, &len))) {
        Oj *j = oj_parse(body, len);
        if (j) incoming(l, j);
        oj_free(j);
        g_free(body);
    }
    g_input_stream_read_bytes_async(l->out, 65536, G_PRIORITY_DEFAULT, NULL, got, l);
}

static void sent_free(gpointer p) { Sent *s = p; g_free(s->text); g_free(s); }

OmarLsp *omar_lsp_get(const char *const *argv, const char *root)
{
    if (!clients) clients = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char *key = g_strdup_printf("%s\n%s", argv[0], root);
    OmarLsp *old = g_hash_table_lookup(clients, key);
    if (old && (!old->dead || old->starts >= 3)) { g_free(key); return old->dead ? NULL : old; }
    GSubprocessLauncher *sl = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    g_subprocess_launcher_set_cwd(sl, root);
    GSubprocess *p = g_subprocess_launcher_spawnv(sl, argv, NULL);
    g_object_unref(sl);
    if (!p) { g_free(key); return NULL; }
    OmarLsp *l = g_new0(OmarLsp, 1);
    l->proc = p;
    l->in = g_subprocess_get_stdin_pipe(p);
    l->out = g_subprocess_get_stdout_pipe(p);
    l->buf = g_byte_array_new();
    g_queue_init(&l->send);
    g_queue_init(&l->held);
    l->waits = g_hash_table_new(NULL, NULL);
    l->docs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, sent_free);
    l->starts = old ? old->starts + 1 : 1;
    g_hash_table_replace(clients, key, l);
    g_input_stream_read_bytes_async(l->out, 65536, G_PRIORITY_DEFAULT, NULL, got, l);
    char *uri = g_filename_to_uri(root, NULL, NULL), *q = oj_quote(uri ? uri : "");
    char *params = g_strdup_printf("{\"processId\":%d,\"rootUri\":%s,\"workspaceFolders\":[{\"uri\":%s,\"name\":\"project\"}],"
        "\"capabilities\":{\"textDocument\":{\"completion\":{\"completionItem\":{\"snippetSupport\":false}},\"definition\":{},\"references\":{},\"hover\":{},\"rename\":{},\"publishDiagnostics\":{}}}}",
        (int)getpid(), q, q);
    request(l, "initialize", params, initialized, l, TRUE);
    g_free(params); g_free(q); g_free(uri);
    return l;
}

/* the whole text, only when it changed since the last time */
void omar_lsp_sync(OmarLsp *l, const char *uri, const char *language, const char *text)
{
    Sent *s = g_hash_table_lookup(l->docs, uri);
    if (s && !strcmp(s->text, text)) return;
    char *u = oj_quote(uri), *t = oj_quote(text), *p;
    if (!s) {
        s = g_new0(Sent, 1);
        g_hash_table_insert(l->docs, g_strdup(uri), s);
        p = g_strdup_printf("{\"textDocument\":{\"uri\":%s,\"languageId\":\"%s\",\"version\":%d,\"text\":%s}}", u, language, ++s->version, t);
        notify(l, "textDocument/didOpen", p);
    } else {
        p = g_strdup_printf("{\"textDocument\":{\"uri\":%s,\"version\":%d},\"contentChanges\":[{\"text\":%s}]}", u, ++s->version, t);
        notify(l, "textDocument/didChange", p);
    }
    g_free(s->text);
    s->text = g_strdup(text);
    g_free(p); g_free(t); g_free(u);
}

void omar_lsp_close(const char *uri)
{
    if (!clients) return;
    GHashTableIter it;
    gpointer v;
    g_hash_table_iter_init(&it, clients);
    while (g_hash_table_iter_next(&it, NULL, &v)) {
        OmarLsp *l = v;
        if (l->dead || !g_hash_table_remove(l->docs, uri)) continue;
        char *u = oj_quote(uri), *p = g_strdup_printf("{\"textDocument\":{\"uri\":%s}}", u);
        notify(l, "textDocument/didClose", p);
        g_free(p); g_free(u);
    }
}

void omar_lsp_shutdown(void)
{
    if (!clients) return;
    GHashTableIter it;
    gpointer v;
    g_hash_table_iter_init(&it, clients);
    while (g_hash_table_iter_next(&it, NULL, &v)) g_subprocess_force_exit(((OmarLsp *)v)->proc);
}
