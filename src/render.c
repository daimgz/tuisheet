#include "render.h"
#include "ui_internal.h"
#include "util.h"

#include <stdio.h>
#include <string.h>
#include "config.h"

#define FORMULA_BAR_ROW  0
#define HEADER_ROW       1
#define GRID_START_ROW   2

#define STYLE_RESET        "\x1b[0m"

static void
draw_default_cell_style(void)
{
#ifdef STYLE_DEFAULT_BG
	term_printf(STYLE_DEFAULT_BG);
#endif
#ifdef STYLE_DEFAULT_FG
	term_printf(STYLE_DEFAULT_FG);
#endif
}

static void
draw_cell_color(int is_bg, unsigned char red, unsigned char green,
                unsigned char blue)
{
	term_printf(is_bg ? "\x1b[48;2;%u;%u;%um" : "\x1b[38;2;%u;%u;%um",
	            (unsigned int)red, (unsigned int)green, (unsigned int)blue);
}

/* Shows the color being typed for :bg/:fg, keeping the cell's other color
 * component and falling back to the default colors for "none". */
static void
draw_preview_cell_style(const Cell *cell, int is_bg, int has_color,
                        unsigned char red, unsigned char green,
                        unsigned char blue)
{
	unsigned char cr, cg, cb;
	int use_cell_bg = cell_has_bg(cell);
	int use_cell_fg = cell_has_fg(cell);
	int override_bg = 0;
	int override_fg = 0;

	if (is_bg) {
		override_bg = has_color;
		if (!has_color)
			use_cell_bg = 0;
	} else {
		override_fg = has_color;
		if (!has_color)
			use_cell_fg = 0;
	}
	draw_default_cell_style();
	if (override_bg) {
		draw_cell_color(1, red, green, blue);
	} else if (use_cell_bg) {
		cell_bg_color(cell, &cr, &cg, &cb);
		draw_cell_color(1, cr, cg, cb);
	}
	if (override_fg) {
		draw_cell_color(0, red, green, blue);
	} else if (use_cell_fg) {
		cell_fg_color(cell, &cr, &cg, &cb);
		draw_cell_color(0, cr, cg, cb);
	}
}

static int
visual_active(const UI *ui)
{
	return ui->mode == MODE_VISUAL ||
	       (ui->mode == MODE_COMMAND && ui->command_return_mode == MODE_VISUAL);
}

#define COLNAME_BUF_SIZE    16
#define CELLREF_BUF_SIZE    64
#define DISPLAY_BUF_SIZE    128
#define ROW_LABEL_BUF_SIZE  16
#define CELL_TEXT_BUF_SIZE  32
#define FORMULA_PREFIX_SIZE 80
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

static int
ref_pick_active(const UI *ui)
{
	return ui->point_mode &&
	       (ui->mode == MODE_INSERT || ui->mode == MODE_COMMAND);
}

static void
ref_pick_bounds(const UI *ui, int *row_start, int *col_start,
                int *row_end, int *col_end, int *point_row, int *point_col)
{
	if (!ref_pick_active(ui)) {
		*row_start = *row_end = *col_start = *col_end = 0;
		*point_row = *point_col = -1;
		return;
	}
	if (ui->mode == MODE_INSERT) {
		*point_row = ui->point_row;
		*point_col = ui->point_col;
		if (ui->point_range) {
			*row_start = MIN(ui->point_anchor_row, ui->point_row);
			*row_end = MAX(ui->point_anchor_row, ui->point_row);
			*col_start = MIN(ui->point_anchor_col, ui->point_col);
			*col_end = MAX(ui->point_anchor_col, ui->point_col);
		} else {
			*row_start = *row_end = ui->point_row;
			*col_start = *col_end = ui->point_col;
		}
		return;
	}
	*point_row = ui->point_row;
	*point_col = ui->point_col;
	if (ui->point_range) {
		*row_start = MIN(ui->point_anchor_row, ui->point_row);
		*row_end = MAX(ui->point_anchor_row, ui->point_row);
		*col_start = MIN(ui->point_anchor_col, ui->point_col);
		*col_end = MAX(ui->point_anchor_col, ui->point_col);
	} else {
		*row_start = *row_end = ui->point_row;
		*col_start = *col_end = ui->point_col;
	}
}

