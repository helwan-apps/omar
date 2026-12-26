#ifndef OMAR_FEATURES_H
#define OMAR_FEATURES_H
#include <gtksourceview/gtksource.h>

typedef GtkSourceView *(*OmarViewFn)(void);   /* view of the current tab, or NULL */
typedef char *(*OmarPathFn)(void);            /* its file (to be freed), or NULL */

GtkWidget *omar_layout(GtkWidget *notebook);  /* room for the split view and the terminal */
void omar_features_menu(GtkWidget *bar, GtkWindow *win, GtkAccelGroup *acc, OmarViewFn view, OmarPathFn path);
#endif
