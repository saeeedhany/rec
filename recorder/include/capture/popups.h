#ifndef GSR_CAPTURE_POPUPS_H
#define GSR_CAPTURE_POPUPS_H

#include "../window_texture.h"
#include "../color_conversion.h"
#include "../vec2.h"

#include <stdbool.h>
#include <X11/Xlib.h>

#define GSR_MAX_POPUPS 32

typedef struct {
    WindowTexture texture;
    vec2i pos;
    vec2i size;
    bool has_alpha;
    bool keep_unzoomed;
    bool unmapped;
    bool in_use;
} gsr_popup;

typedef struct {
    gsr_egl *egl;
    Display *display;
    Window window;
    vec2i window_pos;
    unsigned long client_mask;
    long prev_root_event_mask;
    gsr_popup popups[GSR_MAX_POPUPS];
    int num_popups;
    bool dirty;
    bool damaged;
} gsr_popups;

void gsr_popups_init(gsr_popups *self, gsr_egl *egl, Display *display, Window window);
void gsr_popups_deinit(gsr_popups *self);
void gsr_popups_set_window(gsr_popups *self, Window window);
void gsr_popups_on_event(gsr_popups *self, const XEvent *xev);
void gsr_popups_tick(gsr_popups *self);
void gsr_popups_draw(gsr_popups *self, gsr_color_conversion *color_conversion, vec2i target_pos, vec2i output_size, vec2i window_size, gsr_flip flip);
bool gsr_popups_is_damaged(const gsr_popups *self);
void gsr_popups_clear_damage(gsr_popups *self);

#endif
