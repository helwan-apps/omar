#include "smart.h"
#include <string.h>

/* ---------------------------------------------------------------- JSON ---- */
typedef struct { const char *p, *end; int depth; } P;

void oj_free(Oj *j)
{
    if (!j) return;
    if (j->kids) g_ptr_array_free(j->kids, TRUE);
    g_free(j->str); g_free(j->key); g_free(j);
}

static void space(P *s) { while (s->p < s->end && strchr(" \t\r\n", *s->p) && *s->p) s->p++; }

static int hex4(P *s)
{
    if (s->end - s->p < 4) return -1;
    int v = 0;
    for (int i = 0; i < 4; i++) {
        int d = g_ascii_xdigit_value(*s->p++);
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}

static char *string(P *s)
{
    if (s->p >= s->end || *s->p != '"') return NULL;
    s->p++;
    GString *o = g_string_new(NULL);
    while (s->p < s->end) {
        char c = *s->p++;
        if (c == '"') return g_string_free(o, FALSE);
        if (c != '\\') { g_string_append_c(o, c); continue; }
        if (s->p >= s->end) break;
        c = *s->p++;
        if (c == 'n') g_string_append_c(o, '\n');
        else if (c == 't') g_string_append_c(o, '\t');
        else if (c == 'r') g_string_append_c(o, '\r');
        else if (c == 'b') g_string_append_c(o, '\b');
        else if (c == 'f') g_string_append_c(o, '\f');
        else if (c == 'u') {
            int u = hex4(s);
            if (u < 0) break;
            if (u >= 0xD800 && u < 0xDC00 && s->end - s->p >= 6 && s->p[0] == '\\' && s->p[1] == 'u') {
                s->p += 2;
                int lo = hex4(s);
                if (lo < 0xDC00 || lo > 0xDFFF) break;
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
            }
            if (u) g_string_append_unichar(o, (u >= 0xD800 && u <= 0xDFFF) ? 0xFFFD : (gunichar)u);
        } else g_string_append_c(o, c);
    }
    g_string_free(o, TRUE);
    return NULL;
}

static Oj *value(P *s)
{
    space(s);
    if (s->p >= s->end || s->depth > 128) return NULL;
    Oj *j = g_new0(Oj, 1);
    char c = *s->p;
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        j->type = c == '{' ? OJ_OBJECT : OJ_ARRAY;
        j->kids = g_ptr_array_new_with_free_func((GDestroyNotify)oj_free);
        s->p++; s->depth++;
        space(s);
        if (s->p < s->end && *s->p == close) { s->p++; s->depth--; return j; }
        for (;;) {
            char *key = NULL;
            if (close == '}') {
                space(s);
                key = string(s);
                space(s);
                if (!key || s->p >= s->end || *s->p++ != ':') { g_free(key); break; }
            }
            Oj *kid = value(s);
            if (!kid) { g_free(key); break; }
            kid->key = key;
            g_ptr_array_add(j->kids, kid);
            space(s);
            if (s->p >= s->end) break;
            char n = *s->p++;
            if (n == close) { s->depth--; return j; }
            if (n != ',') break;
        }
    } else if (c == '"') {
        j->type = OJ_STRING;
        if ((j->str = string(s))) return j;
    } else if (s->end - s->p >= 4 && !strncmp(s->p, "true", 4)) { j->type = OJ_BOOL; j->num = 1; s->p += 4; return j; }
    else if (s->end - s->p >= 5 && !strncmp(s->p, "false", 5)) { j->type = OJ_BOOL; s->p += 5; return j; }
    else if (s->end - s->p >= 4 && !strncmp(s->p, "null", 4)) { s->p += 4; return j; }
    else {
        char num[64];
        int n = 0;
        while (s->p < s->end && n < 63 && *s->p && strchr("+-.eE0123456789", *s->p)) num[n++] = *s->p++;
        num[n] = 0;
        if (n) { j->type = OJ_NUMBER; j->num = g_ascii_strtod(num, NULL); return j; }
    }
    oj_free(j);
    return NULL;
}

Oj *oj_parse(const char *text, gsize len) { P s = { text, text + len, 0 }; return value(&s); }
Oj *oj_get(const Oj *j, const char *key)
{
    for (guint i = 0; j && j->type == OJ_OBJECT && i < j->kids->len; i++) {
        Oj *k = g_ptr_array_index(j->kids, i);
        if (!strcmp(k->key, key)) return k;
    }
    return NULL;
}
guint oj_len(const Oj *j) { return j && j->type == OJ_ARRAY ? j->kids->len : 0; }
Oj *oj_at(const Oj *j, guint i) { return i < oj_len(j) ? g_ptr_array_index(j->kids, i) : NULL; }
const char *oj_str(const Oj *j) { return j && j->type == OJ_STRING ? j->str : NULL; }
double oj_num(const Oj *j, double fallback) { return j && j->type == OJ_NUMBER ? j->num : fallback; }

char *oj_quote(const char *s)
{
    GString *o = g_string_new("\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { g_string_append_c(o, '\\'); g_string_append_c(o, (char)c); }
        else if (c == '\n') g_string_append(o, "\\n");
        else if (c < 0x20) g_string_append_printf(o, "\\u%04x", c);
        else g_string_append_c(o, (char)c);
    }
    g_string_append_c(o, '"');
    return g_string_free(o, FALSE);
}

