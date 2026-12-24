#ifndef FILE_H
#define FILE_H

#include "sheet.h"

int sheet_save(Sheet *sheet, const char *path);
int sheet_load(Sheet *sheet, const char *path);

#endif
