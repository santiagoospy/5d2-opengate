#ifndef _opengate_h_
#define _opengate_h_

/* custom menu screen (CONFIG_OPENGATE_UI), called by menu.c */
void og_ui_draw(void);
int og_ui_key(int button_code);

enum
{
    OG_UI_IGNORED,      /* let Canon handle the event */
    OG_UI_HANDLED,      /* consumed, redraw */
    OG_UI_CLOSE,        /* close the screen */
    OG_UI_CLOSE_PASS,   /* close and let Canon handle the event too */
};

#endif
