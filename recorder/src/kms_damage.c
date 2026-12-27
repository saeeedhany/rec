#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "../include/kms_damage.h"
#include "../include/utils.h"
#include "../include/log.h"

#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <sys/eventfd.h>

#include <xf86drm.h>
#include <xf86drmMode.h>

#define CRTC_CHECK_INTERVAL_SECONDS 2.0

typedef struct {
    uint32_t ids[GSR_KMS_DAMAGE_MAX_PROPERTIES];
    uint64_t values[GSR_KMS_DAMAGE_MAX_PROPERTIES];
    uint32_t count;
} drm_property_values;

static bool drm_object_get_property_values(int drm_fd, uint32_t object_id, uint32_t object_type, drm_property_values *property_values) {
    struct drm_mode_obj_get_properties request = {
        .props_ptr = (uint64_t)(uintptr_t)property_values->ids,
        .prop_values_ptr = (uint64_t)(uintptr_t)property_values->values,
        .count_props = GSR_KMS_DAMAGE_MAX_PROPERTIES,
        .obj_id = object_id,
        .obj_type = object_type
    };

    if(drmIoctl(drm_fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &request) != 0)
        return false;

    property_values->count = request.count_props < GSR_KMS_DAMAGE_MAX_PROPERTIES ? request.count_props : GSR_KMS_DAMAGE_MAX_PROPERTIES;
    return true;
}

static uint64_t drm_property_values_find(const drm_property_values *property_values, uint32_t property_id) {
    for(uint32_t i = 0; i < property_values->count; ++i) {
        if(property_values->ids[i] == property_id)
            return property_values->values[i];
    }
    return 0;
}

static uint32_t drm_object_find_property_id(int drm_fd, uint32_t object_id, uint32_t object_type, const char *property_name) {
    drmModeObjectPropertiesPtr properties = drmModeObjectGetProperties(drm_fd, object_id, object_type);
    if(!properties)
        return 0;

    uint32_t property_id = 0;
    for(uint32_t i = 0; i < properties->count_props && property_id == 0; ++i) {
        drmModePropertyPtr property = drmModeGetProperty(drm_fd, properties->props[i]);
        if(!property)
            continue;

        if(strcmp(property->name, property_name) == 0)
            property_id = property->prop_id;

        drmModeFreeProperty(property);
    }

    drmModeFreeObjectProperties(properties);
    return property_id;
}

static uint32_t drm_find_plane_property_id(int drm_fd, const char *property_name) {
    drmModePlaneResPtr plane_resources = drmModeGetPlaneResources(drm_fd);
    if(!plane_resources)
        return 0;

    uint32_t property_id = 0;
    if(plane_resources->count_planes > 0)
        property_id = drm_object_find_property_id(drm_fd, plane_resources->planes[0], DRM_MODE_OBJECT_PLANE, property_name);

    drmModeFreePlaneResources(plane_resources);
    return property_id;
}

static int drm_get_crtc_index(int drm_fd, uint32_t crtc_id) {
    drmModeResPtr resources = drmModeGetResources(drm_fd);
    if(!resources)
        return -1;

    int crtc_index = -1;
    for(int i = 0; i < resources->count_crtcs; ++i) {
        if(resources->crtcs[i] == crtc_id) {
            crtc_index = i;
            break;
        }
    }

    drmModeFreeResources(resources);
    return crtc_index;
}

static double drm_crtc_get_refresh_rate(int drm_fd, uint32_t crtc_id) {
    drmModeCrtcPtr crtc = drmModeGetCrtc(drm_fd, crtc_id);
    if(!crtc)
        return 0.0;

    double refresh_rate = 0.0;
    if(crtc->mode_valid && crtc->mode.htotal > 0 && crtc->mode.vtotal > 0) {
        refresh_rate = (double)crtc->mode.clock * 1000.0 / ((double)crtc->mode.htotal * (double)crtc->mode.vtotal);
        if(crtc->mode.flags & DRM_MODE_FLAG_INTERLACE)
            refresh_rate *= 2.0;
        if(crtc->mode.flags & DRM_MODE_FLAG_DBLSCAN)
            refresh_rate *= 0.5;
        if(crtc->mode.vscan > 1)
            refresh_rate /= (double)crtc->mode.vscan;
    }

    drmModeFreeCrtc(crtc);
    return refresh_rate;
}

static bool drm_has_pending_event(int drm_fd) {
    struct pollfd poll_data = {
        .fd = drm_fd,
        .events = POLLIN,
        .revents = 0
    };
    return poll(&poll_data, 1, 0) > 0 && (poll_data.revents & POLLIN);
}

