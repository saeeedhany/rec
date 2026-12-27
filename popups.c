#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <X11/Xlib-xcb.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xfixes.h>
#include <gsr/plugin.h>

#define MAXPOPUPS 32
#define LEN(a) (sizeof(a) / sizeof((a)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

typedef struct {
	Window win;
	Pixmap pixmap;
	EGLImageKHR image;
	GLuint tex;
	int x, y, w, h, alpha, seen;
} Popup;

typedef struct {
	GLint program, vao, vbo, tex, active, blend, srcrgb, dstrgb, srca, dsta;
	GLint viewport[4], scissor, align;
} Saved;

static Display *dpy;
static Window root, target;
static int tx, ty, tw, th;
static int dirty = 1, changed = 1, showcursor;
static Popup popups[MAXPOPUPS];
static size_t npopups;
static GLuint program, vao, vbo, cursortex;
static GLint urect, uopaque;
static unsigned long cursorserial, idmask;
static int (*olderror)(Display *, XErrorEvent *);
static PFNEGLCREATEIMAGEKHRPROC createimage;
static PFNEGLDESTROYIMAGEKHRPROC destroyimage;
static PFNGLEGLIMAGETARGETTEXTURE2DOESPROC imagetexture;

static int
onerror(Display *d, XErrorEvent *e)
{
	if (d == dpy || !olderror)
		return 0;
	return olderror(d, e);
}

static void
drop(Popup *p)
{
	if (p->tex)
		glDeleteTextures(1, &p->tex);
	if (p->image)
		destroyimage(eglGetCurrentDisplay(), p->image);
	if (p->pixmap)
		XFreePixmap(dpy, p->pixmap);
	memset(p, 0, sizeof(*p));
}

static int
bind(Popup *p)
{
	EGLint attr[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };

	XCompositeRedirectWindow(dpy, p->win, CompositeRedirectAutomatic);
	p->pixmap = XCompositeNameWindowPixmap(dpy, p->win);
	XSync(dpy, False);
	p->image = createimage(eglGetCurrentDisplay(), EGL_NO_CONTEXT,
		EGL_NATIVE_PIXMAP_KHR, (EGLClientBuffer)p->pixmap, attr);
	if (!p->image)
		return 0;
	glGenTextures(1, &p->tex);
	glBindTexture(GL_TEXTURE_2D, p->tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	imagetexture(GL_TEXTURE_2D, p->image);
	return 1;
}

static int
belongs(Window w, const XWindowAttributes *wa)
{
	Window owner = None;

	if (w == target || wa->map_state != IsViewable || wa->class != InputOutput)
		return 0;
	if (XGetTransientForHint(dpy, w, &owner) && owner == target)
		return 1;
	return wa->override_redirect && (w & ~idmask) == (target & ~idmask);
}

static void
scan(void)
{
	XWindowAttributes wa;
	Window r, parent, kid, *kids = NULL;
	Popup next[MAXPOPUPS] = { 0 }, *p;
	unsigned int i, n = 0;
	size_t j, count = 0;
	int bw;

	dirty = 0;
	changed = 1;
	if (!XGetWindowAttributes(dpy, target, &wa))
		return;
	tw = wa.width;
	th = wa.height;
	XTranslateCoordinates(dpy, target, root, 0, 0, &tx, &ty, &kid);
	if (!XQueryTree(dpy, root, &r, &parent, &kids, &n))
		return;
	for (i = 0; i < n && count < MAXPOPUPS; i++) {
		if (!XGetWindowAttributes(dpy, kids[i], &wa) || !belongs(kids[i], &wa))
			continue;
		bw = wa.border_width;
		wa.width += 2 * bw;
		wa.height += 2 * bw;
		if (wa.x >= tx + tw || wa.y >= ty + th ||
		    wa.x + wa.width <= tx || wa.y + wa.height <= ty)
			continue;
		p = &next[count];
		for (j = 0; j < npopups; j++)
			if (popups[j].win == kids[i] && popups[j].w == wa.width &&
			    popups[j].h == wa.height && !popups[j].seen) {
				*p = popups[j];
				popups[j].seen = 1;
				break;
			}
		if (!p->win) {
			p->win = kids[i];
			p->w = wa.width;
			p->h = wa.height;
			p->alpha = wa.depth == 32;
			if (!bind(p)) {
				drop(p);
				continue;
			}
		}
		p->x = wa.x;
		p->y = wa.y;
		count++;
	}
	if (kids)
		XFree(kids);
	for (j = 0; j < npopups; j++)
		if (!popups[j].seen)
			drop(&popups[j]);
	memcpy(popups, next, sizeof(popups));
	npopups = count;
}

static void
events(void)
{
	XEvent ev;
	size_t i;

	while (XPending(dpy)) {
		XNextEvent(dpy, &ev);
		switch (ev.type) {
		case UnmapNotify:
			for (i = 0; i < npopups; i++)
				if (popups[i].win == ev.xunmap.window)
					popups[i].w = -1;
			dirty = 1;
			break;
		case MapNotify:
		case ConfigureNotify:
		case DestroyNotify:
		case ReparentNotify:
		case CirculateNotify:
			dirty = 1;
			break;
		}
	}
}

static void
save(Saved *s)
{
	glGetIntegerv(GL_CURRENT_PROGRAM, &s->program);
	glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &s->vao);
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->vbo);
	glGetIntegerv(GL_ACTIVE_TEXTURE, &s->active);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &s->tex);
	glGetIntegerv(GL_BLEND_SRC_RGB, &s->srcrgb);
	glGetIntegerv(GL_BLEND_DST_RGB, &s->dstrgb);
	glGetIntegerv(GL_BLEND_SRC_ALPHA, &s->srca);
	glGetIntegerv(GL_BLEND_DST_ALPHA, &s->dsta);
	glGetIntegerv(GL_VIEWPORT, s->viewport);
	glGetIntegerv(GL_UNPACK_ALIGNMENT, &s->align);
	s->blend = glIsEnabled(GL_BLEND);
	s->scissor = glIsEnabled(GL_SCISSOR_TEST);
}

