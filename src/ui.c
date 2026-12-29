#include "ui.h"
#include "commands.h"
#include "config.h"
#include "date.h"
#include "edit.h"
#include "file.h"
#include "formula.h"
#include "render.h"
#include "ui_internal.h"
#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define GRID_MOUSE_ROW 2

#define COLNAME_BUF_SIZE 16

static int
mouse_cell_at(UI *ui, int terminal_row, int terminal_col,
              int *row, int *col)
{
	int sheet_row = ui->view_row;
	int sheet_col;
	int used_col = ROWNUM_WIDTH;
	int delta = terminal_row - GRID_MOUSE_ROW;

	if (delta < 0)
		return -1;
	for (int index = 0; index < delta;) {
		if (sheet_row > MAX_ROW)
			return -1;
		if (!sheet_is_row_hidden(ui->sheet, sheet_row))
			index++;
		sheet_row++;
	}
	if (sheet_row > MAX_ROW)
		return -1;

	if (terminal_col < used_col)
		return -1;
	sheet_col = ui->view_col;
	while (sheet_col <= MAX_COL) {
		if (sheet_is_col_hidden(ui->sheet, sheet_col)) {
			sheet_col++;
			continue;
		}
		int width = sheet_get_col_width(ui->sheet, sheet_col);
		if (terminal_col < used_col + width)
			break;
		used_col += width;
		sheet_col++;
	}
	if (sheet_col > MAX_COL)
		return -1;
	*row = sheet_row;
	*col = sheet_col;
	return 0;
}

static int
is_arrow(KeyType key_type)
{
	return key_type == KEY_UP || key_type == KEY_DOWN ||
	       key_type == KEY_LEFT || key_type == KEY_RIGHT;
}

static void
begin_selection(UI *ui)
{
	if (ui->mode == MODE_VISUAL)
		return;
	ui->visual_return_mode = ui->mode;
	ui->anchor_row = ui->cur_row;
	ui->anchor_col = ui->cur_col;
	ui->mode = MODE_VISUAL;
}

static int
grid_data_rows(UI *ui)
{
	return MAX(1, ui->rows - CHROME_ROWS);
}

static int
columns_fit(UI *ui, int start_col)
{
	int available = ui->cols - ROWNUM_WIDTH;
	int count = 0;
	int col = start_col;

	while (col <= MAX_COL) {
		if (sheet_is_col_hidden(ui->sheet, col)) {
			col++;
			continue;
		}
		if (available < sheet_get_col_width(ui->sheet, col))
			break;
		available -= sheet_get_col_width(ui->sheet, col);
		count++;
		col++;
	}
	if (count == 0)
		count = 1;
	return count;
}

void
ui_clamp_view(UI *ui)
{
	int visible_rows = grid_data_rows(ui);
	int visible_cols;

	ui->cur_row = MIN(MAX(ui->cur_row, 0), MAX_ROW);
	ui->cur_col = MIN(MAX(ui->cur_col, 0), MAX_COL);
	ui->view_row = MIN(MAX(ui->view_row, 0), MAX_ROW);
	ui->view_col = MIN(MAX(ui->view_col, 0), MAX_COL);

	while (ui->view_row <= MAX_ROW && sheet_is_row_hidden(ui->sheet, ui->view_row))
		ui->view_row++;
	while (ui->view_col <= MAX_COL && sheet_is_col_hidden(ui->sheet, ui->view_col))
		ui->view_col++;
	while (ui->cur_row <= MAX_ROW && sheet_is_row_hidden(ui->sheet, ui->cur_row)) {
		int next_row = ui->cur_row + 1;
		if (next_row > MAX_ROW)
			next_row = ui->cur_row - 1;
		if (next_row < 0)
			break;
		ui->cur_row = next_row;
	}
	while (ui->cur_col <= MAX_COL && sheet_is_col_hidden(ui->sheet, ui->cur_col)) {
		int next_col = ui->cur_col + 1;
		if (next_col > MAX_COL)
			next_col = ui->cur_col - 1;
		if (next_col < 0)
			break;
		ui->cur_col = next_col;
	}

	/* Wheel scrolling moves the view without moving the cursor; only follow
	 * the cursor again once it actually changes. */
	if (ui->cur_row == ui->view_follow_row &&
	    ui->cur_col == ui->view_follow_col)
		return;

	if (ui->cur_row < ui->view_row)
		ui->view_row = ui->cur_row;
	if (ui->cur_col < ui->view_col)
		ui->view_col = ui->cur_col;

	visible_cols = columns_fit(ui, ui->view_col);
	while (ui->cur_col >= ui->view_col + visible_cols && ui->view_col < ui->cur_col) {
		ui->view_col++;
		while (ui->view_col <= MAX_COL && sheet_is_col_hidden(ui->sheet, ui->view_col))
			ui->view_col++;
		visible_cols = columns_fit(ui, ui->view_col);
	}

	if (ui->cur_row >= ui->view_row + visible_rows) {
		int visible_count = 0;
		int row = ui->view_row;

		while (row <= MAX_ROW && visible_count < visible_rows) {
			if (!sheet_is_row_hidden(ui->sheet, row))
				visible_count++;
			row++;
		}
		ui->view_row = ui->cur_row;
		visible_count = 0;
		while (ui->view_row > 0 && visible_count < visible_rows - 1) {
			ui->view_row--;
			if (!sheet_is_row_hidden(ui->sheet, ui->view_row))
				visible_count++;
		}
		while (ui->view_row <= MAX_ROW && sheet_is_row_hidden(ui->sheet, ui->view_row))
			ui->view_row++;
	}

	ui->view_row = MIN(MAX(ui->view_row, 0), MAX_ROW);
	ui->view_col = MIN(MAX(ui->view_col, 0), MAX_COL);
	ui->view_follow_row = ui->cur_row;
	ui->view_follow_col = ui->cur_col;
}

#define SCROLL_ROW_STEP 3
#define SCROLL_COL_STEP 1

static void
scroll_view_rows(UI *ui, int delta)
{
	int step = delta > 0 ? 1 : -1;
	int remaining = delta > 0 ? delta : -delta;
	int row = ui->view_row;

	while (remaining > 0) {
		int next = row + step;

		if (next < 0 || next > MAX_ROW)
			break;
		row = next;
		if (!sheet_is_row_hidden(ui->sheet, row))
			remaining--;
	}
	ui->view_row = row;
}

static void
scroll_view_cols(UI *ui, int delta)
{
	int step = delta > 0 ? 1 : -1;
	int remaining = delta > 0 ? delta : -delta;
	int col = ui->view_col;

	while (remaining > 0) {
		int next = col + step;

		if (next < 0 || next > MAX_COL)
			break;
		col = next;
		if (!sheet_is_col_hidden(ui->sheet, col))
			remaining--;
	}
	ui->view_col = col;
}

static void
handle_scroll(UI *ui, Key *key)
{
	switch (key->type) {
	case KEY_SCROLL_UP:
		scroll_view_rows(ui, -SCROLL_ROW_STEP);
		break;
	case KEY_SCROLL_DOWN:
		scroll_view_rows(ui, SCROLL_ROW_STEP);
		break;
	case KEY_SCROLL_LEFT:
		scroll_view_cols(ui, -SCROLL_COL_STEP);
		break;
	case KEY_SCROLL_RIGHT:
		scroll_view_cols(ui, SCROLL_COL_STEP);
		break;
	default:
		break;
	}
}

static void
enter_normal(UI *ui)
{
	ui->mode = MODE_NORMAL;
	ui->rapid_entry = 0;
	ui->pending_command = 0;
	edit_clear(ui);
}

static void
enter_visual(UI *ui)
{
	begin_selection(ui);
	ui->pending_command = 0;
	edit_clear(ui);
}

static void
exit_visual(UI *ui)
{
	if (ui->visual_return_mode == MODE_RAPID) {
		ui->mode = MODE_RAPID;
		ui->rapid_entry = 1;
	} else {
		enter_normal(ui);
	}
	edit_clear(ui);
}

/* Mouse press anchors a cell; drag enters Visual anchored at that press cell. */
static void
mouse_select_cell(UI *ui, Key *key)
{
	int row;
	int col;

	if (mouse_cell_at(ui, key->row, key->col, &row, &col) != 0)
		return;
	if (key->type == KEY_MOUSE_PRESS) {
		ui->anchor_row = row;
		ui->anchor_col = col;
		ui->cur_row = row;
		ui->cur_col = col;
		return;
	}
	if (ui->mode != MODE_VISUAL) {
		ui->cur_row = ui->anchor_row;
		ui->cur_col = ui->anchor_col;
		enter_visual(ui);
	}
	ui->cur_row = row;
	ui->cur_col = col;
}

