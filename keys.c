#include <limits.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <cairo-xlib.h>
#include <pango/pangocairo.h>
#include <xkbcommon/xkbcommon.h>

typedef struct {
	const char *label;
	const char *cmd;
} Action;

#include "config.h"

#define LEN(a) (sizeof(a) / sizeof((a)[0]))
#define MAXITEMS 12
#define CLICKSLOP 6

typedef struct {
	int x, y, w, h;
} Rect;

typedef struct {
	char text[256];
	int plain, count;
} Item;

static const struct {
	KeySym sym;
	const char *name;
} names[] = {
	{ XK_space, "Space" },
	{ XK_Return, "Enter" },
	{ XK_KP_Enter, "Enter" },
	{ XK_Escape, "Esc" },
	{ XK_BackSpace, "Backspace" },
	{ XK_ISO_Left_Tab, "Tab" },
	{ XK_Prior, "Page Up" },
	{ XK_Next, "Page Down" },
	{ XK_Left, "←" },
	{ XK_Up, "↑" },
	{ XK_Right, "→" },
	{ XK_Down, "↓" },
	{ XK_Print, "Print Screen" },
};

static Display *dpy;
static Window root, win;
static Item items[MAXITEMS];
static int nitems;
static int zoomed, posx, posy;
static Window shownfor;

static int
ignoreerror(Display *d, XErrorEvent *e)
{
	(void)d;
	(void)e;
	return 0;
}

static void
add(const char *text, int plain)
{
	Item *last = nitems ? &items[nitems - 1] : NULL;
	size_t len, skip;

	if (last && plain && last->plain) {
		len = strlen(last->text);
		if (len + strlen(text) >= sizeof(last->text)) {
			skip = g_utf8_offset_to_pointer(last->text, 16) - last->text;
			memmove(last->text, last->text + skip, len - skip + 1);
			len -= skip;
		}
		strcpy(last->text + len, text);
		return;
	}
	if (last && !plain && !last->plain && !strcmp(last->text, text)) {
		last->count++;
		return;
	}
	if (nitems == MAXITEMS)
		memmove(items, items + 1, --nitems * sizeof(items[0]));
	snprintf(items[nitems].text, sizeof(items[nitems].text), "%s", text);
	items[nitems].plain = plain;
	items[nitems++].count = 1;
}

static int
press(int code)
{
	XkbStateRec st;
	KeySym sym = NoSymbol, base;
	unsigned int used;
	char text[64] = "", name[256] = "";
	const char *label = NULL;
	size_t i;
	int combo;

	XkbGetState(dpy, XkbUseCoreKbd, &st);
	XkbLookupKeySym(dpy, code, XkbBuildCoreState(st.mods & ~(ControlMask | Mod1Mask | Mod4Mask), st.group), &used, &sym);
	if (sym == NoSymbol || IsModifierKey(sym) || (sym >= XK_ISO_Lock && sym <= XK_ISO_Last_Group_Lock))
		return 0;
	combo = st.mods & (ControlMask | Mod1Mask | Mod4Mask);
	if (combo && (base = XkbKeycodeToKeysym(dpy, code, 0, 0)) != NoSymbol)
		sym = base;
	if (sym == XK_space && !combo && nitems && items[nitems - 1].plain) {
		add(" ", 1);
		return 1;
	}
	for (i = 0; i < LEN(names) && !label; i++)
		if (names[i].sym == sym)
			label = names[i].name;
	if (!label && xkb_keysym_to_utf8(sym, text, sizeof(text)) > 1 && (unsigned char)text[0] > ' ' && text[0] != 127) {
		if (!combo) {
			add(text, 1);
			return 1;
		}
		if (text[0] >= 'a' && text[0] <= 'z')
			text[0] -= 'a' - 'A';
		label = text;
	}
	if (!label && !(label = XKeysymToString(sym)))
		return 0;
	snprintf(name, sizeof(name), "%s%s%s%s%s",
		st.mods & Mod4Mask ? "Super + " : "",
		st.mods & ControlMask ? "Ctrl + " : "",
		st.mods & Mod1Mask ? "Alt + " : "",
		st.mods & ShiftMask ? "Shift + " : "", label);
	add(name, 0);
	return 1;
}

