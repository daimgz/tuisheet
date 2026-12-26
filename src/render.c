#include "render.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

#define FORMULA_BAR_ROW  0
#define HEADER_ROW       1
#define GRID_START_ROW   2

#define STYLE_HEADER "\x1b[7m"     /* inverso: cabeceras normales */
#define STYLE_ACTIVE "\x1b[47;30m" /* blanco: fila/columna/celda actual */
#define STYLE_RESET  "\x1b[0m"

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
	int available = ui->cols - ROWNUM_WIDTH;
	int count = 0;
	int col = ui->view_col;

	while (col <= MAX_COL && available >= sheet_get_col_width(ui->sheet, col)) {
		available -= sheet_get_col_width(ui->sheet, col);
		count++;
		col++;
	}
	if (count == 0)
		count = 1;
	return count;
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

static void
ref_pick_bounds(const UI *ui, int *row_start, int *col_start, int *row_end,
                int *col_end)
{
	*row_start = MIN(ui->point_anchor_row, ui->point_row);
	*row_end = MAX(ui->point_anchor_row, ui->point_row);
	*col_start = MIN(ui->point_anchor_col, ui->point_col);
	*col_end = MAX(ui->point_anchor_col, ui->point_col);
}

static const char *
mode_label(const UI *ui)
{
	if (ui->mode == MODE_NORMAL)
		return "[NORMAL]";
	if (ui->mode == MODE_VISUAL)
		return "[VISUAL]";
	if (ui->mode == MODE_COMMAND)
		return "[COMMAND]";
	if (ui->mode == MODE_SEARCH)
		return "[SEARCH]";
	return ui->point_mode ? "[INSERT:REF]" : "[INSERT:EDIT]";
}

static const char *
help_text(const UI *ui)
{
	static char command_line[EDITBUF_SIZE + 2];

	if (ui->status[0] != '\0')
		return ui->status;
	if (ui->mode == MODE_NORMAL)
		return " i insert | e edit | = formula(ref) | v visual | y copy | d cut | p paste | / search | n/N next | : cmd | Ctrl-S save | Ctrl-Q quit ";
	if (ui->mode == MODE_VISUAL)
		return " arrows select | y copy | d cut | p paste | / search | : command | Esc normal | Ctrl-S save | Ctrl-Q quit ";
	if (ui->mode == MODE_COMMAND) {
		snprintf(command_line, sizeof(command_line), ":%s", ui->commandbuf);
		return command_line;
	}
	if (ui->mode == MODE_SEARCH) {
		snprintf(command_line, sizeof(command_line), "/%s", ui->searchbuf);
		return command_line;
	}
	if (ui->point_mode)
		return " arrows pick reference | Shift+arrows select range | Shift+Tab edit text | Esc exits ref pick | Enter confirm | Ctrl-Q quit ";
	return " Enter commit/down | Tab commit/right | Shift+Tab pick ref | Esc cancel | Ctrl-S save | Ctrl-Q quit ";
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
	int used_width = ROWNUM_WIDTH;

	term_move(HEADER_ROW, 0);
	term_printf(STYLE_HEADER);
	for (int column = 0; column < ROWNUM_WIDTH; column++)
		term_write(" ", 1);
	term_printf(STYLE_RESET);
	int sheet_col = ui->view_col;

	for (int column = 0; column < view_cols; column++) {
		while (sheet_col <= MAX_COL && sheet_is_col_hidden(ui->sheet, sheet_col))
			sheet_col++;
		if (sheet_col > MAX_COL)
			break;

		int col_width = sheet_get_col_width(ui->sheet, sheet_col);
		char header_name[COLNAME_BUF_SIZE];
		int name_length;
		int left_padding;
		int right_padding;

		col_to_name(sheet_col, header_name, sizeof(header_name));
		name_length = (int)strlen(header_name);
		if (name_length > col_width)
			name_length = col_width;
		left_padding = (col_width - name_length) / 2;
		right_padding = col_width - left_padding - name_length;

		/* Blanco en el header de la columna actual. */
		term_printf(sheet_col == ui->cur_col ? STYLE_ACTIVE : STYLE_HEADER);
		for (int pad = 0; pad < left_padding; pad++)
			term_write(" ", 1);
		term_write(header_name, (size_t)name_length);
		for (int pad = 0; pad < right_padding; pad++)
			term_write(" ", 1);
		term_printf(STYLE_RESET);
		used_width += col_width;
		sheet_col++;
	}
	term_printf(STYLE_HEADER);
	for (int column = used_width; column < ui->cols; column++)
		term_write(" ", 1);
	term_printf(STYLE_RESET);
}