void
set_status(UI *ui, const char *message)
{
	snprintf(ui->status, sizeof(ui->status), "%s", message ? message : "");
}

void
clear_status(UI *ui)
{
	ui->status[0] = '\0';
}

int
save_sheet(UI *ui)
{
	if (!ui->file_path || ui->file_path[0] == '\0') {
		set_status(ui, "error: no file name");
		return -1;
	}
	if (sheet_save(ui->sheet, ui->file_path) == 0) {
		set_status(ui, "saved");
		return 0;
	}
	set_status(ui, strerror(errno));
	return -1;
}

static void
undo_group_free(UndoGroup *group)
{
	if (!group)
		return;
	for (int index = 0; index < group->count; index++) {
		if (group->actions[index].kind == UNDO_SET_INPUT) {
			free(group->actions[index].data.input.before_text);
			free(group->actions[index].data.input.after_text);
		}
	}
	free(group->actions);
	group->actions = NULL;
	group->count = 0;
	group->cap = 0;
}

static void
undo_stack_clear(UndoGroup *stack, int *count)
{
	for (int index = 0; index < *count; index++)
		undo_group_free(&stack[index]);
	*count = 0;
}

static void
undo_group_push_action(UndoGroup *group, const UndoAction *action)
{
	if (group->count == group->cap) {
		int new_cap = group->cap ? group->cap * 2 : 8;
		UndoAction *new_actions = erealloc(group->actions,
		                                    (size_t)new_cap * sizeof(UndoAction));
		group->actions = new_actions;
		group->cap = new_cap;
	}
	group->actions[group->count++] = *action;
}

void
undo_begin(UI *ui)
{
	if (ui->undo_grouping)
		return;
	ui->undo_grouping = 1;
	ui->undo_current.actions = NULL;
	ui->undo_current.count = 0;
	ui->undo_current.cap = 0;
	ui->undo_current.cursor_row_before = ui->cur_row;
	ui->undo_current.cursor_col_before = ui->cur_col;
	ui->undo_current.cursor_row_after = ui->cur_row;
	ui->undo_current.cursor_col_after = ui->cur_col;
}

void
undo_commit(UI *ui)
{
	if (!ui->undo_grouping)
		return;
	ui->undo_grouping = 0;
	ui->undo_current.cursor_row_after = ui->cur_row;
	ui->undo_current.cursor_col_after = ui->cur_col;
	if (ui->undo_current.count == 0) {
		undo_group_free(&ui->undo_current);
		return;
	}
	if (ui->undo_count == UNDO_STACK_SIZE) {
		undo_group_free(&ui->undo_stack[0]);
		memmove(&ui->undo_stack[0], &ui->undo_stack[1],
		        (size_t)(UNDO_STACK_SIZE - 1) * sizeof(UndoGroup));
		ui->undo_count--;
	}
	ui->undo_stack[ui->undo_count++] = ui->undo_current;
	ui->undo_current.actions = NULL;
	ui->undo_current.count = 0;
	ui->undo_current.cap = 0;
	undo_stack_clear(ui->redo_stack, &ui->redo_count);
}

static char *
copy_text_or_null(const char *text)
{
	if (!text)
		return NULL;
	return estrdup(text);
}

static void
record_set_input(UI *ui, int row, int col, const char *before, const char *after)
{
	UndoAction action;

	if ((before == NULL && after == NULL) ||
	    (before && after && strcmp(before, after) == 0))
		return;
	if (!ui->undo_grouping)
		return;
	memset(&action, 0, sizeof(action));
	action.kind = UNDO_SET_INPUT;
	action.row = row;
	action.col = col;
	action.data.input.before_text = copy_text_or_null(before);
	action.data.input.after_text = copy_text_or_null(after);
	undo_group_push_action(&ui->undo_current, &action);
}

void
record_set_bg(UI *ui, int row, int col, const Cell *before_cell,
              unsigned char has_bg, unsigned char red, unsigned char green,
              unsigned char blue)
{
	UndoAction action;
	CellStyle before_style = cell_style(before_cell);
	CellStyle after_style;

	if (before_style.has_bg == has_bg &&
	    (!has_bg || (before_style.bg_red == red &&
	                 before_style.bg_green == green &&
	                 before_style.bg_blue == blue)))
		return;
	if (!ui->undo_grouping)
		return;
	memset(&action, 0, sizeof(action));
	memset(&after_style, 0, sizeof(after_style));
	after_style.has_bg = has_bg;
	after_style.bg_red = red;
	after_style.bg_green = green;
	after_style.bg_blue = blue;
	action.kind = UNDO_SET_BG;
	action.row = row;
	action.col = col;
	action.data.color.before = before_style;
	action.data.color.after = after_style;
	undo_group_push_action(&ui->undo_current, &action);
}

void
record_set_fg(UI *ui, int row, int col, const Cell *before_cell,
              unsigned char has_fg, unsigned char red, unsigned char green,
              unsigned char blue)
{
	UndoAction action;
	CellStyle before_style = cell_style(before_cell);
	CellStyle after_style;

	if (before_style.has_fg == has_fg &&
	    (!has_fg || (before_style.fg_red == red &&
	                 before_style.fg_green == green &&
	                 before_style.fg_blue == blue)))
		return;
	if (!ui->undo_grouping)
		return;
	memset(&action, 0, sizeof(action));
	memset(&after_style, 0, sizeof(after_style));
	after_style.has_fg = has_fg;
	after_style.fg_red = red;
	after_style.fg_green = green;
	after_style.fg_blue = blue;
	action.kind = UNDO_SET_FG;
	action.row = row;
	action.col = col;
	action.data.color.before = before_style;
	action.data.color.after = after_style;
	undo_group_push_action(&ui->undo_current, &action);
}

void
record_set_row_hidden(UI *ui, int row, int before_hidden, int after_hidden)
{
	UndoAction action;

	if (before_hidden == after_hidden || !ui->undo_grouping)
		return;
	memset(&action, 0, sizeof(action));
	action.kind = UNDO_SET_ROW_HIDDEN;
	action.row = row;
	action.data.width.before_width = before_hidden;
	action.data.width.after_width = after_hidden;
	undo_group_push_action(&ui->undo_current, &action);
}

void
record_set_col_hidden(UI *ui, int col, int before_hidden, int after_hidden)
{
	UndoAction action;

	if (before_hidden == after_hidden || !ui->undo_grouping)
		return;
	memset(&action, 0, sizeof(action));
	action.kind = UNDO_SET_COL_HIDDEN;
	action.col = col;
	action.data.width.before_width = before_hidden;
	action.data.width.after_width = after_hidden;
	undo_group_push_action(&ui->undo_current, &action);
}

static void
record_set_col_width(UI *ui, int col, int before_width, int after_width)
{
	UndoAction action;

	if (before_width == after_width)
		return;
	if (!ui->undo_grouping)
		return;
	memset(&action, 0, sizeof(action));
	action.kind = UNDO_SET_COL_WIDTH;
	action.col = col;
	action.data.width.before_width = before_width;
	action.data.width.after_width = after_width;
	undo_group_push_action(&ui->undo_current, &action);
}

static void
apply_action(UI *ui, const UndoAction *action, int forward)
{
	switch (action->kind) {
	case UNDO_SET_INPUT:
		sheet_set_input(ui->sheet, action->row, action->col,
		                forward ? action->data.input.after_text : action->data.input.before_text);
		break;
	case UNDO_SET_BG:
	case UNDO_SET_FG: {
		CellStyle style = forward ? action->data.color.after
		                          : action->data.color.before;

		if (action->kind == UNDO_SET_BG) {
			if (style.has_bg)
				sheet_set_cell_bg(ui->sheet, action->row, action->col,
				                  style.bg_red, style.bg_green, style.bg_blue);
			else
				sheet_clear_cell_bg(ui->sheet, action->row, action->col);
		} else {
			if (style.has_fg)
				sheet_set_cell_fg(ui->sheet, action->row, action->col,
				                  style.fg_red, style.fg_green, style.fg_blue);
			else
				sheet_clear_cell_fg(ui->sheet, action->row, action->col);
		}
		break;
	}
	case UNDO_SET_COL_WIDTH:
		sheet_set_col_width(ui->sheet, action->col,
		                    forward ? action->data.width.after_width : action->data.width.before_width);
		break;
	case UNDO_SET_ROW_HIDDEN:
		sheet_set_row_hidden(ui->sheet, action->row,
		                     forward ? action->data.width.after_width : action->data.width.before_width);
		break;
	case UNDO_SET_COL_HIDDEN:
		sheet_set_col_hidden(ui->sheet, action->col,
		                     forward ? action->data.width.after_width : action->data.width.before_width);
		break;
	}
}

