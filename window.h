#ifndef WINDOW_H
#define WINDOW_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "lib/string.h"
#include "registers_t.h"
#include "window_t.h"

void window_drag(window_t *window, int x, int y, int relX, int relY);
void window_click(window_t *window, int x, int y);
void window_keypress(window_t *window, uint16_t c);
void window_keyrelease(window_t *window, uint16_t c);
void window_mousemove(window_t *window, int x, int y);
void window_mouseout(window_t *window);
bool window_rightclick(window_t *window, int x, int y);
void window_release(window_t *window, int x, int y);

void window_scroll(window_t *window);
void window_drawcharat(char c, uint16_t colour, int x, int y, int windowIndex);
void window_writestrat(char *c, uint16_t colour, int x, int y, int windowIndex);
void window_clearbuffer(window_t *window, uint16_t colour);
void window_writeuint(uint32_t num, uint16_t colour, int windowIndex);
void window_writestr(char *c, uint16_t colour, int windowIndex);
void window_writestrn(char *c, size_t size, uint16_t colour, int windowIndex);
void window_drawchar(char c, uint16_t colour, int windowIndex);
void window_writenum(int num, uint16_t colour, int windowIndex);
void window_newline(window_t* window);
windowobj_t *window_create_button(window_t *window, int x, int y, char *text, void (*func)(void *windowobj, int x, int y));
windowobj_t *window_create_text(window_t *window, int x, int y, char *text);
windowobj_t *window_create_scrollbar(window_t *window, void (*callback)(int deltaY, int offsetY));
void window_set_scrollable_height(registers_t *regs, window_t *window, int height);
void window_scroll_to(void *regs, window_t *window, int y);
void window_scroll_update(windowobj_t *scroller);

handle_t window_get_handle(process_t *owner, window_t *window);
void window_detach_inst(window_t *window);
void window_handle_close(kobj_ref_t *ref, process_t *process, bool ending);
window_t *window_from_handle(process_t *process, handle_t h, uint32_t rights);

#endif