static const char *
mode_label(const UI *ui)
{
	if (ui->mode == MODE_NORMAL)
		return "[NORMAL]";
	if (ui->mode == MODE_VISUAL)
		return "[VISUAL]";
	if (ui->mode == MODE_COMMAND)
		return ui->point_mode ? "[COMMAND:REF]" : "[COMMAND]";
	if (ui->mode == MODE_SEARCH)
		return "[SEARCH]";
	if (ui->mode == MODE_RAPID)
		return "[RAPID]";
	return ui->point_mode ? "[INSERT:REF]" : "[INSERT:EDIT]";
}

static const char *
help_text(const UI *ui)
{
	static char command_line[EDITBUF_SIZE + 2];

	if (ui->status[0] != '\0')
		return ui->status;
	if (ui->mode == MODE_RAPID)
		return " type to edit | Enter down | Tab right | Esc normal | Ctrl-S save | Ctrl-Q quit ";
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

static const char *
mode_style(const UI *ui)
{
	if (ui->mode == MODE_NORMAL)
		return STYLE_MODE_NORMAL;
	if (ui->mode == MODE_VISUAL)
		return STYLE_MODE_VISUAL;
	if (ui->mode == MODE_INSERT)
		return STYLE_MODE_INSERT;
	if (ui->mode == MODE_RAPID)
		return STYLE_MODE_RAPID;
	return STYLE_MODE_COMMAND;
}

static void
draw_status_line(UI *ui, int row)
{
	const char *mode = mode_label(ui);
	const char *help = help_text(ui);
	int mode_length = (int)strlen(mode);
	int columns = ui->cols;
	int help_length;

	term_move(row, 0);
	term_printf(mode_style(ui));
	term_write(" ", 1);
	term_write(mode, (size_t)mode_length);
	term_write(" ", 1);
	term_printf(STYLE_RESET);

	term_printf(STYLE_BAR);
	help_length = columns - mode_length - 2;
	if (help_length > 0) {
		int text_length = help ? (int)strlen(help) : 0;

		text_length = MIN(text_length, help_length);
		if (text_length > 0)
			term_write(help, (size_t)text_length);
		for (int column = text_length; column < help_length; column++)
			term_write(" ", 1);
	}
	term_printf(STYLE_RESET);
}

static void
draw_formula_bar(UI *ui, const char *cell_name, const char *content,
                 int editing, int *cursor_col)
{
	char prefix[FORMULA_PREFIX_SIZE];
	char line[BAR_LINE_BUF_SIZE];
	int line_length;
	int prefix_length;
	int content_space;
	int content_length;
	int content_start = 0;
	int shown_length;
	int cursor_position;

	line_length = MIN(ui->cols, (int)sizeof(line));
	if (line_length < 1)
		line_length = 1;
	memset(line, ' ', (size_t)line_length);

	snprintf(prefix, sizeof(prefix), " %s  fx ", cell_name);
	prefix_length = (int)strlen(prefix);
	content_space = line_length - prefix_length - 2;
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

	term_move(FORMULA_BAR_ROW, 0);
	term_printf(STYLE_BAR);
	term_write(line, (size_t)line_length);
	term_printf("\x1b[0m");

	cursor_position = prefix_length + ui->edit_cursor - content_start;
	if (cursor_col)
		*cursor_col = MIN(MAX(cursor_position, 0), line_length - 1);
}

static void
render_column_headers(UI *ui, int view_cols,
                      int visual_col_start, int visual_col_end,
                      int point_col, int point_col_start, int point_col_end)
{
	int used_width = ROWNUM_WIDTH;

	term_move(HEADER_ROW, 0);
	term_printf(STYLE_HEADER_BOLD);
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

		if (sheet_col == ui->cur_col)
			term_printf(STYLE_ACTIVE_BOLD);
		else if (point_col >= 0 &&
		         point_col_start <= sheet_col && sheet_col <= point_col_end)
			term_printf(STYLE_ACTIVE_SELECTED_BOLD);
		else if (visual_active(ui) &&
		         BETWEEN(sheet_col, visual_col_start, visual_col_end))
			term_printf(STYLE_ACTIVE_SELECTED_BOLD);
		else
			term_printf(STYLE_HEADER_BOLD);
		for (int pad = 0; pad < left_padding; pad++)
			term_write(" ", 1);
		term_write(header_name, (size_t)name_length);
		for (int pad = 0; pad < right_padding; pad++)
			term_write(" ", 1);
		term_printf(STYLE_RESET);
		used_width += col_width;
		sheet_col++;
	}
	term_printf(STYLE_HEADER_BOLD);
	for (int column = used_width; column < ui->cols; column++)
		term_write(" ", 1);
	term_printf(STYLE_RESET);
}

