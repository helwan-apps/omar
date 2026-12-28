#include <stdio.h>
#include "../smart.h"
#include "../lsp.h"
#include <glib/gstdio.h>
#include <string.h>

static int checks, failed;
#define OK(c) do { checks++; if (!(c)) { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int indent_of(int line, gpointer u)
{
    const char *s = ((const char **)u)[line];
    int n = 0;
    while (s[n] == ' ') n++;
    return s[n] ? n : -1;
}

static void reply(const Oj *r, gpointer u)
{
    char **out = u;
    *out = g_strdup_printf("%d %s", (int)(oj_get(r, "ready") && oj_get(r, "ready")->num), r ? oj_str(oj_get(r, "text")) : "none");
}

static char *wait_for(OmarLsp *l)
{
    char *out = NULL;
    omar_lsp_request(l, "textDocument/definition", "{}", reply, &out);
    gint64 until = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!out && g_get_monotonic_time() < until) g_main_context_iteration(NULL, FALSE);
    return out ? out : g_strdup("timeout");
}

static void extra_checks(void)
{
    OmarEdit e[] = { { 0, 0, 0, 3, "new" }, { 1, 2, 1, 5, "new" } };
    char *r = omar_apply_edits("old\na old\n", e, 2);
    g_assert_cmpstr(r, ==, "new\na new\n");
    g_free(r);
    char *d = g_dir_make_tmp("ec-XXXXXX", NULL), *c = g_build_filename(d, ".editorconfig", NULL), *f = g_build_filename(d, "a.py", NULL);
    g_file_set_contents(c, "root = true\n[*]\ninsert_final_newline = false\n[*.{py,c}]\nindent_style = space\nindent_size = 2\n", -1, NULL);
    OmarEditorConfig ec;
    omar_editorconfig(f, &ec);
    g_assert_true(ec.spaces == 1 && ec.width == 2 && ec.final_newline == 0 && ec.trim == -1);
    remove(c); remove(d);
    g_free(c); g_free(f); g_free(d);
    g_print("editorconfig and text edit checks passed\n");
}

int main(void)
{
    extra_checks();
    const char *j = "{\"a\":[1,true,null,\"x\\n\\u0639\\ud83d\\ude00\"],\"b\":{}}";
    Oj *o = oj_parse(j, strlen(j));
    OK(o && oj_len(oj_get(o, "a")) == 4);
    OK(!strcmp(oj_str(oj_at(oj_get(o, "a"), 3)), "x\nع😀"));
    oj_free(o);
    OK(!oj_parse("{\"a\":", 5));
    OK(!oj_parse("[1,]", 4));
    char *q = oj_quote("a\"b\\c\n\x01");
    OK(!strcmp(q, "\"a\\\"b\\\\c\\n\\u0001\""));
    g_free(q);

    GByteArray *buf = g_byte_array_new();
    gsize len;
    g_byte_array_append(buf, (const guint8 *)"Content-Length: 2\r\n\r\n{", 22);
    OK(!omar_frame_take(buf, &len));
    g_byte_array_append(buf, (const guint8 *)"}", 1);
    char *body = omar_frame_take(buf, &len);
    OK(body && !strcmp(body, "{}") && buf->len == 0);
    g_free(body);
    g_byte_array_unref(buf);

    const char *s = "a😀b";
    OK(omar_utf16_len(s, s + strlen(s)) == 4);
    OK(omar_utf16_to_chars(s, 3) == 2);

    const char *code[] = { "def f():", "    a", "", "    if x:", "        b", "g()" };
    OK(omar_fold_starts(6, 0, indent_of, code));
    OK(omar_fold_end(6, 0, indent_of, code) == 4);
    OK(omar_fold_end(6, 3, indent_of, code) == 4);
    OK(!omar_fold_starts(6, 1, indent_of, code));
    OK(omar_fold_end(6, 5, indent_of, code) == -1);

    char *tmp = g_dir_make_tmp("omar-XXXXXX", NULL), *src = g_build_filename(tmp, "src", NULL), *root = NULL;
    g_mkdir(src, 0700);
    char *pkg = g_build_filename(tmp, "package.json", NULL), *run = g_build_filename(tmp, ".omar-run", NULL);
    g_file_set_contents(pkg, "{\"scripts\":{\"dev\":\"x\"}}", -1, NULL);
    char *cmd = omar_project_command(src, &root);
    OK(cmd && !strcmp(cmd, "npm run dev") && !strcmp(root, tmp));
    g_free(cmd); g_free(root);
    g_file_set_contents(run, "# mine\n./go.sh --fast\n", -1, NULL);
    cmd = omar_project_command(src, &root);
    OK(cmd && !strcmp(cmd, "./go.sh --fast"));
    g_free(cmd); g_free(root);
    g_remove(run); g_remove(pkg); g_rmdir(src); g_rmdir(tmp);

    const char *argv[] = { "python3", NULL, NULL };
    char *cwd = g_get_current_dir(), *fake = g_build_filename(cwd, "tests", "fake_lsp.py", NULL);
    argv[1] = fake;
    OmarLsp *l = omar_lsp_get(argv, cwd);
    OK(l != NULL);
    omar_lsp_sync(l, "file:///t.c", "c", "one");
    char *r = wait_for(l);
    OK(!strcmp(r, "1 one"));
    g_free(r);
    omar_lsp_sync(l, "file:///t.c", "c", "two ع");
    r = wait_for(l);
    OK(!strcmp(r, "1 two ع"));
    g_free(r);
    omar_lsp_close("file:///t.c");
    omar_lsp_shutdown();

    printf("%d smart checks, %d failed\n", checks, failed);
    return failed != 0;
}
