#include "ui.h"
#include "config.h"
#include "edit.h"
#include "render.h"
#include "util.h"

#include <string.h>

static int
is_arrow(KeyType key_type)
{
	return key_type == KEY_UP || key_type == KEY_DOWN ||
	       key_type == KEY_LEFT || key_type == KEY_RIGHT;
}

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

void
ui_clamp_view(UI *ui)
{
	int visible_rows = grid_data_rows(ui);
	int visible_cols = grid_data_cols(ui);

	ui->cur_row = MIN(MAX(ui->cur_row, 0), MAX_ROW);
	ui->cur_col = MIN(MAX(ui->cur_col, 0), MAX_COL);

	if (ui->cur_row < ui->view_row)
		ui->view_row = ui->cur_row;
	if (ui->cur_col < ui->view_col)
		ui->view_col = ui->cur_col;
	if (ui->cur_row >= ui->view_row + visible_rows)
		ui->view_row = ui->cur_row - visible_rows + 1;
	if (ui->cur_col >= ui->view_col + visible_cols)
		ui->view_col = ui->cur_col - visible_cols + 1;

	ui->view_row = MAX(ui->view_row, 0);
	ui->view_col = MAX(ui->view_col, 0);
}

static void
enter_normal(UI *ui)
{
	ui->mode = MODE_NORMAL;
	ui->phase = INSERT_READY;
	edit_clear(ui);
}

static void
enter_insert(UI *ui)
{
	ui->mode = MODE_INSERT;
	ui->phase = INSERT_READY;
	edit_clear(ui);
}

static void
enter_visual(UI *ui)
{
	ui->mode = MODE_VISUAL;
	ui->anchor_row = ui->cur_row;
	ui->anchor_col = ui->cur_col;
	edit_clear(ui);
}

static void
begin_edit(UI *ui, const char *initial)
{
	ui->mode = MODE_INSERT;
	ui->phase = INSERT_EDIT;
	edit_set(ui, initial);
	edit_refresh_ref_pick(ui);
}

static void
commit_edit(UI *ui)
{
	sheet_set_input(ui->sheet, ui->cur_row, ui->cur_col, ui->editbuf);
	ui->phase = INSERT_READY;
	edit_clear(ui);
}

static void
cancel_edit(UI *ui)
{
	ui->phase = INSERT_READY;
	edit_clear(ui);
}

static void
move_cur(UI *ui, int delta_row, int delta_col)
{
	ui->cur_row = MIN(MAX(ui->cur_row + delta_row, 0), MAX_ROW);
	ui->cur_col = MIN(MAX(ui->cur_col + delta_col, 0), MAX_COL);
}

static int
handle_movement_key(UI *ui, Key *key)
{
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
	case KEY_HOME:
		ui->cur_col = 0;
		return 1;
	case KEY_END:
		ui->cur_col = MAX_COL;
		return 1;
	case KEY_DELETE:
	case KEY_BACKSPACE:
		sheet_set_input(ui->sheet, ui->cur_row, ui->cur_col, "");
		return 1;
	default:
		return 0;
	}
}

static void
handle_normal_key(UI *ui, Key *key)
{
	if (key->type == KEY_CHAR) {
		if ((char)key->ch == KEY_INSERT_MODE)
			enter_insert(ui);
		else if ((char)key->ch == KEY_VISUAL_MODE)
			enter_visual(ui);
		return;
	}
	if (key->type == KEY_CTRL_Q) {
		ui->running = 0;
		return;
	}
	if (key->type == KEY_ESC)
		return; /* already in normal mode */
	(void)handle_movement_key(ui, key);
}

static void
handle_insert_ready_key(UI *ui, Key *key)
{
	char initial[2];

	if (key->type == KEY_ESC) {
		enter_normal(ui);
		return;
	}
	if (key->type == KEY_CTRL_Q) {
		ui->running = 0;
		return;
	}
	if (key->type == KEY_CHAR) {
		initial[0] = (char)key->ch;
		initial[1] = '\0';
		begin_edit(ui, initial);
		return;
	}
	(void)handle_movement_key(ui, key);
}

static void
handle_visual_key(UI *ui, Key *key)
{
	if (key->type == KEY_ESC) {
		enter_normal(ui);
		return;
	}
	if (key->type == KEY_CTRL_Q) {
		ui->running = 0;
		return;
	}
	if (is_arrow(key->type))
		move_cur(ui,
		         key->type == KEY_UP ? -1 : (key->type == KEY_DOWN ? 1 : 0),
		         key->type == KEY_LEFT ? -1 : (key->type == KEY_RIGHT ? 1 : 0));
}

static void
handle_insert_edit_key(UI *ui, Key *key)
{
	if (ui->point_mode && is_arrow(key->type)) {
		edit_move_ref_pick(ui, key->type);
		edit_update_ref_pick(ui);
		return;
	}

	if (!ui->point_mode && ui->editbuf[0] == '=' &&
	    edit_can_pick_ref(ui->editbuf, ui->edit_cursor) &&
	    is_arrow(key->type)) {
		edit_start_ref_pick(ui);
		edit_move_ref_pick(ui, key->type);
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
	case KEY_ESC:
		/* 1) exit ref pick; 2) cancel edit;
		 * 3) handle_insert_ready_key -> normal. */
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
	case KEY_CTRL_Q:
		cancel_edit(ui);
		ui->running = 0;
		break;
	default:
		break;
	}
}

void
ui_init(UI *ui, Sheet *sheet)
{
	memset(ui, 0, sizeof(*ui));
	ui->sheet = sheet;
	ui->mode = INITIAL_MODE;
	ui->phase = INSERT_READY;
	ui->cur_row = 0;
	ui->cur_col = 0;
	ui->view_row = 0;
	ui->view_col = 0;
	ui->anchor_row = 0;
	ui->anchor_col = 0;
	ui->running = 1;
	edit_clear(ui);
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

		switch (ui->mode) {
		case MODE_NORMAL:
			handle_normal_key(ui, &key);
			break;
		case MODE_VISUAL:
			handle_visual_key(ui, &key);
			break;
		case MODE_INSERT:
			if (ui->phase == INSERT_EDIT)
				handle_insert_edit_key(ui, &key);
			else
				handle_insert_ready_key(ui, &key);
			break;
		}
		render_ui(ui);
	}
}