static struct timespec seconds_to_timespec(double seconds) {
    const int64_t nanoseconds = (int64_t)(seconds * 1000000000.0);
    return (struct timespec){ .tv_sec = nanoseconds / 1000000000, .tv_nsec = nanoseconds % 1000000000 };
}

static uint32_t gsr_kms_damage_get_connector_crtc_id(gsr_kms_damage *self, uint32_t connector_id) {
    drm_property_values property_values;
    if(!drm_object_get_property_values(self->drm_fd, connector_id, DRM_MODE_OBJECT_CONNECTOR, &property_values))
        return 0;
    return drm_property_values_find(&property_values, self->crtc_id_property_id);
}

static bool gsr_kms_damage_plane_is_cursor(gsr_kms_damage *self, uint32_t plane_id) {
    drm_property_values property_values;
    return drm_object_get_property_values(self->drm_fd, plane_id, DRM_MODE_OBJECT_PLANE, &property_values)
        && drm_property_values_find(&property_values, self->plane_type_property_id) == DRM_PLANE_TYPE_CURSOR;
}

static void gsr_kms_damage_queue_vblank_event(gsr_kms_damage *self) {
    if(self->monitor.crtc.object_id == 0 || self->vblank.delivery_failed) {
        self->vblank.event_queued = false;
        return;
    }

    self->vblank.event_queued = drmCrtcQueueSequence(self->drm_fd, self->monitor.crtc.object_id, DRM_CRTC_SEQUENCE_RELATIVE, 1, NULL, (uint64_t)(uintptr_t)self) == 0;
    if(self->vblank.event_queued)
        self->vblank.last_queue_time = clock_get_monotonic_seconds();

    /* The nvidia driver only supports vblank events when the nvidia-drm.vblank=1 kernel module parameter is set */
    if(!self->vblank.event_queued && !self->vblank.unsupported_message_shown) {
        self->vblank.unsupported_message_shown = true;
        gsr_log(GSR_LOG_LEVEL_INFO, "gsr_kms_damage_queue_vblank_event: failed to queue a vblank event, error: %s. Polling for screen changes instead", strerror(errno));
    }
}

static void gsr_kms_damage_on_vblank_event(int drm_fd, uint64_t sequence, uint64_t ns, uint64_t user_data) {
    (void)drm_fd;
    (void)sequence;
    (void)ns;
    gsr_kms_damage *self = (gsr_kms_damage*)(uintptr_t)user_data;
    self->vblank.occurred = true;
    gsr_kms_damage_queue_vblank_event(self);
}

static bool gsr_kms_damage_process_vblank_events(gsr_kms_damage *self) {
    drmEventContext event_context = {
        .version = DRM_EVENT_CONTEXT_VERSION,
        .sequence_handler = gsr_kms_damage_on_vblank_event
    };

    self->vblank.occurred = false;
    drmHandleEvent(self->drm_fd, &event_context);
    return self->vblank.occurred;
}

static bool gsr_kms_damage_update_object(gsr_kms_damage *self, gsr_kms_damage_object *object) {
    drm_property_values property_values;
    if(!drm_object_get_property_values(self->drm_fd, object->object_id, object->object_type, &property_values))
        return false;

    object->crtc_id = drm_property_values_find(&property_values, self->crtc_id_property_id);

    const size_t property_values_size = property_values.count * sizeof(uint64_t);
    if(property_values.count == object->num_property_values && memcmp(property_values.values, object->property_values, property_values_size) == 0)
        return false;

    object->num_property_values = property_values.count;
    memcpy(object->property_values, property_values.values, property_values_size);
    return true;
}

static bool gsr_kms_damage_update_objects(gsr_kms_damage *self) {
    gsr_kms_damage_monitor *monitor = &self->monitor;
    bool changed = gsr_kms_damage_update_object(self, &monitor->connector);

    if(gsr_kms_damage_update_object(self, &monitor->crtc)) {
        const double refresh_rate = drm_crtc_get_refresh_rate(self->drm_fd, monitor->crtc.object_id);
        monitor->poll_interval_seconds = refresh_rate > 0.0 ? 0.5 / refresh_rate : CRTC_CHECK_INTERVAL_SECONDS;
        changed = true;
    }

    for(int i = 0; i < monitor->num_planes; ++i) {
        gsr_kms_damage_object *plane = &monitor->planes[i];
        const uint32_t prev_crtc_id = plane->crtc_id;
        if(gsr_kms_damage_update_object(self, plane) && (plane->crtc_id == monitor->crtc.object_id || prev_crtc_id == monitor->crtc.object_id))
            changed = true;
    }

    return changed;
}

