#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "../kms_shared.h"

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <locale.h>

#include <unistd.h>
#include <limits.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>

#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_mode.h>
#include <drm_fourcc.h>

#define MAX_CONNECTORS 32
#define DRM_PROPERTY_CACHE_SIZE 1024
#define DRM_PROPERTY_CACHE_MAX_ENTRIES (DRM_PROPERTY_CACHE_SIZE * 3 / 4)

typedef enum {
    DRM_PROPERTY_KIND_OTHER,
    DRM_PROPERTY_KIND_CRTC_ID,
    DRM_PROPERTY_KIND_HDR_OUTPUT_METADATA,
    DRM_PROPERTY_KIND_CRTC_X,
    DRM_PROPERTY_KIND_CRTC_Y,
    DRM_PROPERTY_KIND_CRTC_W,
    DRM_PROPERTY_KIND_CRTC_H,
    DRM_PROPERTY_KIND_SRC_X,
    DRM_PROPERTY_KIND_SRC_Y,
    DRM_PROPERTY_KIND_SRC_W,
    DRM_PROPERTY_KIND_SRC_H,
    DRM_PROPERTY_KIND_ZPOS,
    DRM_PROPERTY_KIND_SIGNED_ZPOS,
    DRM_PROPERTY_KIND_PLANE_TYPE,
    DRM_PROPERTY_KIND_ROTATION
} drm_property_kind;

typedef struct {
    uint32_t property_id;
    drm_property_kind kind;
} drm_property_cache_entry;

typedef struct {
    drm_property_cache_entry entries[DRM_PROPERTY_CACHE_SIZE];
    int num_entries;
} drm_property_cache;

typedef struct {
    int drmfd;
    drm_property_cache property_cache;
} gsr_drm;

typedef struct {
    uint64_t crtc_id;
    uint64_t hdr_metadata_blob_id;
} connector_crtc_pair;

typedef struct {
    connector_crtc_pair maps[MAX_CONNECTORS];
    int num_maps;
} connector_to_crtc_map;

static int max_int(int a, int b) {
    return a > b ? a : b;
}

static void close_fd(int *fd) {
    if(*fd != -1) {
        close(*fd);
        *fd = -1;
    }
}

static void kms_response_close_fds(gsr_kms_response *response) {
    for(int i = 0; i < response->num_items; ++i) {
        for(int j = 0; j < response->items[i].num_dma_bufs; ++j) {
            close_fd(&response->items[i].dma_buf[j].fd);
        }
        response->items[i].num_dma_bufs = 0;
    }
    response->num_items = 0;
}

static int count_num_fds(const gsr_kms_response *response) {
    int num_fds = 0;
    for(int i = 0; i < response->num_items; ++i) {
        num_fds += response->items[i].num_dma_bufs;
    }
    return num_fds;
}

static int send_msg_to_client(int client_fd, gsr_kms_response *response) {
    struct iovec iov;
    iov.iov_base = response;
    iov.iov_len = sizeof(*response);

    struct msghdr response_message = {0};
    response_message.msg_iov = &iov;
    response_message.msg_iovlen = 1;

    const int num_fds = count_num_fds(response);
    char cmsgbuf[CMSG_SPACE(sizeof(int) * max_int(1, num_fds))];
    memset(cmsgbuf, 0, sizeof(cmsgbuf));

    if(num_fds > 0) {
        response_message.msg_control = cmsgbuf;
        response_message.msg_controllen = sizeof(cmsgbuf);

        struct cmsghdr *cmsg = CMSG_FIRSTHDR(&response_message);
        cmsg->cmsg_level = SOL_SOCKET;
        cmsg->cmsg_type = SCM_RIGHTS;
        cmsg->cmsg_len = CMSG_LEN(sizeof(int) * num_fds);

        int *fds = (int*)CMSG_DATA(cmsg);
        int fd_index = 0;
        for(int i = 0; i < response->num_items; ++i) {
            for(int j = 0; j < response->items[i].num_dma_bufs; ++j) {
                fds[fd_index++] = response->items[i].dma_buf[j].fd;
            }
        }

        response_message.msg_controllen = cmsg->cmsg_len;
    }

    return sendmsg(client_fd, &response_message, 0);
}