static void
render_grid(UI *ui, int view_rows, int view_cols,
            int row_start, int col_start, int row_end, int col_end,
            int point_row_start, int point_col_start,
            int point_row_end, int point_col_end)
{
	char display_buffer[DISPLAY_BUF_SIZE];

	int sheet_row = ui->view_row;

	for (int row_index = 0; row_index < view_rows; row_index++) {
		while (sheet_row <= MAX_ROW && sheet_is_row_hidden(ui->sheet, sheet_row))
			sheet_row++;
		if (sheet_row > MAX_ROW)
			break;

		char row_label[ROW_LABEL_BUF_SIZE];

		term_move(GRID_START_ROW + row_index, 0);
		snprintf(row_label, sizeof(row_label), "%*d ", ROWNUM_WIDTH - 1,
		         sheet_row + 1);
		/* Blanco en el número de la fila actual. */
		term_printf(sheet_row == ui->cur_row ? STYLE_ACTIVE : STYLE_HEADER);
		term_write(row_label, strlen(row_label));
		term_printf(STYLE_RESET);

		int sheet_col = ui->view_col;

		for (int col_index = 0; col_index < view_cols; col_index++) {
			while (sheet_col <= MAX_COL && sheet_is_col_hidden(ui->sheet, sheet_col))
				sheet_col++;
			if (sheet_col > MAX_COL)
				break;

			int col_width = sheet_get_col_width(ui->sheet, sheet_col);
			Cell *cell = sheet_get_cell(ui->sheet, sheet_row, sheet_col);
			char cell_text[CELL_TEXT_BUF_SIZE];
			int is_current = (sheet_row == ui->cur_row &&
			                  sheet_col == ui->cur_col);
			int is_editing_cell = (is_current &&
			                       ui->mode == MODE_INSERT);
			const char *shown_text = is_editing_cell ? ui->editbuf :
			                         cell_display(cell,
			                                      display_buffer,
			                                      sizeof(display_buffer));
			int is_point = (ui->mode == MODE_INSERT &&
			                ui->point_mode &&
			                sheet_row == ui->point_row &&
			                sheet_col == ui->point_col);
			int is_point_range = (ui->mode == MODE_INSERT &&
			                      ui->point_mode &&
			                      ui->point_range &&
			                      BETWEEN(sheet_row, point_row_start, point_row_end) &&
			                      BETWEEN(sheet_col, point_col_start, point_col_end));
			int is_selected = (ui->mode == MODE_VISUAL &&
			                   BETWEEN(sheet_row, row_start, row_end) &&
			                   BETWEEN(sheet_col, col_start, col_end));
			int is_visual_range = (ui->mode == MODE_VISUAL &&
			                       (ui->anchor_row != ui->cur_row ||
			                        ui->anchor_col != ui->cur_col));
			int is_active_in_range = (is_point_range && is_point) ||
			                         (is_visual_range && is_selected && is_current);

			snprintf(cell_text, sizeof(cell_text), "%-*.*s",
			         col_width, col_width - 1,
			         shown_text ? shown_text : "");

			if (is_active_in_range)
				term_printf("\x1b[104;30m");
			else if (is_point || is_point_range || is_selected)
				term_printf("\x1b[44;30m");
			else if (is_current)
				term_printf(STYLE_ACTIVE);
			else {
				if (cell_has_bg(cell)) {
					unsigned char red, green, blue;

					cell_bg_color(cell, &red, &green, &blue);
					term_printf("\x1b[48;2;%u;%u;%um",
					            (unsigned int)red,
					            (unsigned int)green,
					            (unsigned int)blue);
				}
				if (cell_has_fg(cell)) {
					unsigned char red, green, blue;

					cell_fg_color(cell, &red, &green, &blue);
					term_printf("\x1b[38;2;%u;%u;%um",
					            (unsigned int)red,
					            (unsigned int)green,
					            (unsigned int)blue);
				}
			}

			term_write(cell_text, (size_t)col_width);

			if (is_active_in_range || is_point || is_point_range || is_selected || is_current || cell_has_bg(cell) || cell_has_fg(cell))
				term_printf("\x1b[0m");
			sheet_col++;
		}
		term_printf("\x1b[K");
		sheet_row++;
	}
}

static void
render_help_line(UI *ui, int view_rows)
{
	draw_reverse_line(GRID_START_ROW + view_rows, help_text(ui), ui->cols);
}

static void
place_cursor(UI *ui, int editing, int cursor_col)
{
	if (editing) {
		term_move(FORMULA_BAR_ROW, cursor_col);
		term_hide_cursor(0);
		return;
	}
	if (ui->mode == MODE_COMMAND) {
		term_move(GRID_START_ROW + grid_data_rows(ui), 1 + ui->command_cursor);
		term_hide_cursor(0);
		return;
	}
	if (ui->mode == MODE_SEARCH) {
		term_move(GRID_START_ROW + grid_data_rows(ui), 1 + ui->search_cursor);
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
	int point_row_start = 0;
	int point_row_end = 0;
	int point_col_start = 0;
	int point_col_end = 0;
	int editing;
	int cursor_col = 0;

	term_size(&ui->rows, &ui->cols);
	ui_clamp_view(ui);
	view_rows = grid_data_rows(ui);
	view_cols = grid_data_cols(ui);
	visual_bounds(ui, &row_start, &col_start, &row_end, &col_end);
	ref_pick_bounds(ui, &point_row_start, &point_col_start,
	                &point_row_end, &point_col_end);

	term_hide_cursor(1);

	col_to_name(ui->cur_col, column_name, sizeof(column_name));
	snprintf(cell_name, sizeof(cell_name), "%s%d", column_name,
	         ui->cur_row + 1);
	current_cell = sheet_get_cell(ui->sheet, ui->cur_row, ui->cur_col);
	display_text = cell_display(current_cell, value_buffer,
	                                  sizeof(value_buffer));
	content = (current_cell && current_cell->formula &&
	           current_cell->formula[0]) ? current_cell->formula :
	                                      display_text;
	editing = (ui->mode == MODE_INSERT);
	bar_content = editing ? ui->editbuf : content;
	draw_formula_bar(ui, cell_name, bar_content, editing, &cursor_col);

	render_column_headers(ui, view_cols);
	render_grid(ui, view_rows, view_cols, row_start, col_start, row_end, col_end,
	            point_row_start, point_col_start, point_row_end, point_col_end);
	render_help_line(ui, view_rows);
	place_cursor(ui, editing, cursor_col);

	term_flush();
}
