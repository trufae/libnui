"""Exercise the interactive smoke demo in a pseudo-terminal."""
import fcntl
import os
import pty
import select
import signal
import struct
import subprocess
import sys
import termios
import time

backend = sys.argv[1] if len(sys.argv) > 1 else "term"
assert backend in ("term", "libvtk")
master, slave = pty.openpty()


def resize(rows, cols):
    size = struct.pack("HHHH", rows, cols, 0, 0)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, size)


def expect(text):
    output = bytearray()
    deadline = time.monotonic() + 3
    while text not in output:
        timeout = deadline - time.monotonic()
        if timeout <= 0 or not select.select([master], [], [], timeout)[0]:
            raise AssertionError((text, output))
        output.extend(os.read(master, 8192))


resize(24, 80)
before = termios.tcgetattr(slave)
env = dict(os.environ, TERM="xterm-256color", LC_ALL="en_US.UTF-8" if sys.platform == "darwin" else "C.UTF-8")
env.pop("NUI_TEST_HIDDEN", None)
env.pop("LINES", None)
env.pop("COLUMNS", None)
with subprocess.Popen([f"build/{backend}/smoke"], stdin=slave, stdout=slave,
                      stderr=slave, env=env) as demo:
    try:
        expect(b"root")
        # Replace the first character, then delete a whole UTF-8 character.
        os.write(master, "\t\x01X\x1b[3~\x05éä\x1b[D\x7f\x05!".encode())
        expect(b"!")
        time.sleep(0.05)
        resize(8 if backend == "term" else 16, 40)
        demo.send_signal(signal.SIGWINCH)
        expect("Xelloä!".encode())
        if backend == "term":
            os.write(master, b"\t\t")
            expect(b"Space toggle")
        else:
            # Each line of Notes is a separate native VTK entry.
            os.write(master, b"\t\t\t")
        os.write(master, b" ")
        time.sleep(0.05)
        resize(24, 80)
        demo.send_signal(signal.SIGWINCH)
        expect(b"[ ] Show canvas")
        if backend == "term":
            os.write(master, b"\x1b[Z" * 3 + b"\r")
        else:
            os.write(master, b"\x1b[21~")
            expect(b"Close")
            os.write(master, b"\r")
        expect(b"event loop passed")
        assert demo.wait(timeout=2) == 0
    finally:
        if demo.poll() is None:
            demo.kill()

after = termios.tcgetattr(slave)
# Darwin sets PENDIN when switching back to canonical mode.
for flags in (before, after):
    flags[3] &= ~getattr(termios, "PENDIN", 0)
assert after == before
os.close(master)
os.close(slave)
print("terminal interaction passed")
