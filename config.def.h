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

#endif
