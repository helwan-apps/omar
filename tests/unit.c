#include "../core.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

static int fails, total;
#define CHECK(c) do { total++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) do { total++; char *_a = (a); if (strcmp(_a, (b))) { fails++; printf("FAIL %s:%d got [%s] want [%s]\n", __FILE__, __LINE__, _a, (b)); } g_free(_a); } while (0)

static gboolean match(const char *query, const char *text)
{
    char *pat = hel_arabic_pattern(query);
    GRegex *re = g_regex_new(pat, 0, 0, NULL);
    gboolean ok = re && g_regex_match(re, text, 0, NULL);
    if (re) g_regex_unref(re);
    g_free(pat);
    return ok;
}

static void test_arabic(void)
{
    CHECK(match("\xD9\x83\xD8\xAA\xD8\xA7\xD8\xA8", "\xD9\x83\xD9\x90\xD8\xAA\xD9\x8E\xD8\xA7\xD8\xA8\xD9\x8C"));   /* كتاب finds كِتَابٌ */
    CHECK(match("\xD9\x83\xD9\x90\xD8\xAA\xD9\x8E\xD8\xA7\xD8\xA8", "\xD9\x83\xD8\xAA\xD8\xA7\xD8\xA8"));          /* and the other way round */
    CHECK(match("\xD8\xA7\xD9\x85\xD9\x8A\xD9\x86", "\xD8\xA3\xD9\x85\xD9\x8A\xD9\x86"));          /* امين finds أمين (alef forms) */
    CHECK(match("\xD9\x85\xD8\xB5\xD8\xB7\xD9\x81\xD9\x89", "\xD9\x85\xD8\xB5\xD8\xB7\xD9\x81\xD9\x8A"));          /* ى finds ي */
    CHECK(match("\xD9\x83\xD9\x80\xD9\x80\xD8\xAA", "\xD9\x83\xD8\xAA"));                                              /* tatweel is ignored */
    CHECK(!match("\xD9\x83\xD8\xAA\xD8\xA8", "\xD9\x83\xD8\xAA\xD8\xA7\xD8\xA8"));                                    /* but letters still count */
    CHECK(match("a.b", "xa.by"));
    CHECK(!match("a.b", "axb"));                                                                                       /* a dot stays a dot */
    CHECK(match("(1+1)", "= (1+1) ="));                                                                                /* regex characters are escaped */
    char *e = hel_regex_escape("a.b*c[1]");
    STREQ(e, "a\\.b\\*c\\[1\\]");
}

static void test_args(void)
{
    char *p; int l;
    hel_parse_arg("/etc/fstab", &p, &l);              STREQ(p, "/etc/fstab"); CHECK(l == 0);
    hel_parse_arg("/nonexistent/file.c:42", &p, &l);  STREQ(p, "/nonexistent/file.c"); CHECK(l == 42);
    hel_parse_arg("/nonexistent/file.c:", &p, &l);    STREQ(p, "/nonexistent/file.c:"); CHECK(l == 0);
    hel_parse_arg("/nonexistent/a:b", &p, &l);        STREQ(p, "/nonexistent/a:b"); CHECK(l == 0);
    hel_parse_arg("/nonexistent/a:0", &p, &l);        STREQ(p, "/nonexistent/a:0"); CHECK(l == 0);
    hel_parse_arg(":5", &p, &l);                      STREQ(p, ":5"); CHECK(l == 0);
    char tmpl[] = "/tmp/hel-unit-XXXXXX";
    int fd = g_mkstemp(tmpl);
    char *odd = g_strdup_printf("%s:7", tmpl);
    FILE *f = fopen(odd, "w"); if (f) fclose(f);
    hel_parse_arg(odd, &p, &l);                        STREQ(p, odd); CHECK(l == 0);   /* a file really named x:7 wins */
    g_remove(odd); g_remove(tmpl); g_free(odd); (void)fd;
}

