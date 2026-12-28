#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/scrnsaver.h>
#include <X11/keysym.h>

typedef struct {
	const char *label;
	const char *cmd;
} Action;

#include "config.h"

#define LEN(a) (sizeof(a) / sizeof((a)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MAXARGS 128
#define DISKCHECK 2
#define MICON (SIGRTMIN + 7)
#define MICOFF (SIGRTMIN + 8)
#define ZOOMIN (SIGRTMIN + 9)
#define ZOOMOUT (SIGRTMIN + 10)

static const char alloutput[] = "default_output";
static const char allsound[] = "all sound";

typedef struct {
	int x, y, w, h;
} Rect;

typedef struct {
	char what[128];
	Window window;
	int sound;
} Target;

typedef struct {
	const char *name;
	int (*pick)(Target *);
} Mode;

static int pickselect(Target *t);
static int pickarea(Target *t);
static int pickfull(Target *t);
static int picklast(Target *t);
static int picksound(Target *t);

static const Mode modes[] = {
	{ "select", pickselect },
	{ "area",   pickarea },
	{ "full",   pickfull },
	{ "last",   picklast },
	{ "sound",  picksound },
};

static Display *dpy;
static Window root;
static sigset_t sigs;
static int lockfd = -1;
static long limit;
static int diskfull;
static const char *limittext;
static char lockpath[PATH_MAX], logpath[PATH_MAX], statepath[PATH_MAX], lastpath[PATH_MAX], micpath[PATH_MAX], apppath[PATH_MAX];

static pid_t
spawn(const char **argv)
{
	pid_t pid = fork();

	if (pid == 0) {
		sigprocmask(SIG_UNBLOCK, &sigs, NULL);
		execvp(argv[0], (char **)argv);
		_exit(127);
	}
	return pid;
}

static void
notifyfor(const char *ms, const char *title, const char *body)
{
	const char *argv[MAXARGS];
	size_t n = 0, i;
	pid_t pid;

	fprintf(stderr, "rec: %s: %s\n", title, body);
	if (!notifycmd[0])
		return;
	for (i = 0; notifycmd[i] && n < MAXARGS - 6; i++)
		argv[n++] = notifycmd[i];
	if (ms) {
		argv[n++] = "-t";
		argv[n++] = ms;
	}
	argv[n++] = "--";
	argv[n++] = title;
	argv[n++] = body;
	argv[n] = NULL;
	if ((pid = spawn(argv)) > 0)
		while (waitpid(pid, NULL, 0) < 0 && errno == EINTR);
}

static void
notify(const char *title, const char *body)
{
	notifyfor(NULL, title, body);
}

static void
die(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	notify("recording failed", buf);
	exit(1);
}

static void
format(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= size)
		die("text too long");
}

static int
ignoreerror(Display *d, XErrorEvent *e)
{
	(void)d;
	(void)e;
	return 0;
}

static void
opendisplay(void)
{
	XSetErrorHandler(ignoreerror);
	if (!(dpy = XOpenDisplay(NULL)))
		die("cannot open display");
	root = DefaultRootWindow(dpy);
}

static void
grab(void)
{
	struct timespec ts = { 0, 10000000 };
	Cursor cross = XCreateFontCursor(dpy, XC_crosshair);
	int i, ptr = 0, kbd = 0;

	for (i = 0; i < 100 && !(ptr && kbd); i++) {
		if (!ptr)
			ptr = XGrabPointer(dpy, root, False,
				ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
				GrabModeAsync, GrabModeAsync, None, cross,
				CurrentTime) == GrabSuccess;
		if (!kbd)
			kbd = XGrabKeyboard(dpy, root, False, GrabModeAsync,
				GrabModeAsync, CurrentTime) == GrabSuccess;
		if (!(ptr && kbd))
			nanosleep(&ts, NULL);
	}
	if (!(ptr && kbd))
		die("cannot grab the pointer and keyboard");
}

static void
ungrab(void)
{
	XUngrabPointer(dpy, CurrentTime);
	XUngrabKeyboard(dpy, CurrentTime);
	XSync(dpy, False);
}

static void
makeborder(Window *b)
{
	XSetWindowAttributes wa = { 0 };
	XColor c, exact;
	int i, scr = DefaultScreen(dpy);

	wa.override_redirect = True;
	wa.background_pixel = WhitePixel(dpy, scr);
	if (XAllocNamedColor(dpy, DefaultColormap(dpy, scr), bordercolor, &c, &exact))
		wa.background_pixel = c.pixel;
	for (i = 0; i < 4; i++)
		b[i] = XCreateWindow(dpy, root, 0, 0, 1, 1, 0, CopyFromParent,
			InputOutput, CopyFromParent,
			CWOverrideRedirect | CWBackPixel, &wa);
}

static void
drawborder(Window *b, Rect r)
{
	int i, bw = MAX(borderwidth, 1);

	XMoveResizeWindow(dpy, b[0], r.x - bw, r.y - bw, r.w + 2 * bw, bw);
	XMoveResizeWindow(dpy, b[1], r.x - bw, r.y + r.h, r.w + 2 * bw, bw);
	XMoveResizeWindow(dpy, b[2], r.x - bw, r.y, bw, r.h);
	XMoveResizeWindow(dpy, b[3], r.x + r.w, r.y, bw, r.h);
	for (i = 0; i < 4; i++)
		XMapRaised(dpy, b[i]);
	XFlush(dpy);
}

