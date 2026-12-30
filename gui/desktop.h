#ifndef NW_KERNEL_DESKTOP_WRAPPER_H
#define NW_KERNEL_DESKTOP_WRAPPER_H

#include "../include/nw_ui.h"
#include "../include/nw_video.h"
#include "../include/nw_lib.h"

/* Window hit-testing */
int window_top_at(int mx, int my);

/* Desktop context menu activation */
void handle_ctx_item(int item);

#endif
