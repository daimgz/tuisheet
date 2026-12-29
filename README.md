# tuisheet

Minimalist terminal spreadsheet in C99 + POSIX. No ncurses: `termios` + ANSI.

Status: **0.1.0-alpha.2** (second alpha).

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
./tuisheet [file.tsheet]
./tuisheet --help
./tuisheet --version
```

If `file.tsheet` exists, it is loaded on startup. `Ctrl-S` saves to that file.
Legacy `.tsh` files are also loaded for compatibility. Saving without a file name shows an error (no prompt).

## Modes

- **Normal** (initial): arrows/Enter/Tab move the selection; `Page Up`/`Page Down` move one visible page and `Shift+Page Up/Down` extends the selection. `i` edits the cell (empty buffer), `e` edits the current cell content, `=` starts a formula in reference-pick mode, `v` enters Visual, and `Shift+I` enters Rapid Entry. `y` copies, `d` cuts, `p` pastes formulas/values normally, and `P` pastes literal displayed values. `/` searches, `n`/`N` next/prev match. `u` undo, `U` redo. `:` enters command mode. `c>`/`c<` changes current column width. `Ctrl-S` saves, `Ctrl-Q` quits.
- **Rapid**: entered from Normal with `Shift+I`. `[RAPID]` keeps the spreadsheet in continuous-entry mode; any printable key starts editing a cell (`=` opens `[INSERT:REF]` immediately, as in Normal), `Enter` confirms and moves down, `Tab` confirms and moves right, and `Esc` returns to Normal. An `Esc` inside Insert from Rapid cancels only the edit and returns to `[RAPID]`. Shift+arrows and Shift+Page Up/Down enter/extend Visual and return to Rapid when Visual closes.
- **Insert** (edit): entered from Normal (`i` / `e` / `=`) or automatically in Rapid when typing. `Enter` commits and moves down, `Tab` commits and moves right, `Esc` cancels and returns to Normal or Rapid depending on the entry mode. `Shift+Tab` toggles `[INSERT:REF]` / `[INSERT:EDIT]`; in `[INSERT:EDIT]` auto reference pick is disabled so you can type literal characters such as `$` (press `Shift+Tab` again to pick a reference with arrows). In `[INSERT:REF]` arrows pick cell references and Shift+arrows extend ranges. Page Up/Down moves the reference point one page.
- **Visual**: `v` or Shift+arrows anchors/extends the selection; arrows extend it, and Page Up/Down or Shift+Page Up/Down move one page. `y`/`d` copy/cut the selection, `p` pastes formula/values, and `P` pastes literal values. Copy paste tiles the clipboard across the whole destination range and shifts relative formula references per tile; cut paste moves the copied block once. `/` searches; `:` runs commands on the selection; `Esc` returns to Normal or Rapid when Visual was entered from Rapid.
- **Command**: `:rand min max [range]` fills integers in a range, `:fill value [step] [range]` repeats or creates a numeric/formula series, `:today [range]` inserts today's ISO date. `:goto A1` moves the cursor, `:select A1:B2` creates a Visual selection, `:hide row 2:4` / `:hide col B:D` hide rows or columns, and `:show row 2:4` / `:show col B:D` restore them. Hide/show participate in Undo/Redo and are saved in the file. `:sort asc|desc <key-range> <table-range>` sorts a table stably (the key range must be inside the table). `:filter <col> <op> <value> [range]` adds a fixed filter rule (operators: `=`, `<>`, `!=`, `<`, `<=`, `>`, `>=`, `contains`, `starts`, `ends`, `blank`, `notblank`), `:filterui [table-range]` uses the cells on row `row0 - 1` (same columns) as live criteria, `:filterlist` shows the number of active rules, and `:filteroff` clears the rules and the UI criteria cells while restoring rows. Active filters are not persisted on save. `Shift+Tab` toggles `[COMMAND]`/`[COMMAND:REF]`; in REF mode arrows and Shift+arrows select coordinates/ranges and Page Up/Down moves one page. Backspace deletes backward and Delete deletes forward. `:bg`/`:fg` accept named colors (from `NAMED_COLORS` in `config.def.h`, e.g. `red`, `litred`, `darkblue`), `#rgb`, `#rrggbb`, or `none` to use the configured default cell color (`STYLE_DEFAULT_BG`/`STYLE_DEFAULT_FG`, white/black by default; comment them out for the terminal default). Colors are previewed in real time while typing `:bg`/`:fg`, in Normal and Visual mode, without modifying the sheet until `Enter`. `:w`, `:q`, and `:wq` save and quit. `Esc` cancels. Up/Down browses command history.

  Range-taking commands use the same target priority: an explicit trailing range wins, otherwise Visual selection supplies the range (`:bg`, `:fg`, `:hide`, `:show`, `:rand`, `:sort`, `:filter`, `:fill`, `:select`, `:filterui`, `:today`), otherwise the command applies to the current cell. The Visual selection stays highlighted while typing `:`.