static int
pickpoint(int drag, Rect *r)
{
	XEvent ev, next;
	Window border[4];
	int i, down = 0, done = 0, ok = 0, moved = 0, sx = 0, sy = 0;

	grab();
	makeborder(border);
	while (!done && !XNextEvent(dpy, &ev)) {
		switch (ev.type) {
		case KeyPress:
			if (XLookupKeysym(&ev.xkey, 0) == XK_Escape)
				done = 1;
			break;
		case ButtonPress:
			if (ev.xbutton.button == Button1) {
				down = 1;
				sx = ev.xbutton.x_root;
				sy = ev.xbutton.y_root;
			} else if (ev.xbutton.button == Button3) {
				done = 1;
			}
			break;
		case MotionNotify:
			while (XCheckTypedEvent(dpy, MotionNotify, &next))
				ev = next;
			if (!down || !drag)
				break;
			r->x = MIN(sx, ev.xmotion.x_root);
			r->y = MIN(sy, ev.xmotion.y_root);
			r->w = abs(ev.xmotion.x_root - sx) + 1;
			r->h = abs(ev.xmotion.y_root - sy) + 1;
			if (moved || MAX(r->w, r->h) > mindrag) {
				moved = 1;
				drawborder(border, *r);
			}
			break;
		case ButtonRelease:
			if (ev.xbutton.button != Button1 || !down)
				break;
			r->x = MIN(sx, ev.xbutton.x_root);
			r->y = MIN(sy, ev.xbutton.y_root);
			r->w = abs(ev.xbutton.x_root - sx) + 1;
			r->h = abs(ev.xbutton.y_root - sy) + 1;
			if (!drag || MAX(r->w, r->h) <= mindrag) {
				r->x = sx;
				r->y = sy;
				r->w = r->h = 0;
			}
			done = ok = 1;
			break;
		}
	}
	for (i = 0; i < 4; i++)
		XDestroyWindow(dpy, border[i]);
	ungrab();
	return ok;
}

static int
isclient(Window w)
{
	Atom type, state = XInternAtom(dpy, "WM_STATE", False);
	unsigned long n, left;
	unsigned char *data = NULL;
	int fmt;

	if (XGetWindowProperty(dpy, w, state, 0, 0, False, AnyPropertyType,
			&type, &fmt, &n, &left, &data) != Success)
		return 0;
	if (data)
		XFree(data);
	return type != None;
}

static Window
findclient(Window w)
{
	Window r, p, found = None, *kids = NULL;
	unsigned int i, n = 0;

	if (isclient(w))
		return w;
	if (!XQueryTree(dpy, w, &r, &p, &kids, &n))
		return None;
	for (i = n; i > 0 && !found; i--)
		found = findclient(kids[i - 1]);
	if (kids)
		XFree(kids);
	return found;
}

static Window
windowat(int x, int y)
{
	Window kid = None, client;
	int dx, dy;

	XTranslateCoordinates(dpy, root, root, x, y, &dx, &dy, &kid);
	if (kid == None)
		die("no window at that spot");
	client = findclient(kid);
	return client ? client : kid;
}

static void
setregion(Target *t, Rect r)
{
	int sw = DisplayWidth(dpy, DefaultScreen(dpy));
	int sh = DisplayHeight(dpy, DefaultScreen(dpy));
	int x = MAX(r.x, 0), y = MAX(r.y, 0);
	int w = (MIN(r.x + r.w, sw) - x) & ~1;
	int h = (MIN(r.y + r.h, sh) - y) & ~1;

	if (w < 2 || h < 2)
		die("that area is too small");
	format(t->what, sizeof(t->what), "%dx%d+%d+%d", w, h, x, y);
}

static int
pickselect(Target *t)
{
	Rect r;

	if (!pickpoint(1, &r))
		return 0;
	if (r.w)
		setregion(t, r);
	else
		t->window = windowat(r.x, r.y);
	if (t->window)
		format(t->what, sizeof(t->what), "%lu", t->window);
	return 1;
}

static int
pickarea(Target *t)
{
	XWindowAttributes wa;
	Window w, kid;
	Rect r;

	if (!pickpoint(0, &r))
		return 0;
	w = windowat(r.x, r.y);
	if (!XGetWindowAttributes(dpy, w, &wa))
		die("that window is gone");
	XTranslateCoordinates(dpy, w, root, 0, 0, &r.x, &r.y, &kid);
	r.w = wa.width;
	r.h = wa.height;
	setregion(t, r);
	return 1;
}

static int
pickfull(Target *t)
{
	XRRMonitorInfo *m;
	Window r, kid;
	unsigned int mask;
	int i, n = 0, x, y, wx, wy, cur = 0;
	char *name;

	XQueryPointer(dpy, root, &r, &kid, &x, &y, &wx, &wy, &mask);
	m = XRRGetMonitors(dpy, root, True, &n);
	if (!m || n < 1)
		die("no monitor found");
	for (i = 0; i < n; i++)
		if (x >= m[i].x && x < m[i].x + m[i].width &&
		    y >= m[i].y && y < m[i].y + m[i].height)
			cur = i;
	name = XGetAtomName(dpy, m[cur].name);
	format(t->what, sizeof(t->what), "%s", name);
	XFree(name);
	XRRFreeMonitors(m);
	return 1;
}

