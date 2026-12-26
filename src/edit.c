#include "edit.h"
#include "util.h"

#include <string.h>
#include <stdio.h>

#define CELLREF_BUF_SIZE 32
#define COLNAME_BUF_SIZE 16

static void
make_cell_ref(int row, int col, char *output, size_t output_size)
{
	char column_name[COLNAME_BUF_SIZE];

	col_to_name(col, column_name, sizeof(column_name));
	snprintf(output, output_size, "%s%d", column_name, row + 1);
}

void
edit_clear(UI *ui)
{
	ui->editbuf[0] = '\0';
	ui->edit_len = 0;
	ui->edit_cursor = 0;
	ui->ref_pick_lock = 0;
	ui->point_mode = 0;
	ui->point_anchor = 0;
	ui->point_range = 0;
	ui->ref_start = 0;
	ui->ref_len = 0;
	ui->point_row = ui->cur_row;
	ui->point_col = ui->cur_col;
	ui->point_anchor_row = ui->cur_row;
	ui->point_anchor_col = ui->cur_col;
}

void
edit_set(UI *ui, const char *text)
{
	size_t length;

	edit_clear(ui);
	if (!text)
		return;

	length = strlen(text);
	if (length >= sizeof(ui->editbuf))
		length = sizeof(ui->editbuf) - 1;
	memcpy(ui->editbuf, text, length);
	ui->editbuf[length] = '\0';
	ui->edit_len = (int)length;
	ui->edit_cursor = (int)length;
}

void
edit_insert_char(UI *ui, char character)
{
	if (ui->edit_len + 1 >= (int)sizeof(ui->editbuf))
		return;

	memmove(ui->editbuf + ui->edit_cursor + 1,
	        ui->editbuf + ui->edit_cursor,
	        (size_t)(ui->edit_len - ui->edit_cursor) + 1);
	ui->editbuf[ui->edit_cursor] = character;
	ui->edit_len++;
	ui->edit_cursor++;
}

void
edit_delete_back(UI *ui)
{
	if (ui->edit_cursor <= 0)
		return;

	memmove(ui->editbuf + ui->edit_cursor - 1,
	        ui->editbuf + ui->edit_cursor,
	        (size_t)(ui->edit_len - ui->edit_cursor) + 1);
	ui->edit_cursor--;
	ui->edit_len--;
}

int
edit_can_pick_ref(const char *buffer, int cursor)
{
	char previous;
	int in_string = 0;

	if (!buffer || buffer[0] != '=' || cursor <= 0)
		return 0;
	/* Dentro de un literal "..." no se seleccionan referencias. */
	for (int index = 1; index < cursor; index++) {
		if (buffer[index] == '\\' && in_string) {
			index++;
			continue;
		}
		if (buffer[index] == '"')
			in_string = !in_string;
	}
	if (in_string)
		return 0;
	if (cursor == 1)
		return 1;

	previous = buffer[cursor - 1];
	return previous == '=' || previous == '+' || previous == '-' ||
	       previous == '*' || previous == '/' || previous == '(' ||
	       previous == ',' || previous == ':';
}

void
edit_start_ref_pick(UI *ui)
{
	ui->point_mode = 1;
	ui->point_anchor = 0;
	ui->point_range = 0;
	ui->point_row = ui->cur_row;
	ui->point_col = ui->cur_col;
	while (ui->point_row <= MAX_ROW && sheet_is_row_hidden(ui->sheet, ui->point_row))
		ui->point_row++;
	while (ui->point_col <= MAX_COL && sheet_is_col_hidden(ui->sheet, ui->point_col))
		ui->point_col++;
	ui->point_anchor_row = ui->cur_row;
	ui->point_anchor_col = ui->cur_col;
	ui->ref_start = ui->edit_cursor;
	ui->ref_len = 0;
}

void
edit_end_ref_pick(UI *ui)
{
	ui->point_mode = 0;
	ui->point_anchor = 0;
	ui->point_range = 0;
	ui->point_anchor_row = ui->point_row;
	ui->point_anchor_col = ui->point_col;
	ui->ref_start = ui->edit_cursor;
	ui->ref_len = 0;
}

