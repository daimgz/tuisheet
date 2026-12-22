#include "render.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

#define FORMULA_BAR_ROW  0
#define HEADER_ROW       1
#define GRID_START_ROW   2

#define COLNAME_BUF_SIZE    16
#define CELLREF_BUF_SIZE    32
#define DISPLAY_BUF_SIZE    128
#define ROW_LABEL_BUF_SIZE  16
#define CELL_TEXT_BUF_SIZE  32
#define FORMULA_PREFIX_SIZE 64
#define BAR_LINE_BUF_SIZE   1024

static int
grid_data_rows(UI *ui)
{
	return MAX(1, ui->rows - CHROME_ROWS);
}

static int
grid_data_cols(UI *ui)
{
	return MAX(1, (ui->cols - ROWNUM_WIDTH) / COL_WIDTH);
}

static void
visual_bounds(UI *ui, int *row_start, int *col_start, int *row_end,
              int *col_end)
{
	*row_start = MIN(ui->anchor_row, ui->cur_row);
	*row_end = MAX(ui->anchor_row, ui->cur_row);
	*col_start = MIN(ui->anchor_col, ui->cur_col);
	*col_end = MAX(ui->anchor_col, ui->cur_col);
}

static const char *
mode_label(const UI *ui)
{
	if (ui->mode == MODE_NORMAL)
		return "[NORMAL]";
	if (ui->mode == MODE_VISUAL)
		return "[VISUAL]";
	if (ui->phase == INSERT_EDIT)
		return ui->point_mode ? "[INSERT:REF]" : "[INSERT:EDIT]";
	return "[INSERT]";
}

static const char *
help_text(const UI *ui)
{
	if (ui->mode == MODE_NORMAL)
		return " i insert | v visual | arrows move | Ctrl-Q quit ";
	if (ui->mode == MODE_VISUAL)
		return " arrows select | Esc normal | Ctrl-Q quit ";
	if (ui->phase == INSERT_EDIT) {
		if (ui->point_mode)
			return " arrows pick reference | Esc exits ref pick | Enter confirm | Ctrl-Q quit ";
		return " Enter commit/down | Tab commit/right | Esc cancel | Ctrl-Q quit ";
	}
	return " type to edit | = formula | Esc normal | Ctrl-Q quit ";
}

static void
draw_reverse_line(int row, const char *text, int columns)
{
	int length = text ? (int)strlen(text) : 0;

	term_move(row, 0);
	term_printf("\x1b[7m");
	length = MIN(length, columns);
	if (length > 0)
		term_write(text, (size_t)length);
	for (int column = length; column < columns; column++)
		term_write(" ", 1);
	term_printf("\x1b[0m");
}

static void
draw_formula_bar(UI *ui, const char *cell_name, const char *content,
                 int editing, int *cursor_col)
{
	char prefix[FORMULA_PREFIX_SIZE];
	char line[BAR_LINE_BUF_SIZE];
	const char *mode = mode_label(ui);
	int line_length;
	int prefix_length;
	int mode_length;
	int content_space;
	int content_length;
	int content_start = 0;
	int shown_length;
	int mode_start;
	int cursor_position;

	line_length = MIN(ui->cols, (int)sizeof(line));
	if (line_length < 1)
		line_length = 1;
	memset(line, ' ', (size_t)line_length);

	snprintf(prefix, sizeof(prefix), " %s  fx ", cell_name);
	prefix_length = (int)strlen(prefix);
	mode_length = (int)strlen(mode);
	content_space = line_length - prefix_length - mode_length - 2;
	if (content_space < 1)
		content_space = 1;

	content_length = content ? (int)strlen(content) : 0;
	if (editing) {
		int cursor = MIN(MAX(ui->edit_cursor, 0), content_length);

		if (cursor >= content_space)
			content_start = cursor - content_space + 1;
	}
	content_start = MAX(content_start, 0);
	shown_length = MIN(content_length - content_start, content_space);
	shown_length = MIN(shown_length, line_length - prefix_length);
	shown_length = MAX(shown_length, 0);

	for (int index = 0; index < prefix_length && index < line_length; index++)
		line[index] = prefix[index];
	for (int index = 0; index < shown_length; index++)
		line[prefix_length + index] = content[content_start + index];

	mode_start = MAX(line_length - mode_length,
	                 prefix_length + shown_length + 1);
	for (int index = 0; index < mode_length && mode_start + index < line_length;
	     index++)
		line[mode_start + index] = mode[index];

	term_move(FORMULA_BAR_ROW, 0);
	term_printf("\x1b[7m");
	term_write(line, (size_t)line_length);
	term_printf("\x1b[0m");

	cursor_position = prefix_length + ui->edit_cursor - content_start;
	if (cursor_col)
		*cursor_col = MIN(MAX(cursor_position, 0), line_length - 1);
}

