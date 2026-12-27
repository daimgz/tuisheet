#include "ui.h"
#include "config.h"
#include "edit.h"
#include "file.h"
#include "formula.h"
#include "render.h"
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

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
	ui->visual_return_mode = ui->mode;
	ui->mode = MODE_VISUAL;
	ui->anchor_row = ui->cur_row;
	ui->anchor_col = ui->cur_col;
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

static void
set_status(UI *ui, const char *message)
{
	snprintf(ui->status, sizeof(ui->status), "%s", message ? message : "");
}

static void
clear_status(UI *ui)
{
	ui->status[0] = '\0';
}

static int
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

static void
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

static void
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

static void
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

static void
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

static void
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

static void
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

static void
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

static const char *
cell_formula_text(const Cell *cell)
{
	return (cell && cell->formula) ? cell->formula : NULL;
}

static void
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

static void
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

static void
set_cell_input_recorded(UI *ui, int row, int col, const char *after)
{
	Cell *cell = sheet_get_cell(ui->sheet, row, col);

	record_set_input(ui, row, col, cell_formula_text(cell), after);
	sheet_set_input(ui->sheet, row, col, after ? after : "");
}

static void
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

static int
is_iso_date(const char *literal)
{
	if (!literal || strlen(literal) != 10)
		return 0;
	for (int index = 0; index < 10; index++) {
		if (index == 4 || index == 7) {
			if (literal[index] != '-')
				return 0;
		} else if (!isdigit((unsigned char)literal[index])) {
			return 0;
		}
	}
	return 1;
}

static int
shift_iso_date(const char *literal, int days, char *output, size_t output_size)
{
	int year, month, day;
	struct tm tm;
	time_t raw;

	if (!is_iso_date(literal) ||
	    sscanf(literal, "%d-%d-%d", &year, &month, &day) != 3)
		return -1;
	if (month < 1 || month > 12 || day < 1 || day > 31)
		return -1;
	memset(&tm, 0, sizeof(tm));
	tm.tm_year = year - 1900;
	tm.tm_mon = month - 1;
	tm.tm_mday = day + days;
	tm.tm_isdst = -1;
	raw = mktime(&tm);
	if (raw == (time_t)-1)
		return -1;
	if (!localtime_r(&raw, &tm))
		return -1;
	if (snprintf(output, output_size, "%04d-%02d-%02d",
	             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday) < 0)
		return -1;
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

		if (shift_iso_date(src->literal, days, shifted, sizeof(shifted)) == 0)
			after_text = shifted;
	}
	set_cell_recorded(ui, row, col, after_text, &src->style);
}

static void
record_move_ref_rewrite(void *ctx, int row, int col,
                        const char *before, const char *after)
{
	UI *ui = ctx;

	record_set_input(ui, row, col, before, after);
}

static void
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


static void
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



static void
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

static int
hex_digit_value(char character)
{
	if (character >= '0' && character <= '9')
		return character - '0';
	if (character >= 'a' && character <= 'f')
		return 10 + (character - 'a');
	if (character >= 'A' && character <= 'F')
		return 10 + (character - 'A');
	return -1;
}

static int
parse_hex_color(const char *text, unsigned char *red, unsigned char *green,
                unsigned char *blue)
{
	int red_value;
	int green_value;
	int blue_value;
	size_t length;

	if (!text || text[0] != '#')
		return -1;
	length = strlen(text + 1);
	if (length == 3) {
		red_value = hex_digit_value(text[1]);
		green_value = hex_digit_value(text[2]);
		blue_value = hex_digit_value(text[3]);
		if (red_value < 0 || green_value < 0 || blue_value < 0)
			return -1;
		*red = (unsigned char)(red_value * 16 + red_value);
		*green = (unsigned char)(green_value * 16 + green_value);
		*blue = (unsigned char)(blue_value * 16 + blue_value);
		return 0;
	}
	if (length == 6) {
		int red_high = hex_digit_value(text[1]);
		int red_low = hex_digit_value(text[2]);
		int green_high = hex_digit_value(text[3]);
		int green_low = hex_digit_value(text[4]);
		int blue_high = hex_digit_value(text[5]);
		int blue_low = hex_digit_value(text[6]);

		if (red_high < 0 || red_low < 0 || green_high < 0 || green_low < 0 ||
		    blue_high < 0 || blue_low < 0)
			return -1;
		*red = (unsigned char)(red_high * 16 + red_low);
		*green = (unsigned char)(green_high * 16 + green_low);
		*blue = (unsigned char)(blue_high * 16 + blue_low);
		return 0;
	}
	return -1;
}