static void
identify(Window w, char *buf, size_t size)
{
	XClassHint ch = { 0 };
	Atom type, prop = XInternAtom(dpy, "_NET_WM_PID", False);
	unsigned long n = 0, left, pid = 0;
	unsigned char *data = NULL;
	int fmt;

	if (XGetWindowProperty(dpy, w, prop, 0, 1, False, XA_CARDINAL,
			&type, &fmt, &n, &left, &data) == Success && data) {
		if (n == 1 && fmt == 32)
			pid = *(unsigned long *)data;
		XFree(data);
	}
	XGetClassHint(dpy, w, &ch);
	snprintf(buf, size, "%lu %s", pid, ch.res_class ? ch.res_class : "");
	buf[strcspn(buf, "\n")] = '\0';
	if (ch.res_name)
		XFree(ch.res_name);
	if (ch.res_class)
		XFree(ch.res_class);
}

static int
picksound(Target *t)
{
	t->sound = 1;
	return 1;
}

static void
remember(const Target *t)
{
	char who[256] = "";
	FILE *f;

	if (t->window)
		identify(t->window, who, sizeof(who));
	if (!(f = fopen(lastpath, "w")))
		return;
	fprintf(f, "%s\n%lu\n%s\n", t->what, t->window, who);
	fclose(f);
}

static int
picklast(Target *t)
{
	XWindowAttributes wa;
	char id[32] = "", who[256] = "", now[256];
	FILE *f = fopen(lastpath, "r");

	if (!f)
		die("nothing to repeat yet");
	if (!fgets(t->what, sizeof(t->what), f) || !fgets(id, sizeof(id), f) ||
	    !fgets(who, sizeof(who), f))
		die("cannot read the last target");
	fclose(f);
	t->what[strcspn(t->what, "\n")] = '\0';
	t->sound = !t->what[0];
	who[strcspn(who, "\n")] = '\0';
	if (!(t->window = strtoul(id, NULL, 10)))
		return 1;
	if (!XGetWindowAttributes(dpy, t->window, &wa))
		die("the last window is closed");
	identify(t->window, now, sizeof(now));
	if (strcmp(who, now))
		die("the last window is closed");
	return 1;
}

static void
makedirs(const char *path)
{
	char buf[PATH_MAX], *p;

	format(buf, sizeof(buf), "%s", path);
	for (p = buf + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = '\0';
		mkdir(buf, 0755);
		*p = '/';
	}
	if (mkdir(buf, 0755) < 0 && errno != EEXIST)
		die("cannot create %s: %s", buf, strerror(errno));
}

static void
outputdir(char *dir, size_t size)
{
	const char *home = getenv("HOME");

	if (!strncmp(outdir, "~/", 2) && home)
		format(dir, size, "%s/%s", home, outdir + 2);
	else
		format(dir, size, "%s", outdir);
	makedirs(dir);
}

static long
diskfree(void)
{
	static char dir[PATH_MAX];
	struct statvfs st;

	if (!dir[0])
		outputdir(dir, sizeof(dir));
	if (statvfs(dir, &st) < 0)
		return LONG_MAX;
	return (double)st.f_bavail * st.f_frsize / 1e6;
}

static void
makename(char *buf, size_t size, const char *fmt, const char *type)
{
	char dir[PATH_MAX], stamp[256];
	time_t now = time(NULL);
	int i;

	outputdir(dir, sizeof(dir));
	if (!strftime(stamp, sizeof(stamp), fmt, localtime(&now)))
		die("bad file name format: %s", fmt);
	format(buf, size, "%s/%s.%s", dir, stamp, type);
	for (i = 2; !access(buf, F_OK); i++)
		format(buf, size, "%s/%s_%d.%s", dir, stamp, i, type);
}

static void
setpaths(const char *name)
{
	const char *dir = getenv("XDG_RUNTIME_DIR");

	if (!dir || !*dir)
		die("XDG_RUNTIME_DIR is not set");
	format(lockpath, sizeof(lockpath), "%s/%s.lock", dir, name);
	format(logpath, sizeof(logpath), "%s/%s.log", dir, name);
	format(statepath, sizeof(statepath), "%s/%s.state", dir, name);
	format(lastpath, sizeof(lastpath), "%s/rec.last", dir);
	format(micpath, sizeof(micpath), "%s/rec.mic", dir);
	format(apppath, sizeof(apppath), "%s/rec.app", dir);
}

static int
lock(pid_t *owner)
{
	char buf[32] = "";
	int fd, busy;

	*owner = 0;
	if ((fd = open(lockpath, O_RDWR | O_CREAT | O_CLOEXEC, 0600)) < 0)
		die("cannot open %s: %s", lockpath, strerror(errno));
	busy = flock(fd, LOCK_EX | LOCK_NB) < 0;
	if (busy) {
		if (errno != EWOULDBLOCK)
			die("cannot lock %s: %s", lockpath, strerror(errno));
		if (read(fd, buf, sizeof(buf) - 1) > 0)
			*owner = atoi(buf);
		close(fd);
		return -1;
	}
	if (ftruncate(fd, 0) < 0 || dprintf(fd, "%d\n", (int)getpid()) < 0)
		die("cannot write %s: %s", lockpath, strerror(errno));
	return fd;
}

