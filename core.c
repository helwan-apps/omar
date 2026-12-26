#include "core.h"

#include <stdlib.h>
#include <string.h>

#define DIACRITICS "[\\x{064B}-\\x{065F}\\x{0670}\\x{0640}]*"

char *hel_regex_escape(const char *s)
{
    GString *o = g_string_new(NULL);
    for (const char *p = s; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (c < 128 && strchr("\\^$.|?*+()[]{}", (int)c)) g_string_append_c(o, '\\');
        g_string_append_unichar(o, c);
    }
    return g_string_free(o, FALSE);
}

static gboolean is_diacritic(gunichar c) { return (c >= 0x064B && c <= 0x065F) || c == 0x0670 || c == 0x0640; }
static gboolean is_arabic_letter(gunichar c) { return c >= 0x0621 && c <= 0x064A; }

char *hel_arabic_pattern(const char *query)
{
    GString *o = g_string_new(NULL);
    for (const char *p = query; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (is_diacritic(c)) continue;
        if (c == 0x0627 || c == 0x0623 || c == 0x0625 || c == 0x0622 || c == 0x0671)
            g_string_append(o, "[\xD8\xA7\xD8\xA3\xD8\xA5\xD8\xA2\xD9\xB1]");        /* ا أ إ آ ٱ */
        else if (c == 0x064A || c == 0x0649)
            g_string_append(o, "[\xD9\x8A\xD9\x89]");                                 /* ي ى */
        else {
            char buf[8] = { 0 };
            g_unichar_to_utf8(c, buf);
            char *esc = hel_regex_escape(buf);
            g_string_append(o, esc);
            g_free(esc);
        }
        if (is_arabic_letter(c)) g_string_append(o, DIACRITICS);
    }
    return g_string_free(o, FALSE);
}

gboolean hel_parse_arg(const char *arg, char **path, int *line)
{
    *line = 0;
    *path = g_strdup(arg);
    if (g_file_test(arg, G_FILE_TEST_EXISTS)) return TRUE;
    const char *colon = strrchr(arg, ':');
    if (!colon || colon == arg || !colon[1]) return TRUE;
    for (const char *q = colon + 1; *q; q++) if (*q < '0' || *q > '9') return TRUE;
    int n = atoi(colon + 1);
    if (n <= 0) return TRUE;
    g_free(*path);
    *path = g_strndup(arg, (gsize)(colon - arg));
    *line = n;
    return TRUE;
}

static size_t indent_len(const char *l, size_t n)
{
    size_t i = 0;
    while (i < n && (l[i] == ' ' || l[i] == '\t')) i++;
    return i;
}

char *hel_toggle_comment(const char *lines, const char *prefix, gboolean *now_commented)
{
    size_t plen = strlen(prefix);
    gchar **v = g_strsplit(lines, "\n", -1);
    int n = (int)g_strv_length(v);
    gboolean any = FALSE, all_commented = TRUE;
    size_t min_indent = (size_t)-1;
    for (int i = 0; i < n; i++) {
        size_t len = strlen(v[i]), ind = indent_len(v[i], len);
        if (ind == len || (len && v[i][len - 1] == '\r' && ind == len - 1)) continue;   /* blank */
        any = TRUE;
        if (ind < min_indent) min_indent = ind;
        if (strncmp(v[i] + ind, prefix, plen) != 0) all_commented = FALSE;
    }
    gboolean comment = !(any && all_commented);
    GString *o = g_string_new(NULL);
    for (int i = 0; i < n; i++) {
        size_t len = strlen(v[i]), ind = indent_len(v[i], len);
        gboolean blank = ind == len || (len && v[i][len - 1] == '\r' && ind == len - 1);
        if (blank) g_string_append(o, v[i]);
        else if (comment) {
            g_string_append_len(o, v[i], (gssize)min_indent);
            g_string_append(o, prefix);
            g_string_append_c(o, ' ');
            g_string_append(o, v[i] + min_indent);
        } else {
            g_string_append_len(o, v[i], (gssize)ind);
            const char *rest = v[i] + ind + plen;
            if (*rest == ' ') rest++;
            g_string_append(o, rest);
        }
        if (i + 1 < n) g_string_append_c(o, '\n');
    }
    g_strfreev(v);
    if (now_commented) *now_commented = comment;
    return g_string_free(o, FALSE);
}

char *hel_trim_trailing(const char *text)
{
    GString *o = g_string_new(NULL);
    const char *p = text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        gboolean cr = len && p[len - 1] == '\r';
        size_t end = cr ? len - 1 : len;
        while (end > 0 && (p[end - 1] == ' ' || p[end - 1] == '\t')) end--;
        g_string_append_len(o, p, (gssize)end);
        if (cr) g_string_append_c(o, '\r');
        if (nl) g_string_append_c(o, '\n');
        p = nl ? nl + 1 : p + len;
    }
    return g_string_free(o, FALSE);
}

