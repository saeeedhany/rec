#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#define OUT 0x7f0001
#define CRTC 0x7f0002
#define MODE 0x7f0003
static XRRScreenResources *fake(XRRScreenResources *r) {
	static RROutput o = OUT; static RRCrtc c = CRTC; static XRRModeInfo m;
	if (!r || r->noutput) return r;
	m.id = MODE; m.width = 1920; m.height = 1080; m.name = "1920x1080"; m.nameLength = 9;
	m.dotClock = 148500000; m.hTotal = 2200; m.vTotal = 1125;
	r->noutput = 1; r->outputs = &o; r->ncrtc = 1; r->crtcs = &c; r->nmode = 1; r->modes = &m;
	return r;
}
XRRScreenResources *XRRGetScreenResourcesCurrent(Display *d, Window w) {
	XRRScreenResources *(*f)(Display *, Window) = dlsym(RTLD_NEXT, "XRRGetScreenResourcesCurrent");
	return fake(f(d, w));
}
XRRScreenResources *XRRGetScreenResources(Display *d, Window w) {
	XRRScreenResources *(*f)(Display *, Window) = dlsym(RTLD_NEXT, "XRRGetScreenResources");
	return fake(f(d, w));
}
XRROutputInfo *XRRGetOutputInfo(Display *d, XRRScreenResources *r, RROutput o) {
	static RRCrtc c = CRTC; static RRMode m = MODE;
	XRROutputInfo *i = calloc(1, sizeof *i);
	i->crtc = CRTC; i->name = "screen"; i->nameLen = 6; i->connection = RR_Connected;
	i->ncrtc = 1; i->crtcs = &c; i->nmode = 1; i->npreferred = 1; i->modes = &m;
	return i;
}
XRRCrtcInfo *XRRGetCrtcInfo(Display *d, XRRScreenResources *r, RRCrtc c) {
	static RROutput o = OUT;
	XRRCrtcInfo *i = calloc(1, sizeof *i);
	i->width = 1920; i->height = 1080; i->mode = MODE; i->rotation = i->rotations = RR_Rotate_0;
	i->noutput = i->npossible = 1; i->outputs = i->possible = &o;
	return i;
}
int XRRGetOutputProperty(Display *d, RROutput o, Atom p, long a, long b, Bool c, Bool e, Atom t, Atom *at, int *af, unsigned long *n, unsigned long *l, unsigned char **v) {
	*at = None; *af = 0; *n = *l = 0; *v = NULL; return Success;
}
XRRMonitorInfo *XRRGetMonitors(Display *d, Window w, Bool a, int *n) {
	static RROutput o = OUT;
	XRRMonitorInfo *m = calloc(1, sizeof *m);
	m->name = XInternAtom(d, "screen", False); m->primary = True; m->width = 1920; m->height = 1080;
	m->noutput = 1; m->outputs = &o; *n = 1;
	return m;
}
