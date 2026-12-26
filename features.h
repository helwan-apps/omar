#ifndef OMAR_FEATURES_H
#define OMAR_FEATURES_H
#include <gtksourceview/gtksource.h>

typedef GtkSourceView *(*OmarViewFn)(void);   /* view of the current tab, or NULL */
typedef char *(*OmarPathFn)(void);            /* its file (to be freed), or NULL */

GtkWidget *omar_layout(GtkWidget *notebook);  /* room for the split view and the terminal */
void omar_features_config(GKeyFile *cfg, void (*save)(void));   /* where the terminal's font size is kept */
void omar_features_apply(gboolean dark);      /* theme and font of the terminal */
void omar_features_set_save(gboolean (*save)(void));    /* saves the current file before it runs */
void omar_features_menu(GtkWidget *bar, GtkWindow *win, GtkAccelGroup *acc, OmarViewFn view, OmarPathFn path);
#endif