static void test_comment(void)
{
    gboolean c;
    char *r = hel_toggle_comment("int a;\n  int b;\n", "//", &c);
    CHECK(c);
    STREQ(r, "// int a;\n//   int b;\n");
    r = hel_toggle_comment("// int a;\n//   int b;\n", "//", &c);
    CHECK(!c);
    STREQ(r, "int a;\n  int b;\n");
    r = hel_toggle_comment("  a\n\n  b", "#", &c);                 /* blank lines are left alone, indent is shared */
    CHECK(c);
    STREQ(r, "  # a\n\n  # b");
    r = hel_toggle_comment("# a\nb\n", "#", &c);                   /* a mix comments everything */
    CHECK(c);
    STREQ(r, "# # a\n# b\n");
    r = hel_toggle_comment("\n\n", "#", &c);                       /* nothing to comment */
    CHECK(c);
    STREQ(r, "\n\n");
    r = hel_toggle_comment("#x\r\n#y\r\n", "#", &c);
    CHECK(!c);
    STREQ(r, "x\r\ny\r\n");
}

static void test_trim(void)
{
    STREQ(hel_trim_trailing("a  \nb\t\n\nc "), "a\nb\n\nc");
    STREQ(hel_trim_trailing("a  \r\nb \r\n"), "a\r\nb\r\n");
    STREQ(hel_trim_trailing(""), "");
    STREQ(hel_trim_trailing("  lead stays  \n"), "  lead stays\n");
}

static void test_locale(void)
{
    CHECK(hel_is_word_char(0x093F));   /* Devanagari vowel sign */
    CHECK(hel_is_word_char(0x0E31));   /* Thai vowel */
    CHECK(hel_is_word_char(0x200C));   /* zero width non-joiner */
    CHECK(hel_is_word_char(0x4E2D));   /* CJK */
    CHECK(!hel_is_word_char(' '));
    CHECK(!hel_is_word_char(0x3002));  /* ideographic full stop */
}

static void test_fuzzy(void)
{
    CHECK(hel_fuzzy_score("main", "src/main.c") > hel_fuzzy_score("main", "src/domain_model.c"));
    CHECK(hel_fuzzy_score("main", "src/main.c") > hel_fuzzy_score("main", "main_notes/readme.txt"));   /* the file name beats a folder name */
    CHECK(hel_fuzzy_score("mc", "src/main.c") >= 0);
    CHECK(hel_fuzzy_score("xyz", "src/main.c") == -1);
    CHECK(hel_fuzzy_score("MAIN", "src/main.c") >= 0);                                              /* case does not matter */
    CHECK(hel_fuzzy_score("", "anything") == 0);
    CHECK(hel_fuzzy_score("main.c", "src/main.c") > hel_fuzzy_score("main.c", "src/main.cpp.bak"));
    CHECK(hel_fuzzy_score("\xD9\x85\xD9\x84\xD9\x81", "docs/\xD9\x85\xD9\x84\xD9\x81.txt") >= 0);      /* Arabic names */
}

static void test_indent(void)
{
    gboolean sp = FALSE; int w = 0;
    CHECK(hel_detect_indent("def f():\n    x = 1\n    if x:\n        y = 2\n", &sp, &w) && sp && w == 4);
    CHECK(hel_detect_indent("function f() {\n  a();\n  if (b) {\n    c();\n  }\n}\n", &sp, &w) && sp && w == 2);
    CHECK(hel_detect_indent("all:\n\tgcc a.c\n\tgcc b.c\n\techo done\n", &sp, &w) && !sp);
    CHECK(!hel_detect_indent("", &sp, &w));
    CHECK(!hel_detect_indent("one line\nanother\n", &sp, &w));
    CHECK(!hel_detect_indent("x\n    a\n\tb\n", &sp, &w));                                          /* too little, and mixed */
    w = 0; CHECK(hel_detect_indent("a\n        b\n        c\n        d\n", &sp, &w) && sp && w == 8);
}

static void test_lines(void)
{
    STREQ(hel_sort_lines("b\na\nC\n", FALSE, FALSE), "C\na\nb\n");
    STREQ(hel_sort_lines("b\na\nC\n", FALSE, TRUE), "a\nb\nC\n");
    STREQ(hel_sort_lines("b\na\nC\n", TRUE, TRUE), "C\nb\na\n");
    STREQ(hel_sort_lines("b\na", FALSE, FALSE), "a\nb");
    STREQ(hel_unique_lines("a\nb\na\nc\nb\n"), "a\nb\nc\n");
    STREQ(hel_unique_lines("x"), "x");
    STREQ(hel_join_lines("a\n  b\n\n c  \n"), "a b c\n");
    STREQ(hel_join_lines("only"), "only");
}

