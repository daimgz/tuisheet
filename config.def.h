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

/* header and active selection colors */
#define HEADER_RED      73
#define HEADER_GREEN    73
#define HEADER_BLUE     73
#define HEADER_TEXT_RED   255
#define HEADER_TEXT_GREEN 255
#define HEADER_TEXT_BLUE  255
#define ACTIVE_RED      21
#define ACTIVE_GREEN    83
#define ACTIVE_BLUE     158
#define SELECTED_RED      58
#define SELECTED_GREEN    93
#define SELECTED_BLUE     193
#define BAR_RED           45
#define BAR_GREEN         45
#define BAR_BLUE          45
#define MODE_INSERT_RED     46
#define MODE_INSERT_GREEN  125
#define MODE_INSERT_BLUE    50
#define MODE_COMMAND_RED   115
#define MODE_COMMAND_GREEN 115
#define MODE_COMMAND_BLUE  115
#define MODE_VISUAL_RED    125
#define MODE_VISUAL_GREEN   75
#define MODE_VISUAL_BLUE   180

#endif