static void
apply_style_to_selection(UI *ui, int is_bg, int has_color,
                         unsigned char red, unsigned char green,
                         unsigned char blue)
{
	int row_start;
	int row_end;
	int col_start;
	int col_end;

	selection_bounds(ui, ui->command_return_mode == MODE_VISUAL,
	                 &row_start, &col_start, &row_end, &col_end);
	undo_begin(ui);
	for (int row = row_start; row <= row_end; row++) {
		for (int col = col_start; col <= col_end; col++) {
			Cell *cell = sheet_get_cell(ui->sheet, row, col);

			if (is_bg) {
				record_set_bg(ui, row, col, cell, has_color ? 1 : 0,
				              red, green, blue);
				if (has_color)
					sheet_set_cell_bg(ui->sheet, row, col, red, green, blue);
				else
					sheet_clear_cell_bg(ui->sheet, row, col);
			} else {
				record_set_fg(ui, row, col, cell, has_color ? 1 : 0,
				              red, green, blue);
				if (has_color)
					sheet_set_cell_fg(ui->sheet, row, col, red, green, blue);
				else
					sheet_clear_cell_fg(ui->sheet, row, col);
			}
		}
	}
	undo_commit(ui);
}

static int
command_split(char *line, char *argv[], int max_args)
{
	int argc = 0;
	char *cursor = line;

	while (*cursor != '\0') {
		while (*cursor == ' ' || *cursor == '\t')
			cursor++;
		if (*cursor == '\0')
			break;
		if (argc >= max_args)
			return -1;
		argv[argc++] = cursor;
		while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t')
			cursor++;
		if (*cursor == '\0')
			break;
		*cursor++ = '\0';
	}
	return argc;
}

static int
parse_row_range(const char *text, int *row0, int *row1)
{
	char left[16];
	char right[16];
	const char *colon;
	int left_len;
	int right_len;
	char *end_left;
	char *end_right;
	long first;
	long last;

	colon = strchr(text, ':');
	if (colon) {
		left_len = (int)(colon - text);
		right_len = (int)strlen(colon + 1);
		if (left_len <= 0 || left_len >= (int)sizeof(left) ||
		    right_len <= 0 || right_len >= (int)sizeof(right))
			return -1;
		memcpy(left, text, (size_t)left_len);
		left[left_len] = '\0';
		snprintf(right, sizeof(right), "%s", colon + 1);
	} else {
		left_len = (int)strlen(text);
		if (left_len <= 0 || left_len >= (int)sizeof(left))
			return -1;
		snprintf(left, sizeof(left), "%s", text);
		snprintf(right, sizeof(right), "%s", text);
	}

	first = strtol(left, &end_left, 10);
	last = strtol(right, &end_right, 10);
	if (*end_left != '\0' || *end_right != '\0' ||
	    first < 1 || last < 1 || first > MAX_ROW + 1 || last > MAX_ROW + 1)
		return -1;

	*row0 = (int)MIN(first, last) - 1;
	*row1 = (int)MAX(first, last) - 1;
	return 0;
}

static int
parse_column_range(const char *text, int *col0, int *col1)
{
	char left[16];
	char right[16];
	const char *colon;
	int left_len;
	int right_len;
	int first = 0;
	int last = 0;

	colon = strchr(text, ':');
	if (colon) {
		left_len = (int)(colon - text);
		right_len = (int)strlen(colon + 1);
		if (left_len <= 0 || left_len >= (int)sizeof(left) ||
		    right_len <= 0 || right_len >= (int)sizeof(right))
			return -1;
		memcpy(left, text, (size_t)left_len);
		left[left_len] = '\0';
		snprintf(right, sizeof(right), "%s", colon + 1);
	} else {
		left_len = (int)strlen(text);
		if (left_len <= 0 || left_len >= (int)sizeof(left))
			return -1;
		snprintf(left, sizeof(left), "%s", text);
		snprintf(right, sizeof(right), "%s", text);
	}

	for (int i = 0; left[i] != '\0'; i++) {
		if (left[i] >= 'a' && left[i] <= 'z')
			left[i] = (char)(left[i] - 'a' + 'A');
		if (left[i] < 'A' || left[i] > 'Z')
			return -1;
	}
	for (int i = 0; right[i] != '\0'; i++) {
		if (right[i] >= 'a' && right[i] <= 'z')
			right[i] = (char)(right[i] - 'a' + 'A');
		if (right[i] < 'A' || right[i] > 'Z')
			return -1;
	}

	for (int i = 0; left[i] != '\0'; i++)
		first = first * 26 + (left[i] - 'A' + 1);
	for (int i = 0; right[i] != '\0'; i++)
		last = last * 26 + (right[i] - 'A' + 1);
	first--;
	last--;
	if (first < 0 || last < 0 || first > MAX_COL || last > MAX_COL)
		return -1;

	*col0 = MIN(first, last);
	*col1 = MAX(first, last);
	return 0;
}