static void gsr_kms_damage_set_crtc(gsr_kms_damage *self, uint32_t crtc_id) {
    gsr_kms_damage_monitor *monitor = &self->monitor;
    atomic_store(&self->tracking_active, false);
    monitor->crtc.object_id = 0;
    monitor->num_planes = 0;

    const int crtc_index = crtc_id != 0 ? drm_get_crtc_index(self->drm_fd, crtc_id) : -1;
    if(crtc_index < 0)
        return;

    drmModePlaneResPtr plane_resources = drmModeGetPlaneResources(self->drm_fd);
    if(!plane_resources)
        return;

    for(uint32_t i = 0; i < plane_resources->count_planes && monitor->num_planes < GSR_KMS_DAMAGE_MAX_PLANES; ++i) {
        drmModePlanePtr plane = drmModeGetPlane(self->drm_fd, plane_resources->planes[i]);
        if(!plane) {
            monitor->num_planes = 0;
            drmModeFreePlaneResources(plane_resources);
            return;
        }

        if((plane->possible_crtcs & (1u << crtc_index)) && (self->track_cursor || !gsr_kms_damage_plane_is_cursor(self, plane->plane_id))) {
            monitor->planes[monitor->num_planes] = (gsr_kms_damage_object){ .object_id = plane->plane_id, .object_type = DRM_MODE_OBJECT_PLANE };
            ++monitor->num_planes;
        }

        drmModeFreePlane(plane);
    }
    drmModeFreePlaneResources(plane_resources);

    monitor->connector = (gsr_kms_damage_object){ .object_id = monitor->connector_id, .object_type = DRM_MODE_OBJECT_CONNECTOR };
    monitor->crtc = (gsr_kms_damage_object){ .object_id = crtc_id, .object_type = DRM_MODE_OBJECT_CRTC };
    monitor->poll_interval_seconds = CRTC_CHECK_INTERVAL_SECONDS;
    gsr_kms_damage_update_objects(self);

    if(!self->vblank.event_queued)
        gsr_kms_damage_queue_vblank_event(self);

    atomic_store(&self->damaged, true);
    atomic_store(&self->tracking_active, true);
}

static void gsr_kms_damage_update_crtc(gsr_kms_damage *self, double now) {
    gsr_kms_damage_monitor *monitor = &self->monitor;
    const uint32_t connector_id = atomic_load(&self->requested_connector_id);
    const bool connector_changed = connector_id != monitor->connector_id;
    if(!connector_changed && now - monitor->last_crtc_check_time < CRTC_CHECK_INTERVAL_SECONDS)
        return;

    monitor->connector_id = connector_id;
    monitor->last_crtc_check_time = now;

    if(self->vblank.event_queued && now - self->vblank.last_queue_time >= CRTC_CHECK_INTERVAL_SECONDS && !drm_has_pending_event(self->drm_fd)) {
        gsr_log(GSR_LOG_LEVEL_WARNING, "gsr_kms_damage_update_crtc: the drm driver stopped sending vblank events. Polling for screen changes instead");
        self->vblank.delivery_failed = true;
        self->vblank.event_queued = false;
    }

    const uint32_t crtc_id = connector_id != 0 ? gsr_kms_damage_get_connector_crtc_id(self, connector_id) : 0;
    if(crtc_id != monitor->crtc.object_id || connector_changed)
        gsr_kms_damage_set_crtc(self, crtc_id);
    else if(crtc_id != 0 && !self->vblank.event_queued)
        gsr_kms_damage_queue_vblank_event(self);
}

static double gsr_kms_damage_get_wait_seconds(const gsr_kms_damage *self, double now) {
    const gsr_kms_damage_monitor *monitor = &self->monitor;
    double wait_seconds = CRTC_CHECK_INTERVAL_SECONDS - (now - monitor->last_crtc_check_time);
    if(monitor->crtc.object_id != 0 && !self->vblank.event_queued && monitor->poll_interval_seconds < wait_seconds)
        wait_seconds = monitor->poll_interval_seconds;
    return wait_seconds > 0.0 ? wait_seconds : 0.0;
}