static void
writestate(const char *state, pid_t pid, long value)
{
	FILE *f = fopen(statepath, "w");

	if (!f)
		return;
	fprintf(f, "%s %d %ld\n", state, (int)pid, value);
	fclose(f);
}

static void
lasterror(char *buf, size_t size)
{
	char line[512];
	FILE *f = fopen(logpath, "r");
	int found = 0;

	format(buf, size, "%s stopped unexpectedly", recorder);
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = '\0';
		if (strstr(line, "error")) {
			format(buf, size, "%s", line);
			found = 1;
		} else if (!found && *line) {
			format(buf, size, "%s", line);
		}
	}
	fclose(f);
}

static int
choose(const char *title, const char *file)
{
	const char *argv[MAXARGS];
	char ms[32], buf[32] = "", names[LEN(actions)][128], *end;
	size_t n = 0, i;
	ssize_t len;
	long pick;
	pid_t pid;
	int fd[2];

	for (i = 0; notifycmd[i] && n < MAXARGS / 2; i++)
		argv[n++] = notifycmd[i];
	format(ms, sizeof(ms), "%d", menudelay);
	argv[n++] = "-t";
	argv[n++] = ms;
	for (i = 0; i < LEN(actions) && actions[i].label && n < MAXARGS - 6; i++) {
		argv[n++] = "-A";
		format(names[i], sizeof(names[i]), "%zu=%s", i, actions[i].label);
		argv[n++] = names[i];
	}
	argv[n++] = "--";
	argv[n++] = title;
	argv[n++] = file;
	argv[n] = NULL;
	if (pipe(fd) < 0)
		return -1;
	if ((pid = fork()) == 0) {
		dup2(fd[1], STDOUT_FILENO);
		close(fd[0]);
		close(fd[1]);
		execvp(argv[0], (char **)argv);
		_exit(127);
	}
	close(fd[1]);
	while ((len = read(fd[0], buf, sizeof(buf) - 1)) < 0 && errno == EINTR);
	close(fd[0]);
	if (pid > 0)
		while (waitpid(pid, NULL, 0) < 0 && errno == EINTR);
	if (len <= 0)
		return -1;
	pick = strtol(buf, &end, 10);
	return end != buf && pick >= 0 && (size_t)pick < i ? (int)pick : -1;
}

static void
offer(const char *title, const char *file)
{
	char self[PATH_MAX];
	ssize_t len;
	int pick;

	if (lockfd >= 0)
		close(lockfd);
	sigprocmask(SIG_UNBLOCK, &sigs, NULL);
	if (!notifycmd[0] || !actions[0].label) {
		notify(title, file);
		return;
	}
	fprintf(stderr, "rec: %s: %s\n", title, file);
	if ((pick = choose(title, file)) < 0)
		return;
	if ((len = readlink("/proc/self/exe", self, sizeof(self) - 1)) > 0) {
		self[len] = '\0';
		setenv("REC", self, 1);
	}
	execl("/bin/sh", "sh", "-c", actions[pick].cmd, "rec", file, (char *)NULL);
	die("cannot run %s", actions[pick].label);
}

static int
micon(void)
{
	return !access(micpath, F_OK);
}

static int
soundapp(char *name, size_t size)
{
	FILE *f = fopen(apppath, "r");

	name[0] = '\0';
	if (!f)
		return 0;
	if (!fgets(name, size, f))
		name[0] = '\0';
	fclose(f);
	name[strcspn(name, "\n")] = '\0';
	return name[0] != '\0';
}

static int
announce(void)
{
	struct timespec now, end;
	char ms[32], text[512], space[64] = "", app[128];
	long mb = diskfree();
	int sig, wait = startdelay + fadedelay;

	if (startdelay <= 0 || !notifycmd[0])
		return 1;
	if (mb < diskwarn)
		format(space, sizeof(space), ", only %ld MB of disk left", mb);
	format(ms, sizeof(ms), "%d", startdelay);
	format(text, sizeof(text), "%s%s%s%s%s%s%s", starttext, soundapp(app, sizeof(app)) ? ", sound only from " : "", app,
		micon() ? ", microphone on" : "",
		limit ? ", stops after " : "", limit ? limittext : "", space);
	notifyfor(ms, "recording starts now", text);
	clock_gettime(CLOCK_MONOTONIC, &end);
	end.tv_sec += wait / 1000;
	end.tv_nsec += wait % 1000 * 1000000L;
	for (;;) {
		clock_gettime(CLOCK_MONOTONIC, &now);
		now.tv_sec = end.tv_sec - now.tv_sec;
		now.tv_nsec = end.tv_nsec - now.tv_nsec;
		while (now.tv_nsec < 0) {
			now.tv_nsec += 1000000000L;
			now.tv_sec--;
		}
		while (now.tv_nsec >= 1000000000L) {
			now.tv_nsec -= 1000000000L;
			now.tv_sec++;
		}
		if (now.tv_sec < 0)
			return 1;
		sig = sigtimedwait(&sigs, NULL, &now);
		if (sig == SIGINT || sig == SIGTERM || sig == SIGHUP) {
			notify("recording cancelled", "stopped before it started");
			return 0;
		}
	}
}

