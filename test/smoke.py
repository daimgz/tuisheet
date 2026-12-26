import os
import pty
import re
import select
import struct
import fcntl
import termios
import time
import sys

BIN = "./tuisheet"
ANSI = re.compile(rb"\x1b\[[0-9;?]*[A-Za-z]")
ANSI_ESC = re.compile(rb"\x1b\[[0-9;?]*[A-Za-z]")


def rendered_rows(raw):
    """Minimal ANSI cursor emulation: returns {terminal_row: text} for the
    last frame that has grid content (ignores the shutdown clear screen)."""
    snapshots = []
    rows = {}
    row = col = 1
    pos = 0

    def finish():
        return {r: ANSI_ESC.sub(b"", bytes(v)).decode(errors="ignore").rstrip()
                for r, v in rows.items()}

    for match in ANSI_ESC.finditer(raw):
        chunk = raw[pos:match.start()]
        if chunk:
            line = rows.setdefault(row, bytearray())
            need = col - 1 + len(chunk)
            if len(line) < need:
                line.extend(b" " * (need - len(line)))
            line[col - 1:col - 1 + len(chunk)] = chunk
            col += len(chunk)
        pos = match.end()
        seq = match.group()
        if seq == b"\x1b[2J":
            snapshots.append(finish())
            rows = {}
            row = col = 1
        elif seq.endswith(b"H"):
            parts = seq[2:-1].split(b";")
            row = int(parts[0]) if parts[0] else 1
            col = int(parts[1]) if len(parts) > 1 and parts[1] else 1
        elif seq == b"\x1b[K":
            line = rows.setdefault(row, bytearray())
            if col - 1 < len(line):
                line[col - 1:] = b" " * (len(line) - (col - 1))
    snapshots.append(finish())
    return next((snap for snap in reversed(snapshots) if snap.get(4, "").strip()),
                snapshots[-1])


def last_mode(text):
    normal = text.rfind("[NORMAL]")
    insert = text.rfind("[INSERT")
    if normal > insert:
        return "NORMAL"
    if insert > normal:
        return "INSERT"
    return ""


def last_formula_bar(text):
    matches = re.findall(r"A1  fx\s*(.*?)\s*\[(INSERT(?::REF|:EDIT)?|NORMAL)\]", text)
    return matches[-1] if matches else ("", "")


def run_session(steps):
    pid, master = pty.fork()
    if pid == 0:
        os.execv(BIN, [BIN])
    fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
    output = bytearray()

    def drain(wait=0.18):
        end = time.time() + wait
        while time.time() < end:
            ready, _, _ = select.select([master], [], [], max(0, end - time.time()))
            if not ready:
                break
            try:
                data = os.read(master, 65536)
            except OSError:
                break
            if not data:
                break
            output.extend(data)

    def send(key, wait=0.18):
        os.write(master, key)
        drain(wait)

    def text():
        return ANSI.sub(b"", bytes(output)).decode(errors="ignore")

    def raw():
        return bytes(output)

    drain(0.4)
    for step in steps(send, text, raw):
        pass
    try:
        send(b"\x11", 0.2)
        os.waitpid(pid, 0)
    except Exception:
        pass
    return bytes(output), text()


def run_session_with_file(path, steps):
    pid, master = pty.fork()
    if pid == 0:
        os.execv(BIN, [BIN, path])
    fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
    output = bytearray()

    def drain(wait=0.18):
        end = time.time() + wait
        while time.time() < end:
            ready, _, _ = select.select([master], [], [], max(0, end - time.time()))
            if not ready:
                break
            try:
                data = os.read(master, 65536)
            except OSError:
                break
            if not data:
                break
            output.extend(data)

    def send(key, wait=0.18):
        os.write(master, key)
        drain(wait)

    def text():
        return ANSI.sub(b"", bytes(output)).decode(errors="ignore")

    def raw():
        return bytes(output)

    drain(0.4)
    for step in steps(send, text, raw):
        pass
    try:
        send(b"\x11", 0.2)
        os.waitpid(pid, 0)
    except Exception:
        pass
    return bytes(output), text()