static void
apply_group(UI *ui, const UndoGroup *group, int forward)
{
	if (forward) {
		for (int index = 0; index < group->count; index++)
			apply_action(ui, &group->actions[index], 1);
	} else {
		for (int index = group->count - 1; index >= 0; index--)
			apply_action(ui, &group->actions[index], 0);
	}
}

static void
push_group(UndoGroup *stack, int *count, UndoGroup *group)
{
	if (*count == UNDO_STACK_SIZE) {
		undo_group_free(&stack[0]);
		memmove(&stack[0], &stack[1],
		        (size_t)(UNDO_STACK_SIZE - 1) * sizeof(UndoGroup));
		(*count)--;
	}
	stack[*count] = *group;
	(*count)++;
	group->actions = NULL;
	group->count = 0;
	group->cap = 0;
}

static void
apply_active_filter(UI *ui)
{
	if (ui->sheet->filters.ui_active && ui->sheet->filters.dirty)
		sheet_filter_apply(ui->sheet);
}

static void
do_undo(UI *ui)
{
	UndoGroup group;

	if (ui->undo_count == 0) {
		set_status(ui, "already at oldest change");
		return;
	}
	group = ui->undo_stack[--ui->undo_count];
	apply_group(ui, &group, 0);
	ui->cur_row = group.cursor_row_before;
	ui->cur_col = group.cursor_col_before;
	push_group(ui->redo_stack, &ui->redo_count, &group);
	apply_active_filter(ui);
}

static void
do_redo(UI *ui)
{
	UndoGroup group;

	if (ui->redo_count == 0) {
		set_status(ui, "already at newest change");
		return;
	}
	group = ui->redo_stack[--ui->redo_count];
	apply_group(ui, &group, 1);
	ui->cur_row = group.cursor_row_after;
	ui->cur_col = group.cursor_col_after;
	push_group(ui->undo_stack, &ui->undo_count, &group);
	apply_active_filter(ui);
}

static void
clipboard_free(Clipboard *clipboard)
{
	if (clipboard->cells) {
		int count = clipboard->rows * clipboard->cols;

		for (int index = 0; index < count; index++)
			free(clipboard->cells[index].formula);
		free(clipboard->cells);
	}
	clipboard->cells = NULL;
	clipboard->rows = 0;
	clipboard->cols = 0;
	clipboard->valid = 0;
	clipboard->cut = 0;
}

void
clipboard_capture_cell(ClipboardCell *dest, const Cell *src)
{
	memset(dest, 0, sizeof(*dest));
	if (!src)
		return;
	if (src->formula)
		dest->formula = estrdup(src->formula);
	{
		char display[128];
		const char *literal = cell_display(src, display, sizeof(display));
		if (literal)
			snprintf(dest->literal, sizeof(dest->literal), "%s", literal);
	}
	dest->style = cell_style(src);
}

const char *
cell_formula_text(const Cell *cell)
{
	return (cell && cell->formula) ? cell->formula : NULL;
}

void
selection_bounds(const UI *ui, int use_visual, int *row0, int *col0,
                 int *row1, int *col1)
{
	if (use_visual) {
		*row0 = MIN(ui->anchor_row, ui->cur_row);
		*row1 = MAX(ui->anchor_row, ui->cur_row);
		*col0 = MIN(ui->anchor_col, ui->cur_col);
		*col1 = MAX(ui->anchor_col, ui->cur_col);
		return;
	}
	*row0 = ui->cur_row;
	*row1 = ui->cur_row;
	*col0 = ui->cur_col;
	*col1 = ui->cur_col;
}

void
apply_style_recorded(UI *ui, int row, int col, const CellStyle *style)
{
	Cell *cell = sheet_get_cell(ui->sheet, row, col);

	record_set_bg(ui, row, col, cell, style->has_bg,
	              style->bg_red, style->bg_green, style->bg_blue);
	if (style->has_bg)
		sheet_set_cell_bg(ui->sheet, row, col,
		                  style->bg_red, style->bg_green, style->bg_blue);
	else
		sheet_clear_cell_bg(ui->sheet, row, col);

	cell = sheet_get_cell(ui->sheet, row, col);
	record_set_fg(ui, row, col, cell, style->has_fg,
	              style->fg_red, style->fg_green, style->fg_blue);
	if (style->has_fg)
		sheet_set_cell_fg(ui->sheet, row, col,
		                  style->fg_red, style->fg_green, style->fg_blue);
	else
		sheet_clear_cell_fg(ui->sheet, row, col);
}

void
set_cell_input_recorded(UI *ui, int row, int col, const char *after)
{
	Cell *cell = sheet_get_cell(ui->sheet, row, col);

	record_set_input(ui, row, col, cell_formula_text(cell), after);
	sheet_set_input(ui->sheet, row, col, after ? after : "");
}

void
set_cell_recorded(UI *ui, int row, int col, const char *after,
                  const CellStyle *style)
{
	set_cell_input_recorded(ui, row, col, after);
	apply_style_recorded(ui, row, col, style);
}

static void
clear_cell_recorded(UI *ui, int row, int col)
{
	static const CellStyle empty_style = { 0 };

	set_cell_recorded(ui, row, col, NULL, &empty_style);
}

static int
copy_selection(UI *ui, int cut_mode)
{
	int row_start;
	int row_end;
	int col_start;
	int col_end;
	int rows;
	int cols;

	selection_bounds(ui, ui->mode == MODE_VISUAL, &row_start, &col_start,
	                 &row_end, &col_end);
	rows = row_end - row_start + 1;
	cols = col_end - col_start + 1;
	if (rows > CLIPBOARD_MAX_ROWS || cols > CLIPBOARD_MAX_COLS) {
		set_status(ui, "error: selection too large to copy");
		return -1;
	}

	clipboard_free(&ui->clipboard);
	ui->clipboard.cells = ecalloc((size_t)(rows * cols), sizeof(ClipboardCell));
	ui->clipboard.rows = rows;
	ui->clipboard.cols = cols;
	ui->clipboard.valid = 1;
	ui->clipboard.cut = cut_mode ? 1 : 0;
	ui->clipboard.src_row = row_start;
	ui->clipboard.src_col = col_start;
	for (int row = 0; row < rows; row++) {
		for (int col = 0; col < cols; col++) {
			int index = row * cols + col;
			Cell *cell = sheet_get_cell(ui->sheet, row_start + row, col_start + col);
			clipboard_capture_cell(&ui->clipboard.cells[index], cell);
		}
	}
	return 0;
}

static void
apply_clipboard_cell(UI *ui, int row, int col, const ClipboardCell *src,
                     int row_delta, int col_delta, int shift_refs,
                     int date_axis)
{
	char adjusted[EDITBUF_SIZE];
	const char *after_text = src->formula;

	if (shift_refs && src->formula && src->formula[0] == '=') {
		formula_shift_refs(src->formula, adjusted, sizeof(adjusted), row_delta, col_delta);
		after_text = adjusted;
	} else if (shift_refs) {
		int days = date_axis ? col_delta : row_delta;
		char shifted[32];

		if (date_shift_iso(src->literal, days, shifted, sizeof(shifted)) == 0)
			after_text = shifted;
	}
	set_cell_recorded(ui, row, col, after_text, &src->style);
}

void
record_move_ref_rewrite(void *ctx, int row, int col,
                        const char *before, const char *after)
{
	UI *ui = ctx;

	record_set_input(ui, row, col, before, after);
}

void
remap_sheet_refs_for_move(UI *ui,
                          int src_row0, int src_col0, int src_row1, int src_col1,
                          int dst_row0, int dst_col0)
{
	sheet_remap_refs_outside_range(ui->sheet,
	                               src_row0, src_col0, src_row1, src_col1,
	                               dst_row0, dst_col0,
	                               record_move_ref_rewrite, ui);
}

