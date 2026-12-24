#include "file.h"
#include "config.h"
#include "util.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TSH_MAGIC "TSH1"
#define TSH_MAGIC_SIZE 4
#define TSH_VERSION 3
#define TSH_VERSION_WIDTHS 2
#define TSH_VERSION_LEGACY 1
#define CELL_RECORD_SIZE_V2 5
#define CELL_RECORD_SIZE_V3 6
#define WIDTH_RECORD_SIZE 2
#define WIDTH_COUNT_SIZE 2
#define CELL_FLAG_BG 0x01
#define CELL_FLAG_FG 0x02

static void
put_u16_le(unsigned char *buffer, unsigned int value)
{
	buffer[0] = (unsigned char)(value & 0xff);
	buffer[1] = (unsigned char)((value >> 8) & 0xff);
}

static unsigned int
get_u16_le(const unsigned char *buffer)
{
	return (unsigned int)buffer[0] | ((unsigned int)buffer[1] << 8);
}

static int
compare_cells(const void *left, const void *right)
{
	const Cell *const *left_cell = (const Cell *const *)left;
	const Cell *const *right_cell = (const Cell *const *)right;

	if ((*left_cell)->row != (*right_cell)->row)
		return (*left_cell)->row - (*right_cell)->row;
	return (*left_cell)->col - (*right_cell)->col;
}

static int
collect_cells(Sheet *sheet, Cell ***out_cells, int *out_count)
{
	Cell **cells;
	int count = 0;
	int index = 0;

	cells = ecalloc((size_t)sheet->count, sizeof(Cell *));
	for (int bucket = 0; bucket < sheet->nbuckets; bucket++) {
		for (Cell *cell = sheet->buckets[bucket]; cell; cell = cell->next) {
			if ((cell->formula && cell->formula[0] != '\0') || cell->has_bg)
				cells[index++] = cell;
		}
	}
	count = index;
	if (count > 1)
		qsort(cells, (size_t)count, sizeof(Cell *), compare_cells);
	*out_cells = cells;
	*out_count = count;
	return 0;
}

static int
count_custom_widths(const Sheet *sheet)
{
	int count = 0;

	for (int col = 0; col <= MAX_COL; col++) {
		if (sheet->col_widths[col] != (unsigned char)DEFAULT_COL_WIDTH)
			count++;
	}
	return count;
}

static int
write_widths(FILE *file, const Sheet *sheet)
{
	unsigned char count_buffer[WIDTH_COUNT_SIZE];
	int width_count = count_custom_widths(sheet);

	put_u16_le(count_buffer, (unsigned int)width_count);
	if (fwrite(count_buffer, 1, sizeof(count_buffer), file) != sizeof(count_buffer))
		return -1;

	for (int col = 0; col <= MAX_COL; col++) {
		unsigned char record[WIDTH_RECORD_SIZE];

		if (sheet->col_widths[col] == (unsigned char)DEFAULT_COL_WIDTH)
			continue;
		record[0] = (unsigned char)col;
		record[1] = sheet->col_widths[col];
		if (fwrite(record, 1, sizeof(record), file) != sizeof(record))
			return -1;
	}
	return 0;
}

static int
read_widths(FILE *file, Sheet *sheet)
{
	unsigned char count_buffer[WIDTH_COUNT_SIZE];
	unsigned int width_count;

	if (fread(count_buffer, 1, sizeof(count_buffer), file) != sizeof(count_buffer))
		return -1;
	width_count = get_u16_le(count_buffer);
	if (width_count > (unsigned int)(MAX_COL + 1))
		return -1;

	for (unsigned int index = 0; index < width_count; index++) {
		unsigned char record[WIDTH_RECORD_SIZE];
		unsigned int col;
		unsigned int width;

		if (fread(record, 1, sizeof(record), file) != sizeof(record))
			return -1;
		col = record[0];
		width = record[1];
		if (col > MAX_COL || width < MIN_COL_WIDTH || width > MAX_COL_WIDTH)
			return -1;
		sheet_set_col_width(sheet, (int)col, (int)width);
	}
	return 0;
}