static int recv_msg_from_client(int client_fd, gsr_kms_request *request) {
    struct iovec iov;
    iov.iov_base = request;
    iov.iov_len = sizeof(*request);

    struct msghdr response_message = {0};
    response_message.msg_iov = &iov;
    response_message.msg_iovlen = 1;

    char cmsgbuf[CMSG_SPACE(sizeof(int) * 1)];
    memset(cmsgbuf, 0, sizeof(cmsgbuf));
    response_message.msg_control = cmsgbuf;
    response_message.msg_controllen = sizeof(cmsgbuf);

    const int res = recvmsg(client_fd, &response_message, MSG_WAITALL | MSG_CMSG_CLOEXEC);
    if(res <= 0)
        return res;

    request->new_connection_fd = -1;
    const struct cmsghdr *cmsg = CMSG_FIRSTHDR(&response_message);
    if(cmsg && cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS && cmsg->cmsg_len == CMSG_LEN(sizeof(int)))
        memcpy(&request->new_connection_fd, CMSG_DATA(cmsg), sizeof(int));

    return res;
}

static bool drm_property_get_kind_from_device(int drmfd, uint32_t property_id, drm_property_kind *kind) {
    drmModePropertyPtr prop = drmModeGetProperty(drmfd, property_id);
    if(!prop)
        return false;

    const uint32_t type = prop->flags & (DRM_MODE_PROP_LEGACY_TYPE | DRM_MODE_PROP_EXTENDED_TYPE);
    if(strcmp(prop->name, "CRTC_ID") == 0)
        *kind = DRM_PROPERTY_KIND_CRTC_ID;
    else if(strcmp(prop->name, "HDR_OUTPUT_METADATA") == 0)
        *kind = DRM_PROPERTY_KIND_HDR_OUTPUT_METADATA;
    else if((type & DRM_MODE_PROP_SIGNED_RANGE) && strcmp(prop->name, "CRTC_X") == 0)
        *kind = DRM_PROPERTY_KIND_CRTC_X;
    else if((type & DRM_MODE_PROP_SIGNED_RANGE) && strcmp(prop->name, "CRTC_Y") == 0)
        *kind = DRM_PROPERTY_KIND_CRTC_Y;
    else if((type & DRM_MODE_PROP_RANGE) && strcmp(prop->name, "CRTC_W") == 0)
        *kind = DRM_PROPERTY_KIND_CRTC_W;
    else if((type & DRM_MODE_PROP_RANGE) && strcmp(prop->name, "CRTC_H") == 0)
        *kind = DRM_PROPERTY_KIND_CRTC_H;
    else if((type & DRM_MODE_PROP_RANGE) && strcmp(prop->name, "SRC_X") == 0)
        *kind = DRM_PROPERTY_KIND_SRC_X;
    else if((type & DRM_MODE_PROP_RANGE) && strcmp(prop->name, "SRC_Y") == 0)
        *kind = DRM_PROPERTY_KIND_SRC_Y;
    else if((type & DRM_MODE_PROP_RANGE) && strcmp(prop->name, "SRC_W") == 0)
        *kind = DRM_PROPERTY_KIND_SRC_W;
    else if((type & DRM_MODE_PROP_RANGE) && strcmp(prop->name, "SRC_H") == 0)
        *kind = DRM_PROPERTY_KIND_SRC_H;
    else if(((type & DRM_MODE_PROP_RANGE) || (type & DRM_MODE_PROP_SIGNED_RANGE)) && (strcmp(prop->name, "zpos") == 0 || strcmp(prop->name, "ZPOS") == 0))
        *kind = (type & DRM_MODE_PROP_SIGNED_RANGE) ? DRM_PROPERTY_KIND_SIGNED_ZPOS : DRM_PROPERTY_KIND_ZPOS;
    else if((type & DRM_MODE_PROP_ENUM) && strcmp(prop->name, "type") == 0)
        *kind = DRM_PROPERTY_KIND_PLANE_TYPE;
    else if((type & DRM_MODE_PROP_BITMASK) && strcmp(prop->name, "rotation") == 0)
        *kind = DRM_PROPERTY_KIND_ROTATION;
    else
        *kind = DRM_PROPERTY_KIND_OTHER;

    drmModeFreeProperty(prop);
    return true;
}

