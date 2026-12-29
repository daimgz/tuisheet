/* Compile-time configuration, dwm-style.
 * Copy to config.h and edit config.h (not this file).
 */

#ifndef CONFIG_H
#define CONFIG_H

/* initial state */
#define INITIAL_MODE MODE_NORMAL

/* mode transitions (no feature keybindings yet) */
#define KEY_INSERT_MODE 'i'
#define KEY_VISUAL_MODE 'v'

/* limits and presentation */
#define DEFAULT_COL_WIDTH 10
#define MIN_COL_WIDTH     3
#define MAX_COL_WIDTH     40
#define ROWNUM_WIDTH      5
#define CHROME_ROWS       3
#define EDITBUF_SIZE      512
#define MAX_ROW           9999
#define MAX_COL           255
#define MAX_COL_NAME_LEN  2  /* enough for MAX_COL = 255 (ZZ = 701) */

/* terminal */
#define OUTBUF_SIZE     8192

#define STYLE_HEADER_BOLD "\x1b[48;2;73;73;73m\x1b[38;2;255;255;255m"
#define STYLE_ACTIVE      "\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m"
#define STYLE_ACTIVE_BOLD "\x1b[1m\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m"
#define STYLE_ACTIVE_SELECTED_BOLD "\x1b[1m\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m"
#define STYLE_SELECTED    "\x1b[48;2;58;93;193m\x1b[38;2;255;255;255m"
#define STYLE_BAR          "\x1b[48;2;45;45;45m\x1b[38;2;255;255;255m"
#define STYLE_MODE_NORMAL  "\x1b[1m\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m"
#define STYLE_MODE_VISUAL  "\x1b[1m\x1b[48;2;102;50;122m\x1b[38;2;255;255;255m"
#define STYLE_MODE_INSERT  "\x1b[1m\x1b[48;2;21;77;39m\x1b[38;2;255;255;255m"
#define STYLE_MODE_RAPID   "\x1b[1m\x1b[48;2;181;99;29m\x1b[38;2;255;255;255m"
#define STYLE_MODE_COMMAND "\x1b[1m\x1b[48;2;36;36;36m\x1b[38;2;255;255;255m"

/* default cell background/foreground (used by :bg none / :fg none and cells
 * without an explicit color); comment out either one to use the terminal's
 * own default color for that component */
#define STYLE_DEFAULT_BG   "\x1b[48;2;255;255;255m"
#define STYLE_DEFAULT_FG   "\x1b[38;2;0;0;0m"

/* named colors accepted by :bg and :fg, in addition to #rgb/#rrggbb/none;
 * names are matched case-insensitively, ignoring '_' and '-' */
#define NAMED_COLORS \
	{ "black",          0,   0,   0   }, \
	{ "white",          255, 255, 255 }, \
	{ "gray",           128, 128, 128 }, \
	{ "grey",           128, 128, 128 }, \
	{ "darkgray",       64,  64,  64  }, \
	{ "darkgrey",       64,  64,  64  }, \
	{ "lightgray",      211, 211, 211 }, \
	{ "lightgrey",      211, 211, 211 }, \
	{ "red",            255, 0,   0   }, \
	{ "darkred",        128, 0,   0   }, \
	{ "lightred",       255, 153, 153 }, \
	{ "ltred",          255, 153, 153 }, \
	{ "litred",         255, 153, 153 }, \
	{ "green",          0,   128, 0   }, \
	{ "darkgreen",      0,   100, 0   }, \
	{ "lightgreen",     144, 238, 144 }, \
	{ "blue",           0,   0,   255 }, \
	{ "darkblue",       0,   0,   128 }, \
	{ "lightblue",      173, 216, 230 }, \
	{ "ltblue",         173, 216, 230 }, \
	{ "yellow",         255, 255, 0   }, \
	{ "lightyellow",    255, 255, 153 }, \
	{ "cyan",           0,   255, 255 }, \
	{ "lightcyan",      224, 255, 255 }, \
	{ "magenta",        255, 0,   255 }, \
	{ "lightmagenta",   255, 153, 255 }, \
	{ "orange",         255, 165, 0   }, \
	{ "lightorange",    255, 204, 153 }, \
	{ "purple",         128, 0,   128 }, \
	{ "lightpurple",    216, 191, 216 }, \
	{ "pink",           255, 192, 203 }, \
	{ "brown",          165, 42,  42  }

#endif
