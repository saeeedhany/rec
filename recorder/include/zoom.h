#ifndef GSR_ZOOM_H
#define GSR_ZOOM_H

#include "vec2.h"
#include <stdatomic.h>
#include <stdbool.h>

typedef struct {
    atomic_bool requested;
    double level;
    double seconds;
    double amount;
    double amount_velocity;
    vec2d center;
    vec2d center_target;
    vec2d center_velocity;
    double now;
    double last_time;
    bool has_center;
    bool moving;

    float scale;
    vec2d offset;
    vec2i area_pos;
    vec2i area_size;
} gsr_zoom;

void gsr_zoom_init(gsr_zoom *self, double level, double seconds);
void gsr_zoom_request(gsr_zoom *self, bool enabled);
void gsr_zoom_set_time(gsr_zoom *self, double now);
bool gsr_zoom_needs_pointer(gsr_zoom *self);
bool gsr_zoom_needs_frame(gsr_zoom *self);
void gsr_zoom_follow(gsr_zoom *self, vec2d pointer, vec2i area_pos, vec2i area_size);
bool gsr_zoom_is_active(const gsr_zoom *self);
vec2f gsr_zoom_apply(const gsr_zoom *self, vec2i pos);

#endif