static drm_property_kind drm_property_cache_get_kind(drm_property_cache *self, int drmfd, uint32_t property_id) {
    uint32_t index = property_id % DRM_PROPERTY_CACHE_SIZE;
    while(self->entries[index].property_id != 0) {
        if(self->entries[index].property_id == property_id)
            return self->entries[index].kind;
        index = (index + 1) % DRM_PROPERTY_CACHE_SIZE;
    }

    drm_property_kind kind = DRM_PROPERTY_KIND_OTHER;
    if(drm_property_get_kind_from_device(drmfd, property_id, &kind) && self->num_entries < DRM_PROPERTY_CACHE_MAX_ENTRIES) {
        self->entries[index].property_id = property_id;
        self->entries[index].kind = kind;
        ++self->num_entries;
    }
    return kind;
}

static bool drm_get_plane_fb_and_crtc_id(int drmfd, uint32_t plane_id, uint32_t *fb_id, uint32_t *crtc_id) {
    struct drm_mode_get_plane get_plane;
    memset(&get_plane, 0, sizeof(get_plane));
    get_plane.plane_id = plane_id;
    if(drmIoctl(drmfd, DRM_IOCTL_MODE_GETPLANE, &get_plane) != 0)
        return false;

    *fb_id = get_plane.fb_id;
    *crtc_id = get_plane.crtc_id;
    return true;
}

typedef enum {
    PLANE_PROPERTY_X          = 1 << 0,
    PLANE_PROPERTY_Y          = 1 << 1,
    PLANE_PROPERTY_SRC_X      = 1 << 2,
    PLANE_PROPERTY_SRC_Y      = 1 << 3,
    PLANE_PROPERTY_SRC_W      = 1 << 4,
    PLANE_PROPERTY_SRC_H      = 1 << 5,
    PLANE_PROPERTY_IS_CURSOR  = 1 << 6,
    PLANE_PROPERTY_IS_PRIMARY = 1 << 7,
    PLANE_PROPERTY_ROTATION   = 1 << 8,
    PLANE_PROPERTY_W          = 1 << 9,
    PLANE_PROPERTY_H          = 1 << 10,
    PLANE_PROPERTY_IS_OVERLAY = 1 << 11,
    PLANE_PROPERTY_ZPOS       = 1 << 12,
} plane_property_mask;

typedef struct {
    int x, y, w, h;             /* Region on the crtc (monitor) where the plane is displayed (CRTC_* properties) */
    int src_x, src_y, src_w, src_h; /* Region in the framebuffer that is displayed (SRC_* properties) */
    int zpos;
    gsr_kms_rotation rotation;
} plane_properties;

