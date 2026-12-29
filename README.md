# tuisheet

**A minimalist spreadsheet for the terminal.**

`tuisheet` is a lightweight terminal spreadsheet written in C99 and POSIX. It provides spreadsheet-style editing, formulas, range operations, sorting, filtering, and undo/redo — without ncurses or external UI libraries.

The interface is built directly on `termios` and ANSI escape sequences.

**Current version:** `0.1.0-alpha.2`

## Features

- **Native terminal UI:** no ncurses, just C99, POSIX, `termios`, and ANSI escape sequences.
- **Spreadsheet editing:** navigate, edit, copy, cut, and paste cells and ranges.
- **Formula engine:** arithmetic, comparisons, cell references, ranges, and built-in functions.
- **Visual selection:** select and operate on entire ranges.
- **Rapid Entry:** continuous data entry without repeatedly switching modes.
- **Reference picking:** insert cell references and ranges directly into formulas and commands.
- **Sorting and filtering:** stable table sorting and live filtering.
- **Cell styling:** configurable foreground and background colors.
- **Undo/Redo:** edits, clipboard operations, styles, sorting, and row/column visibility changes.
- **Mouse support:** cell selection, range dragging, reference picking, and scrolling.
- **Compact storage:** versioned, little-endian binary format with sparse cell storage.

## Build

Requirements:
- C99 compiler
- POSIX-compatible environment
- `make`

Build and run:

```sh
make
./tuisheet
```

Configuration lives in `config.h`, generated from `config.def.h` during the first build.

Changes to `config.h` or `config.mk` require a rebuild:

```sh
make clean all
```

## Usage

```sh
./tuisheet [file.tsheet]
./tuisheet --help
./tuisheet --version
```

If the specified file exists, it is loaded on startup. `Ctrl-S` saves the current sheet to that file.

Legacy `.tsh` files are also supported for backward compatibility.

Saving without an associated filename displays an error; no filename prompt is provided.

---

## Interface and modes

`tuisheet` uses modal interaction. Each mode has its own set of keyboard shortcuts and behavior.

### Normal mode

The default mode.

| Key | Action |
|---|---|
| Arrow keys | Move the selection |
| `Enter` / `Tab` | Move down / right |
| `Page Up` / `Page Down` | Move one visible page |
| `Shift` + `Page Up/Down` | Extend the selection |
| `i` | Edit the cell with an empty buffer |
| `e` | Edit the current cell content |
| `=` | Start a formula in reference-pick mode |
| `v` | Enter Visual mode |
| `Shift-I` | Enter Rapid Entry mode |
| `y` | Copy |
| `d` | Cut |
| `p` | Paste formulas and values |
| `P` | Paste literal displayed values |
| `/` | Search |
| `n` / `N` | Next / previous match |
| `u` / `U` | Undo / redo |
| `:` | Enter Command mode |
| `c>` / `c<` | Increase / decrease current column width |
| `Ctrl-S` | Save |
| `Ctrl-Q` | Quit |

### Rapid Entry mode

Enter with `Shift-I` from Normal mode.

Rapid Entry is designed for continuous data input. The `[RAPID]` indicator identifies the mode.

- Any printable key starts editing the current cell.
- `=` immediately enters `[INSERT:REF]`, just as in Normal mode.
- `Enter` confirms the edit and moves down.
- `Tab` confirms the edit and moves right.
- `Esc` returns to Normal mode.
- Pressing `Esc` inside Insert cancels only the current edit and returns to Rapid Entry.
- Shift + arrow keys and Shift + Page Up/Down enter Visual mode. Closing Visual mode returns to Rapid Entry.

### Insert mode

Enter from Normal mode using `i`, `e`, or `=`, or automatically from Rapid Entry when typing.

There are two Insert submodes:

| Submode | Behavior |
|---|---|
| `[INSERT:REF]` | Arrow keys pick cell references; Shift + arrows extend ranges |
| `[INSERT:EDIT]` | Normal text editing, with automatic reference picking disabled |

Controls:

- `Enter`: commit and move down.
- `Tab`: commit and move right.
- `Esc`: cancel the edit and return to the previous mode.
- `Shift-Tab`: toggle between `[INSERT:REF]` and `[INSERT:EDIT]`.
- `Page Up` / `Page Down`: move the reference point one visible page.

`[INSERT:EDIT]` allows literal characters such as `$` to be typed without triggering reference picking. Press `Shift-Tab` again to return to reference selection.

### Visual mode

Enter with `v` or Shift + arrow keys.

Visual mode anchors and extends a selection across cells.

- Arrow keys extend the selection.
- `Page Up` / `Page Down` move one visible page.
- `Shift` + `Page Up/Down` extend the selection by one page.
- `y` copies the selected range.
- `d` cuts the selected range.
- `p` pastes formulas and values.
- `P` pastes literal displayed values.
- `/` searches.
- `:` executes commands on the selected range.
- `Esc` returns to Normal mode, or Rapid Entry if Visual was entered from Rapid Entry.

**Clipboard behavior**

Copy/paste tiles the copied block across the entire destination range. Relative formula references are adjusted for each tile.

Cut/paste moves the copied block once, without tiling.

### Command mode

Enter with `:`.

Commands operate on the current cell, an explicit range, or the active Visual selection.

`Shift-Tab` toggles between `[COMMAND]` and `[COMMAND:REF]`.

In `[COMMAND:REF]`:

- Arrow keys select coordinates.
- Shift + arrows extend ranges.
- Page Up / Page Down move one visible page.

Additional controls:

- `Backspace`: delete backward.
- `Delete`: delete forward.
- `Up` / `Down`: browse command history.
- `Esc`: cancel the command.