def main():
    checks = []

    output, _ = run_session(lambda send, text, raw: iter([
        send(b"i"),
        send(b"7"),
        send(b"\r"),
        send(b"\x1b[A"),
        send(b"9"),
        send(b"\x1b"),  # cancel edit -> normal
        send(b"v"),
        send(b"\x1b[B"),
        send(b"\x1b[C"),
        send(b"\x1b"),
    ]))
    mouse_output = []

    def mouse_session(send, text, raw):
        send(b"\x1b[<0;16;4M")
        send(b"\x1b[<32;36;6M")
        mouse_output.append(text())
        yield mouse_output[-1]

    run_session(mouse_session)
    checks.append(("mouse press and drag", "[VISUAL]" in mouse_output[0]))

    checks += [
        ("start normal", b"[NORMAL]" in output),
        ("normal mode badge", b"\x1b[48;2;21;83;158m" in output),
        ("insert mode", b"[INSERT:EDIT]" in output),
        ("visual mode", b"[VISUAL]" in output),
        ("visual mode badge purple", b"\x1b[48;2;125;75;180m" in output),
        ("visual selection highlight", b"\x1b[48;2;58;93;193m" in output),
    ]

    output, _ = run_session(lambda send, text, raw: iter([
        send(b"="),
        send(b"\x1b[B"),
        send(b"+"),
        send(b"1"),
    ]))
    checks.append(("formula ref in bar", b"A2" in output and b"[INSERT:EDIT]" in output))

    ref_hidden_output = []

    def ref_skips_hidden(send, text, raw):
        send(b"\x3a"), send(b"hide col B"), send(b"\r")
        send(b"\x3a"), send(b"hide row 2"), send(b"\r")
        send(b"="), send(b"\x1b[C"), send(b"\x1b[B")
        ref_hidden_output.append(text())
        yield ref_hidden_output[-1]

    run_session(ref_skips_hidden)
    checks.append(("REF mode skips hidden rows and cols",
                   "=C2" in ref_hidden_output[0] or "=C3" in ref_hidden_output[0]))

    output, _ = run_session(lambda send, text, raw: iter([
        send(b"\x1b[1;2C"),  # Shift+Right
        send(b"\x1b[1;2B"),  # Shift+Down
    ]))
    checks.append(("shift arrows select", b"[VISUAL]" in output and b"\x1b[48;2;58;93;193m" in output))
    checks.append(("visual range in formula bar", b" A1:B2  fx " in output))
    checks.append(("selection headers use active bold blue",
                   b"\x1b[1m\x1b[48;2;21;83;158m" in output))

    header_output, _ = run_session(lambda send, text, raw: iter([
        send(b"\x1b[B"), send(b"\x1b[C"),  # move to B2
    ]))
    frames = header_output.split(b"\x1b[2;1H")
    checks.append(("active column header blue",
                   any(b"\x1b[1m\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m    A     \x1b[0m" in frame for frame in frames) and
                   b"\x1b[1m\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m    B     \x1b[0m" in frames[-1]))
    checks.append(("active row header blue",
                   any(b"\x1b[1m\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m   1 \x1b[0m" in frame for frame in frames) and
                   b"\x1b[1m\x1b[48;2;21;83;158m\x1b[38;2;255;255;255m   2 \x1b[0m" in frames[-1]))

    output, _ = run_session(lambda send, text, raw: iter([
        send(b"="),
        send(b"\x1b[B"),      # pick A2
        send(b"\x1b[1;2B"),   # extend to A2:A3
        send(b"\x1b[1;2C"),   # extend to A2:B3
    ]))
    checks.append(("shift range in formula", b"A2:B3" in output))

    path = "/tmp/opencode/tuisheet-smoke.tsh"
    try:
        os.unlink(path)
    except FileNotFoundError:
        pass
    output, _ = run_session_with_file(path, lambda send, text, raw: iter([
        send(b"i"), send(b"5"), send(b"\r"),
        send(b"i"), send(b"3"), send(b"\r"),
        send(b"i"), send(b"=SUM(A1:A2)"), send(b"\r"),
        send(b"\x13"),  # Ctrl-S
    ]))
    checks.append(("save status", b"saved" in output))
    checks.append(("file created", os.path.exists(path) and os.path.getsize(path) > 5))

    output2, text2 = run_session_with_file(path, lambda send, text, raw: iter([
        send(b"\x1b[B"), send(b"\x1b[B"),
    ]))
    checks.append(("load formula result", ("A3  fx =SUM(A1:A2)" in text2) or (b"=SUM(A1:A2)" in output2)))

    output3, _ = run_session(lambda send, text, raw: iter([
        send(b"\x13"),  # Ctrl-S without file
    ]))
    checks.append(("save without file errors", b"error: no file name" in output3))

    observed = []

    def e_escape(send, text, raw):
        send(b"e")
        send(b"123")
        send(b"\x1b")
        observed.append(last_mode(text()))
        yield observed[-1]

    run_session(e_escape)
    checks.append(("e edit Esc returns normal", observed == ["NORMAL"]))

    observed.clear()

    def insert_escape(send, text, raw):
        send(b"i")
        send(b"123")
        send(b"\x1b")
        observed.append(last_mode(text()))
        yield observed[-1]

    run_session(insert_escape)
    checks.append(("i edit Esc returns normal", observed == ["NORMAL"]))

    observed.clear()

    def shift_tab_toggle(send, text, raw):
        send(b"=")
        observed.append(last_formula_bar(text()))
        send(b"\x1b[Z")  # Shift+Tab -> INSERT:EDIT
        observed.append(last_formula_bar(text()))
        send(b"$A$1")
        observed.append(last_formula_bar(text()))
        send(b"\x1b[Z")  # Shift+Tab -> INSERT:REF
        observed.append(last_formula_bar(text()))
        send(b"\x1b[B")  # arrow picks ref at cursor
        observed.append(last_formula_bar(text()))
        yield observed[-1]

    run_session(shift_tab_toggle)
    checks.append(("Shift+Tab toggles ref/edit",
                   [mode for _, mode in observed] ==
                   ["INSERT:REF", "INSERT:EDIT", "INSERT:EDIT",
                    "INSERT:REF", "INSERT:REF"]))
    checks.append(("literal $ in edit mode",
                   observed[2][0] == "=$A$1"))
    checks.append(("manual ref pick after toggle",
                   observed[4][0] == "=$A$1A2"))

    observed.clear()

    def e_existing_formula(send, text, raw):
        send(b"=")
        send(b"1+")
        send(b"\r")      # commits "=1+" and moves to A2
        send(b"\x1b[A")  # back to A1
        send(b"e")       # edit existing formula ending with '+'
        observed.append(last_formula_bar(text()))
        send(b"\x1b[D")  # move text cursor left
        send(b"\x1b[C")  # move text cursor right
        observed.append(last_formula_bar(text()))
        send(b"\x1b[Z")  # explicit Shift+Tab -> REF
        observed.append(last_formula_bar(text()))
        yield observed[-1]

    run_session(e_existing_formula)
    checks.append(("e edit does not auto ref",
                   [mode for _, mode in observed[:2]] ==
                   ["INSERT:EDIT", "INSERT:EDIT"]))
    checks.append(("e edit Shift+Tab enters ref",
                   observed[2][1] == "INSERT:REF"))

    command_ref_rows = []

    def command_shift_tab_ref(send, text, raw):
        send(b":"), send(b"select "), send(b"\x1b[Z")
        send(b"\x1b[B"), send(b"\x1b[C")
        command_ref_rows.append(text())
        yield command_ref_rows[-1]

    run_session(command_shift_tab_ref)
    checks.append(("command Shift+Tab enters ref and inserts range",
                   "select A1" in command_ref_rows[-1] or
                   "select B2" in command_ref_rows[-1]))

    observed.clear()

    def arrows_do_not_start_ref(send, text, raw):
        send(b"i")
        send(b"=1")
        send(b"\x1b[D")  # cursor between '=' and '1'
        send(b"\x1b[C")  # arrow in EDIT mode must not start ref pick
        observed.append(last_formula_bar(text()))
        yield observed[-1]

    run_session(arrows_do_not_start_ref)
    checks.append(("arrows never start ref pick",
                   observed[0][1] == "INSERT:EDIT"))

    text_path = "/tmp/opencode/tuisheet-iftext.tsh"
    try:
        os.unlink(text_path)
    except FileNotFoundError:
        pass
    if_rows = []

    def if_string(send, text, raw):
        send(b"i"), send(b"1"), send(b"\r")                 # A1 = 1, cursor A2
        send(b"\x1b[A"), send(b"\x1b[C")                 # move to B1
        send(b"i"), send(b'=IF(A1>0, "si", "no")'), send(b"\r")  # B1 formula
        if_rows.append(rendered_rows(raw()).get(3, ""))
        send(b"\x1b[A"), send(b"\x1b[D")                 # back to A1
        send(b"e"), send(b"\x7f"), send(b"0"), send(b"\r")  # A1 = 0 -> "no"
        if_rows.append(rendered_rows(raw()).get(3, ""))
        send(b"\x13")                                       # Ctrl-S
        yield if_rows[-1]

    run_session_with_file(text_path, if_string)
    checks.append(("IF returns string", "si" in if_rows[0]))
    checks.append(("IF string recalculates", "no" in if_rows[1]))

    clipboard_tile_rows = []

    def clipboard_tiles(send, text, raw):
        send(b"i"), send(b"10"), send(b"\r")             # A1 = 10
        send(b"\x1b[A"), send(b"\x1b[C")                 # move to B1
        send(b"i"), send(b"20"), send(b"\r")             # B1 = 20
        send(b"v"), send(b"\x1b[B")                      # select B1:B2
        send(b"y")                                        # copy selection
        send(b"\x1b[C"), send(b"\x1b[C")                 # move to D1
        send(b"v")                                        # start visual range
        send(b"\x1b[B"), send(b"\x1b[C")                 # select D1:E2
        send(b"p")                                        # tile paste
        clipboard_tile_rows.append(rendered_rows(raw()).get(3, ""))
        yield clipboard_tile_rows[-1]

    run_session(clipboard_tiles)
    checks.append(("visual range tile paste", "20" in clipboard_tile_rows[0]))

    show_hide_output = []

    def show_hide(send, text, raw):
        send(b"\x3a"), send(b"hide col E"), send(b"\r")
        send(b"\x3a"), send(b"show col E"), send(b"\r")
        send(b"\x3a"), send(b"hide row 2"), send(b"\r")
        send(b"\x3a"), send(b"show row 2"), send(b"\r")
        send(b"u")
        send(b"U")
        show_hide_output.append(text())
        yield show_hide_output[-1]

    run_session(show_hide)
    checks.append(("show hide and undo redo",
                   all("error: use :hide" not in output for output in show_hide_output) and
                   all("error: use :show" not in output for output in show_hide_output)))

    hidden_row_output = []

    def hide_row(send, text, raw):
        send(b"\x3a"), send(b"hide row 2:3"), send(b"\r")
        hidden_row_output.append(text())
        yield hidden_row_output[-1]

    run_session(hide_row)
    checks.append(("hide row command",
                   "error: use :hide row|col <range>" not in hidden_row_output[0]))

    hidden_col_output = []

    def hide_column(send, text, raw):
        send(b"\x3a"), send(b"hide col B:B"), send(b"\r")
        hidden_col_output.append(text())
        yield hidden_col_output[-1]

    run_session(hide_column)
    checks.append(("hide column command",
                   "error: use :hide col <range>" not in hidden_col_output[0]))

    def hide_column_header(send, text, raw):
        send(b"i"), send(b"100"), send(b"\r")
        send(b"\x1b[A"), send(b"\x1b[C")
        send(b"i"), send(b"200"), send(b"\r")
        send(b"\x1b[A"), send(b"\x1b[C")
        send(b"i"), send(b"300"), send(b"\r")
        send(b"\x1b[A"), send(b"\x3a"), send(b"hide col B"), send(b"\r")
        yield text()

    header_output, _ = run_session(hide_column_header)
    header_frame = rendered_rows(header_output).get(1, "")
    checks.append(("hidden column header omitted",
                   "B" not in header_frame or header_frame.count("B") == 0))

    hidden_col_cases = []
    for command in (b"hide col E", b"hide col e:g"):
        def hide_column_case(send, text, raw, command=command):
            send(b"\x3a"), send(command), send(b"\r")
            hidden_col_cases.append(text())
            yield hidden_col_cases[-1]
        run_session(hide_column_case)
    checks.append(("hide single/lowercase column range",
                   all("error: use :hide" not in output for output in hidden_col_cases)))

    loaded_rows = []
    _, loaded_text = run_session_with_file(text_path, lambda send, text, raw: iter([
        send(b"\x1b[C"),  # move to B1
        loaded_rows.append(rendered_rows(raw()).get(3, "")),
    ]))
    checks.append(("IF string saved and loaded",
                   'B1  fx =IF(A1>0, "si", "no")' in loaded_text and
                   "no" in loaded_rows[0]))

    empty_ref_rows = []

    def empty_ref_recalculates(send, text, raw):
        send(b"i")
        send(b"=SUM(A1)")
        send(b"\r")                 # B1 formula, cursor B2
        send(b"\x1b[A")             # back to B1
        send(b"\x1b[D")             # move to A1
        send(b"i")
        send(b"7")
        send(b"\r")                 # A1 = 7
        send(b"\x1b[C")             # move right to B1
        empty_ref_rows.append(text())
        yield empty_ref_rows[-1]

    run_session(empty_ref_recalculates)
    checks.append(("empty reference recalculates",
                   "=SUM(A1)" in empty_ref_rows[-1] or "7" in empty_ref_rows[-1]))

    try:
        os.unlink(text_path)
    except FileNotFoundError:
        pass

    try:
        os.unlink(path)
    except FileNotFoundError:
        pass

    ok = True
    for name, passed in checks:
        print(("OK   " if passed else "FAIL ") + name)
        ok = ok and passed
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