/* Returns plane_property_mask */
static uint32_t plane_get_properties(gsr_drm *drm, uint32_t plane_id, plane_properties *properties) {
    memset(properties, 0, sizeof(*properties));
    properties->rotation = KMS_ROT_0;

    plane_property_mask property_mask = 0;

    drmModeObjectPropertiesPtr props = drmModeObjectGetProperties(drm->drmfd, plane_id, DRM_MODE_OBJECT_PLANE);
    if(!props)
        return property_mask;

    for(uint32_t i = 0; i < props->count_props; ++i) {
        const uint64_t value = props->prop_values[i];
        // SRC_* values are fixed 16.16 points
        switch(drm_property_cache_get_kind(&drm->property_cache, drm->drmfd, props->props[i])) {
            case DRM_PROPERTY_KIND_CRTC_X:
                properties->x = (int)value;
                property_mask |= PLANE_PROPERTY_X;
                break;
            case DRM_PROPERTY_KIND_CRTC_Y:
                properties->y = (int)value;
                property_mask |= PLANE_PROPERTY_Y;
                break;
            case DRM_PROPERTY_KIND_CRTC_W:
                properties->w = (int)value;
                property_mask |= PLANE_PROPERTY_W;
                break;
            case DRM_PROPERTY_KIND_CRTC_H:
                properties->h = (int)value;
                property_mask |= PLANE_PROPERTY_H;
                break;
            case DRM_PROPERTY_KIND_SRC_X:
                properties->src_x = (int)(value >> 16);
                property_mask |= PLANE_PROPERTY_SRC_X;
                break;
            case DRM_PROPERTY_KIND_SRC_Y:
                properties->src_y = (int)(value >> 16);
                property_mask |= PLANE_PROPERTY_SRC_Y;
                break;
            case DRM_PROPERTY_KIND_SRC_W:
                properties->src_w = (int)(value >> 16);
                property_mask |= PLANE_PROPERTY_SRC_W;
                break;
            case DRM_PROPERTY_KIND_SRC_H:
                properties->src_h = (int)(value >> 16);
                property_mask |= PLANE_PROPERTY_SRC_H;
                break;
            case DRM_PROPERTY_KIND_ZPOS:
                properties->zpos = (int)value;
                property_mask |= PLANE_PROPERTY_ZPOS;
                break;
            case DRM_PROPERTY_KIND_SIGNED_ZPOS:
                properties->zpos = (int)(int64_t)value;
                property_mask |= PLANE_PROPERTY_ZPOS;
                break;
            case DRM_PROPERTY_KIND_PLANE_TYPE:
                if(value == DRM_PLANE_TYPE_PRIMARY)
                    property_mask |= PLANE_PROPERTY_IS_PRIMARY;
                else if(value == DRM_PLANE_TYPE_CURSOR)
                    property_mask |= PLANE_PROPERTY_IS_CURSOR;
                else if(value == DRM_PLANE_TYPE_OVERLAY)
                    property_mask |= PLANE_PROPERTY_IS_OVERLAY;
                break;
            case DRM_PROPERTY_KIND_ROTATION:
                properties->rotation = KMS_ROT_0;
                if(value & 2)
                    properties->rotation = (properties->rotation + KMS_ROT_90) % 4;
                if(value & 4)
                    properties->rotation = (properties->rotation + KMS_ROT_180) % 4;
                if(value & 8)
                    properties->rotation = (properties->rotation + KMS_ROT_270) % 4;
                break;
            default:
                break;
        }
    }

    drmModeFreeObjectProperties(props);
    return property_mask;
}

/* Returns NULL if not found */
static const connector_crtc_pair* get_connector_pair_by_crtc_id(const connector_to_crtc_map *c2crtc_map, uint32_t crtc_id) {
    for(int i = 0; i < c2crtc_map->num_maps; ++i) {
        if(c2crtc_map->maps[i].crtc_id == crtc_id)
            return &c2crtc_map->maps[i];
    }
    return NULL;
}

