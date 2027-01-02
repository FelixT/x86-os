#ifndef API_WM_H
#define API_WM_H

#define WM_SETTING_STR_LEN 256

typedef enum {
   SETTING_WIN_BGCOLOUR,
   SETTING_WIN_TXTCOLOUR,
   SETTING_DESKTOP_ENABLED,
   SETTING_DESKTOP_BGIMG_ENABLED,
   SETTING_DESKTOP_BGIMG_PATH, // str
   SETTING_WIN_TITLEBARCOLOUR,
   SETTING_THEME_TYPE,
   SETTING_WIN_TITLEBARCOLOUR2,
   SETTING_SYS_FONT_PATH, // str
   SETTING_BGCOLOUR,
   SETTING_SYS_FONT_PADDING,
   SETTING_THEME_GRADIENTSTYLE,
   SETTING_MOUSE_SPEED,
   SETTING_MOUSE_WRAP
} api_setting_t;

typedef enum { // callback args:
   WM_KEYPRESS, // uint16_t c, int w
   WM_KEYRELEASE, // uint16_t c, int w
   WM_CHECKCMD, // char *buffer
   WM_CLICK, // int x, int y, int w
   WM_MOUSERELEASE, // int x, int y, int w
   WM_DRAW, // (use NULL to disable default terminal draw)
   WM_RESIZE, // uint16_t *framebuffer, int width, int height, int w - width not including scrollbar if shown
   WM_DRAG, // int x, int y, int w
   WM_HOVER, // int x, int y, int w
   WM_CLOSE, // int w
   WM_RIGHTCLICK, // int x, int y, int w
   WM_MOUSEOUT, // int w
} wm_action_t;

#define KEY_BACKSPACE 0x08
#define KEY_ESCAPE 0x1B
#define KEY_RETURN 0x0D
#define KEY_CONTROL 0x80
#define KEY_SHIFT 0x81
#define KEY_UPARROW 0x100
#define KEY_DOWNARROW 0x101
#define KEY_LEFTARROW 0x102
#define KEY_RIGHTARROW 0x103

typedef enum {
   W_SETTING_BGCOLOUR,
   W_SETTING_TXTCOLOUR
} w_setting_t;

#endif