static void* gsr_kms_damage_thread(void *userdata) {
    gsr_kms_damage *self = userdata;
    struct pollfd poll_fds[2] = {
        { .fd = self->drm_fd, .events = POLLIN, .revents = 0 },
        { .fd = self->stop_event_fd, .events = POLLIN, .revents = 0 }
    };

    for(;;) {
        const struct timespec timeout = seconds_to_timespec(gsr_kms_damage_get_wait_seconds(self, clock_get_monotonic_seconds()));
        poll_fds[0].revents = 0;
        poll_fds[1].revents = 0;
        if(ppoll(poll_fds, 2, &timeout, NULL) < 0) {
            if(errno == EINTR)
                continue;

            gsr_log(GSR_LOG_LEVEL_ERROR, "gsr_kms_damage_thread: ppoll failed, error: %s. Screen changes are no longer tracked", strerror(errno));
            break;
        }

        if(poll_fds[1].revents & POLLIN)
            break;

        const bool check_objects = (poll_fds[0].revents & POLLIN) ? gsr_kms_damage_process_vblank_events(self) : !self->vblank.event_queued;
        gsr_kms_damage_update_crtc(self, clock_get_monotonic_seconds());

        if(self->monitor.crtc.object_id != 0 && check_objects && gsr_kms_damage_update_objects(self))
            atomic_store(&self->damaged, true);
    }

    atomic_store(&self->tracking_active, false);
    return NULL;
}

bool gsr_kms_damage_init(gsr_kms_damage *self, const char *card_path, uint32_t connector_id, bool track_cursor) {
    memset(self, 0, sizeof(*self));
    self->track_cursor = track_cursor;
    atomic_store(&self->requested_connector_id, connector_id);
    atomic_store(&self->tracking_active, false);
    atomic_store(&self->damaged, true);

    self->drm_fd = open(card_path, O_RDONLY | O_CLOEXEC);
    if(self->drm_fd <= 0) {
        gsr_log(GSR_LOG_LEVEL_ERROR, "gsr_kms_damage_init: failed to open %s, error: %s", card_path, strerror(errno));
        goto error;
    }

    if(drmSetClientCap(self->drm_fd, DRM_CLIENT_CAP_ATOMIC, 1) != 0) {
        gsr_log(GSR_LOG_LEVEL_WARNING, "gsr_kms_damage_init: the drm driver doesn't support atomic modesetting, screen changes can't be tracked");
        goto error;
    }

    self->crtc_id_property_id = drm_find_plane_property_id(self->drm_fd, "CRTC_ID");
    self->plane_type_property_id = drm_find_plane_property_id(self->drm_fd, "type");
    if(self->crtc_id_property_id == 0 || self->plane_type_property_id == 0) {
        gsr_log(GSR_LOG_LEVEL_WARNING, "gsr_kms_damage_init: failed to find the CRTC_ID or type drm plane property, screen changes can't be tracked");
        goto error;
    }

    self->stop_event_fd = eventfd(0, EFD_CLOEXEC);
    if(self->stop_event_fd <= 0) {
        gsr_log(GSR_LOG_LEVEL_ERROR, "gsr_kms_damage_init: failed to create eventfd, error: %s", strerror(errno));
        goto error;
    }

    if(pthread_create(&self->thread, NULL, gsr_kms_damage_thread, self) != 0) {
        gsr_log(GSR_LOG_LEVEL_ERROR, "gsr_kms_damage_init: failed to create thread");
        goto error;
    }

    self->thread_started = true;
    return true;

    error:
    gsr_kms_damage_deinit(self);
    return false;
}

void gsr_kms_damage_deinit(gsr_kms_damage *self) {
    if(self->thread_started) {
        const uint64_t stop_value = 1;
        if(write(self->stop_event_fd, &stop_value, sizeof(stop_value)) != sizeof(stop_value))
            gsr_log(GSR_LOG_LEVEL_ERROR, "gsr_kms_damage_deinit: failed to signal the thread to stop, error: %s", strerror(errno));

        pthread_join(self->thread, NULL);
        self->thread_started = false;
    }

    if(self->stop_event_fd > 0) {
        close(self->stop_event_fd);
        self->stop_event_fd = -1;
    }

    if(self->drm_fd > 0) {
        close(self->drm_fd);
        self->drm_fd = -1;
    }
}

void gsr_kms_damage_set_connector_id(gsr_kms_damage *self, uint32_t connector_id) {
    atomic_store(&self->requested_connector_id, connector_id);
}

bool gsr_kms_damage_is_damaged(const gsr_kms_damage *self) {
    return !self->thread_started || !atomic_load(&self->tracking_active) || atomic_load(&self->damaged);
}

void gsr_kms_damage_clear(gsr_kms_damage *self) {
    atomic_store(&self->damaged, false);
}