static void map_crtc_to_connector_ids(gsr_drm *drm, connector_to_crtc_map *c2crtc_map) {
    c2crtc_map->num_maps = 0;
    drmModeResPtr resources = drmModeGetResources(drm->drmfd);
    if(!resources)
        return;

    for(int i = 0; i < resources->count_connectors && c2crtc_map->num_maps < MAX_CONNECTORS; ++i) {
        drmModeObjectPropertiesPtr props = drmModeObjectGetProperties(drm->drmfd, resources->connectors[i], DRM_MODE_OBJECT_CONNECTOR);
        if(!props)
            continue;

        connector_crtc_pair *crtc_pair = &c2crtc_map->maps[c2crtc_map->num_maps];
        crtc_pair->crtc_id = 0;
        crtc_pair->hdr_metadata_blob_id = 0;
        for(uint32_t j = 0; j < props->count_props; ++j) {
            switch(drm_property_cache_get_kind(&drm->property_cache, drm->drmfd, props->props[j])) {
                case DRM_PROPERTY_KIND_CRTC_ID:
                    crtc_pair->crtc_id = props->prop_values[j];
                    break;
                case DRM_PROPERTY_KIND_HDR_OUTPUT_METADATA:
                    crtc_pair->hdr_metadata_blob_id = props->prop_values[j];
                    break;
                default:
                    break;
            }
        }
        ++c2crtc_map->num_maps;

        drmModeFreeObjectProperties(props);
    }
    drmModeFreeResources(resources);
}

static void drm_mode_cleanup_handles(int drmfd, drmModeFB2Ptr drmfb) {
    for(int i = 0; i < 4; ++i) {
        if(!drmfb->handles[i])
            continue;

        bool already_closed = false;
        for(int j = 0; j < i; ++j) {
            if(drmfb->handles[i] == drmfb->handles[j]) {
                already_closed = true;
                break;
            }
        }

        if(already_closed)
            continue;

        drmCloseBufferHandle(drmfd, drmfb->handles[i]);
    }
}

static bool get_hdr_metadata(int drm_fd, uint64_t hdr_metadata_blob_id, struct hdr_output_metadata *hdr_metadata) {
    drmModePropertyBlobPtr hdr_metadata_blob = drmModeGetPropertyBlob(drm_fd, hdr_metadata_blob_id);
    if(!hdr_metadata_blob)
        return false;

    if(hdr_metadata_blob->length >= sizeof(struct hdr_output_metadata))
        *hdr_metadata = *(struct hdr_output_metadata*)hdr_metadata_blob->data;

    drmModeFreePropertyBlob(hdr_metadata_blob);
    return true;
}

/* Returns the number of drm handles that we managed to get */
static int drm_prime_handles_to_fds(gsr_drm *drm, drmModeFB2Ptr drmfb, int *fb_fds) {
    for(int i = 0; i < GSR_KMS_MAX_DMA_BUFS; ++i) {
        if(!drmfb->handles[i])
            return i;

        const int ret = drmPrimeHandleToFD(drm->drmfd, drmfb->handles[i], O_RDONLY, &fb_fds[i]);
        if(ret != 0 || fb_fds[i] == -1)
            return i;
    }
    return GSR_KMS_MAX_DMA_BUFS;
}

