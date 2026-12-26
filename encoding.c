#include "encoding.h"
#include "core.h"
#include <string.h>
#include <uchardet.h>

const char *omar_detect_charset(const char *data, gsize len)
{
    const guchar *b = (const guchar *)data;
    if (len >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) return "UTF-16";
    /* ISO-2022 is 7-bit, so it also looks like valid UTF-8 */
    if (g_utf8_validate(data, (gssize)len, NULL) && !g_strstr_len(data, (gssize)len, "\x1b$")) return "UTF-8";
    uchardet_t ud = uchardet_new();
    const char *found = NULL;
    if (uchardet_handle_data(ud, data, len) == 0) {
        uchardet_data_end(ud);
        const char *cs = uchardet_get_charset(ud);
        if (cs && *cs && g_ascii_strcasecmp(cs, "ASCII")) found = g_intern_string(cs);
    }
    uchardet_delete(ud);
    return found ? found : "WINDOWS-1252";
}

char *omar_to_utf8(const char *data, gsize len)
{
    const char *cs = omar_detect_charset(data, len);
    if (strcmp(cs, "UTF-16") && hel_looks_binary((const guchar *)data, len)) return NULL;
    if (!strcmp(cs, "UTF-8")) return g_strndup(data, len);
    return g_convert(data, (gssize)len, "UTF-8", cs, NULL, NULL, NULL);
}
