#ifndef GSR_WINDOW_H
#define GSR_WINDOW_H

#include "../utils.h"
#include <stdbool.h>

typedef union _XEvent XEvent;
typedef struct gsr_window gsr_window;

struct gsr_window {
    void (*destroy)(gsr_window *self);
    /* Returns true if an event is available */
    bool (*process_event)(gsr_window *self);
    XEvent* (*get_event_data)(gsr_window *self); /* can be NULL */
    void* (*get_display)(const gsr_window *self);
    void* (*get_window)(gsr_window *self);
    void (*for_each_active_monitor_output_cached)(const gsr_window *self, active_monitor_callback callback, void *userdata);
    void *priv;
};

void gsr_window_destroy(gsr_window *self);

/* Returns true if an event is available */
bool gsr_window_process_event(gsr_window *self);
XEvent* gsr_window_get_event_data(gsr_window *self);
void* gsr_window_get_display(const gsr_window *self);
void* gsr_window_get_window(gsr_window *self);
void gsr_window_for_each_active_monitor_output_cached(const gsr_window *self, active_monitor_callback callback, void *userdata);

#endif /* GSR_WINDOW_H */
