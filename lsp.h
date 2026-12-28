/* A small Language Server Protocol client (GIO only). */
#ifndef OMAR_LSP_H
#define OMAR_LSP_H
#include <gio/gio.h>
#include "smart.h"

typedef struct OmarLsp OmarLsp;
typedef void (*OmarLspReply)(const Oj *result, gpointer user);   /* result is NULL on failure; called once */

OmarLsp *omar_lsp_get(const char *const *argv, const char *root);   /* one per server and folder; NULL: cannot start */
void     omar_lsp_sync(OmarLsp *l, const char *uri, const char *language, const char *text);
void     omar_lsp_request(OmarLsp *l, const char *method, const char *params, OmarLspReply cb, gpointer user);
void     omar_lsp_close(const char *uri);
void     omar_lsp_shutdown(void);
typedef void (*OmarLspDiag)(const char *uri, const Oj *list);
void     omar_lsp_on_diagnostics(OmarLspDiag cb);
#endif