static void
holdscreen(int on)
{
	int event, error;

	if (!dpy || !XScreenSaverQueryExtension(dpy, &event, &error))
		return;
	XScreenSaverSuspend(dpy, on);
	XSync(dpy, False);
}

static double
seconds(void)
{
	struct timespec now;

	clock_gettime(CLOCK_BOOTTIME, &now);
	return now.tv_sec + now.tv_nsec / 1e9;
}

static int
nextsignal(double left)
{
	struct timespec wait;

	if (left < 0)
		left = 0;
	wait.tv_sec = left;
	wait.tv_nsec = (left - wait.tv_sec) * 1e9;
	return sigtimedwait(&sigs, NULL, &wait);
}

static int
supervise(pid_t pid, int mic, int awake)
{
	double begin = seconds(), elapsed = 0, wait;
	char text[128];
	long mb;
	int status = 0, paused = 0, limited = limit > 0, warned = diskfree() < diskwarn, sig;

	dpy = awake ? XOpenDisplay(NULL) : NULL;
	holdscreen(1);
	writestate("running", pid, time(NULL));
	if (micon() != mic)
		kill(pid, micon() ? MICON : MICOFF);
	while (waitpid(pid, &status, WNOHANG) != pid) {
		wait = DISKCHECK;
		if (limited && !paused)
			wait = MIN(wait, begin + limit - seconds());
		sig = nextsignal(wait);
		if (limited && !paused && seconds() - begin >= limit) {
			limited = 0;
			kill(pid, SIGINT);
		}
		mb = diskfree();
		if (!diskfull && mb < diskstop) {
			diskfull = 1;
			kill(pid, SIGINT);
		} else if (!warned && mb < diskwarn) {
			warned = 1;
			format(text, sizeof(text), "%ld MB left, recording stops at %d MB", mb, diskstop);
			notify("disk almost full", text);
		}
		if (sig < 0 || sig == SIGCHLD)
			continue;
		if (sig == SIGUSR1) {
			kill(pid, micon() ? MICON : MICOFF);
			continue;
		}
		if (sig != SIGUSR2) {
			kill(pid, SIGINT);
			continue;
		}
		kill(pid, SIGUSR2);
		paused = !paused;
		holdscreen(!paused);
		if (paused) {
			elapsed = seconds() - begin;
			writestate("paused", pid, elapsed);
		} else {
			begin = seconds() - elapsed;
			writestate("running", pid, time(NULL) - (long)elapsed);
		}
	}
	unlink(statepath);
	if (dpy)
		XCloseDisplay(dpy);
	return status;
}

static size_t
command(const char **argv, const Target *t, int mic)
{
	static char sources[LEN(audio)][512];
	char app[128];
	const char *out;
	int chosen = soundapp(app, sizeof(app));
	size_t n = 0, i;

	argv[n++] = recorder;
	if (!t->sound) {
		argv[n++] = "-w";
		argv[n++] = t->what;
		argv[n++] = "-f";
		argv[n++] = framerate;
		argv[n++] = "-q";
		argv[n++] = quality;
		argv[n++] = "-cursor";
		argv[n++] = cursor;
		argv[n++] = "-zoom";
		argv[n++] = zoomlevel;
		argv[n++] = "-zoom-time";
		argv[n++] = zoomtime;
	}
	argv[n++] = "-c";
	argv[n++] = t->sound ? soundtype : container;
	argv[n++] = "-v";
	argv[n++] = "no";
	if (t->window && !popups) {
		argv[n++] = "-popups";
		argv[n++] = "no";
	}
	argv[n++] = "-mic";
	argv[n++] = mic ? "yes" : "no";
	for (i = 0; audio[i] && n < MAXARGS - 7; i++) {
		argv[n++] = "-a";
		argv[n++] = audio[i];
		if (!chosen || !(out = strstr(audio[i], alloutput)))
			continue;
		format(sources[i], sizeof(sources[i]), "%.*sapp:%s%s", (int)(out - audio[i]), audio[i], app, out + strlen(alloutput));
		argv[n - 1] = sources[i];
	}
	for (i = 0; !t->sound && extraargs[i] && n < MAXARGS - 5; i++)
		argv[n++] = extraargs[i];
	return n;
}