gboolean hel_is_word_char(gunichar c)
{
    /* marks: vowel signs of Hindi, Thai, ... ; 200C/200D: joiners inside Persian and Indic words */
    return c == '_' || g_unichar_isalnum(c) || g_unichar_ismark(c) || c == 0x200C || c == 0x200D;
}

char *hel_cache_dir(void)
{
    const char *o = g_getenv("OMAR_CACHE");
    return o && *o ? g_strdup(o) : g_build_filename(g_get_user_cache_dir(), "omar", NULL);
}

char *hel_config_dir(void)
{
    const char *o = g_getenv("OMAR_CONFIG");
    return o && *o ? g_strdup(o) : g_build_filename(g_get_user_config_dir(), "omar", NULL);
}


/* ------------------------------------------------------------------ fuzzy file names ---- */

static gboolean boundary(const char *p, const char *start)
{
    if (p == start) return TRUE;
    char c = p[-1];
    return c == '/' || c == '_' || c == '-' || c == '.' || c == ' ';
}

int hel_fuzzy_score(const char *query, const char *path)
{
    if (!query || !*query) return 0;
    char *q = g_utf8_casefold(query, -1), *t = g_utf8_casefold(path, -1);
    const char *base = strrchr(t, '/');
    base = base ? base + 1 : t;
    int score = 0, prev_pos = -2, pos = 0;
    gboolean in_base = TRUE;
    const char *tp = t;
    for (const char *qp = q; *qp; qp = g_utf8_next_char(qp)) {
        gunichar qc = g_utf8_get_char(qp);
        gboolean found = FALSE;
        while (*tp) {
            gunichar tc = g_utf8_get_char(tp);
            const char *here = tp;
            tp = g_utf8_next_char(tp);
            if (tc == qc) {
                score += 10;
                if (pos == prev_pos + 1) score += 15;
                if (boundary(here, t)) score += 20;
                if (here < base) in_base = FALSE;
                prev_pos = pos;
                pos++;
                found = TRUE;
                break;
            }
            pos++;
        }
        if (!found) { g_free(q); g_free(t); return -1; }
    }
    if (in_base) score += 50;                       /* everything matched inside the file name */
    score -= (int)(strlen(t) / 4);                  /* of two equal matches the shorter path wins */
    char *bq = g_utf8_casefold(query, -1);
    if (strstr(base, bq)) score += 40;              /* the file name contains the query as typed */
    g_free(bq);
    g_free(q);
    g_free(t);
    return score < 0 ? 0 : score;
}

/* ------------------------------------------------------------------ indentation ---- */

