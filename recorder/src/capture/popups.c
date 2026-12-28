#include "../../include/capture/popups.h"
#include "../../include/capture/keys_overlay.h"
#include "../../include/egl.h"

#include <string.h>

#include <X11/Xlib-xcb.h>
#include <X11/Xutil.h>

static void gsr_popups_remove_all(gsr_popups *self) {
    for(int i = 0; i < self->num_popups; ++i)
        window_texture_deinit(&self->popups[i].texture);
    self->num_popups = 0;
}

void gsr_popups_init(gsr_popups *self, gsr_egl *egl, Display *display, Window window) {
    memset(self, 0, sizeof(*self));
    self->egl = egl;
    self->display = display;
    self->window = window;
    self->client_mask = ~(unsigned long)xcb_get_setup(XGetXCBConnection(display))->resource_id_mask;
    self->dirty = true;

    XWindowAttributes attr;
    memset(&attr, 0, sizeof(attr));
    XGetWindowAttributes(display, DefaultRootWindow(display), &attr);
    self->prev_root_event_mask = attr.your_event_mask;
    XSelectInput(display, DefaultRootWindow(display), attr.your_event_mask | SubstructureNotifyMask);
}

void gsr_popups_deinit(gsr_popups *self) {
    if(!self->display)
        return;

    gsr_popups_remove_all(self);
    XSelectInput(self->display, DefaultRootWindow(self->display), self->prev_root_event_mask);
    self->display = NULL;
}

void gsr_popups_set_window(gsr_popups *self, Window window) {
    gsr_popups_remove_all(self);
    self->window = window;
    self->dirty = true;
}

void gsr_popups_on_event(gsr_popups *self, const XEvent *xev) {
    switch(xev->type) {
        case UnmapNotify: {
            for(int i = 0; i < self->num_popups; ++i) {
                if(self->popups[i].texture.window == xev->xunmap.window)
                    self->popups[i].unmapped = true;
            }
            self->dirty = true;
            break;
        }
        case MapNotify:
        case ConfigureNotify:
        case DestroyNotify:
        case ReparentNotify:
        case CirculateNotify:
            self->dirty = true;
            break;
    }
}

static bool gsr_popups_is_popup(const gsr_popups *self, Window window, const XWindowAttributes *attr) {
    if(window == self->window || attr->map_state != IsViewable || attr->class != InputOutput)
        return false;

    Window owner = None;
    if(XGetTransientForHint(self->display, window, &owner) && owner == self->window)
        return true;

    return attr->override_redirect && (window & self->client_mask) == (self->window & self->client_mask);
}

static gsr_popup* gsr_popups_find_reusable(gsr_popups *self, Window window, vec2i size) {
    for(int i = 0; i < self->num_popups; ++i) {
        gsr_popup *popup = &self->popups[i];
        if(popup->texture.window == window && popup->size.x == size.x && popup->size.y == size.y && !popup->unmapped && !popup->in_use)
            return popup;
    }
    return NULL;
}

void gsr_popups_tick(gsr_popups *self) {
    if(!self->dirty)
        return;

    self->dirty = false;
    self->damaged = true;

    XWindowAttributes window_attr;
    if(!XGetWindowAttributes(self->display, self->window, &window_attr))
        return;

    const Window root = DefaultRootWindow(self->display);
    Window child = None;
    XTranslateCoordinates(self->display, self->window, root, 0, 0, &self->window_pos.x, &self->window_pos.y, &child);

    Window root_return = None;
    Window parent = None;
    Window *children = NULL;
    unsigned int num_children = 0;
    if(!XQueryTree(self->display, root, &root_return, &parent, &children, &num_children))
        return;

    const Window keys_window = gsr_keys_overlay_find_window(self->display);
    gsr_popup new_popups[GSR_MAX_POPUPS];
    int num_new_popups = 0;
    for(unsigned int i = 0; i < num_children && num_new_popups < GSR_MAX_POPUPS; ++i) {
        XWindowAttributes attr;
        if(!XGetWindowAttributes(self->display, children[i], &attr) || !gsr_popups_is_popup(self, children[i], &attr))
            continue;

        if(children[i] == keys_window)
            attr.y = gsr_keys_overlay_onscreen_y(self->display, attr.y);

        const vec2i size = { attr.width + attr.border_width * 2, attr.height + attr.border_width * 2 };
        if(attr.x >= self->window_pos.x + window_attr.width || attr.y >= self->window_pos.y + window_attr.height
            || attr.x + size.x <= self->window_pos.x || attr.y + size.y <= self->window_pos.y)
        {
            continue;
        }

        gsr_popup popup;
        gsr_popup *reusable = gsr_popups_find_reusable(self, children[i], size);
        if(reusable) {
            popup = *reusable;
            popup.in_use = false;
            reusable->in_use = true;
        } else {
            memset(&popup, 0, sizeof(popup));
            popup.size = size;
            popup.has_alpha = attr.depth == 32;
            if(window_texture_init(&popup.texture, self->display, children[i], self->egl) != 0) {
                window_texture_deinit(&popup.texture);
                self->dirty = true;
                continue;
            }
        }
        popup.keep_unzoomed = children[i] == keys_window;
        popup.pos = (vec2i){ attr.x, attr.y };
        new_popups[num_new_popups++] = popup;
    }
    if(children)
        XFree(children);

    for(int i = 0; i < self->num_popups; ++i) {
        if(!self->popups[i].in_use)
            window_texture_deinit(&self->popups[i].texture);
    }
    memcpy(self->popups, new_popups, num_new_popups * sizeof(*new_popups));
    self->num_popups = num_new_popups;
}

void gsr_popups_draw(gsr_popups *self, gsr_color_conversion *color_conversion, vec2i target_pos, vec2i output_size, vec2i window_size, gsr_flip flip) {
    if(self->num_popups == 0 || window_size.x <= 0 || window_size.y <= 0)
        return;

    const vec2d scale = { (double)output_size.x / window_size.x, (double)output_size.y / window_size.y };
    gsr_color_conversion_begin_clip(color_conversion, target_pos, output_size);
    for(int i = 0; i < self->num_popups; ++i) {
        gsr_popup *popup = &self->popups[i];
        const vec2i pos = {
            target_pos.x + (popup->pos.x - self->window_pos.x) * scale.x,
            target_pos.y + (popup->pos.y - self->window_pos.y) * scale.y
        };
        const vec2i size = { popup->size.x * scale.x, popup->size.y * scale.y };

        gsr_zoom *zoom = color_conversion->zoom;
        if(popup->keep_unzoomed)
            color_conversion->zoom = NULL;
        color_conversion->source_premultiplied = popup->has_alpha;
        gsr_color_conversion_draw(color_conversion, window_texture_get_opengl_texture_id(&popup->texture),
            pos, size, (vec2i){0, 0}, popup->size, popup->size,
            GSR_ROT_0, flip, GSR_SOURCE_COLOR_RGB, false);
        color_conversion->zoom = zoom;
    }
    color_conversion->source_premultiplied = false;
    gsr_color_conversion_end_clip(color_conversion);
}

bool gsr_popups_is_damaged(const gsr_popups *self) {
    return self->dirty || self->damaged || self->num_popups > 0;
}

void gsr_popups_clear_damage(gsr_popups *self) {
    self->damaged = false;
}