static void
render_grid(UI *ui, int view_rows, int view_cols,
            int row_start, int col_start, int row_end, int col_end,
            int point_row, int point_col,
            int point_row_start, int point_col_start,
            int point_row_end, int point_col_end,
            int preview_active, int preview_row0, int preview_col0,
            int preview_row1, int preview_col1,
            int preview_is_bg, int preview_has_color,
            unsigned char preview_red, unsigned char preview_green,
            unsigned char preview_blue)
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
		if (sheet_row == ui->cur_row)
			term_printf(STYLE_ACTIVE_BOLD);
		else if (point_row_start <= sheet_row && sheet_row <= point_row_end &&
		         point_row >= 0)
			term_printf(STYLE_ACTIVE_SELECTED_BOLD);
		else if (visual_active(ui) &&
		         BETWEEN(sheet_row, row_start, row_end))
			term_printf(STYLE_ACTIVE_SELECTED_BOLD);
		else
			term_printf(STYLE_HEADER_BOLD);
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
			int is_point = (point_row >= 0 && point_col >= 0 &&
			                 sheet_row == point_row && sheet_col == point_col);
			int is_point_range = (point_row >= 0 && point_col >= 0 &&
			                      BETWEEN(sheet_row, point_row_start, point_row_end) &&
			                      BETWEEN(sheet_col, point_col_start, point_col_end));
			int is_selected = (visual_active(ui) &&
			                   BETWEEN(sheet_row, row_start, row_end) &&
			                   BETWEEN(sheet_col, col_start, col_end));
			int is_visual_range = (visual_active(ui) &&
			                       (ui->anchor_row != ui->cur_row ||
			                        ui->anchor_col != ui->cur_col));
			int is_active_in_range = (is_point_range && is_point) ||
			                         (is_visual_range && is_selected && is_current);
			int in_preview = (preview_active &&
			                  BETWEEN(sheet_row, preview_row0, preview_row1) &&
			                  BETWEEN(sheet_col, preview_col0, preview_col1));

			snprintf(cell_text, sizeof(cell_text), "%-*.*s",
			         col_width, col_width - 1,
			         shown_text ? shown_text : "");

			if (in_preview) {
				draw_preview_cell_style(cell, preview_is_bg,
				                        preview_has_color,
				                        preview_red, preview_green,
				                        preview_blue);
			} else if (is_active_in_range) {
				term_printf(STYLE_ACTIVE);
			} else if (is_point || is_point_range || is_selected) {
				term_printf(STYLE_SELECTED);
			} else if (is_current) {
				term_printf(STYLE_ACTIVE);
			} else {
				draw_default_cell_style();
				if (cell_has_bg(cell)) {
					unsigned char red, green, blue;

					cell_bg_color(cell, &red, &green, &blue);
					draw_cell_color(1, red, green, blue);
				}
				if (cell_has_fg(cell)) {
					unsigned char red, green, blue;

					cell_fg_color(cell, &red, &green, &blue);
					draw_cell_color(0, red, green, blue);
				}
			}

			term_write(cell_text, (size_t)col_width);
			term_printf(STYLE_RESET);
			sheet_col++;
		}
		draw_default_cell_style();
		term_printf("\x1b[K");
		term_printf(STYLE_RESET);
		sheet_row++;
	}
}

