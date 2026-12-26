/* omar: the parts that need no screen (tested by tests/unit.c) */
#ifndef HEL_CORE_H
#define HEL_CORE_H
#include <glib.h>

char    *hel_regex_escape(const char *s);
char    *hel_arabic_pattern(const char *query);   /* regex that ignores tashkeel, tatweel and alef/ya forms */
gboolean hel_parse_arg(const char *arg, char **path, int *line);   /* "file" or "file:12" */
char    *hel_toggle_comment(const char *lines, const char *prefix, gboolean *now_commented);
char    *hel_trim_trailing(const char *text);
gboolean hel_is_word_char(gunichar c);
char    *hel_cache_dir(void);                     /* ~/.cache/omar (OMAR_CACHE overrides) */
char    *hel_config_dir(void);                    /* ~/.config/omar (OMAR_CONFIG overrides) */

/* ---- developer features ---- */
int      hel_fuzzy_score(const char *query, const char *path);       /* -1: no match; higher is better */
gboolean hel_detect_indent(const char *text, gboolean *use_spaces, int *width);   /* TRUE when the file clearly decides */
char    *hel_sort_lines(const char *text, gboolean descending, gboolean ignore_case);
char    *hel_unique_lines(const char *text);                         /* drops repeated lines, keeps the first */
char    *hel_join_lines(const char *text);                           /* one line, single spaces */

typedef enum { HEL_PAIR_NONE, HEL_PAIR_INSERT, HEL_PAIR_SKIP, HEL_PAIR_WRAP } HelPair;
HelPair  hel_autopair(gunichar typed, gunichar prev, gunichar next, gboolean has_selection, gboolean code, gunichar *closing);
gboolean hel_autopair_backspace(gunichar prev, gunichar next);       /* between "(" and ")": delete both */

typedef void (*HelHitFn)(int line, int col, const char *line_text, gpointer user);
int      hel_grep(const char *content, GRegex *re, int max_hits, HelHitFn fn, gpointer user);
gboolean hel_looks_binary(const guchar *buf, gsize len);

#endif
