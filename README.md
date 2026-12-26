# tuisheet

Minimalist terminal spreadsheet in C99 + POSIX. No ncurses: `termios` + ANSI.

Status: **0.1.0-alpha.1** (first alpha).

## Build

```sh
make
./tuisheet
```

Configuration lives in `config.h`, generated from `config.def.h` on the first build.
Any change to `config.h` or `config.mk` triggers a rebuild:

```sh
make clean all
```

## Usage

```sh
./tuisheet [file.tsh]
./tuisheet --help
./tuisheet --version
```

If `file.tsh` exists, it is loaded on startup. `Ctrl-S` saves to that file.
Saving without a file name shows an error (no prompt).

## Modes

- **Normal** (initial): arrows/Enter/Tab move the selection. `i` edits the cell (empty buffer), `e` edits the current cell content, `=` starts a formula in reference-pick mode, `v` enters Visual. `y` copies, `d` cuts, `p` pastes. `/` searches, `n`/`N` next/prev match. `u` undo, `U` redo. `:` enters command mode. `c>`/`c<` changes current column width. `Ctrl-S` saves.
- **Insert** (edit): only entered from Normal (`i` / `e` / `=`). `Enter` commits and moves down, `Tab` commits and moves right, `Esc` cancels and returns to Normal. `Shift+Tab` toggles `[INSERT:REF]` / `[INSERT:EDIT]`; in `[INSERT:EDIT]` auto reference pick is disabled so you can type literal characters such as `$` (press `Shift+Tab` again to pick a reference with arrows). Arrow keys move the text cursor and never activate reference pick by themselves; in `[INSERT:REF]` arrows pick cell references (Shift extends a range).
- **Visual**: `v` anchors the selection; arrows extend it; `y`/`d` copy/cut the selection, and `p` pastes. Copy paste tiles the clipboard across the whole destination range and shifts relative formula references per tile; cut paste moves the copied block once. `/` searches; `:` runs commands on the selection; `Esc` returns to Normal.
- **Command**: `:goto A1`, `:select A1:B2`, `:sort asc|desc <key-range> <table-range>`, `:bg #fff` / `:bg #ffffff`, and `:fg #fff` set the current cell or visual selection. `:bg none` / `:fg none` clears it. `:w`, `:q`, and `:wq` save/load lifecycle commands are available; `Esc` cancels. Up/Down browses command history.

The formula bar sits at the top, like in Excel:

```text
 A1  fx =B2+10                                   [INSERT:EDIT]
```

It shows the active cell, the full content (or raw formula), and the current mode.
If the text is too long, it scrolls to keep the cursor visible.

### `Esc` in Insert

1. If you are picking a cell reference with arrows, `Esc` exits the reference pick and keeps editing.
2. Otherwise `Esc` cancels the edit and returns to Normal.

`Ctrl-Q` quits (in edit mode it cancels the edit and quits).

## File format

Compact binary format (`.tsh`), versioned, little-endian, sparse (only non-empty cells):

- Header: magic `TSH1` (4 bytes) + version `3` (1 byte)
- Column widths: `u16 count`, then `count` records of (`u8 col`, `u8 width`) for non-default columns
- Cells (repeated): `u16 row`, `u8 col`, `u8 flags`, `u16 len`, optional bg `rgb` (3 bytes), optional fg `rgb` (3 bytes), `len` bytes of raw cell input

Version 1/2 files are still loaded.

Only the raw input is stored (`123`, `text`, `=A1+B1`); values/dependencies are recalculated on load.

## Formulas
- Values: numbers, cell references (numbers or text) and quoted string literals `"..."` (`\"` and `\\` escapes).
- Operators: `+`, `-`, `*`, `/`, unary `+/-`, comparisons `=`, `<>`, `!=`, `<`, `<=`, `>`, `>=` (text compares lexicographically).
- Cell refs: `A1`, `$A$1`, `$A1`, `A$1`; ranges `A1:B3` inside aggregate functions.
- Aggregations (streaming, ranges + args): `SUM`, `MIN`, `MAX`, `AVG`, `COUNT`.
- Scalar fixed-arity: `ABS`, `ROUND(x[, decimals])`, `POW`, `SQRT`, `MOD`.
- Lazy conditional: `IF(cond, true_value[, false_value])` (evaluates only the taken branch, returns 0 when false branch is omitted). Branches may return text, e.g. `=IF(A1>0, "si", "no")`; text used in arithmetic must be numeric or produces `#VALUE!`.
- To add a function, implement a handler and register it in `FUNC_DEFS` in `src/formula_functions.c`.

## Current limitations (alpha)
- No mouse support.
- ASCII input only (no UTF-8).
- The logical grid is bounded by `MAX_ROW`/`MAX_COL` in `config.h`, but only non-empty cells are stored.
- No terminal resize handling (`SIGWINCH`) or TTY recovery signals (planned for beta).

## Patches

New features are added as patches in `patches/`: apply the diff to the source and rebuild.
There is no runtime configuration and no plugins.

```sh
patch -p1 < patches/xxx-something.patch
make clean all
```

## License

MIT. See `LICENSE`.
