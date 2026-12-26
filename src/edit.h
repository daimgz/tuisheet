#ifndef EDIT_H
#define EDIT_H

#include "ui.h"

void edit_clear(UI *ui);
void edit_set(UI *ui, const char *text);
void edit_insert_char(UI *ui, char character);
void edit_delete_back(UI *ui);

int  edit_can_pick_ref(const char *buffer, int cursor);
void edit_start_ref_pick(UI *ui);
void edit_end_ref_pick(UI *ui);
void edit_move_ref_pick(UI *ui, KeyType key_type, int extend_selection);
void edit_update_ref_pick(UI *ui);
int ref_pick_make_text(UI *ui, char *output, size_t output_size);
void ref_pick_replace_command(UI *ui);
void edit_refresh_ref_pick(UI *ui);

#endif