static void
render_column_headers(UI *ui, int view_cols)
{
	term_move(HEADER_ROW, 0);
	term_printf("\x1b[7m");
	for (int column = 0; column < ROWNUM_WIDTH; column++)
		term_write(" ", 1);
	for (int column = 0; column < view_cols; column++) {
		char header_name[COLNAME_BUF_SIZE];
		char header_text[CELL_TEXT_BUF_SIZE];
		int header_length;

		col_to_name(ui->view_col + column, header_name, sizeof(header_name));
		snprintf(header_text, sizeof(header_text), "%-*s", COL_WIDTH,
		         header_name);
		header_length = MIN((int)strlen(header_text), COL_WIDTH);
		term_write(header_text, (size_t)header_length);
		for (int pad = header_length; pad < COL_WIDTH; pad++)
			term_write(" ", 1);
	}
	for (int column = ROWNUM_WIDTH + view_cols * COL_WIDTH;
	     column < ui->cols; column++)
		term_write(" ", 1);
	term_printf("\x1b[0m");
}

static void
render_grid(UI *ui, int view_rows, int view_cols,
            int row_start, int col_start, int row_end, int col_end)
{
	char display_buffer[DISPLAY_BUF_SIZE];

	for (int row_index = 0; row_index < view_rows; row_index++) {
		int sheet_row = ui->view_row + row_index;
		char row_label[ROW_LABEL_BUF_SIZE];

		term_move(GRID_START_ROW + row_index, 0);
		snprintf(row_label, sizeof(row_label), "%*d ", ROWNUM_WIDTH - 1,
		         sheet_row + 1);
		term_printf("\x1b[7m");
		term_write(row_label, strlen(row_label));
		term_printf("\x1b[0m");

		for (int col_index = 0; col_index < view_cols; col_index++) {
			int sheet_col = ui->view_col + col_index;
			Cell *cell = sheet_get_cell(ui->sheet, sheet_row, sheet_col);
			const char *cell_display = sheet_cell_display(cell,
			                                              display_buffer,
			                                              sizeof(display_buffer));
			char cell_text[CELL_TEXT_BUF_SIZE];
			int is_current = (sheet_row == ui->cur_row &&
			                  sheet_col == ui->cur_col);
			int is_point = (ui->mode == MODE_INSERT &&
			                ui->phase == INSERT_EDIT &&
			                ui->point_mode &&
			                sheet_row == ui->point_row &&
			                sheet_col == ui->point_col);
			int is_selected = (ui->mode == MODE_VISUAL &&
			                   BETWEEN(sheet_row, row_start, row_end) &&
			                   BETWEEN(sheet_col, col_start, col_end));

			snprintf(cell_text, sizeof(cell_text), "%-*.*s",
			         COL_WIDTH, COL_WIDTH - 1,
			         cell_display ? cell_display : "");

			if (is_point)
				term_printf("\x1b[42;30m");
			else if (is_selected)
				term_printf("\x1b[44;30m");
			else if (is_current)
				term_printf("\x1b[47;30m");

			term_write(cell_text, (size_t)COL_WIDTH);

			if (is_point || is_selected || is_current)
				term_printf("\x1b[0m");
		}
		term_printf("\x1b[K");
	}
}

static void
render_help_line(UI *ui, int view_rows)
{
	draw_reverse_line(GRID_START_ROW + view_rows, help_text(ui), ui->cols);
}

static void
place_cursor(int editing, int cursor_col)
{
	if (editing) {
		term_move(FORMULA_BAR_ROW, cursor_col);
		term_hide_cursor(0);
		return;
	}
	term_hide_cursor(1);
}

void
render_ui(UI *ui)
{
	char column_name[COLNAME_BUF_SIZE];
	char cell_name[CELLREF_BUF_SIZE];
	char value_buffer[DISPLAY_BUF_SIZE];
	Cell *current_cell;
	const char *display_text;
	const char *content;
	const char *bar_content;
	int view_rows;
	int view_cols;
	int row_start;
	int row_end;
	int col_start;
	int col_end;
	int editing;
	int cursor_col = 0;

	term_size(&ui->rows, &ui->cols);
	ui_clamp_view(ui);
	view_rows = grid_data_rows(ui);
	view_cols = grid_data_cols(ui);
	visual_bounds(ui, &row_start, &col_start, &row_end, &col_end);

	term_hide_cursor(1);

	col_to_name(ui->cur_col, column_name, sizeof(column_name));
	snprintf(cell_name, sizeof(cell_name), "%s%d", column_name,
	         ui->cur_row + 1);
	current_cell = sheet_get_cell(ui->sheet, ui->cur_row, ui->cur_col);
	display_text = sheet_cell_display(current_cell, value_buffer,
	                                  sizeof(value_buffer));
	content = (current_cell && current_cell->formula &&
	           current_cell->formula[0]) ? current_cell->formula :
	                                      display_text;
	editing = (ui->mode == MODE_INSERT && ui->phase == INSERT_EDIT);
	bar_content = editing ? ui->editbuf : content;
	draw_formula_bar(ui, cell_name, bar_content, editing, &cursor_col);

	render_column_headers(ui, view_cols);
	render_grid(ui, view_rows, view_cols, row_start, col_start, row_end, col_end);
	render_help_line(ui, view_rows);
	place_cursor(editing, cursor_col);

	term_flush();
}