int
sheet_save(Sheet *sheet, const char *path)
{
	FILE *file;
	Cell **cells = NULL;
	int cell_count = 0;
	char temp_path[1024];
	unsigned char header[TSH_MAGIC_SIZE + 1];
	int written;

	if (!path || path[0] == '\0') {
		errno = EINVAL;
		return -1;
	}

	written = snprintf(temp_path, sizeof(temp_path), "%s.tmp", path);
	if (written < 0 || (size_t)written >= sizeof(temp_path)) {
		errno = ENAMETOOLONG;
		return -1;
	}

	file = fopen(temp_path, "wb");
	if (!file)
		return -1;

	memcpy(header, TSH_MAGIC, TSH_MAGIC_SIZE);
	header[TSH_MAGIC_SIZE] = TSH_VERSION;
	if (fwrite(header, 1, sizeof(header), file) != sizeof(header))
		goto fail;

	if (write_widths(file, sheet) != 0)
		goto fail;

	collect_cells(sheet, &cells, &cell_count);
	for (int index = 0; index < cell_count; index++) {
		Cell *cell = cells[index];
		size_t length = cell->formula ? strlen(cell->formula) : 0;
		unsigned char record[CELL_RECORD_SIZE_V3];
		unsigned char flags = 0;

		if (length >= EDITBUF_SIZE)
			continue;
		if (cell->has_bg)
			flags |= CELL_FLAG_BG;
		if (cell->has_fg)
			flags |= CELL_FLAG_FG;

		put_u16_le(record, (unsigned int)cell->row);
		record[2] = (unsigned char)cell->col;
		record[3] = flags;
		put_u16_le(record + 4, (unsigned int)length);
		if (fwrite(record, 1, sizeof(record), file) != sizeof(record))
			goto fail;
		if (cell->has_bg) {
			unsigned char color[3];

			color[0] = cell->bg_red;
			color[1] = cell->bg_green;
			color[2] = cell->bg_blue;
			if (fwrite(color, 1, sizeof(color), file) != sizeof(color))
				goto fail;
		}
		if (cell->has_fg) {
			unsigned char color[3];

			color[0] = cell->fg_red;
			color[1] = cell->fg_green;
			color[2] = cell->fg_blue;
			if (fwrite(color, 1, sizeof(color), file) != sizeof(color))
				goto fail;
		}
		if (length > 0 && fwrite(cell->formula, 1, length, file) != length)
			goto fail;
	}

	free(cells);
	cells = NULL;

	if (fflush(file) != 0)
		goto fail;
	if (fclose(file) != 0) {
		file = NULL;
		remove(temp_path);
		return -1;
	}
	file = NULL;
	if (rename(temp_path, path) != 0) {
		remove(temp_path);
		return -1;
	}
	return 0;

fail:
	if (cells)
		free(cells);
	if (file)
		fclose(file);
	remove(temp_path);
	if (errno == 0)
		errno = EIO;
	return -1;
}

int
sheet_load(Sheet *sheet, const char *path)
{
	FILE *file;
	unsigned char header[TSH_MAGIC_SIZE + 1];
	char input[EDITBUF_SIZE];
	unsigned int version;

	if (!path || path[0] == '\0') {
		errno = EINVAL;
		return -1;
	}

	file = fopen(path, "rb");
	if (!file)
		return -1;

	{
		size_t header_read = fread(header, 1, sizeof(header), file);

		if (header_read == 0 && feof(file)) {
			fclose(file);
			return 0; /* empty file => empty sheet */
		}
		if (header_read != sizeof(header))
			goto bad;
	}
	if (memcmp(header, TSH_MAGIC, TSH_MAGIC_SIZE) != 0)
		goto bad;
	version = header[TSH_MAGIC_SIZE];
	if (version != TSH_VERSION && version != TSH_VERSION_WIDTHS &&
	    version != TSH_VERSION_LEGACY)
		goto bad;

	if (version == TSH_VERSION || version == TSH_VERSION_WIDTHS) {
		if (read_widths(file, sheet) != 0)
			goto bad;
	}

	for (;;) {
		unsigned char record[CELL_RECORD_SIZE_V3];
		size_t read_count;
		size_t record_size = (version == TSH_VERSION) ? CELL_RECORD_SIZE_V3 : CELL_RECORD_SIZE_V2;
		unsigned int row;
		unsigned int col;
		unsigned int flags = 0;
		unsigned int length;

		read_count = fread(record, 1, record_size, file);
		if (read_count == 0) {
			if (feof(file))
				break;
			goto bad;
		}
		if (read_count != record_size)
			goto bad;

		row = get_u16_le(record);
		col = record[2];
		if (version == TSH_VERSION) {
			flags = record[3];
			length = get_u16_le(record + 4);
		} else {
			length = get_u16_le(record + 3);
		}
		if (row > MAX_ROW || col > MAX_COL || length >= EDITBUF_SIZE)
			goto bad;
		if (length == 0 && !(flags & (CELL_FLAG_BG | CELL_FLAG_FG)))
			goto bad;

		if (flags & CELL_FLAG_BG) {
			unsigned char color[3];

			if (fread(color, 1, sizeof(color), file) != sizeof(color))
				goto bad;
			sheet_set_cell_bg(sheet, (int)row, (int)col, color[0], color[1], color[2]);
		}
		if (flags & CELL_FLAG_FG) {
			unsigned char color[3];

			if (fread(color, 1, sizeof(color), file) != sizeof(color))
				goto bad;
			sheet_set_cell_fg(sheet, (int)row, (int)col, color[0], color[1], color[2]);
		}

		if (length > 0) {
			if (fread(input, 1, length, file) != length)
				goto bad;
			input[length] = '\0';
			sheet_set_input(sheet, (int)row, (int)col, input);
		}
	}

	fclose(file);
	return 0;

bad:
	fclose(file);
	if (errno == 0)
		errno = EINVAL;
	return -1;
}