static void test_pair(void)
{
    gunichar c = 0;
    CHECK(hel_autopair('(', 'x', 0, FALSE, TRUE, &c) == HEL_PAIR_INSERT && c == ')');
    CHECK(hel_autopair('{', ' ', '\n', FALSE, TRUE, &c) == HEL_PAIR_INSERT && c == '}');
    CHECK(hel_autopair('(', ' ', 'a', FALSE, TRUE, &c) == HEL_PAIR_NONE);                          /* in front of a word: no pair */
    CHECK(hel_autopair(')', 'x', ')', FALSE, TRUE, &c) == HEL_PAIR_SKIP);                          /* typing over the closer */
    CHECK(hel_autopair('"', ' ', 0, FALSE, TRUE, &c) == HEL_PAIR_INSERT && c == '"');
    CHECK(hel_autopair('"', 'a', 0, FALSE, TRUE, &c) == HEL_PAIR_NONE);                            /* after a letter: closing quote */
    CHECK(hel_autopair('\'', ' ', 0, FALSE, FALSE, &c) == HEL_PAIR_NONE);                          /* prose: apostrophes stay single */
    CHECK(hel_autopair('"', 'x', '"', FALSE, TRUE, &c) == HEL_PAIR_SKIP);
    CHECK(hel_autopair('(', ' ', 0, TRUE, TRUE, &c) == HEL_PAIR_WRAP && c == ')');                 /* a selection is wrapped */
    CHECK(hel_autopair('a', ' ', 0, FALSE, TRUE, &c) == HEL_PAIR_NONE);
    CHECK(hel_autopair('(', ' ', 0, TRUE, FALSE, &c) == HEL_PAIR_WRAP);
    CHECK(hel_autopair('\'', ' ', 0, TRUE, FALSE, &c) == HEL_PAIR_NONE);
    CHECK(hel_autopair_backspace('(', ')'));
    CHECK(hel_autopair_backspace('"', '"'));
    CHECK(!hel_autopair_backspace('(', ']'));
    CHECK(!hel_autopair_backspace('a', ')'));
}

typedef struct { int n; int lines[8]; int cols[8]; } Hits;
static void on_hit(int line, int col, const char *t, gpointer u) { Hits *h = u; (void)t; if (h->n < 8) { h->lines[h->n] = line; h->cols[h->n] = col; } h->n++; }

static void test_grep(void)
{
    Hits h = { 0 };
    GRegex *re = g_regex_new("foo", 0, 0, NULL);
    CHECK(hel_grep("a\nfoo\nbar foo\r\nfoo foo\n", re, 100, on_hit, &h) == 3);
    CHECK(h.lines[0] == 2 && h.lines[1] == 3 && h.lines[2] == 4 && h.cols[1] == 4);
    h.n = 0;
    CHECK(hel_grep("foo\nfoo\nfoo\n", re, 2, on_hit, &h) == 2);                                   /* stops at the limit */
    g_regex_unref(re);
    char *pat = hel_arabic_pattern("\xD9\x83\xD8\xAA\xD8\xA7\xD8\xA8");
    re = g_regex_new(pat, 0, 0, NULL);
    h.n = 0;
    CHECK(hel_grep("x\n\xD9\x83\xD9\x90\xD8\xAA\xD9\x8E\xD8\xA7\xD8\xA8\xD9\x8C\n", re, 10, on_hit, &h) == 1 && h.lines[0] == 2);
    g_regex_unref(re);
    g_free(pat);
    CHECK(hel_looks_binary((const guchar *)"ab\0cd", 5));
    CHECK(!hel_looks_binary((const guchar *)"plain text", 10));
    CHECK(!hel_looks_binary((const guchar *)"", 0));
}

int main(void)
{
    test_arabic();
    test_args();
    test_comment();
    test_trim();
    test_locale();
    test_fuzzy();
    test_indent();
    test_lines();
    test_pair();
    test_grep();
    printf("%d checks, %d failed\n", total, fails);
    return fails ? 1 : 0;
}
