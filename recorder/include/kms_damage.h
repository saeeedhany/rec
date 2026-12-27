#ifndef GSR_KMS_DAMAGE_H
#define GSR_KMS_DAMAGE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <pthread.h>

#define GSR_KMS_DAMAGE_MAX_PLANES 32
#define GSR_KMS_DAMAGE_MAX_PROPERTIES 64

typedef struct {
    uint32_t object_id;
    uint32_t object_type;
    uint32_t crtc_id;
    uint32_t num_property_values;
    uint64_t property_values[GSR_KMS_DAMAGE_MAX_PROPERTIES];
} gsr_kms_damage_object;

typedef struct {
    uint32_t connector_id;
    double last_crtc_check_time;
    double poll_interval_seconds;

    gsr_kms_damage_object connector;
    gsr_kms_damage_object crtc;
    gsr_kms_damage_object planes[GSR_KMS_DAMAGE_MAX_PLANES];
    int num_planes;
} gsr_kms_damage_monitor;

typedef struct {
    bool event_queued;
    bool occurred;
    bool delivery_failed;
    double last_queue_time;
    bool unsupported_message_shown;
} gsr_kms_damage_vblank;

typedef struct {
    int drm_fd;
    int stop_event_fd;
    uint32_t crtc_id_property_id;
    uint32_t plane_type_property_id;
    bool track_cursor;

    pthread_t thread;
    bool thread_started;

    gsr_kms_damage_monitor monitor;
    gsr_kms_damage_vblank vblank;

    atomic_uint requested_connector_id;
    atomic_bool tracking_active;
    atomic_bool damaged;
} gsr_kms_damage;

bool gsr_kms_damage_init(gsr_kms_damage *self, const char *card_path, uint32_t connector_id, bool track_cursor);
void gsr_kms_damage_deinit(gsr_kms_damage *self);

void gsr_kms_damage_set_connector_id(gsr_kms_damage *self, uint32_t connector_id);
bool gsr_kms_damage_is_damaged(const gsr_kms_damage *self);
void gsr_kms_damage_clear(gsr_kms_damage *self);

#endif /* GSR_KMS_DAMAGE_H */