static int
recorded(char *what, size_t size, Window *w)
{
	const char *dir = getenv("XDG_RUNTIME_DIR");
	char path[PATH_MAX], line[64] = "";
	FILE *f;
	int pid = 0;

	*w = None;
	snprintf(path, sizeof(path), "%s/rec.state", dir ? dir : "");
	if (!(f = fopen(path, "r")))
		return 0;
	if (fscanf(f, "%*s %d", &pid) != 1)
		pid = 0;
	fclose(f);
	if (pid <= 0 || kill(pid, 0) < 0)
		return 0;
	snprintf(path, sizeof(path), "%s/rec.last", dir ? dir : "");
	if (!(f = fopen(path, "r")))
		return 0;
	if (!fgets(what, size, f))
		what[0] = '\0';
	what[strcspn(what, "\n")] = '\0';
	if (fgets(line, sizeof(line), f))
		*w = strtoul(line, NULL, 10);
	fclose(f);
	return what[0] != '\0';
}

static void
attach(Window owner)
{
	static Window prev;

	if (owner == prev)
		return;
	XUnmapWindow(dpy, win);
	if (owner)
		XSetTransientForHint(dpy, win, owner);
	else
		XDeleteProperty(dpy, win, XInternAtom(dpy, "WM_TRANSIENT_FOR", False));
	prev = owner;
}

static Rect
area(Window *owner)
{
	XWindowAttributes wa;
	XRRMonitorInfo *m;
	Rect r = { 0, 0, DisplayWidth(dpy, DefaultScreen(dpy)), DisplayHeight(dpy, DefaultScreen(dpy)) };
	Window kid, w;
	unsigned int mask;
	char what[128] = "", *name;
	int i, n = 0, x, y, wx, wy, on = recorded(what, sizeof(what), owner);

	if (on && *owner && XGetWindowAttributes(dpy, *owner, &wa)) {
		XTranslateCoordinates(dpy, *owner, root, 0, 0, &r.x, &r.y, &kid);
		r.w = wa.width;
		r.h = wa.height;
		return r;
	}
	*owner = None;
	if (on && sscanf(what, "%dx%d+%d+%d", &r.w, &r.h, &r.x, &r.y) == 4)
		return r;
	XQueryPointer(dpy, root, &w, &kid, &x, &y, &wx, &wy, &mask);
	m = XRRGetMonitors(dpy, root, True, &n);
	for (i = 0; i < n; i++) {
		name = XGetAtomName(dpy, m[i].name);
		if (on ? name && !strcmp(name, what) :
		    x >= m[i].x && x < m[i].x + m[i].width && y >= m[i].y && y < m[i].y + m[i].height)
			r = (Rect){ m[i].x, m[i].y, MIN(m[i].width, r.w), MIN(m[i].height, r.h) };
		if (name)
			XFree(name);
	}
	if (m)
		XRRFreeMonitors(m);
	return r;
}

static void
line(GString *s)
{
	int i;

	g_string_truncate(s, 0);
	for (i = 0; i < nitems; i++) {
		if (i)
			g_string_append(s, "   ");
		g_string_append(s, "\xe2\x81\xa8");
		g_string_append(s, items[i].text);
		g_string_append(s, "\xe2\x81\xa9");
		if (items[i].count > 1)
			g_string_append_printf(s, " ×%d", items[i].count);
	}
}

static void
colour(cairo_t *cr, const char *name)
{
	XColor c;

	if (XParseColor(dpy, DefaultColormap(dpy, DefaultScreen(dpy)), name, &c))
		cairo_set_source_rgb(cr, c.red / 65535.0, c.green / 65535.0, c.blue / 65535.0);
}

static void
place(void)
{
	int down = zoomed && !shownfor ? DisplayHeight(dpy, DefaultScreen(dpy)) : 0;

	XMoveWindow(dpy, win, posx, posy + down);
	XFlush(dpy);
}