static int kms_get_fb(gsr_drm *drm, gsr_kms_response *response) {
    int result = -1;

    response->result = KMS_RESULT_OK;
    response->err_msg[0] = '\0';
    response->num_items = 0;

    connector_to_crtc_map c2crtc_map;
    c2crtc_map.num_maps = 0;
    map_crtc_to_connector_ids(drm, &c2crtc_map);

    drmModePlaneResPtr planes = drmModeGetPlaneResources(drm->drmfd);
    if(!planes) {
        fprintf(stderr, "kms server error: failed to get plane resources, error: %s\n", strerror(errno));
        goto done;
    }

    for(uint32_t i = 0; i < planes->count_planes && response->num_items < GSR_KMS_MAX_ITEMS; ++i) {
        drmModeFB2Ptr drmfb = NULL;
        uint32_t fb_id = 0;
        uint32_t crtc_id = 0;

        if(!drm_get_plane_fb_and_crtc_id(drm->drmfd, planes->planes[i], &fb_id, &crtc_id)) {
            response->result = KMS_RESULT_FAILED_TO_GET_PLANE;
            snprintf(response->err_msg, sizeof(response->err_msg), "failed to get drm plane with id %u, error: %s\n", planes->planes[i], strerror(errno));
            fprintf(stderr, "kms server error: %s\n", response->err_msg);
            goto next;
        }

        if(!fb_id)
            goto next;

        drmfb = drmModeGetFB2(drm->drmfd, fb_id);
        if(!drmfb) {
            // Commented out for now because we get here if the cursor is moved to another monitor and we dont care about the cursor
            //response->result = KMS_RESULT_FAILED_TO_GET_PLANE;
            //snprintf(response->err_msg, sizeof(response->err_msg), "drmModeGetFB2 failed, error: %s", strerror(errno));
            //fprintf(stderr, "kms server error: %s\n", response->err_msg);
            goto next;
        }

        if(!drmfb->handles[0]) {
            response->result = KMS_RESULT_FAILED_TO_GET_PLANE;
            snprintf(response->err_msg, sizeof(response->err_msg), "drmfb handle is NULL");
            fprintf(stderr, "kms server error: %s\n", response->err_msg);
            goto cleanup_handles;
        }

        // TODO: Check if dimensions have changed by comparing width and height to previous time this was called.
        // TODO: Support other plane formats than rgb (with multiple planes, such as direct YUV420 on wayland).

        plane_properties properties;
        const uint32_t property_mask = plane_get_properties(drm, planes->planes[i], &properties);
        if(!(property_mask & (PLANE_PROPERTY_IS_PRIMARY | PLANE_PROPERTY_IS_CURSOR | PLANE_PROPERTY_IS_OVERLAY)))
            goto cleanup_handles;

        gsr_kms_plane_type plane_type = KMS_PLANE_TYPE_OVERLAY;
        if(property_mask & PLANE_PROPERTY_IS_PRIMARY)
            plane_type = KMS_PLANE_TYPE_PRIMARY;
        else if(property_mask & PLANE_PROPERTY_IS_CURSOR)
            plane_type = KMS_PLANE_TYPE_CURSOR;

        /* These properties are not available when the drm driver doesn't support atomic modesetting */
        if(!(property_mask & PLANE_PROPERTY_SRC_W))
            properties.src_w = drmfb->width;
        if(!(property_mask & PLANE_PROPERTY_SRC_H))
            properties.src_h = drmfb->height;
        if(!(property_mask & PLANE_PROPERTY_W))
            properties.w = properties.src_w;
        if(!(property_mask & PLANE_PROPERTY_H))
            properties.h = properties.src_h;

        /* Not all drm drivers support zpos. In that case assume that the planes are stacked in the order primary, overlay, cursor (bottom to top) */
        if(!(property_mask & PLANE_PROPERTY_ZPOS)) {
            switch(plane_type) {
                case KMS_PLANE_TYPE_PRIMARY:
                    properties.zpos = 0;
                    break;
                case KMS_PLANE_TYPE_OVERLAY:
                    properties.zpos = 1;
                    break;
                case KMS_PLANE_TYPE_CURSOR:
                    properties.zpos = 2;
                    break;
            }
        }

        int fb_fds[GSR_KMS_MAX_DMA_BUFS];
        const int num_fb_fds = drm_prime_handles_to_fds(drm, drmfb, fb_fds);
        if(num_fb_fds == 0) {
            response->result = KMS_RESULT_FAILED_TO_GET_PLANE;
            snprintf(response->err_msg, sizeof(response->err_msg), "failed to get fd from drm handle, error: %s", strerror(errno));
            fprintf(stderr, "kms server error: %s\n", response->err_msg);
            goto cleanup_handles;
        }

        const int item_index = response->num_items;

        const connector_crtc_pair *crtc_pair = get_connector_pair_by_crtc_id(&c2crtc_map, crtc_id);
        if(crtc_pair && crtc_pair->hdr_metadata_blob_id) {
            response->items[item_index].has_hdr_metadata = get_hdr_metadata(drm->drmfd, crtc_pair->hdr_metadata_blob_id, &response->items[item_index].hdr_metadata);
        } else {
            response->items[item_index].has_hdr_metadata = false;
        }

        for(int j = 0; j < num_fb_fds; ++j) {
            response->items[item_index].dma_buf[j].fd = fb_fds[j];
            response->items[item_index].dma_buf[j].pitch = drmfb->pitches[j];
            response->items[item_index].dma_buf[j].offset = drmfb->offsets[j];
        }
        response->items[item_index].num_dma_bufs = num_fb_fds;

        response->items[item_index].width = drmfb->width;
        response->items[item_index].height = drmfb->height;
        response->items[item_index].pixel_format = drmfb->pixel_format;
        response->items[item_index].modifier = drmfb->flags & DRM_MODE_FB_MODIFIERS ? drmfb->modifier : DRM_FORMAT_MOD_INVALID;
        response->items[item_index].crtc_id = crtc_id;
        response->items[item_index].rotation = properties.rotation;
        response->items[item_index].plane_type = plane_type;
        response->items[item_index].src_x = properties.src_x;
        response->items[item_index].src_y = properties.src_y;
        response->items[item_index].src_w = properties.src_w;
        response->items[item_index].src_h = properties.src_h;
        response->items[item_index].dst_x = properties.x;
        response->items[item_index].dst_y = properties.y;
        response->items[item_index].dst_w = properties.w;
        response->items[item_index].dst_h = properties.h;
        response->items[item_index].zpos = properties.zpos;
        ++response->num_items;

        cleanup_handles:
        drm_mode_cleanup_handles(drm->drmfd, drmfb);

        next:
        if(drmfb)
            drmModeFreeFB2(drmfb);
    }

    done:

    if(planes)
        drmModeFreePlaneResources(planes);

    if(response->num_items > 0)
        response->result = KMS_RESULT_OK;

    if(response->result == KMS_RESULT_OK) {
        result = 0;
    } else {
        kms_response_close_fds(response);
    }

    return result;
}