static void
select_range(UI *ui, int row0, int col0, int row1, int col1)
{
	ui->anchor_row = row0;
	ui->anchor_col = col0;
	ui->cur_row = row1;
	ui->cur_col = col1;
	ui->command_return_mode = MODE_VISUAL;
}

typedef struct {
	int row;
	int original;
} SortRow;

static int
ascii_casecmp(const char *a, const char *b)
{
	unsigned char ca;
	unsigned char cb;

	if (!a)
		a = "";
	if (!b)
		b = "";
	while (*a && *b) {
		ca = (unsigned char)*a++;
		cb = (unsigned char)*b++;
		if (ca >= 'A' && ca <= 'Z')
			ca = (unsigned char)(ca - 'A' + 'a');
		if (cb >= 'A' && cb <= 'Z')
			cb = (unsigned char)(cb - 'A' + 'a');
		if (ca != cb)
			return (ca < cb) ? -1 : 1;
	}
	if (*a == *b)
		return 0;
	return *a ? 1 : -1;
}

static int
sort_key_rank(const Cell *cell, int *is_error)
{
	*is_error = 0;
	if (!cell || cell->value.type == TYPE_EMPTY)
		return 3; /* blanks last */
	if (cell->value.type == TYPE_NUM)
		return 0;
	if (cell->value.type == TYPE_TEXT)
		return 1;
	if (cell->value.type == TYPE_ERR) {
		*is_error = 1;
		return 2;
	}
	return 3;
}

static int
compare_sort_rows(const Sheet *sheet, int row_a, int row_b, int key_col,
                  int descending)
{
	Cell *ca = sheet_get_cell((Sheet *)sheet, row_a, key_col);
	Cell *cb = sheet_get_cell((Sheet *)sheet, row_b, key_col);
	int err_a = 0;
	int err_b = 0;
	int rank_a = sort_key_rank(ca, &err_a);
	int rank_b = sort_key_rank(cb, &err_b);
	int cmp = 0;

	if (rank_a != rank_b)
		cmp = (rank_a < rank_b) ? -1 : 1;
	else if (rank_a == 0) {
		double na = ca ? ca->value.num : 0.0;
		double nb = cb ? cb->value.num : 0.0;
		if (na < nb)
			cmp = -1;
		else if (na > nb)
			cmp = 1;
	} else if (rank_a == 1) {
		const char *ta = (ca && ca->value.text) ? ca->value.text : cell_formula_text(ca);
		const char *tb = (cb && cb->value.text) ? cb->value.text : cell_formula_text(cb);
		cmp = ascii_casecmp(ta ? ta : "", tb ? tb : "");
	} else if (rank_a == 2) {
		const char *ea = err_code_text(ca ? ca->value.error : ERR_GENERIC);
		const char *eb = err_code_text(cb ? cb->value.error : ERR_GENERIC);
		cmp = ascii_casecmp(ea, eb);
	}

	if (descending && rank_a != 3)
		cmp = -cmp;
	return cmp;
}

static void
sort_rows_stable(SortRow *rows, int count, const Sheet *sheet, int key_col,
                 int descending)
{
	/* insertion sort: stable, simple, good for small ranges */
	for (int i = 1; i < count; i++) {
		SortRow item = rows[i];
		int j = i - 1;

		while (j >= 0 && compare_sort_rows(sheet, rows[j].row, item.row, key_col,
		                                   descending) > 0) {
			rows[j + 1] = rows[j];
			j--;
		}
		rows[j + 1] = item;
	}
}

