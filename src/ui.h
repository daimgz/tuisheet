#ifndef UI_H
#define UI_H

#include "sheet.h"
#include "term.h"
#include "config.h"

#define COMMAND_HISTORY_SIZE 64
#define UNDO_STACK_SIZE 256
#define CLIPBOARD_MAX_ROWS 256
#define CLIPBOARD_MAX_COLS 64

typedef enum {
	UNDO_SET_INPUT = 0,
	UNDO_SET_BG,
	UNDO_SET_FG,
	UNDO_SET_COL_WIDTH
} UndoKind;

typedef struct {
	UndoKind kind;
	int row;
	int col;
	union {
		struct {
			char *before_text;
			char *after_text;
		} input;
		struct {
			unsigned char before_has;
			unsigned char before_red;
			unsigned char before_green;
			unsigned char before_blue;
			unsigned char after_has;
			unsigned char after_red;
			unsigned char after_green;
			unsigned char after_blue;
		} color;
		struct {
			int before_width;
			int after_width;
		} width;
	} data;
} UndoAction;

typedef struct {
	UndoAction *actions;
	int count;
	int cap;
	int cursor_row_before;
	int cursor_col_before;
	int cursor_row_after;
	int cursor_col_after;
} UndoGroup;

typedef struct {
	char *formula;
	unsigned char has_bg;
	unsigned char bg_red;
	unsigned char bg_green;
	unsigned char bg_blue;
	unsigned char has_fg;
	unsigned char fg_red;
	unsigned char fg_green;
	unsigned char fg_blue;
} ClipboardCell;

typedef struct {
	int rows;
	int cols;
	int valid;
	int cut;
	int src_row;
	int src_col;
	ClipboardCell cells[CLIPBOARD_MAX_ROWS][CLIPBOARD_MAX_COLS];
} Clipboard;

typedef enum {
	MODE_NORMAL = 0,
	MODE_INSERT,
	MODE_VISUAL,
	MODE_COMMAND,
	MODE_SEARCH
} Mode;

typedef struct {
	Sheet *sheet;

	Mode mode;

	int cur_row;
	int cur_col;
	int view_row;
	int view_col;

	/* visual selection */
	int anchor_row;
	int anchor_col;

	/* edit buffer */
	char editbuf[EDITBUF_SIZE];
	int edit_len;
	int edit_cursor; /* byte index */

	/* cell reference pick inside a formula */
	int ref_pick_lock; /* manual edit mode: no auto ref pick */
	int point_mode;
	int point_row;
	int point_col;
	int point_anchor_row;
	int point_anchor_col;
	int ref_start;
	int ref_len;
	int point_anchor;
	int point_range;

	char pending_command;
	char commandbuf[EDITBUF_SIZE];
	int command_len;
	int command_cursor;
	Mode command_return_mode;
	char command_history[COMMAND_HISTORY_SIZE][EDITBUF_SIZE];
	int command_history_count;
	int command_history_pos;
	char command_saved[EDITBUF_SIZE];

	char searchbuf[EDITBUF_SIZE];
	int search_len;
	int search_cursor;
	char last_search[EDITBUF_SIZE];

	UndoGroup undo_stack[UNDO_STACK_SIZE];
	int undo_count;
	UndoGroup redo_stack[UNDO_STACK_SIZE];
	int redo_count;
	int undo_grouping;
	UndoGroup undo_current;
	Clipboard clipboard;

	int rows;
	int cols;
	int running;
	const char *file_path;
	char status[128];
} UI;

void ui_init(UI *ui, Sheet *sheet, const char *file_path);
void ui_run(UI *ui);
void ui_clamp_view(UI *ui);

#endif