static void handle_replace_connection_request(int *socket_fd, int *new_connection_fd, gsr_kms_response *response) {
    if(*new_connection_fd == -1) {
        response->result = KMS_RESULT_INVALID_REQUEST;
        snprintf(response->err_msg, sizeof(response->err_msg), "received invalid connection fd");
        fprintf(stderr, "kms server error: %s\n", response->err_msg);
        return;
    }

    close_fd(socket_fd);
    *socket_fd = *new_connection_fd;
    *new_connection_fd = -1;
    response->result = KMS_RESULT_OK;
}

static double clock_get_monotonic_seconds(void) {
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 0;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 0.000000001;
}

int main(int argc, char **argv) {
    setlocale(LC_ALL, "C"); // Sigh... stupid C

    int res = 0;
    int socket_fd = -1;
    gsr_drm drm;
    memset(&drm, 0, sizeof(drm));
    drm.drmfd = -1;

    if(argc != 3) {
        fprintf(stderr, "usage: gsr-kms-server <domain_socket_path> <card_path>\n");
        return 1;
    }

    const char *domain_socket_path = argv[1];
    socket_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if(socket_fd == -1) {
        fprintf(stderr, "kms server error: failed to create socket, error: %s\n", strerror(errno));
        return 2;
    }

    const char *card_path = argv[2];

    drm.drmfd = open(card_path, O_RDONLY | O_CLOEXEC);
    if(drm.drmfd < 0) {
        fprintf(stderr, "kms server error: failed to open %s, error: %s\n", card_path, strerror(errno));
        res = 2;
        goto done;
    }

    if(drmGetNodeTypeFromFd(drm.drmfd) != DRM_NODE_PRIMARY) {
        fprintf(stderr, "kms server error: %s is not a drm primary node\n", card_path);
        res = 2;
        goto done;
    }

    if(drmSetClientCap(drm.drmfd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) != 0) {
        fprintf(stderr, "kms server error: drmSetClientCap DRM_CLIENT_CAP_UNIVERSAL_PLANES failed, error: %s\n", strerror(errno));
        res = 2;
        goto done;
    }

    if(drmSetClientCap(drm.drmfd, DRM_CLIENT_CAP_ATOMIC, 1) != 0) {
        fprintf(stderr, "kms server warning: drmSetClientCap DRM_CLIENT_CAP_ATOMIC failed, error: %s. Plane positions and hdr metadata may be incorrect as a result\n", strerror(errno));
    }

    fprintf(stderr, "kms server info: connecting to the client\n");
    bool connected = false;
    const double connect_timeout_sec = 5.0;
    const double start_time = clock_get_monotonic_seconds();
    while(clock_get_monotonic_seconds() - start_time < connect_timeout_sec) {
        struct sockaddr_un remote_addr = {0};
        remote_addr.sun_family = AF_UNIX;
        snprintf(remote_addr.sun_path, sizeof(remote_addr.sun_path), "%s", domain_socket_path);
        // TODO: Check if parent disconnected
        if(connect(socket_fd, (struct sockaddr*)&remote_addr, sizeof(remote_addr.sun_family) + strlen(remote_addr.sun_path)) == -1) {
            if(errno == ECONNREFUSED || errno == ENOENT) {
                goto next;
            } else if(errno == EISCONN) {
                connected = true;
                break;
            }

            fprintf(stderr, "kms server error: connect failed, error: %s (%d)\n", strerror(errno), errno);
            res = 2;
            goto done;
        }

        next:
        usleep(30 * 1000); // 30 milliseconds
    }

    if(connected) {
        fprintf(stderr, "kms server info: connected to the client\n");
    } else {
        fprintf(stderr, "kms server error: failed to connect to the client in %f seconds\n", connect_timeout_sec);
        res = 2;
        goto done;
    }

    for(;;) {
        gsr_kms_request request;
        request.version = 0;
        request.type = -1;
        request.new_connection_fd = -1;

        const int recv_res = recv_msg_from_client(socket_fd, &request);
        if(recv_res == 0) {
            fprintf(stderr, "kms server info: kms client shutdown, shutting down the server\n");
            res = 3;
            goto done;
        } else if(recv_res == -1) {
            const int err = errno;
            fprintf(stderr, "kms server error: failed to read all data in client request (error: %s), ignoring\n", strerror(err));
            if(err == EBADF) {
                fprintf(stderr, "kms server error: invalid client fd, shutting down the server\n");
                res = 3;
                goto done;
            }
            continue;
        }

        if(request.version != GSR_KMS_PROTOCOL_VERSION) {
            fprintf(stderr, "kms server error: expected gpu screen recorder protocol version to be %u, but it's %u. please reinstall gpu screen recorder\n", GSR_KMS_PROTOCOL_VERSION, request.version);
            close_fd(&request.new_connection_fd);
            continue;
        }

        gsr_kms_response response;
        memset(&response, 0, sizeof(response));
        response.version = GSR_KMS_PROTOCOL_VERSION;
        response.result = KMS_RESULT_INVALID_REQUEST;
        response.num_items = 0;

        switch(request.type) {
            case KMS_REQUEST_TYPE_REPLACE_CONNECTION:
                handle_replace_connection_request(&socket_fd, &request.new_connection_fd, &response);
                break;
            case KMS_REQUEST_TYPE_GET_KMS:
                kms_get_fb(&drm, &response);
                break;
            default:
                snprintf(response.err_msg, sizeof(response.err_msg), "invalid request type %d, expected %d (%s)", request.type, KMS_REQUEST_TYPE_GET_KMS, "KMS_REQUEST_TYPE_GET_KMS");
                fprintf(stderr, "kms server error: %s\n", response.err_msg);
                break;
        }

        close_fd(&request.new_connection_fd);

        if(send_msg_to_client(socket_fd, &response) == -1)
            fprintf(stderr, "kms server error: failed to respond to client request type %d\n", request.type);

        kms_response_close_fds(&response);
    }

    done:
    close_fd(&drm.drmfd);
    close_fd(&socket_fd);
    return res;
}
