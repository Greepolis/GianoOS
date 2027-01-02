#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Windows programs of somebody else's on our desktop, and a picture of each.

    windows-program.py <build dir> <dir> <out dir> <program.exe>[@<key>,<key>...]...

<dir> is where desktop-build.sh built labwc. The programs are started one after another
under it in the guest, each with six seconds to draw itself; <out dir> gets one .ppm a
program and the serial log, windows-program.log. A program that stops by itself is a
failure and its last words are printed: a function we do not have ends it with its name.

Keys are typed once the program is there, by QEMU's names (h, shift-h, ctrl-s, ret); "shot"
among them takes one more picture, <program>-1.ppm and on, and "wait" is a second. What a
program saved as C:\\tmp\\wp.txt is printed at the end.

Run by hand. Wine's own programs, which Ubuntu's libwine package has as real PE files,
are what it was written for (docs/abi/windows.md, "Programs of somebody else's"):

    W=/usr/lib/x86_64-linux-gnu/wine/x86_64-windows
    windows-program.py build-gcc-Release ~/desktop shots $W/winemine.exe $W/clock.exe
"""
import importlib.util
import os
import re
import shutil
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SECONDS = 6
# One after another: who is alive after its time is ended, which is 137.
EACH = """/trial/%(n)s & p=$!; echo WP_UP %(n)s; sleep %(s)d; echo WP_LOOK %(n)s
sleep %(k)d; kill -9 $p; wait $p; echo WP_RC %(n)s $?
[ -f /tmp/wp.txt ] && { echo "WP_SAVED $(cat /tmp/wp.txt)"; }
echo WP_DONE %(n)s
"""


def main(argv):
    if len(argv) < 5:
        print(__doc__)
        return 2
    build, where, out, programs = argv[1], argv[2], os.path.abspath(argv[3]), argv[4:]
    spec = importlib.util.spec_from_file_location("compositor_test", os.path.join(HERE, "compositor-test.py"))
    desk = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(desk)
    names = {os.path.basename(p.partition("@")[0]): p.partition("@")[0] for p in programs}
    keys = {os.path.basename(p.partition("@")[0]): [k for k in p.partition("@")[2].split(",") if k] for p in programs}
    os.makedirs(out, exist_ok=True)

    plain = desk.put

    def put(tree, name, text):
        plain(tree, name, text)
        if name == "trial/client.sh":
            for n, path in names.items():
                shutil.copyfile(path, os.path.join(tree, "trial", n))
                os.chmod(os.path.join(tree, "trial", n), 0o700)  # nosemgrep: python.lang.security.audit.insecure-file-permissions.insecure-file-permissions

    desk.put = put
    desk.CLIENT_WINDOWS = "#!/bin/sh\n" + "".join(EACH % {"n": n, "s": SECONDS, "k": 4 + len(keys[n]) * 0.4 + 3 * sum(k in ("shot", "wait") for k in keys[n])} for n in names) + "> /tmp/killed\nsleep 3\n"
    first = desk.load("first_boot", "scripts/dev/verify-first-boot.py")
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        m = first.Machine(desk.image(build, where, "labwc", tmp, True, "desk.exe"), tmp)
        try:
            for n in names:
                m.expect("WP_LOOK " + n, 120 + SECONDS)
                desk.shoot(m, os.path.join(out, n + ".ppm"))
                shots = 0
                for k in keys[n]:
                    if k == "shot":
                        shots += 1
                        desk.shoot(m, os.path.join(out, "%s-%d.ppm" % (n, shots)))
                    elif k == "wait":
                        time.sleep(1)
                    else:
                        m.monitor.sendall(b"sendkey %s\n" % k.encode())
                        time.sleep(0.25)
                m.expect("WP_DONE " + n, 60 + len(keys[n]))
                m.pump()
                rc = re.search(r"WP_RC %s (\d+)" % re.escape(n), m.text)
                # One that was typed to may have been closed, which is 0.
                alive = bool(rc) and rc.group(1) in ("137", "0" if keys[n] else "137")
                bad += not alive
                print("program=%s %s" % (n, "ok" if alive else "FAILED rc=%s" % (rc.group(1) if rc else "?")))
                if not alive:
                    said = m.text[m.text.rindex("WP_UP " + n):].splitlines()[1:]
                    print("\n".join("    " + line[:160] for line in said if "WP_" not in line and "EXEC" not in line)[:900])
        except RuntimeError as e:
            print("program=FAILED " + str(e).splitlines()[0])
            bad += 1
        finally:
            with open(os.path.join(out, "windows-program.log"), "w") as f:
                f.write(m.text)
            m.cut_power()
            for line in re.findall(r"WP_SAVED .*", m.text):
                print(line.strip())
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
