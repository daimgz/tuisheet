#ifndef TERM_H
#define TERM_H

#include <stddef.h>

typedef enum {
	KEY_NONE = 0,
	KEY_CHAR,
	KEY_ENTER,
	KEY_TAB,
	KEY_SHIFT_TAB,
	KEY_BACKSPACE,
	KEY_DELETE,
	KEY_ESC,
	KEY_UP,
	KEY_DOWN,
	KEY_LEFT,
	KEY_RIGHT,
	KEY_HOME,
	KEY_END,
	KEY_SHIFT_UP,
	KEY_SHIFT_DOWN,
	KEY_SHIFT_LEFT,
	KEY_SHIFT_RIGHT,
	KEY_PAGE_UP,
	KEY_PAGE_DOWN,
	KEY_SHIFT_PAGE_UP,
	KEY_SHIFT_PAGE_DOWN,
	KEY_CTRL_Q,
	KEY_CTRL_S,
	KEY_MOUSE_PRESS,
	KEY_MOUSE_RELEASE,
	KEY_MOUSE_DRAG,
	KEY_SCROLL_UP,
	KEY_SCROLL_DOWN,
	KEY_SCROLL_LEFT,
	KEY_SCROLL_RIGHT
} KeyType;

typedef struct {
	KeyType type;
	unsigned int ch; /* valid when type == KEY_CHAR */
	int row;         /* 0-based terminal row, mouse only */
	int col;         /* 0-based terminal column, mouse only */
} Key;

int term_init(void);
void term_shutdown(void);
int term_size(int *rows, int *cols);
int term_read_key(Key *k);

void term_clear(void);
void term_move(int row, int col); /* 0-based */
void term_hide_cursor(int hide);
void term_flush(void);

void term_write(const char *s, size_t n);
void term_printf(const char *fmt, ...);

#endif