static void
run_sort(UI *ui, const char *key_ref, const char *table_ref, int descending)
{
	int key_r0, key_c0, key_r1, key_c1;
	int row0, col0, row1, col1;
	int row_count;
	int col_count;
	int *row_map = NULL;
	SortRow *order = NULL;
	ClipboardCell *snapshot = NULL;
	int changed = 0;

	if (parse_range(key_ref, &key_r0, &key_c0, &key_r1, &key_c1) != 0 ||
	    parse_range(table_ref, &row0, &col0, &row1, &col1) != 0) {
		set_status(ui, "error: use :sort asc|desc <key-range> <table-range>");
		return;
	}
	if (key_c0 != key_c1) {
		set_status(ui, "error: sort key must be one column");
		return;
	}
	if (key_r0 < row0 || key_r1 > row1 || key_c0 < col0 || key_c1 > col1) {
		set_status(ui, "error: sort key range must be inside table range");
		return;
	}
	if (key_r0 != row0 || key_r1 != row1) {
		set_status(ui, "error: sort key rows must match table rows");
		return;
	}

	row_count = row1 - row0 + 1;
	col_count = col1 - col0 + 1;
	order = ecalloc((size_t)row_count, sizeof(SortRow));
	row_map = ecalloc((size_t)row_count, sizeof(int));
	snapshot = ecalloc((size_t)(row_count * col_count), sizeof(ClipboardCell));

	for (int i = 0; i < row_count; i++) {
		order[i].row = row0 + i;
		order[i].original = i;
	}
	sort_rows_stable(order, row_count, ui->sheet, key_c0, descending);

	for (int i = 0; i < row_count; i++) {
		int src_row = order[i].row;
		row_map[src_row - row0] = row0 + i;
		if (src_row != row0 + i)
			changed = 1;
	}

	if (!changed) {
		set_status(ui, "");
		free(snapshot);
		free(row_map);
		free(order);
		return;
	}

	for (int r = 0; r < row_count; r++) {
		for (int c = 0; c < col_count; c++) {
			int idx = r * col_count + c;
			Cell *cell = sheet_get_cell(ui->sheet, row0 + r, col0 + c);
			clipboard_capture_cell(&snapshot[idx], cell);
		}
	}

	undo_begin(ui);
	sheet_remap_refs_row_map_outside_range(ui->sheet, row0, row1, col0, col1,
	                                       row_map, record_move_ref_rewrite, ui);

	for (int dest_i = 0; dest_i < row_count; dest_i++) {
		int src_i = order[dest_i].row - row0;
		int dest_row = row0 + dest_i;
		for (int c = 0; c < col_count; c++) {
			ClipboardCell *src = &snapshot[src_i * col_count + c];
			char remapped[EDITBUF_SIZE];
			const char *after = src->formula;

			if (src->formula && src->formula[0] == '=') {
				formula_remap_rows_for_move(src->formula, remapped, sizeof(remapped),
				                            row0, row1, col0, col1, row_map,
				                            row0 + src_i, dest_row);
				after = remapped;
			}
			set_cell_recorded(ui, dest_row, col0 + c, after, &src->style);
		}
	}
	undo_commit(ui);
	set_status(ui, "");

	for (int i = 0; i < row_count * col_count; i++)
		free(snapshot[i].formula);
	free(snapshot);
	free(row_map);
	free(order);
}

static int
command_target_range(UI *ui, char *argv[], int argc,
                     int data_arg_count, int *row0, int *col0,
                     int *row1, int *col1)
{
	if (argc > data_arg_count) {
		const char *last = argv[argc - 1];
		const char *end = NULL;
		int row, col;

		if (parse_range(last, row0, col0, row1, col1) == 0)
			return argc - 1;
		if (parse_cell_ref(last, &end, &row, &col) == 0 && end && *end == '\0') {
			*row0 = *row1 = row;
			*col0 = *col1 = col;
			return argc - 1;
		}
	}
	selection_bounds(ui, ui->command_return_mode == MODE_VISUAL,
	                 row0, col0, row1, col1);
	return argc;
}

static unsigned long long rng_state = 0;

static unsigned long long
rand_next(void)
{
	unsigned long long x = rng_state;

	x ^= x >> 12;
	x ^= x << 25;
	x ^= x >> 27;
	rng_state = x;
	return x * 2685821657736338717ULL;
}

static unsigned long long
rand_below(unsigned long long span)
{
	unsigned long long limit = (~0ULL / span) * span;
	unsigned long long value;

	do {
		value = rand_next();
	} while (value >= limit);
	return value % span;
}

