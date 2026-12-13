#!/usr/bin/env python3
"""Builds assets/worldwide.pk3 from assets/worldwide/, in the order of assets/worldwide.lst.

    python release/build_worldwide_pk3.py                 # assets/worldwide.pk3
    python release/build_worldwide_pk3.py --console out   # the console variant, to out
    python release/build_worldwide_pk3.py --old old.pk3   # also check against an older pk3

The list gives the order of the entries, which matters to the game: a P_SKIN takes the
lumps after it up to an empty one. So the list ends with the retouched skin frames
(R_SKIN folders, drawn by the "Retouched Sprites" option), after an empty folder entry
that closes the P_SKIN range before them. The console builds have no code for those
frames: their variant stops at the "console" line, and is a prefix of the full pk3.

The same files give the same bytes: fixed dates, fixed compression, the list's order.
Checks: every listed file exists and every file is listed, the console variant is the
start of the full pk3, and with --old the old pk3's entries come first, unchanged."""
import argparse, glob, io, os, sys, zipfile, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "worldwide")
LIST = os.path.join(ROOT, "assets", "worldwide.lst")
OUT = os.path.join(ROOT, "assets", "worldwide.pk3")
CONSOLE_MARK = "console"
DATE = (1980, 1, 1, 0, 0, 0)


def read_list():
    """(entries, console count): an entry is a path under assets/worldwide/, or a folder
    entry (ends with /, written empty). A line with a * takes the files it matches, in
    name order, that no line before named."""
    entries, console = [], None
    with open(LIST, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line.strip() or line.startswith("#"):
                continue
            if line.strip() == CONSOLE_MARK:
                console = len(entries)
                continue
            if "*" in line:
                found = sorted(os.path.relpath(p, SRC).replace(os.sep, "/")
                               for p in glob.glob(os.path.join(SRC, line)) if os.path.isfile(p))
                entries += [p for p in found if p not in entries]
                continue
            entries.append(line)
    if console is None:
        sys.exit("worldwide.lst: no '%s' line" % CONSOLE_MARK)
    return entries, console


def build(entries):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for name in entries:
            info = zipfile.ZipInfo(name, DATE)
            info.create_system = 0
            if name.endswith("/"):
                info.external_attr = 0x10  # MS-DOS directory
                z.writestr(info, b"")
                continue
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            with open(os.path.join(SRC, name), "rb") as f:
                z.writestr(info, f.read(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    return buf.getvalue()


def entries_of(data):
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        return [(i.filename, i.CRC, i.file_size) for i in z.infolist()]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--console", metavar="OUT", help="write the console variant (no retouched frames) to OUT")
    ap.add_argument("--old", metavar="PK3", help="check that this older pk3's entries come first, unchanged")
    a = ap.parse_args()

    entries, console = read_list()
    missing = [e for e in entries if not e.endswith("/") and not os.path.isfile(os.path.join(SRC, e))]
    if missing:
        sys.exit("Listed but not in assets/worldwide/: " + ", ".join(missing))
    on_disk = sorted(os.path.relpath(os.path.join(d, f), SRC).replace(os.sep, "/")
                     for d, _, fs in os.walk(SRC) for f in fs)
    unlisted = [p for p in on_disk if p not in entries]
    if unlisted:
        sys.exit("In assets/worldwide/ but not listed: " + ", ".join(unlisted))

    full = build(entries)
    small = build(entries[:console])
    fe, se = entries_of(full), entries_of(small)
    if fe[:len(se)] != se:
        sys.exit("The console variant is not the start of the full pk3")
    if a.old:
        with open(a.old, "rb") as f:
            oe = entries_of(f.read())
        if fe[:len(oe)] != oe or se[:len(oe)] != oe:
            sys.exit("The old pk3's entries do not come first, unchanged")
        print("old pk3: its %d entries come first, unchanged" % len(oe))

    target = a.console or OUT
    data = small if a.console else full
    with open(target, "wb") as f:
        f.write(data)
    count = console if a.console else len(entries)
    print("%s: %d entries, %d bytes, crc32 %08x" % (target, count, len(data), zlib.crc32(data)))


if __name__ == "__main__":
    main()
