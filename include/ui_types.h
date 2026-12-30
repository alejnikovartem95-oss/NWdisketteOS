#ifndef NW_UI_TYPES_H
#define NW_UI_TYPES_H

#include <stdint.h>

enum {
    APP_NONE = 0, APP_TERMINAL, APP_NOTEPAD, APP_CALC, APP_MONITOR,
    APP_WELCOME, APP_FILES, APP_MINES, APP_DISPLAY, APP_DEVICES, APP_CLOCK,
    APP_PAINT, APP_HELP, APP_SETTINGS, APP_HEXVIEW, APP_BROWSER, APP_NWFS
};
#define MAX_WINDOWS 8
#define TITLE_H 26

typedef struct {
    int used;
    int type;
    int x, y, w, h;
    int minimized, maximized;
    int sx, sy, sw, sh;
    char title[28];
} Window;

#endif
