/* Charset detection for files in any language (uchardet). */
#ifndef OMAR_ENCODING_H
#define OMAR_ENCODING_H
#include <glib.h>

/* The charset of these bytes. Never NULL; the caller does not free it. */
const char *omar_detect_charset(const char *data, gsize len);
/* A newly allocated UTF-8 copy, or NULL for binary data or a failed conversion. */
char *omar_to_utf8(const char *data, gsize len);

#endif