The formula bar sits at the top, like in Excel:

```text
 A1  fx =B2+10                                   [INSERT:EDIT]
```

It shows the active cell or the normalized Visual range (`A1`, `A1:B3`, `A1:A30`), the full content (or raw formula), and the current mode when applicable.
If the text is too long, it scrolls to keep the cursor visible.

### Mouse

Terminal mouse is supported with SGR mouse reporting. A click selects a cell; dragging selects a range. In `[INSERT:REF]` or `[COMMAND:REF]`, mouse press/drag updates the picked reference/range directly. Mouse wheel scrolls the table vertically (3 visible rows per notch); horizontal wheel or `Shift`+vertical wheel scrolls by columns. Scrolling moves the view without changing the selected cell; the view follows the cursor again as soon as it moves.

### `Esc` in Insert

1. If you are picking a cell reference with arrows, `Esc` exits the reference pick and keeps editing.
2. Otherwise `Esc` cancels the edit and returns to Normal, or to `[RAPID]` when the edit was started from Rapid Entry.

`Ctrl-Q` quits (in edit mode it cancels the edit and quits).

## Recent features

- Live filtering with `:filter`, `:filterui` (criteria cells on the row above the table), `:filterlist`, and `:filteroff`; hidden rows are persisted and participate in Undo/Redo.
- Named colors in `config.def.h` (`NAMED_COLORS`) plus configurable default cell background/foreground (`STYLE_DEFAULT_BG`/`STYLE_DEFAULT_FG`, Excel-classic white/black by default) with real-time `:bg`/`:fg` color preview while typing, in Normal and Visual mode.
- Visual selection implicitly supplies the trailing range for all range-taking commands (explicit range > Visual > current cell), while keeping the selection visible in `:` mode.
- Stable row sorting with `:sort asc|desc <key-range> <table-range>`; the key must be one column inside the table. Styles move with rows and formulas are remapped to keep references correct.
- Range selection helpers with `:goto` and `:select`, plus Visual range commands for colors and copying.
- Excel-like clipboard tiling: copy a block, select a larger destination range, and press `p` to repeat the block and adjust relative formula references for each tile. Cutting remains a single move.
- Copy/cut/paste, styles, edits, and sorting participate in Undo/Redo.
- Copying an ISO date and pasting normally in a row or column advances one day per destination position; use `P` to repeat the exact same date literally.
- Rapid Entry for continuous data input.
- Mouse press/drag selection and REF picking, plus wheel scrolling of the table (vertical and horizontal) without moving the cursor.
- Page Up/Down and Shift+Page navigation across Normal, Visual, Rapid, and REF modes.
- Command REF mode with `[COMMAND]`/`[COMMAND:REF]` and range insertion.
- Visual range coordinates shown in the formula bar.
- Range-fill commands: `:rand`, `:fill`, and `:today`.

## Example sheet

`examples/demo.tsheet` is a ready-to-use `.tsheet` file with a small product table, formulas, a criteria row, and colored headers. See `examples/README.md` for a list of commands to try.

## File format

Compact binary format (`.tsheet`), versioned, little-endian, sparse (only non-empty cells). Legacy `.tsh` files remain load-compatible:

- Header: magic `TSH1` (4 bytes) + version `4` (1 byte)
- Column widths: `u16 count`, then `count` records of (`u8 col`, `u8 width`) for non-default columns
- Hidden state: `u16 hidden-row count`, `u16 hidden-col count`, then hidden row indices (`u16`) and hidden column indices (`u8`)
- Cells (repeated): `u16 row`, `u8 col`, `u8 flags`, `u16 len`, optional bg `rgb` (3 bytes), optional fg `rgb` (3 bytes), `len` bytes of raw cell input

Legacy version 1/2/3 files are still loaded; hidden rows/columns are persisted in version 4.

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
- Terminal mouse support requires an SGR-mouse-capable terminal.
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
