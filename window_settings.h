#ifndef WINDOW_SETTINGS_H
#define WINDOW_SETTINGS_H

#include "window_t.h"

typedef struct window_settings_t {
   window_t *window;
   window_t *selected;
   windowobj_t *w_bgcolour_wo;
   windowobj_t *w_bgcolourpick_wo;
   windowobj_t *w_txtcolour_wo;
   windowobj_t *w_txtcolourpick_wo;
} window_settings_t;

bool window_settings_init(window_t *window, window_t *selected);

#endif