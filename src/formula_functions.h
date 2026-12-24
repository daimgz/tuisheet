#ifndef FORMULA_FUNCTIONS_H
#define FORMULA_FUNCTIONS_H

#include "formula_internal.h"

ExprValue fn_abs(Parser *parser, const char *after_name);
ExprValue fn_round(Parser *parser, const char *after_name);
ExprValue fn_pow(Parser *parser, const char *after_name);
ExprValue fn_sqrt(Parser *parser, const char *after_name);
ExprValue fn_mod(Parser *parser, const char *after_name);
ExprValue fn_sum(Parser *parser, const char *after_name);
ExprValue fn_min(Parser *parser, const char *after_name);
ExprValue fn_max(Parser *parser, const char *after_name);
ExprValue fn_avg(Parser *parser, const char *after_name);
ExprValue fn_count(Parser *parser, const char *after_name);
ExprValue fn_if(Parser *parser, const char *after_name);
const FuncDef *formula_find_func(const char *cursor, const char **after_name);

#endif