See [Command reference](#command-reference) for available commands.

---

## Command reference

### Navigation and selection

| Command | Description |
|---|---|
| `:goto A1` | Move the cursor to a cell |
| `:select A1:B2` | Create a Visual selection |

### Data generation

| Command | Description |
|---|---|
| `:rand min max [range]` | Fill a range with random integers |
| `:fill value [step] [range]` | Repeat a value or generate a numeric/formula series |
| `:today [range]` | Insert today's date in ISO format |

### Sorting

```text
:sort asc|desc <key-range> <table-range>
```

Sorts a table in ascending or descending order using a key range.

The key range must be a single column contained within the table range.

Sorting is stable: rows with equal keys retain their original relative order. Cell styles move with their rows, and formulas are remapped to preserve correct references.

### Filtering

| Command | Description |
|---|---|
| `:filter <col> <op> <value> [range]` | Add a fixed filter rule |
| `:filterui [table-range]` | Enable live filtering through criteria cells |
| `:filterlist` | Display the number of active filter rules |
| `:filteroff` | Clear filters and restore hidden rows |

Supported filter operators:

| Operator | Description |
|---|---|
| `=` | Equal |
| `<>` / `!=` | Not equal |
| `<` / `<=` | Less than / less than or equal |
| `>` / `>=` | Greater than / greater than or equal |
| `contains` | Contains text |
| `starts` | Starts with text |
| `ends` | Ends with text |
| `blank` | Is blank |
| `notblank` | Is not blank |

**Live filtering**

`:filterui` uses the row immediately above the table (`row0 - 1`) as its criteria row, using the same columns as the table.

Changing the criteria cells updates the filtering automatically.

`:filteroff` clears active rules and UI criteria cells, then restores rows.

Active filter rules are not persisted when saving the file.

### Row and column visibility

| Command | Description |
|---|---|
| `:hide row 2:4` | Hide rows 2 through 4 |
| `:hide col B:D` | Hide columns B through D |
| `:show row 2:4` | Restore rows 2 through 4 |
| `:show col B:D` | Restore columns B through D |

Visibility changes participate in Undo/Redo and are persisted in the file.

### Cell colors

| Command | Description |
|---|---|
| `:bg <color>` | Set background color |
| `:fg <color>` | Set foreground color |

Supported color formats:

- Named colors defined in `NAMED_COLORS` in `config.def.h`.
- Hexadecimal RGB: `#rgb` or `#rrggbb`.
- `none`: use the configured default cell color.

Default cell colors are controlled by:

- `STYLE_DEFAULT_BG`
- `STYLE_DEFAULT_FG`

The defaults are white background and black foreground. Commenting out these settings allows the terminal's default colors to be used.

Color commands provide real-time previews while typing, in Normal and Visual mode. Changes are only applied after pressing `Enter`.

### File operations

| Command | Description |
|---|---|
| `:w` | Save |
| `:q` | Quit |
| `:wq` | Save and quit |

### Range resolution

Range-taking commands share the same target priority:

1. An explicit trailing range takes precedence.
2. Otherwise, the active Visual selection is used.
3. Otherwise, the current cell is targeted.

This applies to:

`:bg`, `:fg`, `:hide`, `:show`, `:rand`, `:sort`, `:filter`, `:fill`, `:select`, `:filterui`, and `:today`.

The Visual selection remains highlighted while typing commands.

---

## Formula bar

The formula bar is displayed at the top of the terminal, following the familiar spreadsheet layout.

Example:

```text
A1  fx =B2+10                                   [INSERT:EDIT]
```

It displays:

- The active cell coordinate or normalized Visual range.
- The full cell content, including raw formulas.
- The current mode when applicable.

Examples of displayed coordinates:

```text
A1
A1:B3
A1:A30
```

Long content scrolls horizontally to keep the cursor visible.

---

## Mouse support

Mouse interaction uses SGR mouse reporting.

| Action | Behavior |
|---|---|
| Click | Select a cell |
| Click and drag | Select a range |
| Press/drag in `[INSERT:REF]` | Pick a cell reference or range |
| Press/drag in `[COMMAND:REF]` | Pick command coordinates or ranges |
| Mouse wheel | Scroll vertically |
| Horizontal wheel | Scroll horizontally |
| Shift + vertical wheel | Scroll horizontally |

Vertical scrolling moves three visible rows per wheel notch.

Scrolling changes the viewport without moving the selected cell. The view follows the cursor again as soon as the cursor moves.

The terminal must support SGR mouse reporting.

---

## Keyboard behavior

### Escape in Insert mode

`Esc` behaves differently depending on the current Insert submode:

1. In reference-pick mode, `Esc` exits reference picking and keeps the current edit active.
2. Otherwise, `Esc` cancels the edit and returns to Normal mode, or Rapid Entry if the edit originated there.

`Ctrl-Q` quits immediately. In Insert mode, it cancels the current edit before quitting.

---

## Formulas

`tuisheet` includes a built-in formula evaluator.

Formulas are entered by starting a cell's content with `=`.

### Values and literals

Supported values:

- Numeric values.
- Cell references.
- Quoted string literals, e.g. `"hello"`.

String literals support the following escapes:

- `\"` — double quote.
- `\\` — backslash.

### Operators

| Category | Operators |
|---|---|
| Arithmetic | `+`, `-`, `*`, `/` |
| Unary | `+`, `-` |
| Comparison | `=`, `<>`, `!=`, `<`, `<=`, `>`, `>=` |

Text comparisons use lexicographical ordering.

### Cell references

Relative and absolute references are supported:

| Reference | Behavior |
|---|---|
| `A1` | Relative column and row |
| `$A$1` | Absolute column and row |
| `$A1` | Absolute column, relative row |
| `A$1` | Relative column, absolute row |

Ranges such as `A1:B3` are supported inside aggregate functions.

### Built-in functions

**Aggregate functions**

These functions support streaming evaluation over ranges and individual arguments.

| Function | Description |
|---|---|
| `SUM` | Sum values |
| `MIN` | Minimum value |
| `MAX` | Maximum value |
| `AVG` | Average |
| `COUNT` | Count values |

**Scalar functions**

| Function | Description |
|---|---|
| `ABS` | Absolute value |
| `ROUND(x[, decimals])` | Round a number |
| `POW` | Power |
| `SQRT` | Square root |
| `MOD` | Modulo |

**Conditional function**

```text
=IF(condition, true_value[, false_value])
```

`IF` uses lazy evaluation: only the selected branch is evaluated.

If the false branch is omitted, the function returns `0` when the condition is false.

Branches may return text:

```text
=IF(A1>0, "yes", "no")
```

Text used in arithmetic must be numeric; otherwise, evaluation produces `#VALUE!`.

### Extending the formula engine

To add a new function, implement its handler and register it in `FUNC_DEFS` in:

```text
src/formula_functions.c
```

---

## File format

`tuisheet` uses a compact, versioned binary file format with the `.tsheet` extension.

The format is:

- Little-endian.
- Sparse: only non-empty cells are stored.
- Versioned for backward compatibility.
- Based on raw cell input rather than cached formula results.

Legacy `.tsh` files are also supported.

### Current format: version 4

The file structure is:

| Field | Description |
|---|---|
| Header | Magic `TSH1` (4 bytes) + version `4` (1 byte) |
| Column widths | `u16` count, followed by `count` records of `u8 col` + `u8 width` |
| Hidden state | `u16` hidden-row count + `u16` hidden-column count |
| Hidden rows | Row indices (`u16`) |
| Hidden columns | Column indices (`u8`) |
| Cells | Repeated cell records |

Each cell record contains:

```text
u16 row
u8  col
u8  flags
u16 len
[optional bg: 3 bytes RGB]
[optional fg: 3 bytes RGB]
[len bytes of raw cell input]
```

Legacy versions 1, 2, and 3 remain load-compatible.

Version 4 adds persistence for hidden rows and columns.

Only raw input is stored:

```text
123
text
=A1+B1
```

Cell values and formula dependencies are recalculated when the file is loaded.

---

## Recent development

The `0.1.0-alpha.2` release includes several improvements to the spreadsheet engine and terminal interaction.

Highlights:

- Live filtering with `:filter`, `:filterui`, `:filterlist`, and `:filteroff`.
- Persistent hidden rows and columns, integrated with Undo/Redo.
- Named colors and configurable default cell styling.
- Real-time foreground/background color previews.
- Stable table sorting with formula reference remapping.
- Visual selections as implicit ranges for commands.
- Excel-like clipboard tiling with relative formula adjustment.
- Date-aware copy/paste: copying an ISO date and pasting normally across a row or column advances one day per destination position. `P` pastes the exact displayed value.
- Rapid Entry for continuous data input.
- Mouse-based cell selection, range dragging, and reference picking.
- Vertical and horizontal scrolling without moving the cursor.
- Page navigation across Normal, Visual, Rapid, and reference-picking modes.
- Command reference-picking mode.
- Formula bar support for Visual range coordinates.
- Range generation with `:rand`, `:fill`, and `:today`.

---

## Configuration

Configuration is defined at compile time.

The default configuration template is:

```text
config.def.h
```

On the first build, `config.h` is generated from this template.

Relevant configuration options include:

- `MAX_ROW` / `MAX_COL`: logical spreadsheet dimensions.
- `NAMED_COLORS`: available named colors.
- `STYLE_DEFAULT_BG` / `STYLE_DEFAULT_FG`: default cell colors.

Changes to `config.h` or `config.mk` require rebuilding:

```sh
make clean all
```

There is no runtime configuration system.

---

## Current limitations

This is an early alpha release. Some features are still planned for future versions.

- **Terminal compatibility:** mouse support requires an SGR-mouse-capable terminal.
- **Character encoding:** ASCII input only; UTF-8 is not supported yet.
- **Grid dimensions:** the logical grid is bounded by `MAX_ROW` and `MAX_COL`, although only non-empty cells are stored.
- **Terminal resizing:** `SIGWINCH` handling is not implemented yet.
- **TTY recovery:** terminal recovery signal handling is planned for beta.

---

## Patches

New features can also be distributed as patches in `patches/`.

Patches are applied directly to the source code and require rebuilding. There is no plugin system or runtime patch loading.

Example:

```sh
patch -p1 < patches/xxx-something.patch
make clean all
```

---

## License

MIT. See [LICENSE](LICENSE).
