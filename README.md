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
./tuisheet
./tuisheet --help
./tuisheet --version
```

## Modes

- **Normal** (initial): arrows/Enter/Tab move the selection. `i` enters Insert, `v` enters Visual.
- **Insert**: typing edits directly, `Enter` commits and moves down, `Tab` commits and moves right, `=` + arrows picks cell references.
- **Visual**: `v` anchors the selection; arrows extend it; `Esc` returns to Normal.

The formula bar sits at the top, like in Excel:

```text
 A1  fx =B2+10                                   [INSERT:EDIT]
```

It shows the active cell, the full content (or raw formula), and the current mode.
If the text is too long, it scrolls to keep the cursor visible.

### `Esc` in Insert

1. If you are picking a cell reference with arrows, `Esc` exits the reference pick and keeps editing.
2. If you are editing content, `Esc` cancels the change and stays in Insert (cell selected).
3. Another `Esc` returns to Normal.

`Ctrl-Q` always quits.

## Current limitations (alpha)

- No saving/loading files.
- No ranges or functions (`SUM`, etc.); only expressions with `+ - * / ()`, numbers, and cell references.
- No undo/redo.
- No interactive column/row resizing (configured in `config.h`).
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
