#ifndef GSR_CAPTURE_KEYS_OVERLAY_H
#define GSR_CAPTURE_KEYS_OVERLAY_H

#include "../window_texture.h"
#include "../color_conversion.h"
#include "../vec2.h"

#include <stdbool.h>
#include <X11/Xlib.h>

typedef struct {
    gsr_egl *egl;
    Display *display;
    Window claim_window;
    WindowTexture texture;
    vec2i pos;
    double last_offscreen_time;
    bool claimed;
} gsr_keys_overlay;

Window gsr_keys_overlay_find_window(Display *display);
int gsr_keys_overlay_onscreen_y(Display *display, int y);

void gsr_keys_overlay_init(gsr_keys_overlay *self, gsr_egl *egl, Display *display);
void gsr_keys_overlay_deinit(gsr_keys_overlay *self);
void gsr_keys_overlay_draw(gsr_keys_overlay *self, gsr_color_conversion *color_conversion, vec2i capture_pos, vec2i capture_size, vec2i target_pos, vec2i output_size, gsr_flip flip);

#endif
