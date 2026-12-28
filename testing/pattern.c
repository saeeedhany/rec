#include <X11/Xlib.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>

int
main(int argc, char *argv[])
{
	static const unsigned long colors[] = { 0xff0000, 0x00ff00, 0x0000ff, 0xffffff };
	XSetWindowAttributes wa = { .override_redirect = True };
	Display *dpy;
	Window win;
	XEvent ev;
	GC gc;
	int x, y, w, h, i, on = 0;

	if (argc != 5 || !(dpy = XOpenDisplay(NULL)))
		return 1;
	x = atoi(argv[1]);
	y = atoi(argv[2]);
	w = atoi(argv[3]);
	h = atoi(argv[4]);
	win = XCreateWindow(dpy, DefaultRootWindow(dpy), x, y, w, h, 0, CopyFromParent,
		InputOutput, CopyFromParent, CWOverrideRedirect, &wa);
	gc = XCreateGC(dpy, win, 0, NULL);
	XSelectInput(dpy, win, StructureNotifyMask);
	XMapWindow(dpy, win);
	do
		XNextEvent(dpy, &ev);
	while (ev.type != MapNotify);
	printf("%lu\n", win);
	fflush(stdout);
	for (;; on = !on) {
		while (XPending(dpy))
			XNextEvent(dpy, &ev);
		for (i = 0; i < 4; i++) {
			XSetForeground(dpy, gc, colors[i]);
			XFillRectangle(dpy, win, gc, i % 2 * (w / 2), i / 2 * (h / 2), w / 2, h / 2);
		}
		XSetForeground(dpy, gc, on ? 0xffff00 : 0x000000);
		XFillRectangle(dpy, win, gc, w / 2 - 20, h / 2 - 20, 40, 40);
		XFlush(dpy);
		poll(NULL, 0, 200);
	}
}