static void
paste_clipboard_literal(UI *ui)
{
	int dest_row = ui->cur_row;
	int dest_col = ui->cur_col;
	int dest_row1;
	int dest_col1;

	if (!ui->clipboard.valid) {
		set_status(ui, "clipboard empty");
		return;
	}
	if (ui->mode == MODE_VISUAL) {
		selection_bounds(ui, 1, &dest_row, &dest_col, &dest_row1, &dest_col1);
	} else {
		dest_row1 = dest_row;
		dest_col1 = dest_col;
	}
	if (dest_row1 > MAX_ROW || dest_col1 > MAX_COL) {
		set_status(ui, "error: paste out of range");
		return;
	}

	undo_begin(ui);
	if (ui->clipboard.cut) {
		int src_row0 = ui->clipboard.src_row;
		int src_col0 = ui->clipboard.src_col;
		int src_row1 = src_row0 + ui->clipboard.rows - 1;
		int src_col1 = src_col0 + ui->clipboard.cols - 1;

		for (int row = src_row0; row <= src_row1; row++) {
			for (int col = src_col0; col <= src_col1; col++)
				clear_cell_recorded(ui, row, col);
		}
		ui->clipboard.cut = 0;
	}
	for (int row = dest_row; row <= dest_row1; row++) {
		for (int col = dest_col; col <= dest_col1; col++) {
			int src_row = (row - dest_row) % ui->clipboard.rows;
			int src_col = (col - dest_col) % ui->clipboard.cols;
			ClipboardCell *src = &ui->clipboard.cells[src_row * ui->clipboard.cols + src_col];
			const char *literal = src->literal[0] != '\0' ? src->literal : NULL;

			set_cell_input_recorded(ui, row, col, literal);
		}
	}
	ui->cur_row = dest_row;
	ui->cur_col = dest_col;
	undo_commit(ui);
}

static void
paste_clipboard(UI *ui)
{
	int paste_row0 = ui->cur_row;
	int paste_col0 = ui->cur_col;
	int paste_row1;
	int paste_col1;

	if (!ui->clipboard.valid) {
		set_status(ui, "clipboard empty");
		return;
	}

	if (ui->mode == MODE_VISUAL) {
		selection_bounds(ui, 1, &paste_row0, &paste_col0, &paste_row1, &paste_col1);
		/* A cut is a single move; a copy tiles to fill the selected range. */
		if (!ui->clipboard.cut &&
		    (paste_row1 - paste_row0 + 1 < ui->clipboard.rows ||
		     paste_col1 - paste_col0 + 1 < ui->clipboard.cols)) {
			set_status(ui, "error: selection smaller than clipboard");
			return;
		}
	} else {
		paste_row1 = paste_row0 + ui->clipboard.rows - 1;
		paste_col1 = paste_col0 + ui->clipboard.cols - 1;
	}

	if (paste_row1 > MAX_ROW || paste_col1 > MAX_COL) {
		set_status(ui, "error: paste out of range");
		return;
	}

	undo_begin(ui);
	if (ui->clipboard.cut) {
		int src_row0 = ui->clipboard.src_row;
		int src_col0 = ui->clipboard.src_col;
		int src_row1 = src_row0 + ui->clipboard.rows - 1;
		int src_col1 = src_col0 + ui->clipboard.cols - 1;

		/* Remap external formulas that reference the moved range. */
		remap_sheet_refs_for_move(ui, src_row0, src_col0, src_row1, src_col1,
		                          paste_row0, paste_col0);

		/* Clear source cells (move). */
		for (int row = 0; row < ui->clipboard.rows; row++) {
			for (int col = 0; col < ui->clipboard.cols; col++)
				clear_cell_recorded(ui, src_row0 + row, src_col0 + col);
		}

		/* Paste moved cells; remap refs inside them that pointed into source range. */
		for (int row = 0; row < ui->clipboard.rows; row++) {
			for (int col = 0; col < ui->clipboard.cols; col++) {
				ClipboardCell temp = ui->clipboard.cells[row * ui->clipboard.cols + col];
				char remapped[EDITBUF_SIZE];

				if (temp.formula && temp.formula[0] == '=') {
					formula_remap_refs(temp.formula, remapped, sizeof(remapped),
					                   src_row0, src_col0, src_row1, src_col1,
					                   paste_row0, paste_col0);
					temp.formula = remapped;
				}
				apply_clipboard_cell(ui, paste_row0 + row, paste_col0 + col,
				                     &temp, 0, 0, 0, 0);
			}
		}
		ui->clipboard.cut = 0;
	} else {
		/* Copy: tile clipboard over the destination, shifting relative refs per tile. */
		int date_axis = (paste_col1 - paste_col0) > (paste_row1 - paste_row0);

		for (int tile_row = paste_row0; tile_row <= paste_row1;
		     tile_row += ui->clipboard.rows) {
			int row_delta = tile_row - ui->clipboard.src_row;
			int row_end = MIN(tile_row + ui->clipboard.rows - 1, paste_row1);

			for (int tile_col = paste_col0; tile_col <= paste_col1;
			     tile_col += ui->clipboard.cols) {
				int col_delta = tile_col - ui->clipboard.src_col;
				int col_end = MIN(tile_col + ui->clipboard.cols - 1, paste_col1);

				for (int row = tile_row; row <= row_end; row++) {
					for (int col = tile_col; col <= col_end; col++) {
						int index = (row - tile_row) * ui->clipboard.cols +
						            (col - tile_col);

						apply_clipboard_cell(ui, row, col,
						                     &ui->clipboard.cells[index],
						                     row_delta, col_delta, 1,
						                     date_axis);
					}
				}
			}
		}
	}
	ui->cur_row = paste_row0;
	ui->cur_col = paste_col0;
	undo_commit(ui);
	apply_active_filter(ui);
}

static void
begin_edit(UI *ui, const char *initial, int auto_ref_pick)
{
	ui->mode = MODE_INSERT;
	edit_set(ui, initial);
	/* '=' enters REF picking immediately; 'i'/'e' start in manual EDIT mode. */
	ui->ref_pick_lock = !auto_ref_pick;
	edit_refresh_ref_pick(ui);
}

static void
commit_edit(UI *ui)
{
	Cell *cell = sheet_get_cell(ui->sheet, ui->cur_row, ui->cur_col);
	const char *before = cell_formula_text(cell);
	const char *after = ui->editbuf[0] != '\0' ? ui->editbuf : NULL;

	undo_begin(ui);
	record_set_input(ui, ui->cur_row, ui->cur_col, before, after);
	sheet_set_input(ui->sheet, ui->cur_row, ui->cur_col, ui->editbuf);
	undo_commit(ui);
	apply_active_filter(ui);
	if (ui->rapid_entry) {
		ui->mode = MODE_RAPID;
		edit_clear(ui);
	} else
		enter_normal(ui);
}

static void
cancel_edit(UI *ui)
{
	if (ui->rapid_entry) {
		ui->mode = MODE_RAPID;
		edit_clear(ui);
	} else
		enter_normal(ui);
}


void
command_clear(UI *ui)
{
	ui->commandbuf[0] = '\0';
	ui->command_len = 0;
	ui->command_cursor = 0;
}

static void
search_clear(UI *ui)
{
	ui->searchbuf[0] = '\0';
	ui->search_len = 0;
	ui->search_cursor = 0;
}

static void
begin_search(UI *ui)
{
	ui->command_return_mode = ui->mode;
	ui->mode = MODE_SEARCH;
	ui->pending_command = 0;
	search_clear(ui);
}

static void
search_insert_char(UI *ui, char character)
{
	if (ui->search_len + 1 >= (int)sizeof(ui->searchbuf))
		return;
	memmove(ui->searchbuf + ui->search_cursor + 1,
	        ui->searchbuf + ui->search_cursor,
	        (size_t)(ui->search_len - ui->search_cursor) + 1);
	ui->searchbuf[ui->search_cursor] = character;
	ui->search_len++;
	ui->search_cursor++;
}

static void
search_backspace(UI *ui)
{
	if (ui->search_cursor <= 0)
		return;
	memmove(ui->searchbuf + ui->search_cursor - 1,
	        ui->searchbuf + ui->search_cursor,
	        (size_t)(ui->search_len - ui->search_cursor) + 1);
	ui->search_cursor--;
	ui->search_len--;
}

static int
cell_matches_search(const Cell *cell, const char *needle)
{
	char display[128];
	const char *text;

	if (!needle || needle[0] == '\0' || !cell)
		return 0;
	if (cell->formula && strstr(cell->formula, needle))
		return 1;
	text = cell_display(cell, display, sizeof(display));
	return (text && strstr(text, needle) != NULL);
}

static int
find_match(UI *ui, const char *needle, int forward, int *out_row, int *out_col)
{
	int total = (MAX_ROW + 1) * (MAX_COL + 1);
	int start = ui->cur_row * (MAX_COL + 1) + ui->cur_col;

	for (int step = 1; step <= total; step++) {
		int index = forward ? (start + step) % total : (start - step % total + total) % total;
		int row = index / (MAX_COL + 1);
		int col = index % (MAX_COL + 1);
		Cell *cell = sheet_get_cell(ui->sheet, row, col);

		if (cell_matches_search(cell, needle)) {
			*out_row = row;
			*out_col = col;
			return 1;
		}
	}
	return 0;
}

