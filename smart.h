/* The parts of the smart features that need no screen: JSON, LSP framing, folding, project commands. */
#ifndef OMAR_SMART_H
#define OMAR_SMART_H
#include <glib.h>

typedef enum { OJ_NULL, OJ_BOOL, OJ_NUMBER, OJ_STRING, OJ_ARRAY, OJ_OBJECT } OjType;
typedef struct Oj { OjType type; double num; char *str, *key; GPtrArray *kids; } Oj;

Oj         *oj_parse(const char *text, gsize len);              /* NULL when it is not JSON */
void        oj_free(Oj *j);
Oj         *oj_get(const Oj *j, const char *key);               /* NULL-safe */
Oj         *oj_at(const Oj *j, guint i);
guint       oj_len(const Oj *j);
const char *oj_str(const Oj *j);
double      oj_num(const Oj *j, double fallback);
char       *oj_quote(const char *s);                            /* "s" with JSON escapes */

/* takes one "Content-Length" message off the front of buf; NULL when it is not all there */
char    *omar_frame_take(GByteArray *buf, gsize *len);

/* LSP counts columns in UTF-16 units */
int      omar_utf16_len(const char *utf8, const char *end);
int      omar_utf16_to_chars(const char *line, int units);

typedef int (*OmarIndentFn)(int line, gpointer user);           /* -1: blank line */
gboolean omar_fold_starts(int n, int line, OmarIndentFn indent, gpointer user);
int      omar_fold_end(int n, int line, OmarIndentFn indent, gpointer user);   /* last line to hide, or -1 */

/* what F5 should run for a file in dir; *root gets the folder to run it in */
char    *omar_project_command(const char *dir, char **root);
char    *omar_project_root(const char *dir);

/* .editorconfig: -1 means "not set" */
typedef struct { int spaces, width, trim, final_newline; } OmarEditorConfig;
void     omar_editorconfig(const char *file, OmarEditorConfig *out);

typedef struct { int l1, c1, l2, c2; const char *text; } OmarEdit;   /* LSP positions, UTF-16 columns */
char    *omar_apply_edits(const char *text, OmarEdit *edits, guint n);   /* NULL when edits are invalid */
#endif
