/* Go to definition and completion from a language server, code folding, the project's run command. */
#ifndef OMAR_IDE_H
#define OMAR_IDE_H
#include <gtksourceview/gtksource.h>
#include "features.h"

typedef GtkSourceView *(*OmarOpenFn)(const char *path, int line);   /* opens at a 1-based line */

void omar_ide_attach(GtkSourceView *view, GtkSourceFile *file);      /* every new tab */
void omar_ide_menu(GtkWidget *bar, GtkWindow *win, GtkAccelGroup *acc, OmarViewFn view, OmarPathFn path,
                   OmarOpenFn open, void (*say)(const char *));
#endif