static void
run_rand(UI *ui, char *argv[], int argc)
{
	int row0, col0, row1, col1;
	long min;
	long max;
	unsigned long long span;
	char *end1;
	char *end2;
	int arg_count;

	if (argc < 3) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	errno = 0;
	min = strtol(argv[1], &end1, 10);
	if (end1 == argv[1] || *end1 != '\0' || errno == ERANGE) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	errno = 0;
	max = strtol(argv[2], &end2, 10);
	if (end2 == argv[2] || *end2 != '\0' || errno == ERANGE || min > max) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	span = (unsigned long long)max - (unsigned long long)min + 1ULL;
	if (span == 0) {
		set_status(ui, "error: rand range too large");
		return;
	}
	arg_count = command_target_range(ui, argv, argc, 3,
	                                 &row0, &col0, &row1, &col1);
	if (arg_count != 3) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	undo_begin(ui);
	for (int row = row0; row <= row1; row++) {
		for (int col = col0; col <= col1; col++) {
			unsigned long value = (unsigned long)min +
			                      (unsigned long)rand_below(span);
			char text[32];

			snprintf(text, sizeof(text), "%ld", (long)value);
			set_cell_input_recorded(ui, row, col, text);
		}
	}
	undo_commit(ui);
	set_status(ui, "");
}

static void
run_fill(UI *ui, char *argv[], int argc)
{
	int row0, col0, row1, col1;
	const char *fill_value;
	double start = 0.0;
	double step = 0.0;
	char *end;
	int numeric;
	int arg_count;

	arg_count = command_target_range(ui, argv, argc, 2,
	                                 &row0, &col0, &row1, &col1);
	if (arg_count != 2 && arg_count != 3) {
		set_status(ui, "error: use :fill value [step] [range]");
		return;
	}
	fill_value = argv[1];
	if (*fill_value == '\0') {
		set_status(ui, "error: use :fill value [step] [range]");
		return;
	}
	if (arg_count == 3) {
		step = strtod(argv[2], &end);
		if (end == argv[2] || *end != '\0' || !isfinite(step)) {
			set_status(ui, "error: use :fill value [step] [range]");
			return;
		}
	}
	start = strtod(fill_value, &end);
	numeric = (end != fill_value && *end == '\0' && isfinite(start));
	if (!numeric && fill_value[0] != '=' && arg_count == 3) {
		set_status(ui, "error: use :fill value [step] [range]");
		return;
	}

	undo_begin(ui);
	for (int row = row0; row <= row1; row++) {
		for (int col = col0; col <= col1; col++) {
			int position = (row - row0) * (col1 - col0 + 1) + (col - col0);
			char text[EDITBUF_SIZE];

			if (numeric) {
				double value = start + step * position;
				char *dot;

				snprintf(text, sizeof(text), "%.10g", value);
				dot = strchr(text, ',');
				if (dot)
					*dot = '.';
			} else if (fill_value[0] == '=') {
				char adjusted[EDITBUF_SIZE];

				formula_shift_refs(fill_value, adjusted, sizeof(adjusted),
				                   row - row0, col - col0);
				snprintf(text, sizeof(text), "%s", adjusted);
			} else {
				snprintf(text, sizeof(text), "%s", fill_value);
			}
			set_cell_input_recorded(ui, row, col, text);
		}
	}
	undo_commit(ui);
	set_status(ui, "");
}

