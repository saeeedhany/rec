#include "../../include/capture/keys_overlay.h"
#include "../../include/utils.h"

#include <string.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>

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

static int gsr_keys_overlay_init_copy(gsr_keys_overlay *self, Window window) {
    WindowTexture *texture = &self->texture;
    Window root;
    int x, y;
    unsigned int depth;
    texture->display = self->display;
    texture->window = window;
    texture->egl = self->egl;
    XCompositeRedirectWindow(self->display, window, CompositeRedirectAutomatic);
    texture->redirected = 1;
    if(!XGetGeometry(self->display, window, &root, &x, &y, &texture->window_width, &texture->window_height, &texture->window_border, &depth))
        return -1;

    texture->pixmap = XCompositeNameWindowPixmap(self->display, window);
    texture->texture_id = gl_create_texture(self->egl, texture->window_width, texture->window_height, depth == 32 ? GL_RGBA8 : GL_RGB8, GL_RGBA, GL_LINEAR);
    return texture->pixmap && texture->texture_id ? 0 : -1;
}

static bool gsr_keys_overlay_copy(gsr_keys_overlay *self) {
    const WindowTexture *texture = &self->texture;
    XImage *image = XGetImage(self->display, texture->pixmap, 0, 0, texture->window_width, texture->window_height, AllPlanes, ZPixmap);
    if(!image)
        return false;

    const bool supported = image->bits_per_pixel == 32 && image->bytes_per_line == image->width * 4;
    if(supported) {
        self->egl->glBindTexture(GL_TEXTURE_2D, texture->texture_id);
        self->egl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image->width, image->height, GL_RGBA, GL_UNSIGNED_BYTE, image->data);
        self->egl->glBindTexture(GL_TEXTURE_2D, 0);
    }
    XDestroyImage(image);
    return supported;
}

static bool gsr_keys_overlay_update(gsr_keys_overlay *self) {
    const bool copy = self->egl->context_type == GSR_GL_CONTEXT_TYPE_GLX;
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
        const int result = copy ? gsr_keys_overlay_init_copy(self, window) : window_texture_init(&self->texture, self->display, window, self->egl);
        if(result != 0) {
            gsr_keys_overlay_release_texture(self);
            return false;
        }
    }

    if(copy && !gsr_keys_overlay_copy(self))
        return false;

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
        GSR_ROT_0, flip, self->egl->context_type == GSR_GL_CONTEXT_TYPE_GLX ? GSR_SOURCE_COLOR_BGR : GSR_SOURCE_COLOR_RGB, false);
    gsr_color_conversion_end_clip(color_conversion);
    color_conversion->zoom = zoom;
}