gboolean hel_detect_indent(const char *text, gboolean *use_spaces, int *width)
{
    int tabs = 0, spaces = 0, hist[17] = { 0 }, prev = 0, lines = 0;
    const char *p = text;
    while (*p && lines < 600) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        lines++;
        if (len == 0 || (len == 1 && p[0] == '\r')) { p = nl ? nl + 1 : p + len; continue; }
        if (p[0] == '\t') { tabs++; prev = 0; }
        else if (p[0] == ' ') {
            int n = 0;
            while ((size_t)n < len && p[n] == ' ') n++;
            if ((size_t)n < len && n >= 2) {          /* an indented line, not just trailing spaces */
                spaces++;
                int d = abs(n - prev);
                if (d >= 2 && d <= 16) hist[d]++;
                prev = n;
            }
        } else prev = 0;
        p = nl ? nl + 1 : p + len;
    }
    if (tabs + spaces < 3) return FALSE;
    if (tabs > spaces * 2) { *use_spaces = FALSE; return TRUE; }
    if (spaces > tabs * 2) {
        int best = 4, bc = 0;
        static const int order[] = { 4, 2, 8, 3 };
        for (int i = 0; i < 4; i++) if (hist[order[i]] > bc) { bc = hist[order[i]]; best = order[i]; }
        *use_spaces = TRUE;
        *width = best;
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------------ line tools ---- */

static gchar **split_lines(const char *text, gboolean *trailing)
{
    size_t n = strlen(text);
    *trailing = n > 0 && text[n - 1] == '\n';
    char *copy = g_strndup(text, *trailing ? n - 1 : n);
    gchar **v = g_strsplit(copy, "\n", -1);
    g_free(copy);
    return v;
}

static char *join_lines_out(gchar **v, int n, gboolean trailing)
{
    GString *o = g_string_new(NULL);
    for (int i = 0; i < n; i++) { if (i) g_string_append_c(o, '\n'); g_string_append(o, v[i]); }
    if (trailing) g_string_append_c(o, '\n');
    return g_string_free(o, FALSE);
}

static gboolean g_desc, g_icase;
static int line_cmp(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int r;
    if (g_icase) {
        char *fx = g_utf8_casefold(x, -1), *fy = g_utf8_casefold(y, -1);
        r = strcmp(fx, fy);
        g_free(fx);
        g_free(fy);
    } else r = strcmp(x, y);
    return g_desc ? -r : r;
}

char *hel_sort_lines(const char *text, gboolean descending, gboolean ignore_case)
{
    gboolean trailing;
    gchar **v = split_lines(text, &trailing);
    int n = (int)g_strv_length(v);
    g_desc = descending;
    g_icase = ignore_case;
    qsort(v, (size_t)n, sizeof(char *), line_cmp);
    char *out = join_lines_out(v, n, trailing);
    g_strfreev(v);
    return out;
}

char *hel_unique_lines(const char *text)
{
    gboolean trailing;
    gchar **v = split_lines(text, &trailing);
    GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
    GPtrArray *keep = g_ptr_array_new();
    for (int i = 0; v[i]; i++) {
        if (g_hash_table_contains(seen, v[i])) continue;
        g_hash_table_add(seen, v[i]);
        g_ptr_array_add(keep, v[i]);
    }
    char *out = join_lines_out((gchar **)keep->pdata, (int)keep->len, trailing);
    g_ptr_array_free(keep, TRUE);
    g_hash_table_destroy(seen);
    g_strfreev(v);
    return out;
}

char *hel_join_lines(const char *text)
{
    gboolean trailing;
    gchar **v = split_lines(text, &trailing);
    GString *o = g_string_new(NULL);
    for (int i = 0; v[i]; i++) {
        char *s = g_strstrip(v[i]);
        if (!*s) continue;
        if (o->len) g_string_append_c(o, ' ');
        g_string_append(o, s);
    }
    if (trailing) g_string_append_c(o, '\n');
    g_strfreev(v);
    return g_string_free(o, FALSE);
}

/* ------------------------------------------------------------------ brackets and quotes ---- */

static gunichar closer_of(gunichar c) { return c == '(' ? ')' : c == '[' ? ']' : c == '{' ? '}' : 0; }
static gboolean is_quote(gunichar c) { return c == '"' || c == '\'' || c == '`'; }
static gboolean closes_ok(gunichar next) { return next == 0 || g_unichar_isspace(next) || next == ')' || next == ']' || next == '}' || next == ',' || next == ';' || next == ':' || next == '>'; }

HelPair hel_autopair(gunichar typed, gunichar prev, gunichar next, gboolean has_selection, gboolean code, gunichar *closing)
{
    gunichar cl = closer_of(typed);
    if (!cl && is_quote(typed)) cl = typed;
    if (has_selection) { if (cl && (code || !is_quote(typed))) { *closing = cl; return HEL_PAIR_WRAP; } return HEL_PAIR_NONE; }
    if ((typed == ')' || typed == ']' || typed == '}' || is_quote(typed)) && next == typed) return HEL_PAIR_SKIP;
    if (!cl) return HEL_PAIR_NONE;
    if (is_quote(typed)) {
        if (!code) return HEL_PAIR_NONE;                                   /* apostrophes in prose */
        if (hel_is_word_char(prev) || prev == typed || prev == '\\') return HEL_PAIR_NONE;
    }
    if (!closes_ok(next)) return HEL_PAIR_NONE;
    *closing = cl;
    return HEL_PAIR_INSERT;
}

gboolean hel_autopair_backspace(gunichar prev, gunichar next)
{
    gunichar cl = closer_of(prev);
    if (!cl && is_quote(prev)) cl = prev;
    return cl && next == cl;
}

/* ------------------------------------------------------------------ search in files ---- */

gboolean hel_looks_binary(const guchar *buf, gsize len)
{
    if (len > 4096) len = 4096;
    return len && memchr(buf, 0, len) != NULL;
}

int hel_grep(const char *content, GRegex *re, int max_hits, HelHitFn fn, gpointer user)
{
    int hits = 0, line = 0;
    const char *p = content;
    while (*p && hits < max_hits) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        line++;
        char *l = g_strndup(p, len);
        if (len && l[len - 1] == '\r') l[len - 1] = 0;
        GMatchInfo *mi = NULL;
        if (g_regex_match(re, l, 0, &mi)) {
            int s = 0, e = 0;
            g_match_info_fetch_pos(mi, 0, &s, &e);
            fn(line, s, l, user);
            hits++;
        }
        g_match_info_free(mi);
        g_free(l);
        p = nl ? nl + 1 : p + len;
    }
    return hits;
}