static void
run_search(UI *ui, int forward)
{
	int row;
	int col;
	const char *needle = ui->searchbuf[0] != '\0' ? ui->searchbuf : ui->last_search;

	if (!needle || needle[0] == '\0') {
		set_status(ui, "no previous search");
		ui->mode = ui->command_return_mode;
		search_clear(ui);
		return;
	}
	if (ui->searchbuf[0] != '\0')
		snprintf(ui->last_search, sizeof(ui->last_search), "%s", ui->searchbuf);
	if (!find_match(ui, needle, forward, &row, &col)) {
		set_status(ui, "pattern not found");
		ui->mode = ui->command_return_mode;
		search_clear(ui);
		return;
	}
	ui->cur_row = row;
	ui->cur_col = col;
	ui->mode = ui->command_return_mode;
	search_clear(ui);
}

static void
command_set_text(UI *ui, const char *text)
{
	size_t length;

	if (!text)
		text = "";
	length = strlen(text);
	if (length >= sizeof(ui->commandbuf))
		length = sizeof(ui->commandbuf) - 1;
	memcpy(ui->commandbuf, text, length);
	ui->commandbuf[length] = '\0';
	ui->command_len = (int)length;
	ui->command_cursor = (int)length;
}

static const char *
command_history_path(char *buffer, size_t buffer_size)
{
	const char *config_home = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");

	if (config_home && config_home[0] != '\0') {
		snprintf(buffer, buffer_size, "%s/tuisheet/history", config_home);
		return buffer;
	}
	if (home && home[0] != '\0') {
		snprintf(buffer, buffer_size, "%s/.config/tuisheet/history", home);
		return buffer;
	}
	return NULL;
}

static void
ensure_parent_dir(const char *path)
{
	char dir_path[1024];
	char *slash;

	snprintf(dir_path, sizeof(dir_path), "%s", path);
	slash = strrchr(dir_path, '/');
	if (!slash)
		return;
	*slash = '\0';
	if (dir_path[0] == '\0')
		return;
	{
		char parent_path[1024];
		char *parent_slash;

		snprintf(parent_path, sizeof(parent_path), "%s", dir_path);
		parent_slash = strrchr(parent_path, '/');
		if (parent_slash) {
			*parent_slash = '\0';
			mkdir(parent_path, 0755);
		}
	}
	mkdir(dir_path, 0755);
}

static void
load_command_history(UI *ui)
{
	char path[1024];
	FILE *file;
	char line[EDITBUF_SIZE];

	ui->command_history_count = 0;
	if (!command_history_path(path, sizeof(path)))
		return;
	file = fopen(path, "r");
	if (!file)
		return;
	while (fgets(line, sizeof(line), file)) {
		size_t length = strlen(line);

		while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r'))
			line[--length] = '\0';
		if (line[0] == '\0')
			continue;
		if (ui->command_history_count > 0 &&
		    strcmp(ui->command_history[ui->command_history_count - 1], line) == 0)
			continue;
		if (ui->command_history_count < COMMAND_HISTORY_SIZE) {
			snprintf(ui->command_history[ui->command_history_count++],
			         EDITBUF_SIZE, "%s", line);
		} else {
			for (int index = 1; index < COMMAND_HISTORY_SIZE; index++) {
				snprintf(ui->command_history[index - 1], EDITBUF_SIZE, "%s",
				         ui->command_history[index]);
			}
			snprintf(ui->command_history[COMMAND_HISTORY_SIZE - 1],
			         EDITBUF_SIZE, "%s", line);
		}
	}
	fclose(file);
}

static void
save_command_history(UI *ui)
{
	char path[1024];
	FILE *file;

	if (!command_history_path(path, sizeof(path)))
		return;
	ensure_parent_dir(path);
	file = fopen(path, "w");
	if (!file)
		return;
	for (int index = 0; index < ui->command_history_count; index++)
		fprintf(file, "%s\n", ui->command_history[index]);
	fclose(file);
}



void
command_history_add(UI *ui, const char *command)
{
	if (!command || command[0] == '\0')
		return;
	if (ui->command_history_count > 0 &&
	    strcmp(ui->command_history[ui->command_history_count - 1], command) == 0)
		return;
	if (ui->command_history_count < COMMAND_HISTORY_SIZE) {
		snprintf(ui->command_history[ui->command_history_count++],
		         EDITBUF_SIZE, "%s", command);
	} else {
		for (int index = 1; index < COMMAND_HISTORY_SIZE; index++) {
			snprintf(ui->command_history[index - 1], EDITBUF_SIZE, "%s",
			         ui->command_history[index]);
		}
		snprintf(ui->command_history[COMMAND_HISTORY_SIZE - 1], EDITBUF_SIZE, "%s",
		         command);
	}
	save_command_history(ui);
}

static void
begin_command(UI *ui)
{
	ui->command_return_mode = ui->mode;
	ui->mode = MODE_COMMAND;
	ui->pending_command = 0;
	command_clear(ui);
	ui->point_mode = 0;
	ui->point_anchor = 0;
	ui->point_range = 0;
	ui->point_row = ui->cur_row;
	ui->point_col = ui->cur_col;
	ui->point_anchor_row = ui->cur_row;
	ui->point_anchor_col = ui->cur_col;
	ui->ref_start = 0;
	ui->ref_len = 0;
	ui->command_history_pos = ui->command_history_count;
	ui->command_saved[0] = '\0';
}

static void
command_insert_char(UI *ui, char character)
{
	if (ui->command_len + 1 >= (int)sizeof(ui->commandbuf))
		return;
	memmove(ui->commandbuf + ui->command_cursor + 1,
	        ui->commandbuf + ui->command_cursor,
	        (size_t)(ui->command_len - ui->command_cursor) + 1);
	ui->commandbuf[ui->command_cursor] = character;
	ui->command_len++;
	ui->command_cursor++;
}

static int
command_ref_token_range(UI *ui, int *start, int *end)
{
	int cursor = ui->command_cursor;

	if (cursor < 0)
		cursor = 0;
	if (cursor > ui->command_len)
		cursor = ui->command_len;
	*start = cursor;
	while (*start > 0 && ui->commandbuf[*start - 1] != ' ' &&
	       ui->commandbuf[*start - 1] != '\t')
		(*start)--;
	*end = cursor;
	while (*end < ui->command_len && ui->commandbuf[*end] != ' ' &&
	       ui->commandbuf[*end] != '\t')
		(*end)++;
	return *end > *start;
}

static void
command_start_ref_pick(UI *ui)
{
	ui->point_mode = 1;
	ui->point_range = 0;
	ui->point_row = ui->cur_row;
	ui->point_col = ui->cur_col;
	ui->point_anchor_row = ui->cur_row;
	ui->point_anchor_col = ui->cur_col;
	command_ref_token_range(ui, &ui->ref_start, &ui->ref_len);
	ui->ref_len -= ui->ref_start;
}

static void
command_end_ref_pick(UI *ui)
{
	ui->point_mode = 0;
	ui->point_range = 0;
}

static void
command_update_ref_pick(UI *ui)
{
	ref_pick_replace_command(ui);
}

static void
command_delete(UI *ui)
{
	if (ui->command_cursor >= ui->command_len)
		return;
	memmove(ui->commandbuf + ui->command_cursor,
	        ui->commandbuf + ui->command_cursor + 1,
	        (size_t)(ui->command_len - ui->command_cursor));
	ui->command_len--;
}

static void
command_backspace(UI *ui)
{
	if (ui->command_cursor <= 0)
		return;
	memmove(ui->commandbuf + ui->command_cursor - 1,
	        ui->commandbuf + ui->command_cursor,
	        (size_t)(ui->command_len - ui->command_cursor) + 1);
	ui->command_cursor--;
	ui->command_len--;
}

static void
move_cur(UI *ui, int delta_row, int delta_col)
{
	if (delta_col != 0) {
		ui->cur_col = MIN(MAX(ui->cur_col + delta_col, 0), MAX_COL);
		while (sheet_is_col_hidden(ui->sheet, ui->cur_col)) {
			int next_col = ui->cur_col + (delta_col > 0 ? 1 : -1);
			if (next_col < 0 || next_col > MAX_COL)
				break;
			ui->cur_col = next_col;
		}
	}
	if (delta_row == 0)
		return;

	ui->cur_row = MIN(MAX(ui->cur_row + delta_row, 0), MAX_ROW);
	while (sheet_is_row_hidden(ui->sheet, ui->cur_row)) {
		int next_row = ui->cur_row + (delta_row > 0 ? 1 : -1);
		if (next_row < 0 || next_row > MAX_ROW)
			break;
		ui->cur_row = next_row;
	}
}

static int
page_row_delta(UI *ui)
{
	int rows = grid_data_rows(ui);
	return rows > 1 ? rows - 1 : 1;
}