static pid_t
launch(const char **argv, int out)
{
	sigset_t early;
	pid_t pid, self = getpid();
	int fd;

	if ((pid = fork()) < 0)
		die("cannot fork: %s", strerror(errno));
	if (pid)
		return pid;
	prctl(PR_SET_PDEATHSIG, SIGINT);
	if (getppid() != self)
		_exit(1);
	if ((fd = open(logpath, O_WRONLY | O_CREAT | O_TRUNC, 0600)) >= 0) {
		dup2(out >= 0 ? out : fd, STDOUT_FILENO);
		dup2(fd, STDERR_FILENO);
		close(fd);
	}
	sigemptyset(&early);
	sigaddset(&early, SIGUSR1);
	sigaddset(&early, SIGUSR2);
	sigaddset(&early, MICON);
	sigaddset(&early, MICOFF);
	sigaddset(&early, ZOOMIN);
	sigaddset(&early, ZOOMOUT);
	sigprocmask(SIG_SETMASK, &early, NULL);
	execvp(argv[0], (char **)argv);
	fprintf(stderr, "error: cannot run %s: %s\n", argv[0], strerror(errno));
	_exit(127);
}

static int
record(const Target *t)
{
	const char *argv[MAXARGS];
	char file[PATH_MAX], why[1024];
	struct stat st;
	pid_t pid;
	size_t n;
	int status = 0, saved, mic = micon();

	makename(file, sizeof(file), nameformat, t->sound ? soundtype : container);
	n = command(argv, t, mic);
	argv[n++] = "-o";
	argv[n++] = file;
	argv[n] = NULL;
	pid = launch(argv, -1);
	status = supervise(pid, mic, keepawake && !t->sound);

	saved = !stat(file, &st) && st.st_size > 0;
	if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && saved) {
		if (diskfull)
			notify("recording stopped", "the disk is almost full");
		offer("recording saved", file);
		return 0;
	}
	if (WIFSIGNALED(status) && WTERMSIG(status) == SIGINT && !saved) {
		notify("recording cancelled", "stopped before it started");
		return 0;
	}
	if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
		format(why, sizeof(why), "the finished file is missing: %s", file);
	else
		lasterror(why, sizeof(why));
	if (saved) {
		notify("recording ended early", why);
		offer("recording saved", file);
	} else {
		notify("recording failed", why);
	}
	return 1;
}

static void
replaysaved(const char *path)
{
	char file[PATH_MAX];
	pid_t pid;

	makename(file, sizeof(file), replayformat, container);
	if (rename(path, file) < 0)
		format(file, sizeof(file), "%s", path);
	if ((pid = fork()) < 0)
		notify("replay saved", file);
	if (pid)
		return;
	offer("replay saved", file);
	_exit(0);
}

static void
replayoutput(int fd)
{
	static char buf[PATH_MAX];
	static size_t len;
	char *end;
	ssize_t got;

	if ((got = read(fd, buf + len, sizeof(buf) - 1 - len)) <= 0)
		return;
	len += got;
	buf[len] = '\0';
	while ((end = strchr(buf, '\n'))) {
		*end = '\0';
		if (buf[0] == '/')
			replaysaved(buf);
		else if (strstr(buf, "error"))
			notify("replay not saved", buf);
		len -= end + 1 - buf;
		memmove(buf, end + 1, len + 1);
	}
	if (len == sizeof(buf) - 1)
		len = 0;
}

static int
replay(void)
{
	const char *argv[MAXARGS];
	char dir[PATH_MAX], why[1024];
	struct signalfd_siginfo si;
	struct pollfd fds[2];
	Target t = { 0 };
	pid_t pid, owner;
	size_t n;
	int out[2], status = 0, mic, done = 0, asked = 0;

	setpaths("rec.replay");
	if ((lockfd = lock(&owner)) < 0)
		return owner > 0 && !kill(owner, SIGINT) ? 0 : 1;
	signal(SIGINT, SIG_DFL);
	sigprocmask(SIG_BLOCK, &sigs, NULL);
	opendisplay();
	pickfull(&t);
	XCloseDisplay(dpy);
	outputdir(dir, sizeof(dir));
	if (pipe2(out, O_CLOEXEC) < 0)
		die("cannot make a pipe: %s", strerror(errno));
	mic = micon();
	n = command(argv, &t, mic);
	argv[n++] = "-r";
	argv[n++] = replaytime;
	argv[n++] = "-o";
	argv[n++] = dir;
	argv[n] = NULL;
	pid = launch(argv, out[1]);
	close(out[1]);
	fds[0].fd = signalfd(-1, &sigs, SFD_CLOEXEC);
	fds[1].fd = out[0];
	fds[0].events = fds[1].events = POLLIN;
	writestate("running", pid, time(NULL));
	if (micon() != mic)
		kill(pid, micon() ? MICON : MICOFF);
	notify("replay on", replaytext);
	while (!done) {
		if (poll(fds, 2, -1) < 0)
			continue;
		if (fds[1].revents & POLLIN)
			replayoutput(out[0]);
		else if (fds[1].revents)
			fds[1].fd = -1;
		if (!(fds[0].revents & POLLIN) || read(fds[0].fd, &si, sizeof(si)) != sizeof(si))
			continue;
		if (si.ssi_signo == SIGUSR1) {
			kill(pid, micon() ? MICON : MICOFF);
		} else if (si.ssi_signo == SIGUSR2) {
			kill(pid, SIGUSR1);
		} else if (si.ssi_signo != SIGCHLD) {
			asked = 1;
			kill(pid, SIGINT);
		}
		while ((owner = waitpid(-1, &status, WNOHANG)) > 0)
			if (owner == pid) {
				done = 1;
				break;
			}
	}
	unlink(statepath);
	if (asked) {
		notify("replay off", "");
		return 0;
	}
	lasterror(why, sizeof(why));
	notify("replay stopped", why);
	return 1;
}

