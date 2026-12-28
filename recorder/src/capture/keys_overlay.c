#include "../../include/capture/keys_overlay.h"
#include "../../include/utils.h"

#include <string.h>

#define KEEP_DRAWING_SECONDS 0.15

Window gsr_keys_overlay_find_window(Display *display) {
    return XGetSelectionOwner(display, XInternAtom(display, "_REC_KEYS", False));
}

int gsr_keys_overlay_onscreen_y(Display *display, int y) {
    const int height = DisplayHeight(display, DefaultScreen(display));
    return y >= height ? y - height : y;
}

static void gsr_keys_overlay_claim(gsr_keys_overlay *self, bool claim) {
    if(claim == self->claimed)
        return;

    const Atom atom = XInternAtom(self->display, "_REC_ZOOM", False);
    if(claim)
        XSetSelectionOwner(self->display, atom, self->claim_window, CurrentTime);
    else if(XGetSelectionOwner(self->display, atom) == self->claim_window)
        XSetSelectionOwner(self->display, atom, None, CurrentTime);
    XFlush(self->display);
    self->claimed = claim;
}

static void gsr_keys_overlay_release_texture(gsr_keys_overlay *self) {
    if(self->texture.window)
        window_texture_deinit(&self->texture);
    memset(&self->texture, 0, sizeof(self->texture));
}

void gsr_keys_overlay_init(gsr_keys_overlay *self, gsr_egl *egl, Display *display) {
    memset(self, 0, sizeof(*self));
    self->egl = egl;
    self->display = display;
    self->claim_window = XCreateWindow(display, DefaultRootWindow(display), -1, -1, 1, 1, 0, 0, InputOnly, CopyFromParent, 0, NULL);
}

void gsr_keys_overlay_deinit(gsr_keys_overlay *self) {
    if(!self->display)
        return;

    gsr_keys_overlay_release_texture(self);
    gsr_keys_overlay_claim(self, false);
    XDestroyWindow(self->display, self->claim_window);
    self->display = NULL;
}

static bool gsr_keys_overlay_update(gsr_keys_overlay *self) {
    const double now = clock_get_monotonic_seconds();
    const Window window = gsr_keys_overlay_find_window(self->display);
    XWindowAttributes attr;
    if(!window || !XGetWindowAttributes(self->display, window, &attr) || attr.map_state != IsViewable) {
        gsr_keys_overlay_release_texture(self);
        return false;
    }

    const int y = gsr_keys_overlay_onscreen_y(self->display, attr.y);
    if(y != attr.y)
        self->last_offscreen_time = now;
    else if(now - self->last_offscreen_time > KEEP_DRAWING_SECONDS)
        return false;

    if(self->texture.window != window || (int)self->texture.window_width != attr.width || (int)self->texture.window_height != attr.height) {
        gsr_keys_overlay_release_texture(self);
        if(window_texture_init(&self->texture, self->display, window, self->egl) != 0) {
            gsr_keys_overlay_release_texture(self);
            return false;
        }
    }

    self->pos = (vec2i){ attr.x, y };
    return true;
}

void gsr_keys_overlay_draw(gsr_keys_overlay *self, gsr_color_conversion *color_conversion, vec2i capture_pos, vec2i capture_size, vec2i target_pos, vec2i output_size, gsr_flip flip) {
    const bool zoomed = gsr_zoom_is_active(color_conversion->zoom);
    gsr_keys_overlay_claim(self, zoomed);
    if(!zoomed && clock_get_monotonic_seconds() - self->last_offscreen_time > KEEP_DRAWING_SECONDS) {
        gsr_keys_overlay_release_texture(self);
        return;
    }

    if(capture_size.x <= 0 || capture_size.y <= 0 || !gsr_keys_overlay_update(self))
        return;

    const vec2d scale = { (double)output_size.x / capture_size.x, (double)output_size.y / capture_size.y };
    const vec2i size = { self->texture.window_width, self->texture.window_height };
    const vec2i pos = {
        target_pos.x + (self->pos.x - capture_pos.x) * scale.x,
        target_pos.y + (self->pos.y - capture_pos.y) * scale.y
    };

    gsr_zoom *zoom = color_conversion->zoom;
    color_conversion->zoom = NULL;
    gsr_color_conversion_begin_clip(color_conversion, target_pos, output_size);
    gsr_color_conversion_draw(color_conversion, window_texture_get_opengl_texture_id(&self->texture),
        pos, (vec2i){ size.x * scale.x, size.y * scale.y },
        (vec2i){0, 0}, size, size,
        GSR_ROT_0, flip, GSR_SOURCE_COLOR_RGB, false);
    gsr_color_conversion_end_clip(color_conversion);
    color_conversion->zoom = zoom;
}
