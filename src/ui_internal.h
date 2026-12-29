/* Private helpers shared between ui.c and commands.c. */
#ifndef UI_INTERNAL_H
#define UI_INTERNAL_H

#include "ui.h"

void set_status(UI *ui, const char *message);
void clear_status(UI *ui);
int save_sheet(UI *ui);

void undo_begin(UI *ui);
void undo_commit(UI *ui);
void record_set_bg(UI *ui, int row, int col, const Cell *before_cell,
                   unsigned char has_bg, unsigned char red, unsigned char green,
                   unsigned char blue);
void record_set_fg(UI *ui, int row, int col, const Cell *before_cell,
                   unsigned char has_fg, unsigned char red, unsigned char green,
                   unsigned char blue);
void record_set_row_hidden(UI *ui, int row, int before_hidden, int after_hidden);
void record_set_col_hidden(UI *ui, int col, int before_hidden, int after_hidden);
void record_move_ref_rewrite(void *ctx, int row, int col,
                             const char *before, const char *after);

void set_cell_input_recorded(UI *ui, int row, int col, const char *after);
void set_cell_recorded(UI *ui, int row, int col, const char *after,
                       const CellStyle *style);
void apply_style_recorded(UI *ui, int row, int col, const CellStyle *style);
void remap_sheet_refs_for_move(UI *ui,
                               int src_row0, int src_col0, int src_row1, int src_col1,
                               int dst_row0, int dst_col0);
void clipboard_capture_cell(ClipboardCell *dest, const Cell *src);
const char *cell_formula_text(const Cell *cell);
void selection_bounds(const UI *ui, int use_visual, int *row0, int *col0,
                      int *row1, int *col1);

void command_clear(UI *ui);
void command_history_add(UI *ui, const char *command);
int command_color_preview(const UI *ui, int *row0, int *col0, int *row1, int *col1,
                          int *is_bg, int *has_color,
                          unsigned char *red, unsigned char *green,
                          unsigned char *blue);

#endif
