#include "../include/zoom.h"
#include <math.h>
#include <string.h>

#define ZOOM_SMOOTHNESS 0.40
#define FOLLOW_SMOOTHNESS 0.56
#define STILL_AREA 0.30

static double clamp_double(double value, double min, double max) {
    return value < min ? min : value > max ? max : value;
}

static double approach(double value, double target, double *velocity, double seconds, double dt) {
    const double omega = 2.0 / seconds;
    const double x = omega * dt;
    const double decay = 1.0 / (1.0 + x + 0.48 * x * x + 0.235 * x * x * x);
    const double change = value - target;
    const double step = (*velocity + omega * change) * dt;
    *velocity = (*velocity - omega * step) * decay;
    return target + (change + step) * decay;
}

static double keep_near(double center, double pointer, double reach) {
    return clamp_double(center, pointer - reach, pointer + reach);
}

void gsr_zoom_init(gsr_zoom *self, double level, double seconds) {
    memset(self, 0, sizeof(*self));
    atomic_init(&self->requested, false);
    self->level = level;
    self->seconds = seconds;
    self->scale = 1.0f;
}

void gsr_zoom_request(gsr_zoom *self, bool enabled) {
    atomic_store(&self->requested, enabled);
}

void gsr_zoom_set_time(gsr_zoom *self, double now) {
    self->now = now;
}

bool gsr_zoom_needs_pointer(gsr_zoom *self) {
    return self->amount > 0.0 || atomic_load(&self->requested);
}

bool gsr_zoom_needs_frame(gsr_zoom *self) {
    return self->moving || atomic_load(&self->requested) != (self->amount > 0.0);
}

bool gsr_zoom_is_active(const gsr_zoom *self) {
    return self && self->scale > 1.0f;
}

void gsr_zoom_follow(gsr_zoom *self, vec2d pointer, vec2i area_pos, vec2i area_size) {
    const double target = atomic_load(&self->requested) ? 1.0 : 0.0;
    const double dt = clamp_double(self->now - self->last_time, 0.0, 0.05);
    self->last_time = self->now;
    self->area_pos = area_pos;
    self->area_size = area_size;

    if(target == 0.0 && self->amount == 0.0) {
        self->has_center = false;
        self->moving = false;
        self->scale = 1.0f;
        self->offset = (vec2d){0.0, 0.0};
        return;
    }

    pointer.x = clamp_double(pointer.x - area_pos.x, 0.0, area_size.x);
    pointer.y = clamp_double(pointer.y - area_pos.y, 0.0, area_size.y);

    if(!self->has_center || (target > 0.0 && self->amount == 0.0)) {
        self->has_center = true;
        self->center = self->center_target = pointer;
        self->center_velocity = (vec2d){0.0, 0.0};
    }

    self->amount = approach(self->amount, target, &self->amount_velocity, self->seconds * ZOOM_SMOOTHNESS, dt);
    if(fabs(self->amount - target) < 0.0005 && fabs(self->amount_velocity) < 0.005) {
        self->amount = target;
        self->amount_velocity = 0.0;
    }
    self->amount = clamp_double(self->amount, 0.0, 1.0);

    const double scale = pow(self->level, self->amount);
    const vec2d view = { area_size.x / scale, area_size.y / scale };
    const vec2d final_view = { area_size.x / self->level, area_size.y / self->level };

    if(target > 0.0) {
        self->center_target.x = keep_near(self->center_target.x, pointer.x, final_view.x * 0.5 * STILL_AREA);
        self->center_target.y = keep_near(self->center_target.y, pointer.y, final_view.y * 0.5 * STILL_AREA);
        self->center_target.x = clamp_double(self->center_target.x, final_view.x * 0.5, area_size.x - final_view.x * 0.5);
        self->center_target.y = clamp_double(self->center_target.y, final_view.y * 0.5, area_size.y - final_view.y * 0.5);
    }
    self->center.x = approach(self->center.x, self->center_target.x, &self->center_velocity.x, self->seconds * FOLLOW_SMOOTHNESS, dt);
    self->center.y = approach(self->center.y, self->center_target.y, &self->center_velocity.y, self->seconds * FOLLOW_SMOOTHNESS, dt);

    const bool settled = fabs(self->center.x - self->center_target.x) < 0.05 && fabs(self->center.y - self->center_target.y) < 0.05
        && fabs(self->center_velocity.x) < 1.0 && fabs(self->center_velocity.y) < 1.0;
    if(settled) {
        self->center = self->center_target;
        self->center_velocity = (vec2d){0.0, 0.0};
    }

    self->scale = scale;
    self->offset.x = clamp_double(self->center.x - view.x * 0.5, 0.0, area_size.x - view.x);
    self->offset.y = clamp_double(self->center.y - view.y * 0.5, 0.0, area_size.y - view.y);
    self->moving = self->amount != target || (!settled && self->amount > 0.0);
}

vec2f gsr_zoom_apply(const gsr_zoom *self, vec2i pos) {
    return (vec2f){
        self->area_pos.x + (pos.x - self->area_pos.x - self->offset.x) * self->scale,
        self->area_pos.y + (pos.y - self->area_pos.y - self->offset.y) * self->scale
    };
}