static void
render_help_line(UI *ui, int view_rows)
{
	draw_status_line(ui, GRID_START_ROW + view_rows);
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
		const char *mode = mode_label(ui);
		int badge_length = (int)strlen(mode) + 2;
		term_move(GRID_START_ROW + grid_data_rows(ui),
		          badge_length + 1 + ui->command_cursor);
		term_hide_cursor(0);
		return;
	}
	if (ui->mode == MODE_SEARCH) {
		const char *mode = mode_label(ui);
		int badge_length = (int)strlen(mode) + 2;
		term_move(GRID_START_ROW + grid_data_rows(ui),
		          badge_length + 1 + ui->search_cursor);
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
	int point_row = -1;
	int point_col = -1;
	int point_row_start = 0;
	int point_row_end = 0;
	int point_col_start = 0;
	int point_col_end = 0;
	int editing;
	int cursor_col = 0;
	int preview_active;
	int preview_row0 = 0, preview_col0 = 0, preview_row1 = 0, preview_col1 = 0;
	int preview_is_bg = 0, preview_has_color = 0;
	unsigned char preview_red = 0, preview_green = 0, preview_blue = 0;

	term_size(&ui->rows, &ui->cols);
	ui_clamp_view(ui);
	view_rows = grid_data_rows(ui);
	view_cols = grid_data_cols(ui);
	visual_bounds(ui, &row_start, &col_start, &row_end, &col_end);
	ref_pick_bounds(ui, &point_row_start, &point_col_start,
	                &point_row_end, &point_col_end,
	                &point_row, &point_col);
	preview_active = command_color_preview(ui, &preview_row0, &preview_col0,
	                                       &preview_row1, &preview_col1,
	                                       &preview_is_bg, &preview_has_color,
	                                       &preview_red, &preview_green,
	                                       &preview_blue);

	term_hide_cursor(1);

	col_to_name(ui->cur_col, column_name, sizeof(column_name));
	snprintf(cell_name, sizeof(cell_name), "%s%d", column_name,
	         ui->cur_row + 1);
	if (visual_active(ui)) {
		char start_name[COLNAME_BUF_SIZE];
		char end_name[COLNAME_BUF_SIZE];

		col_to_name(col_start, start_name, sizeof(start_name));
		col_to_name(col_end, end_name, sizeof(end_name));
		if (row_start == row_end && col_start == col_end) {
			snprintf(cell_name, sizeof(cell_name), "%s%d", start_name,
			         row_start + 1);
		} else {
			snprintf(cell_name, sizeof(cell_name), "%s%d:%s%d",
			         start_name, row_start + 1,
			         end_name, row_end + 1);
		}
	}
	current_cell = sheet_get_cell(ui->sheet, ui->cur_row, ui->cur_col);
	display_text = cell_display(current_cell, value_buffer,
	                                  sizeof(value_buffer));
	content = (current_cell && current_cell->formula &&
	           current_cell->formula[0]) ? current_cell->formula :
	                                      display_text;
	editing = (ui->mode == MODE_INSERT);
	bar_content = editing ? ui->editbuf : content;
	draw_formula_bar(ui, cell_name, bar_content, editing, &cursor_col);

	render_column_headers(ui, view_cols, col_start, col_end,
	                      point_col, point_col_start, point_col_end);
	render_grid(ui, view_rows, view_cols, row_start, col_start, row_end, col_end,
	            point_row, point_col,
	            point_row_start, point_col_start, point_row_end, point_col_end,
	            preview_active, preview_row0, preview_col0,
	            preview_row1, preview_col1,
	            preview_is_bg, preview_has_color,
	            preview_red, preview_green, preview_blue);
	render_help_line(ui, view_rows);
	place_cursor(ui, editing, cursor_col);

	term_flush();
}
