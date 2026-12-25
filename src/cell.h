#ifndef CELL_H
#define CELL_H

#include <stddef.h>

typedef enum {
	TYPE_EMPTY = 0,
	TYPE_NUM,
	TYPE_TEXT,
	TYPE_ERR
} ValType;

typedef enum {
	ERR_NONE = 0,
	ERR_GENERIC, /* #ERR! */
	ERR_DIV0,    /* #DIV/0! */
	ERR_VALUE,   /* #VALUE! */
	ERR_NUM,     /* #NUM! */
	ERR_CYCLE    /* #CYCLE! */
} ErrCode;

typedef struct {
	ValType type;
	double num;
	char *text; /* TYPE_TEXT only; may be NULL for shared formula text */
	unsigned char text_owned;
	ErrCode error; /* TYPE_ERR code; no heap allocation */
} Value;

const char *err_code_text(ErrCode code);

typedef struct {
	unsigned char has_bg;
	unsigned char bg_red;
	unsigned char bg_green;
	unsigned char bg_blue;
	unsigned char has_fg;
	unsigned char fg_red;
	unsigned char fg_green;
	unsigned char fg_blue;
} CellStyle;

typedef struct Cell Cell;
struct Cell {
	int row;
	int col;
	char *formula; /* raw input; NULL means empty */
	Value value;
	CellStyle style;

	Cell **sources;
	int source_count;
	int source_cap;
	Cell **targets;
	int target_count;
	int target_cap;
	unsigned char dirty;
	unsigned char visiting;
	unsigned char propagating;
	Cell *next;
};

void value_init(Value *value);
void value_free(Value *value);

Cell *cell_new(int row, int col);
void cell_free(Cell *cell);
int cell_has_content(const Cell *cell);
const char *cell_display(const Cell *cell, char *buffer, size_t bufsize);
void cell_reset_value(Cell *cell);
void cell_set_num(Cell *cell, double number);
void cell_set_shared_text(Cell *cell);
void cell_set_error(Cell *cell, ErrCode code);

CellStyle cell_style(const Cell *cell);
unsigned char cell_has_bg(const Cell *cell);
void cell_bg_color(const Cell *cell, unsigned char *red, unsigned char *green,
                   unsigned char *blue);
unsigned char cell_has_fg(const Cell *cell);
void cell_fg_color(const Cell *cell, unsigned char *red, unsigned char *green,
                   unsigned char *blue);
void cell_set_bg(Cell *cell, unsigned char red, unsigned char green,
                 unsigned char blue);
void cell_clear_bg(Cell *cell);
void cell_set_fg(Cell *cell, unsigned char red, unsigned char green,
                 unsigned char blue);
void cell_clear_fg(Cell *cell);

#endif