static void
restore(const Saved *s)
{
	glUseProgram(s->program);
	glBindVertexArray(s->vao);
	glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
	glBindTexture(GL_TEXTURE_2D, s->tex);
	glActiveTexture(s->active);
	glBlendFuncSeparate(s->srcrgb, s->dstrgb, s->srca, s->dsta);
	glViewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
	glPixelStorei(GL_UNPACK_ALIGNMENT, s->align);
	(s->blend ? glEnable : glDisable)(GL_BLEND);
	(s->scissor ? glEnable : glDisable)(GL_SCISSOR_TEST);
}

static void
quad(GLuint tex, int opaque, float x, float y, float w, float h, float vw, float vh)
{
	glBindTexture(GL_TEXTURE_2D, tex);
	glUniform1f(uopaque, opaque);
	glUniform4f(urect, x / vw * 2 - 1, y / vh * 2 - 1, w / vw * 2, h / vh * 2);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void
cursor(float ox, float oy, float scale, float vw, float vh)
{
	XFixesCursorImage *c = XFixesGetCursorImage(dpy);
	unsigned char *px;
	int i, over = 0, n;

	if (!c)
		return;
	for (i = 0; i < (int)npopups; i++)
		over |= c->x >= popups[i].x && c->x < popups[i].x + popups[i].w &&
			c->y >= popups[i].y && c->y < popups[i].y + popups[i].h;
	if (over) {
		if (!cursortex || cursorserial != c->cursor_serial) {
			n = c->width * c->height;
			if ((px = malloc(n * 4))) {
				for (i = 0; i < n; i++) {
					px[i * 4] = c->pixels[i] >> 16;
					px[i * 4 + 1] = c->pixels[i] >> 8;
					px[i * 4 + 2] = c->pixels[i];
					px[i * 4 + 3] = c->pixels[i] >> 24;
				}
				if (!cursortex)
					glGenTextures(1, &cursortex);
				glBindTexture(GL_TEXTURE_2D, cursortex);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, c->width, c->height,
					0, GL_RGBA, GL_UNSIGNED_BYTE, px);
				free(px);
				cursorserial = c->cursor_serial;
			}
		}
		quad(cursortex, 0, ox + (c->x - c->xhot - tx) * scale,
			oy + (c->y - c->yhot - ty) * scale,
			c->width * scale, c->height * scale, vw, vh);
	}
	XFree(c);
}