static void
move_page(UI *ui, int direction)
{
	int delta = page_row_delta(ui);
	int target = ui->cur_row + direction * delta;

	target = MIN(MAX(target, 0), MAX_ROW);
	while (target != ui->cur_row && sheet_is_row_hidden(ui->sheet, target)) {
		int next = target + (direction > 0 ? 1 : -1);
		if (next < 0 || next > MAX_ROW)
			break;
		target = next;
	}
	ui->cur_row = target;
}

static int
handle_shift_arrow(UI *ui, Key *key)
{
	switch (key->type) {
	case KEY_SHIFT_UP:
		begin_selection(ui);
		move_cur(ui, -1, 0);
		return 1;
	case KEY_SHIFT_DOWN:
		begin_selection(ui);
		move_cur(ui, 1, 0);
		return 1;
	case KEY_SHIFT_LEFT:
		begin_selection(ui);
		move_cur(ui, 0, -1);
		return 1;
	case KEY_SHIFT_RIGHT:
		begin_selection(ui);
		move_cur(ui, 0, 1);
		return 1;
	default:
		return 0;
	}
}

static int
handle_movement_key(UI *ui, Key *key)
{
	if (handle_shift_arrow(ui, key))
		return 1;
	switch (key->type) {
	case KEY_UP:
		move_cur(ui, -1, 0);
		return 1;
	case KEY_DOWN:
		move_cur(ui, 1, 0);
		return 1;
	case KEY_LEFT:
		move_cur(ui, 0, -1);
		return 1;
	case KEY_RIGHT:
		move_cur(ui, 0, 1);
		return 1;
	case KEY_TAB:
		move_cur(ui, 0, 1);
		return 1;
	case KEY_ENTER:
		move_cur(ui, 1, 0);
		return 1;
	case KEY_PAGE_UP:
		move_page(ui, -1);
		return 1;
	case KEY_PAGE_DOWN:
		move_page(ui, 1);
		return 1;
	case KEY_SHIFT_PAGE_UP:
		begin_selection(ui);
		move_page(ui, -1);
		return 1;
	case KEY_SHIFT_PAGE_DOWN:
		begin_selection(ui);
		move_page(ui, 1);
		return 1;
	case KEY_HOME:
		ui->cur_col = 0;
		return 1;
	case KEY_END:
		ui->cur_col = MAX_COL;
		return 1;
	case KEY_DELETE:
	case KEY_BACKSPACE: {
		Cell *cell = sheet_get_cell(ui->sheet, ui->cur_row, ui->cur_col);
		const char *before = (cell && cell->formula) ? cell->formula : NULL;

		undo_begin(ui);
		record_set_input(ui, ui->cur_row, ui->cur_col, before, NULL);
		sheet_set_input(ui->sheet, ui->cur_row, ui->cur_col, "");
		undo_commit(ui);
		apply_active_filter(ui);
		if (key->type == KEY_BACKSPACE)
			begin_edit(ui, "", 1);
		return 1;
	}
	default:
		return 0;
	}
}


static void
change_column_width(UI *ui, int delta)
{
	int before = sheet_get_col_width(ui->sheet, ui->cur_col);
	int after = before + delta;

	if (after < MIN_COL_WIDTH)
		after = MIN_COL_WIDTH;
	if (after > MAX_COL_WIDTH)
		after = MAX_COL_WIDTH;
	undo_begin(ui);
	record_set_col_width(ui, ui->cur_col, before, after);
	sheet_set_col_width(ui->sheet, ui->cur_col, after);
	undo_commit(ui);
}

static void
handle_normal_key(UI *ui, Key *key)
{
	if (key->type == KEY_MOUSE_PRESS || key->type == KEY_MOUSE_DRAG) {
		mouse_select_cell(ui, key);
		return;
	}
	if (key->type == KEY_CHAR) {
		char character = (char)key->ch;

		if (ui->pending_command == 'c') {
			if (character == '>')
				change_column_width(ui, 1);
			else if (character == '<')
				change_column_width(ui, -1);
			ui->pending_command = 0;
			return;
		}

		if (character == 'I') {
			ui->mode = MODE_RAPID;
			ui->rapid_entry = 1;
			ui->pending_command = 0;
			return;
		}
		if (character == 'c') {
			ui->pending_command = 'c';
			return;
		}
		if (character == ':') {
			begin_command(ui);
			return;
		}
		if (character == 'y') {
			(void)copy_selection(ui, 0);
			return;
		}
		if (character == 'd') {
			(void)copy_selection(ui, 1);
			return;
		}
		if (character == 'p') {
			paste_clipboard(ui);
			return;
		}
		if (character == 'P') {
			paste_clipboard_literal(ui);
			return;
		}
		if (character == 'u') {
			do_undo(ui);
			return;
		}
		if (character == 'U') {
			do_redo(ui);
			return;
		}
		if (character == '/') {
			begin_search(ui);
			return;
		}
		if (character == 'n') {
			if (ui->last_search[0] != '\0') {
				int row, col;
				if (find_match(ui, ui->last_search, 1, &row, &col)) { ui->cur_row = row; ui->cur_col = col; }
				else set_status(ui, "pattern not found");
			} else set_status(ui, "no previous search");
			return;
		}
		if (character == 'N') {
			if (ui->last_search[0] != '\0') {
				int row, col;
				if (find_match(ui, ui->last_search, 0, &row, &col)) { ui->cur_row = row; ui->cur_col = col; }
				else set_status(ui, "pattern not found");
			} else set_status(ui, "no previous search");
			return;
		}
		if (character == KEY_INSERT_MODE) {
			/* Editar celda (vacía): siempre desde Normal con 'i'. */
			ui->pending_command = 0;
			begin_edit(ui, "", 1);
			return;
		}
		if (character == '=') {
			/* Iniciar fórmula directamente en modo referencia. */
			ui->pending_command = 0;
			begin_edit(ui, "=", 1);
			return;
		}
		if (character == 'e') {
			Cell *cell = sheet_get_cell(ui->sheet, ui->cur_row, ui->cur_col);
			const char *text = (cell && cell->formula) ? cell->formula : "";

			ui->pending_command = 0;
			begin_edit(ui, text, 0);
			return;
		}
		if (character == KEY_VISUAL_MODE) {
			ui->pending_command = 0;
			enter_visual(ui);
			return;
		}
		ui->pending_command = 0;
		return;
	}

	ui->pending_command = 0;
	if (key->type == KEY_CTRL_S) {
		save_sheet(ui);
		return;
	}
	if (key->type == KEY_CTRL_Q) {
		ui->running = 0;
		return;
	}
	if (key->type == KEY_ESC) {
		ui->pending_command = 0;
		return; /* already in normal mode */
	}
	(void)handle_movement_key(ui, key);
}



static void
handle_rapid_key(UI *ui, Key *key)
{
	if (key->type == KEY_CTRL_Q) {
		ui->running = 0;
		return;
	}
	if (key->type == KEY_CTRL_S) {
		save_sheet(ui);
		return;
	}
	if (key->type == KEY_ESC) {
		enter_normal(ui);
		return;
	}
	if (key->type == KEY_MOUSE_PRESS || key->type == KEY_MOUSE_DRAG) {
		mouse_select_cell(ui, key);
		return;
	}
	if (key->type == KEY_SHIFT_UP || key->type == KEY_SHIFT_DOWN ||
	    key->type == KEY_SHIFT_LEFT || key->type == KEY_SHIFT_RIGHT) {
		enter_visual(ui);
		handle_shift_arrow(ui, key);
		return;
	}
	if (key->type == KEY_PAGE_UP) {
		move_page(ui, -1);
		return;
	}
	if (key->type == KEY_PAGE_DOWN) {
		move_page(ui, 1);
		return;
	}
	if (key->type == KEY_SHIFT_PAGE_UP) {
		enter_visual(ui);
		move_page(ui, -1);
		return;
	}
	if (key->type == KEY_SHIFT_PAGE_DOWN) {
		enter_visual(ui);
		move_page(ui, 1);
		return;
	}
	if (key->type == KEY_ENTER) {
		move_cur(ui, 1, 0);
		return;
	}
	if (key->type == KEY_TAB) {
		move_cur(ui, 0, 1);
		return;
	}
	if (key->type == KEY_DELETE || key->type == KEY_BACKSPACE) {
		Cell *cell = sheet_get_cell(ui->sheet, ui->cur_row, ui->cur_col);
		const char *before = cell_formula_text(cell);

		undo_begin(ui);
		record_set_input(ui, ui->cur_row, ui->cur_col, before, NULL);
		sheet_set_input(ui->sheet, ui->cur_row, ui->cur_col, "");
		undo_commit(ui);
		apply_active_filter(ui);
		return;
	}
	if (key->type == KEY_CHAR) {
		char character = (char)key->ch;
		char initial[2] = { character, '\0' };

		if (character == 'P') {
			paste_clipboard_literal(ui);
			return;
		}
		/* '=' starts reference pick immediately, as in Normal mode. */
		begin_edit(ui, initial, character == '=');
		return;
	}
	if (key->type == KEY_UP || key->type == KEY_DOWN ||
	    key->type == KEY_LEFT || key->type == KEY_RIGHT) {
		move_cur(ui,
		         key->type == KEY_UP ? -1 : key->type == KEY_DOWN ? 1 : 0,
		         key->type == KEY_LEFT ? -1 : key->type == KEY_RIGHT ? 1 : 0);
	}
}