static int
watchzoom(void)
{
	Atom zoom = XInternAtom(dpy, "_REC_ZOOM", False);
	int event, error;

	XSetSelectionOwner(dpy, XInternAtom(dpy, "_REC_KEYS", False), win, CurrentTime);
	if (!XFixesQueryExtension(dpy, &event, &error))
		return -1;
	XFixesSelectSelectionInput(dpy, root, zoom, XFixesSetSelectionOwnerNotifyMask |
		XFixesSelectionWindowDestroyNotifyMask | XFixesSelectionClientCloseNotifyMask);
	zoomed = XGetSelectionOwner(dpy, zoom) != None;
	return event + XFixesSelectionNotify;
}

static void
draw(void)
{
	static PangoLayout *layout;
	static cairo_surface_t *measure;
	static GString *text;
	PangoFontDescription *font;
	cairo_surface_t *surface;
	cairo_t *cr;
	Window owner;
	Pixmap pix;
	Rect r = area(&owner);
	int w, h, scr = DefaultScreen(dpy);

	if (!layout) {
		text = g_string_new("");
		measure = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1, 1);
		cr = cairo_create(measure);
		layout = pango_cairo_create_layout(cr);
		cairo_destroy(cr);
		font = pango_font_description_from_string(keyfont);
		pango_layout_set_font_description(layout, font);
		pango_font_description_free(font);
		pango_layout_set_auto_dir(layout, FALSE);
		pango_layout_set_single_paragraph_mode(layout, TRUE);
	}
	for (;;) {
		line(text);
		pango_layout_set_text(layout, text->str, -1);
		pango_layout_get_pixel_size(layout, &w, &h);
		w += keypad * 2;
		h += keypad;
		if (w <= r.w - keypad * 2)
			break;
		if (nitems > 1) {
			memmove(items, items + 1, --nitems * sizeof(items[0]));
		} else if (items[0].plain && g_utf8_strlen(items[0].text, -1) > 1) {
			memmove(items[0].text, g_utf8_next_char(items[0].text), strlen(g_utf8_next_char(items[0].text)) + 1);
		} else {
			break;
		}
	}
	pix = XCreatePixmap(dpy, root, w, h, DefaultDepth(dpy, scr));
	surface = cairo_xlib_surface_create(dpy, pix, DefaultVisual(dpy, scr), w, h);
	cr = cairo_create(surface);
	colour(cr, keybg);
	cairo_paint(cr);
	colour(cr, keyfg);
	cairo_move_to(cr, keypad, keypad / 2);
	pango_cairo_show_layout(cr, layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	attach(owner);
	XSetWindowBackgroundPixmap(dpy, win, pix);
	shownfor = owner;
	posx = r.x + (r.w - w) / 2;
	posy = r.y + MAX(r.h - h - keymargin, 0);
	XResizeWindow(dpy, win, w, h);
	place();
	XClearWindow(dpy, win);
	XMapRaised(dpy, win);
	XFreePixmap(dpy, pix);
	XSync(dpy, False);
}

static long
now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000;
}

static int
listen(int minor, const int *types, size_t n)
{
	unsigned char bits[XIMaskLen(XI_LASTEVENT)] = { 0 };
	XIEventMask mask = { XIAllMasterDevices, sizeof(bits), bits };
	int op, event, error, major = 2;
	size_t i;

	if (!XQueryExtension(dpy, "XInputExtension", &op, &event, &error) || XIQueryVersion(dpy, &major, &minor) != Success)
		exit(1);
	for (i = 0; i < n; i++)
		XISetMask(bits, types[i]);
	XISelectEvents(dpy, root, &mask, 1);
	XFlush(dpy);
	return op;
}