static void
run_today(UI *ui, char *argv[], int argc)
{
	int row0, col0, row1, col1;
	char text[32];
	time_t now = time(NULL);
	struct tm local;
	int arg_count;

	if (argc > 2) {
		set_status(ui, "error: use :today [range]");
		return;
	}
	arg_count = command_target_range(ui, argv, argc, 1,
	                                 &row0, &col0, &row1, &col1);
	if (argc == 2 && arg_count != 1) {
		set_status(ui, "error: use :today [range]");
		return;
	}
	if (!localtime_r(&now, &local)) {
		set_status(ui, "error: cannot get current date");
		return;
	}
	snprintf(text, sizeof(text), "%04d-%02d-%02d",
	         local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
	undo_begin(ui);
	for (int row = row0; row <= row1; row++) {
		for (int col = col0; col <= col1; col++)
			set_cell_input_recorded(ui, row, col, text);
	}
	undo_commit(ui);
	set_status(ui, "");
}

static void
execute_command(UI *ui)
{
	char line[sizeof(ui->commandbuf)];
	char *argv[8];
	int argc;

	command_history_add(ui, ui->commandbuf);
	snprintf(line, sizeof(line), "%s", ui->commandbuf);
	argc = command_split(line, argv, 8);

	if (argc < 0) {
		set_status(ui, "error: too many arguments");
		ui->mode = ui->command_return_mode;
		command_clear(ui);
		return;
	}
	if (argc == 0) {
		set_status(ui, "");
	} else if (strcmp(argv[0], "bg") == 0) {
		unsigned char red;
		unsigned char green;
		unsigned char blue;

		if (argc == 2 && strcmp(argv[1], "none") == 0) {
			apply_style_to_selection(ui, 1, 0, 0, 0, 0);
			set_status(ui, "");
		} else if (argc == 2 && parse_hex_color(argv[1], &red, &green, &blue) == 0) {
			apply_style_to_selection(ui, 1, 1, red, green, blue);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :bg #rgb, #rrggbb, or none");
		}
	} else if (strcmp(argv[0], "fg") == 0) {
		unsigned char red;
		unsigned char green;
		unsigned char blue;

		if (argc == 2 && strcmp(argv[1], "none") == 0) {
			apply_style_to_selection(ui, 0, 0, 0, 0, 0);
			set_status(ui, "");
		} else if (argc == 2 && parse_hex_color(argv[1], &red, &green, &blue) == 0) {
			apply_style_to_selection(ui, 0, 1, red, green, blue);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :fg #rgb, #rrggbb, or none");
		}
	} else if (strcmp(argv[0], "goto") == 0) {
		const char *end = NULL;
		int row;
		int col;

		if (argc == 2 && parse_cell_ref(argv[1], &end, &row, &col) == 0 &&
		    end && *end == '\0') {
			ui->cur_row = row;
			ui->cur_col = col;
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :goto A1");
		}
	} else if (strcmp(argv[0], "select") == 0) {
		int row0, col0, row1, col1;

		if (argc == 2 && parse_range(argv[1], &row0, &col0, &row1, &col1) == 0) {
			select_range(ui, row0, col0, row1, col1);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :select A1:B2");
		}
	} else if (strcmp(argv[0], "hide") == 0) {
		int row0, col0, row1, col1;
		int hide_row0 = 0;
		int hide_row1 = 0;
		int hide_col0 = 0;
		int hide_col1 = 0;
		int parsed = -1;

		if (argc == 3 && strcmp(argv[1], "row") == 0) {
			if (parse_row_range(argv[2], &hide_row0, &hide_row1) == 0)
				parsed = 0;
			else if (parse_range(argv[2], &row0, &col0, &row1, &col1) == 0) {
				hide_row0 = row0;
				hide_row1 = row1;
				parsed = 0;
			}
		} else if (argc == 3 && strcmp(argv[1], "col") == 0) {
			if (parse_column_range(argv[2], &hide_col0, &hide_col1) == 0)
				parsed = 0;
			else if (parse_range(argv[2], &row0, &col0, &row1, &col1) == 0) {
				hide_col0 = col0;
				hide_col1 = col1;
				parsed = 0;
			}
		}
		if (parsed == 0) {
			undo_begin(ui);
			if (strcmp(argv[1], "row") == 0) {
				for (int row = hide_row0; row <= hide_row1; row++) {
					int before = sheet_is_row_hidden(ui->sheet, row);
					record_set_row_hidden(ui, row, before, 1);
					sheet_set_row_hidden(ui->sheet, row, 1);
				}
				while (ui->cur_row >= hide_row0 && ui->cur_row <= hide_row1) {
					if (ui->cur_row < MAX_ROW)
						ui->cur_row++;
					else
						ui->cur_row--;
					if (!sheet_is_row_hidden(ui->sheet, ui->cur_row))
						break;
				}
			} else {
				for (int col = hide_col0; col <= hide_col1; col++) {
					int before = sheet_is_col_hidden(ui->sheet, col);
					record_set_col_hidden(ui, col, before, 1);
					sheet_set_col_hidden(ui->sheet, col, 1);
				}
				while (ui->cur_col >= hide_col0 && ui->cur_col <= hide_col1) {
					if (ui->cur_col < MAX_COL)
						ui->cur_col++;
					else
						ui->cur_col--;
					if (!sheet_is_col_hidden(ui->sheet, ui->cur_col))
						break;
				}
				while (ui->cur_col <= MAX_COL && sheet_is_col_hidden(ui->sheet, ui->cur_col))
					ui->cur_col++;
				if (ui->cur_col > MAX_COL)
					ui->cur_col = hide_col0 > 0 ? hide_col0 - 1 : 0;
			}
			ui_clamp_view(ui);
			undo_commit(ui);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :hide row|col <range>");
		}
	} else if (strcmp(argv[0], "show") == 0) {
		int row0, col0, row1, col1;
		int show_row0 = 0;
		int show_row1 = 0;
		int show_col0 = 0;
		int show_col1 = 0;
		int parsed = -1;

		if (argc == 3 && strcmp(argv[1], "row") == 0) {
			if (parse_row_range(argv[2], &show_row0, &show_row1) == 0)
				parsed = 0;
			else if (parse_range(argv[2], &row0, &col0, &row1, &col1) == 0) {
				show_row0 = row0;
				show_row1 = row1;
				parsed = 0;
			}
		} else if (argc == 3 && strcmp(argv[1], "col") == 0) {
			if (parse_column_range(argv[2], &show_col0, &show_col1) == 0)
				parsed = 0;
			else if (parse_range(argv[2], &row0, &col0, &row1, &col1) == 0) {
				show_col0 = col0;
				show_col1 = col1;
				parsed = 0;
			}
		}

		if (parsed == 0) {
			undo_begin(ui);
			if (strcmp(argv[1], "row") == 0) {
				for (int row = show_row0; row <= show_row1; row++) {
					int before = sheet_is_row_hidden(ui->sheet, row);
					record_set_row_hidden(ui, row, before, 0);
					sheet_set_row_hidden(ui->sheet, row, 0);
				}
			} else {
				for (int col = show_col0; col <= show_col1; col++) {
					int before = sheet_is_col_hidden(ui->sheet, col);
					record_set_col_hidden(ui, col, before, 0);
					sheet_set_col_hidden(ui->sheet, col, 0);
				}
			}
			ui_clamp_view(ui);
			undo_commit(ui);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :show row|col <range>");
		}
	} else if (strcmp(argv[0], "rand") == 0) {
		run_rand(ui, argv, argc);
	} else if (strcmp(argv[0], "fill") == 0) {
		run_fill(ui, argv, argc);
	} else if (strcmp(argv[0], "today") == 0) {
		run_today(ui, argv, argc);
	} else if (strcmp(argv[0], "sort") == 0) {
		if (argc == 4 && strcmp(argv[1], "asc") == 0)
			run_sort(ui, argv[2], argv[3], 0);
		else if (argc == 4 && strcmp(argv[1], "desc") == 0)
			run_sort(ui, argv[2], argv[3], 1);
		else
			set_status(ui, "error: use :sort asc|desc <key-range> <table-range>");
	} else if (strcmp(argv[0], "w") == 0) {
		if (argc != 1) {
			set_status(ui, "error: use :w");
		} else {
			save_sheet(ui);
		}
	} else if (strcmp(argv[0], "q") == 0) {
		if (argc != 1) {
			set_status(ui, "error: use :q");
		} else {
			ui->running = 0;
			clear_status(ui);
		}
	} else if (strcmp(argv[0], "wq") == 0) {
		if (argc != 1) {
			set_status(ui, "error: use :wq");
		} else if (save_sheet(ui) == 0) {
			ui->running = 0;
		}
	} else {
		set_status(ui, "error: unknown command");
	}

	ui->mode = ui->command_return_mode;
	command_clear(ui);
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
		int row, col;
		if (mouse_cell_at(ui, key->row, key->col, &row, &col) == 0) {
			ui->cur_row = row;
			ui->cur_col = col;
			if (key->type == KEY_MOUSE_DRAG)
				begin_selection(ui);
		}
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
		int row, col;
		if (mouse_cell_at(ui, key->row, key->col, &row, &col) == 0) {
			ui->cur_row = row;
			ui->cur_col = col;
		}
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
	if (key->type == KEY_CHAR) {
		char character = (char)key->ch;
		if (character == 'P') {
			paste_clipboard_literal(ui);
			return;
		}
		char initial[2] = { character, '\0' };

		begin_edit(ui, initial, 0);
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
		execute_command(ui);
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
	rng_state = (unsigned long long)time(NULL) ^
	            ((unsigned long long)clock() << 32);
	if (rng_state == 0)
		rng_state = 0x9e3779b97f4a7c15ULL;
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
