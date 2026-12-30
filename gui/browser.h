#ifndef NW_BROWSER_H
#define NW_BROWSER_H

#include "apps.h"

void browser_open(void);
void draw_browser(const Window *w);
void handle_browser_click(Window *w, int mx, int my);
void handle_browser_wheel(Window *w, int delta);
int  handle_browser_key(int key, char ch);

#endif