static void
makewindow(char *name, int size, XVisualInfo *vi)
{
	XSetWindowAttributes at = { .override_redirect = True };
	XClassHint ch = { name, name };

	at.colormap = XCreateColormap(dpy, root, vi->visual, AllocNone);
	win = XCreateWindow(dpy, root, 0, 0, size, size, 0, vi->depth, InputOutput, vi->visual,
		CWOverrideRedirect | CWColormap | CWBackPixel | CWBorderPixel, &at);
	XSetClassHint(dpy, win, &ch);
	XStoreName(dpy, win, name);
	XShapeCombineRectangles(dpy, win, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
}

static void
ring(XVisualInfo *vi, int size, int button, int width)
{
	char sel[32];
	cairo_surface_t *surface;
	cairo_t *cr;
	XWindowAttributes wa;
	Pixmap pix, mask;
	GC gc;
	int edge;

	pix = XCreatePixmap(dpy, root, size, size, vi->depth);
	surface = cairo_xlib_surface_create(dpy, pix, vi->visual, size, size);
	cr = cairo_create(surface);
	cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
	colour(cr, clickcolors[button - 1]);
	cairo_set_line_width(cr, width);
	cairo_arc(cr, size / 2.0, size / 2.0, (size - width) / 2.0 - 1, 0, 2 * G_PI);
	cairo_stroke(cr);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	snprintf(sel, sizeof(sel), "_NET_WM_CM_S%d", DefaultScreen(dpy));
	edge = XGetSelectionOwner(dpy, XInternAtom(dpy, sel, False)) ? 2 : 0;
	mask = XCreatePixmap(dpy, root, size, size, 1);
	gc = XCreateGC(dpy, mask, 0, NULL);
	XFillRectangle(dpy, mask, gc, 0, 0, size, size);
	XSetForeground(dpy, gc, 1);
	XSetLineAttributes(dpy, gc, width + edge, LineSolid, CapButt, JoinMiter);
	XDrawArc(dpy, mask, gc, width / 2 + 1, width / 2 + 1, size - width - 2, size - width - 2, 0, 360 * 64);
	XFreeGC(dpy, gc);
	XSetWindowBackgroundPixmap(dpy, win, pix);
	XGetWindowAttributes(dpy, win, &wa);
	if (wa.map_state == IsUnmapped) {
		XShapeCombineMask(dpy, win, ShapeBounding, 0, 0, None, ShapeSet);
		XMapRaised(dpy, win);
	}
	XClearWindow(dpy, win);
	XShapeCombineMask(dpy, win, ShapeBounding, 0, 0, mask, ShapeSet);
	XClearWindow(dpy, win);
	XFreePixmap(dpy, mask);
	XFreePixmap(dpy, pix);
}

static int
follow(int size)
{
	Window w, kid;
	unsigned int mask;
	int x, y, wx, wy;

	if (!XQueryPointer(dpy, root, &w, &kid, &x, &y, &wx, &wy, &mask))
		return 0;
	XMoveWindow(dpy, win, x - size / 2, y - size / 2);
	return mask & (Button1Mask | Button2Mask | Button3Mask);
}

static void
showclicks(void)
{
	const int types[] = { XI_RawButtonPress };
	const int size = MAX(clicksize, clickwidth * 4 + 4);
	const Atom busy = XInternAtom(dpy, "_REC_DRAW", False);
	struct pollfd fd = { ConnectionNumber(dpy), POLLIN, 0 };
	XVisualInfo vi;
	Window owner;
	XEvent ev;
	char what[128];
	long thin = 0, hide = 0, left, t;
	int op, button, held = 0, last = 1;

	if (!XMatchVisualInfo(dpy, DefaultScreen(dpy), 32, TrueColor, &vi) &&
	    !XMatchVisualInfo(dpy, DefaultScreen(dpy), DefaultDepth(dpy, DefaultScreen(dpy)), TrueColor, &vi))
		exit(1);
	makewindow("rec-clicks", size, &vi);
	op = listen(2, types, LEN(types));
	for (;;) {
		while (XPending(dpy)) {
			XNextEvent(dpy, &ev);
			if (ev.type != GenericEvent || ev.xcookie.extension != op || !XGetEventData(dpy, &ev.xcookie))
				continue;
			button = ((XIRawEvent *)ev.xcookie.data)->detail;
			if (button >= 1 && button <= (int)LEN(clickcolors) && !XGetSelectionOwner(dpy, busy)) {
				last = button;
				recorded(what, sizeof(what), &owner);
				attach(owner);
				held = 1;
				follow(size);
				ring(&vi, size, button, clickwidth * 2);
				XMapRaised(dpy, win);
				thin = now() + clicktime / 3;
				hide = now() + clicktime;
			}
			XFreeEventData(dpy, &ev.xcookie);
		}
		t = now();
		if (held && !(held = follow(size)))
			hide = MAX(hide, t + clicktime / 2);
		if (thin && !held && t >= thin) {
			ring(&vi, size, last, clickwidth);
			XRaiseWindow(dpy, win);
			thin = 0;
		}
		if (hide && !held && t >= hide) {
			XUnmapWindow(dpy, win);
			hide = 0;
		}
		XFlush(dpy);
		left = held ? 16 : thin ? thin - t : hide ? hide - t : -1;
		if (!XPending(dpy))
			poll(&fd, 1, left);
	}
}

static void
showkeys(void)
{
	const int types[] = { XI_RawKeyPress };
	struct pollfd fd = { ConnectionNumber(dpy), POLLIN, 0 };
	XVisualInfo vi = { .visual = DefaultVisual(dpy, DefaultScreen(dpy)), .depth = DefaultDepth(dpy, DefaultScreen(dpy)) };
	XEvent ev;
	long left, hide = 0;
	int op, changed, zoomevent;

	makewindow("rec-keys", 1, &vi);
	zoomevent = watchzoom();
	op = listen(0, types, LEN(types));
	for (;;) {
		changed = 0;
		while (XPending(dpy)) {
			XNextEvent(dpy, &ev);
			if (ev.type == MappingNotify) {
				XRefreshKeyboardMapping(&ev.xmapping);
			} else if (ev.type == zoomevent) {
				zoomed = ((XFixesSelectionNotifyEvent *)&ev)->owner != None;
				place();
			} else if (ev.type == GenericEvent && ev.xcookie.extension == op && XGetEventData(dpy, &ev.xcookie)) {
				if (ev.xcookie.evtype == XI_RawKeyPress)
					changed |= press(((XIRawEvent *)ev.xcookie.data)->detail);
				XFreeEventData(dpy, &ev.xcookie);
			}
		}
		if (changed) {
			draw();
			hide = now() + keytime;
		}
		left = hide ? hide - now() : -1;
		if (hide && left <= 0) {
			XUnmapWindow(dpy, win);
			XFlush(dpy);
			nitems = 0;
			hide = 0;
			left = -1;
		}
		if (!XPending(dpy))
			poll(&fd, 1, left);
	}
}

static int
heldkey(void)
{
	char keys[32];
	KeySym sym;
	int i;

	XQueryKeymap(dpy, keys);
	for (i = 8; i < 256; i++) {
		if (!(keys[i / 8] & (1 << i % 8)))
			continue;
		sym = XkbKeycodeToKeysym(dpy, i, 0, 0);
		if (sym != NoSymbol && !IsModifierKey(sym))
			return i;
	}
	return 0;
}

static int
isdown(int code)
{
	char keys[32];

	XQueryKeymap(dpy, keys);
	return code && keys[code / 8] & (1 << code % 8);
}

enum { PEN, ARROW, CIRCLE };

typedef struct {
	double x, y;
} Point;

typedef struct {
	Point *at;
	size_t n, size;
	int kind;
} Stroke;

static Stroke stroke, *strokes;
static size_t nstrokes;

static void
addpoint(double x, double y)
{
	Point *p = stroke.at, *last = stroke.n ? &stroke.at[stroke.n - 1] : NULL;

	if (stroke.kind != PEN && stroke.n > 1) {
		*last = (Point){ x, y };
		return;
	}
	if (last && hypot(x - last->x, y - last->y) < 2)
		return;
	if (stroke.n == stroke.size) {
		if (!(p = realloc(p, (stroke.size + 256) * sizeof(*p))))
			return;
		stroke.at = p;
		stroke.size += 256;
	}
	stroke.at[stroke.n++] = (Point){ x, y };
}

static Rect
strokebox(size_t from)
{
	double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
	int pad = drawwidth * 6 + 4;
	size_t i;

	for (i = from; i < stroke.n; i++) {
		x0 = fmin(x0, stroke.at[i].x);
		y0 = fmin(y0, stroke.at[i].y);
		x1 = fmax(x1, stroke.at[i].x);
		y1 = fmax(y1, stroke.at[i].y);
	}
	return (Rect){ x0 - pad, y0 - pad, x1 - x0 + 2 * pad, y1 - y0 + 2 * pad };
}

static void
drawstroke(cairo_t *cr, int width, size_t from, int whole)
{
	Point a = stroke.at[0], b = stroke.at[stroke.n - 1], p, q;
	double len = hypot(b.x - a.x, b.y - a.y), head = fmin(drawwidth * 5, len), ux, uy;
	size_t i;

	colour(cr, drawcolor);
	cairo_set_line_width(cr, width);
	cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
	cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
	if (stroke.kind == ARROW && len > 1) {
		ux = (b.x - a.x) / len;
		uy = (b.y - a.y) / len;
		cairo_move_to(cr, a.x, a.y);
		cairo_line_to(cr, b.x - ux * head * 0.7, b.y - uy * head * 0.7);
		cairo_stroke(cr);
		cairo_move_to(cr, b.x, b.y);
		cairo_line_to(cr, b.x - ux * head - uy * head * 0.55, b.y - uy * head + ux * head * 0.55);
		cairo_line_to(cr, b.x - ux * head + uy * head * 0.55, b.y - uy * head - ux * head * 0.55);
		cairo_close_path(cr);
		cairo_fill_preserve(cr);
		cairo_set_line_width(cr, width - drawwidth + 1);
		cairo_stroke(cr);
	} else if (stroke.kind == CIRCLE && fabs(b.x - a.x) > 1 && fabs(b.y - a.y) > 1) {
		cairo_save(cr);
		cairo_translate(cr, (a.x + b.x) / 2, (a.y + b.y) / 2);
		cairo_scale(cr, fabs(b.x - a.x) / 2, fabs(b.y - a.y) / 2);
		cairo_new_sub_path(cr);
		cairo_arc(cr, 0, 0, 1, 0, 2 * G_PI);
		cairo_restore(cr);
		cairo_stroke(cr);
	} else if (stroke.kind == PEN) {
		if (from)
			a = (Point){ (stroke.at[from].x + stroke.at[from + 1].x) / 2, (stroke.at[from].y + stroke.at[from + 1].y) / 2 };
		cairo_move_to(cr, a.x, a.y);
		for (i = from + 1; i + 1 < stroke.n; i++) {
			cairo_get_current_point(cr, &p.x, &p.y);
			q = stroke.at[i];
			b = (Point){ (q.x + stroke.at[i + 1].x) / 2, (q.y + stroke.at[i + 1].y) / 2 };
			cairo_curve_to(cr, p.x + (q.x - p.x) * 2 / 3, p.y + (q.y - p.y) * 2 / 3,
				b.x + (q.x - b.x) * 2 / 3, b.y + (q.y - b.y) * 2 / 3, b.x, b.y);
		}
		b = stroke.at[stroke.n - 1];
		if (whole)
			cairo_line_to(cr, b.x, b.y);
		cairo_stroke(cr);
	}
}

static void
cut(Window to, size_t from, int whole)
{
	Rect b = strokebox(from);
	Pixmap mask = XCreatePixmap(dpy, root, b.w, b.h, 1);
	cairo_surface_t *surface = cairo_xlib_surface_create_for_bitmap(dpy, mask, DefaultScreenOfDisplay(dpy), b.w, b.h);
	cairo_t *cr = cairo_create(surface);

	cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
	cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
	cairo_translate(cr, -b.x, -b.y);
	drawstroke(cr, drawwidth + 3, from, whole);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	XShapeCombineMask(dpy, to, ShapeBounding, b.x, b.y, mask, ShapeUnion);
	XFreePixmap(dpy, mask);
}

static int
moved(void)
{
	size_t i;

	for (i = 1; i < stroke.n; i++)
		if (hypot(stroke.at[i].x - stroke.at[0].x, stroke.at[i].y - stroke.at[0].y) > CLICKSLOP)
			return 1;
	return 0;
}

static int
keep(void)
{
	Stroke *p = realloc(strokes, (nstrokes + 1) * sizeof(*p));

	if (!p)
		return 0;
	strokes = p;
	strokes[nstrokes++] = stroke;
	stroke = (Stroke){ 0 };
	return 1;
}

static volatile sig_atomic_t pressed = 1;

static void
onpress(int sig)
{
	(void)sig;
	pressed = 1;
}

static int
drawscreen(void)
{
	const struct timespec tick = { 0, 8000000 }, watch = { 0, 500000000 };
	struct pollfd fd = { ConnectionNumber(dpy), POLLIN, 0 };
	const int w = DisplayWidth(dpy, DefaultScreen(dpy)), h = DisplayHeight(dpy, DefaultScreen(dpy));
	const Atom busy = XInternAtom(dpy, "_REC_DRAW", False);
	XVisualInfo vi;
	XWindowAttributes wa;
	Window owner, shape, kept;
	Pixmap done, frame;
	cairo_surface_t *surface;
	cairo_t *cr;
	Cursor cross;
	Rect box, old = { 0 };
	sigset_t none, usr;
	XEvent ev;
	GC gc;
	char what[128];
	long since = 0, painted = 0;
	size_t i, part = 0;
	int key = 0, drawing = 0, waiting = 0, button = 0, used = 0, seen = 0, changed = 0, finish, undo;

	if (!XMatchVisualInfo(dpy, DefaultScreen(dpy), 32, TrueColor, &vi))
		return 1;
	sigemptyset(&none);
	sigemptyset(&usr);
	sigaddset(&usr, SIGUSR1);
	sigprocmask(SIG_BLOCK, &usr, NULL);
	signal(SIGUSR1, onpress);
	makewindow("rec-draw", 1, &vi);
	XResizeWindow(dpy, win, w, h);
	shape = XCreateSimpleWindow(dpy, root, 0, 0, w, h, 0, 0, 0);
	kept = XCreateSimpleWindow(dpy, root, 0, 0, w, h, 0, 0, 0);
	XShapeCombineRectangles(dpy, kept, ShapeBounding, 0, 0, NULL, 0, ShapeSet, Unsorted);
	done = XCreatePixmap(dpy, root, w, h, 32);
	frame = XCreatePixmap(dpy, root, w, h, 32);
	gc = XCreateGC(dpy, done, 0, NULL);
	XSetForeground(dpy, gc, 0);
	XFillRectangle(dpy, done, gc, 0, 0, w, h);
	XFillRectangle(dpy, frame, gc, 0, 0, w, h);
	XSetWindowBackgroundPixmap(dpy, win, frame);
	surface = cairo_xlib_surface_create(dpy, frame, vi.visual, w, h);
	cr = cairo_create(surface);
	cross = XCreateFontCursor(dpy, XC_crosshair);
	for (;;) {
		if (pressed) {
			pressed = 0;
			waiting = !drawing && (key = heldkey());
		}
		if (waiting) {
			waiting = isdown(key);
			if (waiting && XGrabPointer(dpy, root, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
			    GrabModeAsync, GrabModeAsync, None, cross, CurrentTime) == GrabSuccess) {
				recorded(what, sizeof(what), &owner);
				attach(owner);
				XGetWindowAttributes(dpy, win, &wa);
				if (wa.map_state == IsUnmapped)
					XShapeCombineMask(dpy, win, ShapeBounding, 0, 0, None, ShapeSet);
				XMapRaised(dpy, win);
				XShapeCombineShape(dpy, win, ShapeBounding, 0, 0, kept, ShapeBounding, ShapeSet);
				XSetSelectionOwner(dpy, busy, win, CurrentTime);
				drawing = 1;
				waiting = used = 0;
				since = now();
			}
		}
		if (!drawing && !waiting && !nstrokes)
			return 0;
		finish = undo = 0;
		while (XPending(dpy) && !finish) {
			XNextEvent(dpy, &ev);
			if (ev.type == ButtonPress && drawing && !button && (ev.xbutton.button == Button1 || ev.xbutton.button == Button3)) {
				button = ev.xbutton.button;
				stroke.n = 0;
				stroke.kind = button == Button3 || ev.xbutton.state & Mod1Mask ? ARROW : ev.xbutton.state & ShiftMask ? CIRCLE : PEN;
				addpoint(ev.xbutton.x_root, ev.xbutton.y_root);
				old = strokebox(0);
				part = 0;
				used = 1;
				changed = stroke.kind == PEN;
			} else if (ev.type == MotionNotify && button) {
				addpoint(ev.xmotion.x_root, ev.xmotion.y_root);
				changed = 1;
			} else if (ev.type == ButtonRelease && button && (int)ev.xbutton.button == button) {
				finish = 1;
			}
		}
		if (button && !isdown(key))
			finish = 1;
		if ((changed || finish) && (stroke.kind == PEN || moved()) && (finish || now() - painted >= 12)) {
			if (stroke.kind == PEN && !finish) {
				box = strokebox(part);
				cairo_surface_mark_dirty(surface);
				drawstroke(cr, drawwidth, part, stroke.n == 1);
				cairo_surface_flush(surface);
				cut(win, part, stroke.n == 1);
				if (stroke.n > 2)
					part = stroke.n - 2;
			} else {
				box = strokebox(0);
				if (stroke.kind == PEN)
					old = box;
				XCopyArea(dpy, done, frame, gc, old.x, old.y, old.w, old.h, old.x, old.y);
				cairo_surface_mark_dirty(surface);
				drawstroke(cr, drawwidth, 0, 1);
				cairo_surface_flush(surface);
				XClearArea(dpy, win, old.x, old.y, old.w, old.h, False);
				XShapeCombineShape(dpy, shape, ShapeBounding, 0, 0, kept, ShapeBounding, ShapeSet);
				cut(shape, 0, 1);
				XShapeCombineShape(dpy, win, ShapeBounding, 0, 0, shape, ShapeBounding, ShapeSet);
			}
			XClearArea(dpy, win, box.x, box.y, box.w, box.h, False);
			old = box;
			painted = now();
			changed = 0;
		}
		if (finish) {
			if ((stroke.kind == PEN || moved()) && keep()) {
				XCopyArea(dpy, frame, done, gc, old.x, old.y, old.w, old.h, old.x, old.y);
				XShapeCombineShape(dpy, kept, ShapeBounding, 0, 0, shape, ShapeBounding, ShapeSet);
			} else {
				undo = 1;
			}
			if (undo && button == Button3 && nstrokes)
				free(strokes[--nstrokes].at);
			button = changed = 0;
		}
		if (undo) {
			XFillRectangle(dpy, frame, gc, 0, 0, w, h);
			XClearWindow(dpy, win);
			cairo_surface_mark_dirty(surface);
			XShapeCombineRectangles(dpy, kept, ShapeBounding, 0, 0, NULL, 0, ShapeSet, Unsorted);
			free(stroke.at);
			for (i = 0; i < nstrokes; i++) {
				stroke = strokes[i];
				drawstroke(cr, drawwidth, 0, 1);
				cut(kept, 0, 1);
			}
			stroke = (Stroke){ 0 };
			cairo_surface_flush(surface);
			XCopyArea(dpy, frame, done, gc, 0, 0, w, h, 0, 0);
			XShapeCombineShape(dpy, win, ShapeBounding, 0, 0, kept, ShapeBounding, ShapeSet);
			XClearWindow(dpy, win);
		}
		if (drawing && !isdown(key)) {
			drawing = 0;
			XUngrabPointer(dpy, CurrentTime);
			XSetSelectionOwner(dpy, busy, None, CurrentTime);
			if (!nstrokes || (!used && now() - since < 300))
				return 0;
		}
		if (!drawing) {
			if (recorded(what, sizeof(what), &owner))
				seen = 1;
			else if (seen)
				return 0;
		}
		XFlush(dpy);
		if (!XPending(dpy) && !pressed)
			ppoll(&fd, 1, drawing || waiting ? &tick : &watch, &none);
	}
}

int
main(int argc, char *argv[])
{
	if (!(dpy = XOpenDisplay(NULL)))
		return 1;
	XSetErrorHandler(ignoreerror);
	root = DefaultRootWindow(dpy);
	if (argc == 2 && !strcmp(argv[1], "clicks"))
		showclicks();
	else if (argc == 2 && !strcmp(argv[1], "draw"))
		return drawscreen();
	else
		showkeys();
	return 0;
}
