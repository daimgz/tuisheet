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

/* Theme selection: uncomment to enable dark mode */
 /*#define THEME_DARK*/

#ifdef THEME_DARK

/* ================================================
 * DARK THEME — Google Workspace inspired
 * ================================================ */

#define STYLE_HEADER_BOLD \
    "\x1b[1m\x1b[48;2;48;52;58m\x1b[38;2;220;224;230m"

#define STYLE_ACTIVE \
    "\x1b[1m\x1b[48;2;67;125;100m\x1b[38;2;255;255;255m"
    /*"\x1b[48;2;49;65;60m\x1b[38;2;190;235;210m"*/

#define STYLE_ACTIVE_BOLD \
    "\x1b[1m\x1b[48;2;67;125;100m\x1b[38;2;255;255;255m"
    /*"\x1b[1m\x1b[48;2;55;78;67m\x1b[38;2;210;245;225m"*/

#define STYLE_ACTIVE_SELECTED_BOLD \
    "\x1b[1m\x1b[48;2;67;125;100m\x1b[38;2;255;255;255m"

#define STYLE_SELECTED \
    "\x1b[48;2;55;69;82m\x1b[38;2;220;232;245m"

#define STYLE_BAR \
    "\x1b[48;2;32;35;40m\x1b[38;2;205;210;218m"

#define STYLE_DEFAULT_BG \
    "\x1b[48;2;32;35;40m"

#define STYLE_DEFAULT_FG \
    "\x1b[38;2;225;228;234m"

#define STYLE_MODE_NORMAL \
    "\x1b[1m\x1b[48;2;52;110;83m\x1b[38;2;255;255;255m"

#define STYLE_MODE_VISUAL \
    "\x1b[1m\x1b[48;2;112;91;155m\x1b[38;2;255;255;255m"

#define STYLE_MODE_INSERT \
    "\x1b[1m\x1b[48;2;40;119;105m\x1b[38;2;255;255;255m"

#define STYLE_MODE_RAPID \
    "\x1b[1m\x1b[48;2;166;105;48m\x1b[38;2;255;255;255m"

#define STYLE_MODE_COMMAND \
    "\x1b[1m\x1b[48;2;65;70;79m\x1b[38;2;245;246;250m"

#else

/* ================================================
 * LIGHT THEME — Google Workspace inspired
 * ================================================ */

#define STYLE_HEADER_BOLD \
    "\x1b[1m\x1b[48;2;241;243;244m\x1b[38;2;60;64;67m"

#define STYLE_ACTIVE \
    "\x1b[1m\x1b[48;2;52;120;83m\x1b[38;2;255;255;255m"
    /*"\x1b[48;2;232;245;233m\x1b[38;2;32;80;45m"*/

#define STYLE_ACTIVE_BOLD \
    "\x1b[1m\x1b[48;2;52;120;83m\x1b[38;2;255;255;255m"
    /*"\x1b[1m\x1b[48;2;220;240;224m\x1b[38;2;24;90;48m"*/

#define STYLE_ACTIVE_SELECTED_BOLD \
    "\x1b[1m\x1b[48;2;52;120;83m\x1b[38;2;255;255;255m"

#define STYLE_SELECTED \
    "\x1b[48;2;225;237;247m\x1b[38;2;45;65;85m"

#define STYLE_BAR \
    "\x1b[48;2;245;246;247m\x1b[38;2;70;75;80m"

#define STYLE_DEFAULT_BG \
    "\x1b[48;2;255;255;255m"

#define STYLE_DEFAULT_FG \
    "\x1b[38;2;32;33;36m"

#define STYLE_MODE_NORMAL \
    "\x1b[1m\x1b[48;2;52;120;83m\x1b[38;2;255;255;255m"

#define STYLE_MODE_VISUAL \
    "\x1b[1m\x1b[48;2;112;91;155m\x1b[38;2;255;255;255m"

#define STYLE_MODE_INSERT \
    "\x1b[1m\x1b[48;2;40;119;105m\x1b[38;2;255;255;255m"

#define STYLE_MODE_RAPID \
    "\x1b[1m\x1b[48;2;190;112;35m\x1b[38;2;255;255;255m"

#define STYLE_MODE_COMMAND \
    "\x1b[1m\x1b[48;2;65;70;79m\x1b[38;2;255;255;255m"

#endif

/* Named colors */
#define NAMED_COLORS \
    { "black",          0,   0,   0   }, \
    { "white",          255, 255, 255 }, \
    { "gray",           128, 128, 128 }, \
    { "grey",           128, 128, 128 }, \
    { "darkgray",       64,  72,  67  }, \
    { "darkgrey",       64,  72,  67  }, \
    { "lightgray",      232, 237, 233 }, \
    { "lightgrey",      232, 237, 233 }, \
    { "red",            220, 53,  69  }, \
    { "darkred",        153, 27,  27  }, \
    { "lightred",       255, 218, 218 }, \
    { "ltred",           255, 218, 218 }, \
    { "litred",          255, 218, 218 }, \
    { "green",          16,  124, 65  }, \
    { "darkgreen",      0,   91,  46  }, \
    { "lightgreen",     217, 240, 225 }, \
    { "blue",           40,  110, 190 }, \
    { "darkblue",       30,  75,  135 }, \
    { "lightblue",      214, 232, 250 }, \
    { "ltblue",         214, 232, 250 }, \
    { "yellow",         255, 193, 7   }, \
    { "lightyellow",    255, 245, 204 }, \
    { "cyan",           0,   150, 160 }, \
    { "lightcyan",      210, 242, 242 }, \
    { "magenta",        180, 80,  160 }, \
    { "lightmagenta",   245, 220, 240 }, \
    { "orange",         230, 126, 34  }, \
    { "lightorange",    255, 232, 204 }, \
    { "purple",         112, 76,  160 }, \
    { "lightpurple",    230, 220, 245 }, \
    { "pink",           245, 190, 210 }, \
    { "brown",          140, 90,  55  }

#endif