static void
clear_selected_cells(UI *ui)
{
	int row_start;
	int row_end;
	int col_start;
	int col_end;

	selection_bounds(ui, 1, &row_start, &col_start, &row_end, &col_end);
	undo_begin(ui);
	for (int row = row_start; row <= row_end; row++) {
		for (int col = col_start; col <= col_end; col++)
			set_cell_input_recorded(ui, row, col, NULL);
	}
	undo_commit(ui);
	apply_active_filter(ui);
}

static void
handle_visual_key(UI *ui, Key *key)
{
	if (key->type == KEY_MOUSE_PRESS || key->type == KEY_MOUSE_DRAG) {
		int row, col;
		if (mouse_cell_at(ui, key->row, key->col, &row, &col) == 0) {
			if (key->type == KEY_MOUSE_PRESS) {
				ui->anchor_row = row;
				ui->anchor_col = col;
			}
			ui->cur_row = row;
			ui->cur_col = col;
		}
		return;
	}
	if (key->type == KEY_ESC) {
		exit_visual(ui);
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == ':') {
		begin_command(ui);
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == '/') {
		begin_search(ui);
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == 'n') {
		if (ui->last_search[0] != '\0') { int row,col; if (find_match(ui, ui->last_search, 1, &row, &col)) { ui->cur_row=row; ui->cur_col=col; } else set_status(ui, "pattern not found"); } else set_status(ui, "no previous search");
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == 'N') {
		if (ui->last_search[0] != '\0') { int row,col; if (find_match(ui, ui->last_search, 0, &row, &col)) { ui->cur_row=row; ui->cur_col=col; } else set_status(ui, "pattern not found"); } else set_status(ui, "no previous search");
		return;
	}
	if (key->type == KEY_CTRL_S) {
		save_sheet(ui);
		return;
	}
	if (key->type == KEY_CTRL_Q) {
		ui->running = 0;
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == 'y') {
		(void)copy_selection(ui, 0);
		exit_visual(ui);
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == 'd') {
		(void)copy_selection(ui, 1);
		exit_visual(ui);
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == 'p') {
		paste_clipboard(ui);
		exit_visual(ui);
		return;
	}
	if (key->type == KEY_CHAR && (char)key->ch == 'P') {
		paste_clipboard_literal(ui);
		exit_visual(ui);
		return;
	}
	if (key->type == KEY_DELETE || key->type == KEY_BACKSPACE) {
		clear_selected_cells(ui);
		exit_visual(ui);
		return;
	}
	if (handle_shift_arrow(ui, key))
		return;
	if (key->type == KEY_PAGE_UP || key->type == KEY_SHIFT_PAGE_UP) {
		move_page(ui, -1);
		return;
	}
	if (key->type == KEY_PAGE_DOWN || key->type == KEY_SHIFT_PAGE_DOWN) {
		move_page(ui, 1);
		return;
	}
	if (is_arrow(key->type))
		move_cur(ui,
		         key->type == KEY_UP ? -1 : (key->type == KEY_DOWN ? 1 : 0),
		         key->type == KEY_LEFT ? -1 : (key->type == KEY_RIGHT ? 1 : 0));
}

static int
is_ref_pick_arrow(KeyType key_type)
{
	return is_arrow(key_type) || key_type == KEY_SHIFT_UP ||
	       key_type == KEY_SHIFT_DOWN || key_type == KEY_SHIFT_LEFT ||
	       key_type == KEY_SHIFT_RIGHT;
}

static int
is_shift_arrow_key(KeyType key_type)
{
	return key_type == KEY_SHIFT_UP || key_type == KEY_SHIFT_DOWN ||
	       key_type == KEY_SHIFT_LEFT || key_type == KEY_SHIFT_RIGHT;
}

static void
handle_command_key(UI *ui, Key *key)
{
	if (!ui->point_mode &&
	    (key->type == KEY_MOUSE_PRESS || key->type == KEY_MOUSE_DRAG)) {
		int row, col;
		if (mouse_cell_at(ui, key->row, key->col, &row, &col) == 0) {
			command_start_ref_pick(ui);
			ui->point_range = key->type == KEY_MOUSE_DRAG ? 1 : 0;
			ui->point_row = row;
			ui->point_col = col;
			ui->point_anchor_row = row;
			ui->point_anchor_col = col;
			command_update_ref_pick(ui);
		}
		return;
	}
	if (ui->point_mode &&
	    (key->type == KEY_MOUSE_PRESS || key->type == KEY_MOUSE_DRAG)) {
		int row, col;
		if (mouse_cell_at(ui, key->row, key->col, &row, &col) == 0) {
			if (key->type == KEY_MOUSE_PRESS) {
				ui->point_range = 0;
				ui->point_anchor_row = row;
				ui->point_anchor_col = col;
			} else
				ui->point_range = 1;
			ui->point_row = row;
			ui->point_col = col;
			command_update_ref_pick(ui);
		}
		return;
	}
	if (ui->mode == MODE_COMMAND && ui->point_mode &&
	    (key->type == KEY_UP || key->type == KEY_DOWN ||
	     key->type == KEY_LEFT || key->type == KEY_RIGHT ||
	     key->type == KEY_SHIFT_UP || key->type == KEY_SHIFT_DOWN ||
	     key->type == KEY_SHIFT_LEFT || key->type == KEY_SHIFT_RIGHT)) {
		edit_move_ref_pick(ui, key->type,
		                   key->type == KEY_SHIFT_UP || key->type == KEY_SHIFT_DOWN ||
		                   key->type == KEY_SHIFT_LEFT || key->type == KEY_SHIFT_RIGHT);
		command_update_ref_pick(ui);
		return;
	}

	switch (key->type) {
	case KEY_SHIFT_TAB:
		if (ui->point_mode)
			command_end_ref_pick(ui);
		else
			command_start_ref_pick(ui);
		break;
	case KEY_ESC:
		command_end_ref_pick(ui);
		ui->mode = ui->command_return_mode;
		command_clear(ui);
		break;
	case KEY_ENTER:
		command_end_ref_pick(ui);
		command_execute(ui);
		break;
	case KEY_DELETE:
		if (ui->point_mode) {
			ui->point_mode = 0;
			ui->point_range = 0;
		}
		command_delete(ui);
		ui->command_history_pos = ui->command_history_count;
		ui->command_saved[0] = '\0';
		break;
	case KEY_BACKSPACE:
		if (ui->point_mode) {
			ui->point_mode = 0;
			ui->point_range = 0;
		}
		command_backspace(ui);
		ui->command_history_pos = ui->command_history_count;
		ui->command_saved[0] = '\0';
		break;
	case KEY_LEFT:
		if (ui->command_cursor > 0)
			ui->command_cursor--;
		break;
	case KEY_RIGHT:
		if (ui->command_cursor < ui->command_len)
			ui->command_cursor++;
		break;
	case KEY_UP:
		if (ui->command_history_count > 0 && ui->command_history_pos > 0) {
			if (ui->command_history_pos == ui->command_history_count)
				snprintf(ui->command_saved, sizeof(ui->command_saved), "%s", ui->commandbuf);
			ui->command_history_pos--;
			command_set_text(ui, ui->command_history[ui->command_history_pos]);
		}
		break;
	case KEY_DOWN:
		if (ui->command_history_pos < ui->command_history_count) {
			ui->command_history_pos++;
			if (ui->command_history_pos == ui->command_history_count)
				command_set_text(ui, ui->command_saved);
			else
				command_set_text(ui, ui->command_history[ui->command_history_pos]);
		}
		break;
	case KEY_HOME:
		ui->command_cursor = 0;
		break;
	case KEY_END:
		ui->command_cursor = ui->command_len;
		break;
	case KEY_CHAR:
		if (ui->point_mode) {
			ui->point_mode = 0;
			ui->point_range = 0;
		}
		command_insert_char(ui, (char)key->ch);
		ui->command_history_pos = ui->command_history_count;
		ui->command_saved[0] = '\0';
		break;
	default:
		break;
	}
}