char *omar_frame_take(GByteArray *buf, gsize *len)
{
    const char *d = (const char *)buf->data;
    gsize head = 0;
    for (gsize i = 0; i + 4 <= buf->len; i++)
        if (!memcmp(d + i, "\r\n\r\n", 4)) { head = i + 4; break; }
    if (!head) return NULL;
    char *h = g_ascii_strdown(d, (gssize)head);
    const char *cl = strstr(h, "content-length:");
    guint64 n = cl ? g_ascii_strtoull(cl + 15, NULL, 10) : 0;
    g_free(h);
    if (n > 64 * 1024 * 1024) n = 0;
    if (buf->len - head < n) return NULL;
    char *body = g_strndup(d + head, (gsize)n);
    *len = (gsize)n;
    g_byte_array_remove_range(buf, 0, (guint)(head + n));
    return body;
}

int omar_utf16_len(const char *p, const char *end)
{
    int n = 0;
    for (; p < end && *p; p = g_utf8_next_char(p)) n += g_utf8_get_char(p) > 0xFFFF ? 2 : 1;
    return n;
}

int omar_utf16_to_chars(const char *p, int units)
{
    int chars = 0;
    for (; units > 0 && *p && *p != '\n'; p = g_utf8_next_char(p), chars++) units -= g_utf8_get_char(p) > 0xFFFF ? 2 : 1;
    return chars;
}

/* ---------------------------------------------------------------- folding: by indentation ---- */
gboolean omar_fold_starts(int n, int line, OmarIndentFn indent, gpointer user)
{
    int base = indent(line, user);
    if (base < 0) return FALSE;
    for (int j = line + 1; j < n; j++) {
        int k = indent(j, user);
        if (k >= 0) return k > base;
    }
    return FALSE;
}

int omar_fold_end(int n, int line, OmarIndentFn indent, gpointer user)
{
    int base = indent(line, user), last = -1;
    if (base < 0) return -1;
    for (int j = line + 1; j < n; j++) {
        int k = indent(j, user);
        if (k < 0) continue;
        if (k <= base) break;
        last = j;
    }
    return last;
}

/* ---------------------------------------------------------------- projects ---- */
static gboolean has(const char *dir, const char *name)
{
    char *p = g_build_filename(dir, name, NULL);
    gboolean ok = g_file_test(p, G_FILE_TEST_EXISTS);
    g_free(p);
    return ok;
}

static char *read_in(const char *dir, const char *name)
{
    char *p = g_build_filename(dir, name, NULL), *text = NULL;
    g_file_get_contents(p, &text, NULL, NULL);
    g_free(p);
    return text;
}

static char *command_here(const char *dir)
{
    char *t = read_in(dir, ".omar-run");
    if (t) {
        char **l = g_strsplit(t, "\n", -1), *cmd = NULL;
        for (int i = 0; l[i] && !cmd; i++) {
            g_strstrip(l[i]);
            if (*l[i] && *l[i] != '#') cmd = g_strdup(l[i]);
        }
        g_strfreev(l); g_free(t);
        if (cmd) return cmd;
    }
    if (has(dir, "Cargo.toml")) return g_strdup("cargo run");
    if ((t = read_in(dir, "package.json"))) {
        Oj *j = oj_parse(t, strlen(t)), *s = oj_get(j, "scripts");
        const char *cmd = oj_get(s, "start") ? "npm start" : oj_get(s, "dev") ? "npm run dev" : NULL;
        oj_free(j); g_free(t);
        if (cmd) return g_strdup(cmd);
    }
    if (has(dir, "go.mod")) return g_strdup("go run .");
    if (has(dir, "pubspec.yaml")) return g_strdup("dart run");
    if (has(dir, "build.zig")) return g_strdup("zig build run");
    if (has(dir, "mix.exs")) return g_strdup("mix run");
    GDir *d = g_dir_open(dir, 0, NULL);
    const char *n;
    gboolean dotnet = FALSE;
    while (d && (n = g_dir_read_name(d))) if (g_str_has_suffix(n, ".csproj")) dotnet = TRUE;
    if (d) g_dir_close(d);
    if (dotnet) return g_strdup("dotnet run");
    if (has(dir, "Makefile") || has(dir, "makefile")) return g_strdup("make");
    if (has(dir, "CMakeLists.txt")) return g_strdup("cmake -B build && cmake --build build");
    return NULL;
}

/* from dir upwards, as far as the repository's top folder; never the home folder itself */
char *omar_project_command(const char *dir, char **root)
{
    char *at = g_strdup(dir);
    *root = NULL;
    for (;;) {
        char *up = g_path_get_dirname(at);
        if (!strcmp(up, at) || !strcmp(at, g_get_home_dir())) { g_free(up); break; }
        char *cmd = command_here(at);
        if (cmd) { *root = at; g_free(up); return cmd; }
        if (has(at, ".git")) { g_free(up); break; }
        g_free(at);
        at = up;
    }
    g_free(at);
    return NULL;
}

char *omar_project_root(const char *dir)
{
    static const char *marks[] = { "Cargo.toml", "go.mod", "package.json", "compile_commands.json", "pyproject.toml",
                                   "setup.py", "Makefile", "CMakeLists.txt", "pom.xml", ".git" };
    char *at = g_strdup(dir);
    for (;;) {
        char *up = g_path_get_dirname(at);
        if (!strcmp(up, at) || !strcmp(at, g_get_home_dir())) { g_free(up); break; }
        for (guint i = 0; i < G_N_ELEMENTS(marks); i++)
            if (has(at, marks[i])) { g_free(up); return at; }
        g_free(at);
        at = up;
    }
    g_free(at);
    return g_strdup(dir);
}
