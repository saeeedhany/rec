static const char *recorder    = "gpu-screen-recorder";
static const char *patched     = LIBDIR "/gpu-screen-recorder";
static const char *outdir      = "~/videos";
static const char *nameformat  = "rec_%Y-%m-%d_%H%M%S";
static const char *container   = "mp4";
static const char *framerate   = "60";
static const char *quality     = "very_high";
static const char *cursor      = "yes";
static const int popups        = 1;

static const char *audio[]     = { "default_output", NULL };
static const char *micaudio[]  = { "default_output|default_input", NULL };
static const char *extraargs[] = { NULL };
static const char *notifycmd[] = { "notify-send", "-a", "rec", "-u", "low", NULL };

static const char *starttext   = "super + ctrl + s to stop";
static const int startdelay    = 1000;
static const int fadedelay     = 300;

static const int menudelay     = 10000;
static const Action actions[]  = {
	{ "play",        "exec mpv \"$1\"" },
	{ "copy file",   "printf 'file://%s\\r\\n' \"$1\" | xclip -selection clipboard -t text/uri-list" },
	{ "open folder", "exec st -e nnn \"${1%/*}\"" },
	{ "trash",       "exec gio trash \"$1\"" },
	{ NULL, NULL },
};

static const char *bordercolor = "#e06c75";
static const int borderwidth   = 2;
static const int mindrag       = 8;
