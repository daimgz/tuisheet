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

    drain(0.4)
    for step in steps(send, text):
        pass
    try:
        send(b"\x11", 0.2)
        os.waitpid(pid, 0)
    except Exception:
        pass
    return bytes(output), text()


def main():
    checks = []

    output, _ = run_session(lambda send, text: iter([
        send(b"i"),
        send(b"7"),
        send(b"\r"),
        send(b"\x1b[A"),
        send(b"9"),
        send(b"\x1b"),  # cancel edit
        send(b"\x1b"),  # back to normal
        send(b"v"),
        send(b"\x1b[B"),
        send(b"\x1b[C"),
        send(b"\x1b"),
    ]))
    checks += [
        ("start normal", b"[NORMAL]" in output),
        ("insert mode", b"[INSERT]" in output),
        ("visual mode", b"[VISUAL]" in output),
        ("visual selection highlight", b"\x1b[44;30m" in output),
    ]

    output, _ = run_session(lambda send, text: iter([
        send(b"i"),
        send(b"="),
        send(b"\x1b[B"),
        send(b"+"),
        send(b"1"),
    ]))
    checks.append(("formula ref in bar", b"A2" in output and b"[INSERT:EDIT]" in output))

    ok = True
    for name, passed in checks:
        print(("OK   " if passed else "FAIL ") + name)
        ok = ok and passed
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
