#ifndef UI_H
#define UI_H

#include "sheet.h"
#include "term.h"
#include "config.h"

typedef enum {
	MODE_NORMAL = 0,
	MODE_INSERT,
	MODE_VISUAL
} Mode;

typedef enum {
	INSERT_READY = 0, /* cell selected, waiting for input */
	INSERT_EDIT       /* editing content */
} InsertPhase;

typedef struct {
	Sheet *sheet;

	Mode mode;
	InsertPhase phase;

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
	int point_mode;
	int point_row;
	int point_col;
	int ref_start;
	int ref_len;
	int point_anchor;

	int rows;
	int cols;
	int running;
} UI;

void ui_init(UI *ui, Sheet *sheet);
void ui_run(UI *ui);
void ui_clamp_view(UI *ui);

#endif