static int
toggleshow(const char *what, const char *title, const char *body)
{
	char name[32], text[64];
	pid_t owner;
	int fd;

	format(name, sizeof(name), "rec.%s", what);
	setpaths(name);
	if ((fd = lock(&owner)) < 0) {
		if (owner <= 0 || kill(owner, SIGTERM) < 0)
			return 1;
		format(text, sizeof(text), "%s hidden", title);
		notify(text, "");
		return 0;
	}
	fcntl(fd, F_SETFD, 0);
	format(text, sizeof(text), "%s shown", title);
	notify(text, body);
	execl(LIBDIR "/rec-keys", "rec-keys", what, (char *)NULL);
	die("cannot run %s: %s", LIBDIR "/rec-keys", strerror(errno));
	return 1;
}

static pid_t
recording(void)
{
	pid_t pid = 0;
	FILE *f = fopen(statepath, "r");

	if (!f)
		return 0;
	if (fscanf(f, "%*s %d", &pid) != 1 || pid <= 0)
		pid = 0;
	fclose(f);
	return pid;
}

static int
held(const char *keys)
{
	KeySym sym;
	int i;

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
draw(void)
{
	pid_t owner;
	int fd;

	setpaths("rec.draw");
	if ((fd = lock(&owner)) < 0)
		return owner > 0 && !kill(owner, SIGUSR1) ? 0 : 1;
	fcntl(fd, F_SETFD, 0);
	signal(SIGUSR1, SIG_IGN);
	execl(LIBDIR "/rec-keys", "rec-keys", "draw", (char *)NULL);
	die("cannot run %s: %s", LIBDIR "/rec-keys", strerror(errno));
	return 1;
}

static int
zoomsignal(const char *name, pid_t *pid, int sig)
{
	pid_t now;

	setpaths(name);
	now = recording();
	if (sig == ZOOMIN)
		*pid = now;
	return *pid > 0 && *pid == now && !kill(now, sig);
}

static int
zoom(void)
{
	char keys[32];
	pid_t owner, pid, replay;
	int key, sig, on;

	setpaths("rec.zoom");
	if (lock(&owner) < 0)
		return 0;
	sigprocmask(SIG_BLOCK, &sigs, NULL);
	opendisplay();
	XQueryKeymap(dpy, keys);
	key = held(keys);
	on = zoomsignal("rec", &pid, ZOOMIN);
	on |= zoomsignal("rec.replay", &replay, ZOOMIN);
	if (!on) {
		fputs("rec: nothing is recording\n", stderr);
		return 1;
	}
	while (key && keys[key / 8] & (1 << key % 8)) {
		sig = nextsignal(0.01);
		if (sig == SIGINT || sig == SIGTERM || sig == SIGHUP)
			break;
		XQueryKeymap(dpy, keys);
	}
	zoomsignal("rec", &pid, ZOOMOUT);
	zoomsignal("rec.replay", &replay, ZOOMOUT);
	return 0;
}

static int
savereplay(void)
{
	pid_t owner;
	int fd;

	setpaths("rec.replay");
	if ((fd = lock(&owner)) >= 0) {
		close(fd);
		notify("replay is off", "turn it on first");
		return 1;
	}
	return owner > 0 && !access(statepath, F_OK) && !kill(owner, SIGUSR2) ? 0 : 1;
}

static int
micsignal(const char *name)
{
	pid_t owner;
	int fd;

	setpaths(name);
	if ((fd = lock(&owner)) >= 0) {
		close(fd);
		return 0;
	}
	return owner > 0 && !access(statepath, F_OK) && !kill(owner, SIGUSR1);
}

static int
tell(int sig)
{
	pid_t owner;
	int fd = lock(&owner);

	if (fd >= 0) {
		close(fd);
		fputs("rec: nothing is recording\n", stderr);
		return 1;
	}
	return owner > 0 && !kill(owner, sig) ? 0 : 1;
}

static int
togglemic(void)
{
	const char *when = "";
	int fd, on = !micon();

	if (on) {
		if ((fd = open(micpath, O_WRONLY | O_CREAT | O_CLOEXEC, 0600)) < 0)
			die("cannot write %s: %s", micpath, strerror(errno));
		close(fd);
	} else if (unlink(micpath) < 0) {
		die("cannot remove %s: %s", micpath, strerror(errno));
	}
	if (micsignal("rec.replay"))
		when = "in the replay";
	if (micsignal("rec"))
		when = "in this recording";
	notify(on ? "microphone on" : "microphone off", when);
	return 0;
}

static size_t
filter(const char *const *argv, const char *in, char *out, size_t size)
{
	size_t len = 0;
	ssize_t got;
	pid_t pid;
	int from[2], to[2];

	if (pipe2(from, O_CLOEXEC) < 0 || pipe2(to, O_CLOEXEC) < 0)
		die("cannot make a pipe: %s", strerror(errno));
	if ((pid = fork()) < 0)
		die("cannot fork: %s", strerror(errno));
	if (!pid) {
		dup2(to[0], STDIN_FILENO);
		dup2(from[1], STDOUT_FILENO);
		execvp(argv[0], (char **)argv);
		_exit(127);
	}
	close(to[0]);
	close(from[1]);
	signal(SIGPIPE, SIG_IGN);
	while (*in && (got = write(to[1], in, strlen(in))) > 0)
		in += got;
	close(to[1]);
	while (len < size - 1 && (got = read(from[0], out + len, size - 1 - len)) > 0)
		len += got;
	out[len] = '\0';
	close(from[0]);
	while (waitpid(pid, NULL, 0) < 0 && errno == EINTR);
	return len;
}

static int
pickapp(void)
{
	const char *const list[] = { recorder, "--list-application-audio", NULL };
	char names[4096], pick[128], text[256];
	FILE *f;
	size_t n;

	n = snprintf(names, sizeof(names), "%s\n", allsound);
	filter(list, "", names + n, sizeof(names) - n);
	if (!filter(appmenu, names, pick, sizeof(pick)))
		return 0;
	pick[strcspn(pick, "\n")] = '\0';
	if (!*pick)
		return 0;
	if (strchr(pick, '|'))
		die("cannot record an app with | in its name");
	if (!strcmp(pick, allsound)) {
		unlink(apppath);
	} else {
		if (!(f = fopen(apppath, "w")))
			die("cannot write %s: %s", apppath, strerror(errno));
		fprintf(f, "%s\n", pick);
		fclose(f);
	}
	format(text, sizeof(text), "sound from %s", strcmp(pick, allsound) ? pick : "all apps");
	notify(text, access(statepath, F_OK) ? "" : "from the next recording");
	return 0;
}

static int
start(const Mode *m)
{
	Target t = { 0 };
	pid_t owner;

	if ((lockfd = lock(&owner)) < 0)
		return owner > 0 && !kill(owner, SIGINT) ? 0 : 1;
	signal(SIGINT, SIG_DFL);
	signal(SIGUSR2, SIG_IGN);
	if (diskfree() < diskstop)
		die("the disk is almost full, only %ld MB left", diskfree());
	opendisplay();
	if (!m->pick(&t))
		return 0;
	remember(&t);
	XCloseDisplay(dpy);
	sigprocmask(SIG_BLOCK, &sigs, NULL);
	signal(SIGUSR2, SIG_DFL);
	if (!announce())
		return 0;
	return record(&t);
}

static long
parsetime(const char *text)
{
	char *end;
	long n;

	errno = 0;
	n = strtol(text, &end, 10);
	if (errno || end == text || n <= 0 || n > 1000000)
		return 0;
	if (!strcmp(end, "h"))
		return n * 3600;
	if (!strcmp(end, "m"))
		return n * 60;
	return !*end || !strcmp(end, "s") ? n : 0;
}

int
main(int argc, char *argv[])
{
	size_t i;

	sigemptyset(&sigs);
	sigaddset(&sigs, SIGINT);
	sigaddset(&sigs, SIGTERM);
	sigaddset(&sigs, SIGHUP);
	sigaddset(&sigs, SIGUSR1);
	sigaddset(&sigs, SIGUSR2);
	sigaddset(&sigs, SIGCHLD);
	if (argc == 3 && !strcmp(argv[1], "menu")) {
		if (access(argv[2], R_OK) < 0)
			die("cannot open %s: %s", argv[2], strerror(errno));
		offer("file saved", argv[2]);
		return 0;
	}
	if (argc == 4 && !strcmp(argv[1], "-t")) {
		if (!(limit = parsetime(argv[2]))) {
			fputs("rec: the time limit looks like 90, 90s, 10m or 1h\n", stderr);
			return 2;
		}
		limittext = argv[2];
		setpaths("rec");
		for (i = 0; i < LEN(modes); i++)
			if (!strcmp(argv[3], modes[i].name))
				return start(&modes[i]);
	}
	if (argc == 2) {
		if (!strcmp(argv[1], "-v")) {
			puts("rec " VERSION);
			return 0;
		}
		setpaths("rec");
		if (!strcmp(argv[1], "stop"))
			return tell(SIGINT);
		if (!strcmp(argv[1], "pause"))
			return tell(SIGUSR2);
		if (!strcmp(argv[1], "mic"))
			return togglemic();
		if (!strcmp(argv[1], "app"))
			return pickapp();
		if (!strcmp(argv[1], "replay"))
			return replay();
		if (!strcmp(argv[1], "save"))
			return savereplay();
		if (!strcmp(argv[1], "keys"))
			return toggleshow("keys", "pressed keys", "passwords you type are visible too");
		if (!strcmp(argv[1], "draw"))
			return draw();
		if (!strcmp(argv[1], "zoom"))
			return zoom();
		if (!strcmp(argv[1], "clicks"))
			return toggleshow("clicks", "mouse clicks", "");
		for (i = 0; i < LEN(modes); i++)
			if (!strcmp(argv[1], modes[i].name))
				return start(&modes[i]);
	}
	fputs("usage: rec [-t time] select|area|full|last|sound\n"
		"       rec mic|app|pause|stop|replay|save|keys|clicks|zoom|draw|-v\n"
		"       rec menu file\n", stderr);
	return 2;
}
