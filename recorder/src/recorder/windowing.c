#include "../../include/recorder/windowing.h"
#include "../../include/recorder/error.h"
#include "../../include/window/x11.h"
#include "../../include/utils.h"
#include "../../include/log.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static int x11_error_handler(Display *display, XErrorEvent *event) {
    (void)display;
    (void)event;
    return 0;
}

static int x11_io_error_handler(Display *display) {
    (void)display;
    return 0;
}

static void xwayland_check_callback(const gsr_monitor *monitor, void *userdata) {
    bool *xwayland_found = (bool*)userdata;
    if(monitor->name_len >= 8 && strncmp(monitor->name, "XWAYLAND", 8) == 0)
        *xwayland_found = true;
    else if(strstr(monitor->name, "X11"))
        *xwayland_found = true;
}

static bool is_xwayland(Display *display) {
    int opcode, event, error;
    if(XQueryExtension(display, "XWAYLAND", &opcode, &event, &error))
        return true;

    bool xwayland_found = false;
    for_each_active_monitor_output_x11_not_cached(display, xwayland_check_callback, &xwayland_found);
    return xwayland_found;
}

static bool is_using_prime_run(void) {
    const char *prime_render_offload = getenv("__NV_PRIME_RENDER_OFFLOAD");
    return (prime_render_offload && strcmp(prime_render_offload, "1") == 0) || getenv("DRI_PRIME");
}

/* Prime run and similar options force rendering onto another gpu, but gpu screen recorder chooses
   which gpu to capture and encode on itself, depending on which gpu the monitor to capture is connected to */
static void disable_prime_run(void) {
    if(!is_using_prime_run())
        return;

    gsr_log(GSR_LOG_LEVEL_WARNING, "prime-run and similar options are not supported. GPU Screen Recorder automatically uses the gpu that the monitor to capture is connected to. Disabling prime-run");
    unsetenv("__NV_PRIME_RENDER_OFFLOAD");
    unsetenv("__NV_PRIME_RENDER_OFFLOAD_PROVIDER");
    unsetenv("__GLX_VENDOR_LIBRARY_NAME");
    unsetenv("__VK_LAYER_NV_optimus");
    unsetenv("DRI_PRIME");
}

bool monitor_capture_use_drm(const gsr_egl *egl) {
    return !egl->x11_primary_provider_is_nvidia;
}

int gsr_windowing_init(gsr_windowing *self, const gsr_windowing_params *params) {
    memset(self, 0, sizeof(*self));
    self->card_path_found = true;

    disable_prime_run();

    self->display = XOpenDisplay(NULL);
    if(!self->display) {
        gsr_log(GSR_LOG_LEVEL_ERROR, "failed to connect to the X server");
        return GSR_ERROR_GENERIC;
    }

    if(params->listen_to_x11_events)
        XSelectInput(self->display, DefaultRootWindow(self->display), PropertyChangeMask);

    XSetErrorHandler(x11_error_handler);
    XSetIOErrorHandler(x11_io_error_handler);

    if(is_xwayland(self->display)) {
        gsr_log(GSR_LOG_LEVEL_ERROR, "wayland is not supported, only X11");
        return GSR_ERROR_UNSUPPORTED;
    }

    self->window = gsr_window_x11_create(self->display);
    if(!self->window) {
        gsr_log(GSR_LOG_LEVEL_ERROR, "failed to create window");
        return GSR_ERROR_GENERIC;
    }

    return GSR_ERROR_OK;
}

static bool get_monitor_to_capture_card_path(const gsr_window *window, const gsr_windowing_params *params, char *card_path) {
    card_path[0] = '\0';
    if(!params->monitor_capture)
        return false;

    if(!params->monitor_to_capture || params->monitor_to_capture[0] == '\0')
        return false;

    return gsr_get_monitor_card_path(window, params->monitor_to_capture, card_path);
}

int gsr_windowing_load_egl(gsr_windowing *self, const gsr_windowing_params *params) {
    const bool monitor_to_capture_specified = params->monitor_to_capture && params->monitor_to_capture[0] != '\0';
    char monitor_card_path[GSR_DRI_CARD_PATH_MAX_SIZE];
    const bool monitor_card_path_found = get_monitor_to_capture_card_path(self->window, params, monitor_card_path);

    char monitor_render_path[128];
    const bool monitor_gpu_usable = monitor_card_path_found && gsr_card_path_get_render_path(monitor_card_path, monitor_render_path);
    if(!gsr_egl_load(&self->egl, self->window, params->monitor_capture, params->gl_debug, monitor_gpu_usable ? monitor_card_path : NULL)) {
        gsr_log(GSR_LOG_LEVEL_ERROR, "failed to load opengl");
        return GSR_ERROR_OPENGL_LOAD_FAILED;
    }
    self->egl_loaded = true;

    /* The monitor capture and the video encoder are gpu vendor specific and run on |card_path|, so it has to be the gpu that opengl runs on */
    if(self->egl.dri_card_path)
        snprintf(self->egl.card_path, sizeof(self->egl.card_path), "%s", self->egl.dri_card_path);
    else if(monitor_card_path_found)
        snprintf(self->egl.card_path, sizeof(self->egl.card_path), "%s", monitor_card_path);
    else
        self->egl.card_path[0] = '\0';

    if(monitor_card_path_found)
        snprintf(self->egl.kms_card_path, sizeof(self->egl.kms_card_path), "%s", monitor_card_path);
    else if(self->egl.card_path[0] != '\0')
        snprintf(self->egl.kms_card_path, sizeof(self->egl.kms_card_path), "%s", self->egl.card_path);
    else
        self->egl.kms_card_path[0] = '\0';

    if(self->egl.kms_card_path[0] == '\0' && monitor_capture_use_drm(&self->egl))
        self->card_path_found = false;

    if(monitor_card_path_found && monitor_to_capture_specified && gsr_egl_uses_card(&self->egl, monitor_card_path))
        gsr_log(GSR_LOG_LEVEL_INFO, "the monitor \"%s\" is connected to %s, capturing and encoding on that gpu", params->monitor_to_capture, monitor_card_path);

    return GSR_ERROR_OK;
}

void gsr_windowing_deinit(gsr_windowing *self) {
    if(self->egl_loaded) {
        gsr_egl_unload(&self->egl);
        self->egl_loaded = false;
    }

    if(self->window) {
        gsr_window_destroy(self->window);
        self->window = NULL;
    }

    if(self->display) {
        /* TODO: XCloseDisplay causes a crash, why? maybe some other library dlclose xlib and that also happened to unload this??? */
        //XCloseDisplay(self->display);
        self->display = NULL;
    }
}