void
edit_move_ref_pick(UI *ui, KeyType key_type, int extend_selection)
{
	switch (key_type) {
	case KEY_UP:
	case KEY_SHIFT_UP:
		ui->point_row = MAX(ui->point_row - 1, 0);
		while (ui->point_row > 0 && sheet_is_row_hidden(ui->sheet, ui->point_row))
			ui->point_row--;
		break;
	case KEY_DOWN:
	case KEY_SHIFT_DOWN:
		ui->point_row = MIN(ui->point_row + 1, MAX_ROW);
		while (ui->point_row < MAX_ROW && sheet_is_row_hidden(ui->sheet, ui->point_row))
			ui->point_row++;
		break;
	case KEY_LEFT:
	case KEY_SHIFT_LEFT:
		ui->point_col = MAX(ui->point_col - 1, 0);
		while (ui->point_col > 0 && sheet_is_col_hidden(ui->sheet, ui->point_col))
			ui->point_col--;
		break;
	case KEY_RIGHT:
	case KEY_SHIFT_RIGHT:
		ui->point_col = MIN(ui->point_col + 1, MAX_COL);
		while (ui->point_col < MAX_COL && sheet_is_col_hidden(ui->sheet, ui->point_col))
			ui->point_col++;
		break;
	default:
		return;
	}
	if (extend_selection) {
		ui->point_anchor = 1;
		ui->point_range = 1;
	} else {
		ui->point_anchor_row = ui->point_row;
		ui->point_anchor_col = ui->point_col;
		ui->point_anchor = 0;
		ui->point_range = 0;
	}
}

int
ref_pick_make_text(UI *ui, char *output, size_t output_size)
{
	char start_reference[CELLREF_BUF_SIZE];
	char end_reference[CELLREF_BUF_SIZE];

	make_cell_ref(ui->point_anchor_row, ui->point_anchor_col,
	              start_reference, sizeof(start_reference));
	make_cell_ref(ui->point_row, ui->point_col,
	              end_reference, sizeof(end_reference));
	if (ui->point_range &&
	    (ui->point_row != ui->point_anchor_row ||
	     ui->point_col != ui->point_anchor_col)) {
		if (snprintf(output, output_size, "%s:%s",
		             start_reference, end_reference) < 0)
			return -1;
	} else {
		if (snprintf(output, output_size, "%s", end_reference) < 0)
			return -1;
	}
	return (int)strlen(output);
}

void
ref_pick_replace_command(UI *ui)
{
	char reference[CELLREF_BUF_SIZE * 2 + 2];
	int reference_length;
	int start;
	int old_length;
	int end;

	reference_length = ref_pick_make_text(ui, reference, sizeof(reference));
	if (reference_length < 0)
		return;
	start = MIN(MAX(ui->ref_start, 0), ui->command_len);
	old_length = MIN(MAX(ui->ref_len, 0), ui->command_len - start);
	end = start + old_length;
	if (ui->command_len - old_length + reference_length >=
	    (int)sizeof(ui->commandbuf))
		return;
	memmove(ui->commandbuf + start + reference_length,
	        ui->commandbuf + end,
	        (size_t)(ui->command_len - end) + 1);
	memcpy(ui->commandbuf + start, reference, (size_t)reference_length);
	ui->command_len = ui->command_len - old_length + reference_length;
	ui->ref_start = start;
	ui->ref_len = reference_length;
	ui->command_cursor = start + reference_length;
}

void
edit_update_ref_pick(UI *ui)
{
	char reference[CELLREF_BUF_SIZE * 2 + 2];
	int reference_length;
	int start;
	int old_length;
	int new_length;

	reference_length = ref_pick_make_text(ui, reference, sizeof(reference));
	if (reference_length < 0)
		return;

	if (ui->point_anchor || ui->ref_len > 0) {
		start = MIN(MAX(ui->ref_start, 0), ui->edit_len);
		old_length = MIN(MAX(ui->ref_len, 0), ui->edit_len - start);
	} else {
		start = ui->edit_cursor;
		old_length = 0;
	}

	new_length = ui->edit_len - old_length + reference_length;
	if (new_length >= (int)sizeof(ui->editbuf))
		return;

	memmove(ui->editbuf + start + reference_length,
	        ui->editbuf + start + old_length,
	        (size_t)(ui->edit_len - (start + old_length)) + 1);
	memcpy(ui->editbuf + start, reference, (size_t)reference_length);

	ui->edit_len = new_length;
	ui->ref_start = start;
	ui->ref_len = reference_length;
	ui->edit_cursor = start + reference_length;
}

void
edit_refresh_ref_pick(UI *ui)
{
	if (!ui->ref_pick_lock && ui->editbuf[0] == '=' &&
	    edit_can_pick_ref(ui->editbuf, ui->edit_cursor))
		edit_start_ref_pick(ui);
	else
		edit_end_ref_pick(ui);
}
