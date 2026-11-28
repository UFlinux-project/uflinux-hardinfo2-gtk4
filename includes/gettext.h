
#ifndef __GETTEXT_H__
#define __GETTEXT_H__

#include <string.h>
#include <libintl.h>
#include <locale.h>

/* glib's <glib/gi18n.h> defines the same macros; keep this header usable
 * next to it (and next to gettext's own copy in deps/). */
#ifndef _
#define _(STRING) gettext(STRING)
#endif
#ifndef N_
#define N_(STRING) (STRING)
#endif
#ifndef C_
#define C_(CTX, STRING) g_dpgettext2(NULL, CTX, STRING)
#endif
#ifndef NC_
#define NC_(CTX, STRING) (STRING)
#endif

#endif
