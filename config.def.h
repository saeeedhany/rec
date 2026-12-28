static const char *recorder    = LIBDIR "/gpu-screen-recorder";
static const char *outdir      = "~/videos";
static const char *nameformat  = "rec_%Y-%m-%d_%H%M%S";
static const char *container   = "mp4";
static const char *soundtype   = "mp3";
static const char *framerate   = "60";
static const char *quality     = "very_high";
static const char *cursor      = "yes";
static const char *zoomlevel   = "2";
static const char *zoomtime    = "500";
static const int popups        = 1;
static const int keepawake     = 1;
static const int diskwarn      = 2000;
static const int diskstop      = 500;

static const char *audio[]     = { "volume:100:default_output|volume:100:mic:default_input", NULL };
static const char *appmenu[]   = { "dmenu", "-l", "8", "-p", "sound from", NULL };
static const char *extraargs[] = { NULL };
static const char *notifycmd[] = { "notify-send", "-a", "rec", "-u", "low", NULL };

static const char *starttext   = "super + ctrl + s to stop";
static const int startdelay    = 1000;
static const int fadedelay     = 300;

static const char *replaytime   = "30";
static const char *replayformat = "replay_%Y-%m-%d_%H%M%S";
static const char *replaytext   = "super + ctrl + v saves the last 30 seconds";

static const int menudelay     = 10000;
static const Action actions[]  = {
	{ "play",        "exec mpv --force-window \"$1\"" },
	{ "copy file",   "printf 'file://%s\\r\\n' \"$1\" | xclip -selection clipboard -t text/uri-list" },
	{ "trim",        "exec " LIBDIR "/share trim \"$1\"" },
	{ "fit in 10 MB", "exec " LIBDIR "/share small 10 \"$1\"" },
	{ "gif",         "exec " LIBDIR "/share gif 12 640 \"$1\"" },
	{ "open folder", "exec st -e nnn \"${1%/*}\"" },
	{ "trash",       "exec gio trash \"$1\"" },
	{ NULL, NULL },
};

static const char *bordercolor = "#e06c75";
static const int borderwidth   = 2;
static const int mindrag       = 8;

#ifdef KEYS
static const char *keyfont     = "sans bold 20";
static const char *keyfg       = "#ffffff";
static const char *keybg       = "#1e1e2e";
static const int keypad        = 16;
static const int keymargin     = 40;
static const int keytime       = 2000;

static const char *clickcolors[] = { "#f9e2af", "#a6e3a1", "#89b4fa" };
static const int clicksize     = 48;
static const int clickwidth    = 3;
static const int clicktime     = 400;

static const char *drawcolor   = "#f38ba8";
static const int drawwidth     = 5;
#endif