static void
draw(const gsr_plugin_draw_params *params, void *userdata)
{
	float vw = params->width, vh = params->height, scale, ox, oy;
	Saved s;
	size_t i;

	(void)userdata;
	events();
	if (!dirty && !npopups)
		return;
	save(&s);
	if (dirty)
		scan();
	if (npopups && tw > 0 && th > 0) {
		scale = MIN(vw / tw, vh / th);
		if (abs((int)vw - tw) < 2 && abs((int)vh - th) < 2)
			scale = 1;
		ox = (int)((vw - tw * scale) / 2);
		oy = (int)((vh - th * scale) / 2);
		glUseProgram(program);
		glBindVertexArray(vao);
		glViewport(0, 0, params->width, params->height);
		glDisable(GL_SCISSOR_TEST);
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		for (i = 0; i < npopups; i++)
			quad(popups[i].tex, !popups[i].alpha,
				ox + (popups[i].x - tx) * scale,
				oy + (popups[i].y - ty) * scale,
				popups[i].w * scale, popups[i].h * scale, vw, vh);
		if (showcursor)
			cursor(ox, oy, scale, vw, vh);
	}
	restore(&s);
}

static bool
isdamaged(void *userdata)
{
	(void)userdata;
	events();
	return dirty || changed || npopups;
}

static void
cleardamage(void *userdata)
{
	(void)userdata;
	changed = 0;
}

static GLuint
shader(GLenum type, const char *src)
{
	GLuint s = glCreateShader(type);
	GLint ok = 0;

	glShaderSource(s, 1, &src, NULL);
	glCompileShader(s);
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok)
		fprintf(stderr, "rec popups error: shader does not compile\n");
	return s;
}

static int
makeprogram(void)
{
	const char *vs =
		"#version 300 es\n"
		"layout(location = 0) in vec2 pos;\n"
		"uniform vec4 rect;\n"
		"out vec2 uv;\n"
		"void main() {\n"
		"	uv = pos;\n"
		"	gl_Position = vec4(rect.xy + pos * rect.zw, 0.0, 1.0);\n"
		"}\n";
	const char *fs =
		"#version 300 es\n"
		"precision mediump float;\n"
		"in vec2 uv;\n"
		"uniform sampler2D tex;\n"
		"uniform float opaque;\n"
		"out vec4 color;\n"
		"void main() {\n"
		"	color = texture(tex, uv);\n"
		"	color.a = max(color.a, opaque);\n"
		"}\n";
	const float square[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	GLint ok = 0;

	program = glCreateProgram();
	glAttachShader(program, shader(GL_VERTEX_SHADER, vs));
	glAttachShader(program, shader(GL_FRAGMENT_SHADER, fs));
	glLinkProgram(program);
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	if (!ok)
		return 0;
	urect = glGetUniformLocation(program, "rect");
	uopaque = glGetUniformLocation(program, "opaque");
	glGenVertexArrays(1, &vao);
	glGenBuffers(1, &vbo);
	glBindVertexArray(vao);
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(square), square, GL_STATIC_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
	return 1;
}

bool
gsr_plugin_init(const gsr_plugin_init_params *params, gsr_plugin_init_return *ret)
{
	const char *id = getenv("REC_WINDOW"), *cur = getenv("REC_CURSOR");
	Saved s;
	int ok;

	if (!id || !(target = strtoul(id, NULL, 0)))
		return false;
	if (params->graphics_api != GSR_PLUGIN_GRAPHICS_API_EGL_ES) {
		fprintf(stderr, "rec popups error: needs egl\n");
		return false;
	}
	createimage = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
	destroyimage = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
	imagetexture = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)
		eglGetProcAddress("glEGLImageTargetTexture2DOES");
	if (!createimage || !destroyimage || !imagetexture)
		return false;
	if (!(dpy = XOpenDisplay(NULL)))
		return false;
	olderror = XSetErrorHandler(onerror);
	root = DefaultRootWindow(dpy);
	idmask = xcb_get_setup(XGetXCBConnection(dpy))->resource_id_mask;
	XSelectInput(dpy, root, SubstructureNotifyMask);
	showcursor = !cur || strcmp(cur, "no");
	save(&s);
	ok = makeprogram();
	restore(&s);
	ret->name = "rec-popups";
	ret->version = 1;
	ret->draw = draw;
	ret->is_damaged = isdamaged;
	ret->clear_damage = cleardamage;
	return ok;
}

void
gsr_plugin_deinit(void *userdata)
{
	size_t i;

	(void)userdata;
	for (i = 0; i < npopups; i++)
		drop(&popups[i]);
	npopups = 0;
	if (dpy) {
		XSetErrorHandler(olderror);
		XCloseDisplay(dpy);
		dpy = NULL;
	}
}
