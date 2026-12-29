#ifndef NW_LANG_H
#define NW_LANG_H

/* Translate an English UI string to Russian (CP866) when RU layout is active.
 * Returns the original pointer when English is active or no translation exists. */
const char *nw_tr(const char *s);

#endif