static void
handle_search_key(UI *ui, Key *key)
{
	switch (key->type) {
	case KEY_ESC:
		ui->mode = ui->command_return_mode;
		search_clear(ui);
		break;
	case KEY_ENTER:
		run_search(ui, 1);
		break;
	case KEY_BACKSPACE:
		search_backspace(ui);
		break;
	case KEY_LEFT:
		if (ui->search_cursor > 0)
			ui->search_cursor--;
		break;
	case KEY_RIGHT:
		if (ui->search_cursor < ui->search_len)
			ui->search_cursor++;
		break;
	case KEY_HOME:
		ui->search_cursor = 0;
		break;
	case KEY_END:
		ui->search_cursor = ui->search_len;
		break;
	case KEY_CHAR:
		search_insert_char(ui, (char)key->ch);
		break;
	default:
		break;
	}
}

static void
handle_insert_edit_key(UI *ui, Key *key)
{
	if (ui->point_mode &&
	    (key->type == KEY_PAGE_UP || key->type == KEY_PAGE_DOWN ||
	     key->type == KEY_SHIFT_PAGE_UP || key->type == KEY_SHIFT_PAGE_DOWN)) {
		int delta = page_row_delta(ui);
		int direction = (key->type == KEY_PAGE_UP || key->type == KEY_SHIFT_PAGE_UP) ? -1 : 1;
		ui->point_row = MIN(MAX(ui->point_row + direction * delta, 0), MAX_ROW);
		while (sheet_is_row_hidden(ui->sheet, ui->point_row)) {
			int next = ui->point_row + (direction > 0 ? 1 : -1);
			if (next < 0 || next > MAX_ROW)
				break;
			ui->point_row = next;
		}
		if (key->type == KEY_SHIFT_PAGE_UP || key->type == KEY_SHIFT_PAGE_DOWN)
			ui->point_range = 1;
		else {
			ui->point_range = 0;
			ui->point_anchor_row = ui->point_row;
			ui->point_anchor_col = ui->point_col;
		}
		edit_update_ref_pick(ui);
		return;
	}
	if (key->type == KEY_MOUSE_PRESS || key->type == KEY_MOUSE_DRAG) {
		int row, col;
		if (mouse_cell_at(ui, key->row, key->col, &row, &col) == 0) {
			if (ui->point_mode) {
				if (key->type == KEY_MOUSE_PRESS) {
					ui->point_range = 0;
					ui->point_anchor_row = row;
					ui->point_anchor_col = col;
				} else
					ui->point_range = 1;
				ui->point_row = row;
				ui->point_col = col;
				edit_update_ref_pick(ui);
			} else if (ui->editbuf[0] == '=') {
				ui->cur_row = row;
				ui->cur_col = col;
				ui->ref_pick_lock = 0;
				edit_start_ref_pick(ui);
				ui->point_range = key->type == KEY_MOUSE_DRAG ? 1 : 0;
				ui->point_row = row;
				ui->point_col = col;
				ui->point_anchor_row = row;
				ui->point_anchor_col = col;
				edit_update_ref_pick(ui);
			} else {
				ui->cur_row = row;
				ui->cur_col = col;
			}
		}
		return;
	}
	/* Arrows only pick references when already in [INSERT:REF];
	 * moving the text cursor must never activate ref pick. */
	if (ui->point_mode && is_ref_pick_arrow(key->type)) {
		edit_move_ref_pick(ui, key->type, is_shift_arrow_key(key->type));
		edit_update_ref_pick(ui);
		return;
	}

	switch (key->type) {
	case KEY_ENTER:
		commit_edit(ui);
		move_cur(ui, 1, 0);
		break;
	case KEY_TAB:
		commit_edit(ui);
		move_cur(ui, 0, 1);
		break;
	case KEY_SHIFT_TAB:
		/* Toggle manual INSERT:REF / INSERT:EDIT; while in EDIT,
		 * auto ref pick stays off so literal text (e.g. '$') can be typed. */
		if (ui->point_mode) {
			edit_end_ref_pick(ui);
			ui->ref_pick_lock = 1;
		} else {
			ui->ref_pick_lock = 0;
			edit_start_ref_pick(ui);
		}
		break;
	case KEY_ESC:
		/* 1) exit ref pick; 2) cancel edit and return to Normal. */
		if (ui->point_mode)
			edit_end_ref_pick(ui);
		else
			cancel_edit(ui);
		break;
	case KEY_BACKSPACE:
		if (ui->point_mode && ui->point_anchor) {
			if (ui->ref_start + ui->ref_len <= ui->edit_len) {
				memmove(ui->editbuf + ui->ref_start,
				        ui->editbuf + ui->ref_start + ui->ref_len,
				        (size_t)(ui->edit_len -
				                 (ui->ref_start + ui->ref_len)) + 1);
				ui->edit_len -= ui->ref_len;
				ui->edit_cursor = ui->ref_start;
			}
			edit_end_ref_pick(ui);
		} else {
			edit_end_ref_pick(ui);
			edit_delete_back(ui);
		}
		edit_refresh_ref_pick(ui);
		break;
	case KEY_LEFT:
		edit_end_ref_pick(ui);
		if (ui->edit_cursor > 0)
			ui->edit_cursor--;
		break;
	case KEY_RIGHT:
		edit_end_ref_pick(ui);
		if (ui->edit_cursor < ui->edit_len)
			ui->edit_cursor++;
		break;
	case KEY_HOME:
		edit_end_ref_pick(ui);
		ui->edit_cursor = 0;
		break;
	case KEY_END:
		edit_end_ref_pick(ui);
		ui->edit_cursor = ui->edit_len;
		break;
	case KEY_UP:
	case KEY_DOWN:
		commit_edit(ui);
		move_cur(ui, key->type == KEY_UP ? -1 : 1, 0);
		break;
	case KEY_DELETE:
		if (ui->point_mode && ui->point_anchor)
			edit_end_ref_pick(ui);
		if (ui->edit_cursor < ui->edit_len) {
			memmove(ui->editbuf + ui->edit_cursor,
			        ui->editbuf + ui->edit_cursor + 1,
			        (size_t)(ui->edit_len - ui->edit_cursor));
			ui->edit_len--;
		}
		break;
	case KEY_CHAR: {
		char character = (char)key->ch;

		if (ui->point_mode && ui->point_anchor) {
			ui->edit_cursor = ui->ref_start + ui->ref_len;
			edit_end_ref_pick(ui);
			edit_insert_char(ui, character);
		} else {
			edit_insert_char(ui, character);
			edit_refresh_ref_pick(ui);
		}
		break;
	}
	case KEY_CTRL_S:
		commit_edit(ui);
		save_sheet(ui);
		break;
	case KEY_CTRL_Q:
		cancel_edit(ui);
		ui->running = 0;
		break;
	default:
		break;
	}
}

void
ui_init(UI *ui, Sheet *sheet, const char *file_path)
{
	memset(ui, 0, sizeof(*ui));
	ui->sheet = sheet;
	ui->file_path = file_path;
	ui->mode = INITIAL_MODE;
	ui->cur_row = 0;
	ui->cur_col = 0;
	ui->view_row = 0;
	ui->view_col = 0;
	ui->anchor_row = 0;
	ui->anchor_col = 0;
	ui->pending_command = 0;
	ui->command_return_mode = MODE_NORMAL;
	command_seed_random();
	ui->running = 1;
	edit_clear(ui);
	command_clear(ui);
	load_command_history(ui);
	term_size(&ui->rows, &ui->cols);
}

void
ui_run(UI *ui)
{
	Key key;

	render_ui(ui);
	while (ui->running) {
		if (term_read_key(&key) < 0)
			break;
		if (key.type == KEY_NONE)
			continue;
		if (key.type == KEY_SCROLL_UP || key.type == KEY_SCROLL_DOWN ||
		    key.type == KEY_SCROLL_LEFT || key.type == KEY_SCROLL_RIGHT) {
			handle_scroll(ui, &key);
			render_ui(ui);
			continue;
		}
		clear_status(ui);

		switch (ui->mode) {
		case MODE_NORMAL:
			handle_normal_key(ui, &key);
			break;
		case MODE_VISUAL:
			handle_visual_key(ui, &key);
			break;
		case MODE_COMMAND:
			handle_command_key(ui, &key);
			break;
		case MODE_SEARCH:
			handle_search_key(ui, &key);
			break;
		case MODE_INSERT:
			handle_insert_edit_key(ui, &key);
			break;
		case MODE_RAPID:
			handle_rapid_key(ui, &key);
			break;
		}
		render_ui(ui);
	}
	clipboard_free(&ui->clipboard);
}
