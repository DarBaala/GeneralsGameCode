"""Texts_English.str: the English texts of Contra, read by the game when the player chose English (GameLanguage::getTextFile).

pack_contra_english.py <!!!!Contra009Final_Patch3_EN_Leikeze.ctr of the mod> <output file>
The output goes beside the archives of Contra (the folder of /DContraDir), the setup takes it from there. It belongs to the
authors of the mod, so it is not in git; contra-english-additions.str (here) holds the texts that it lacks.
"""
import os
import struct
import sys


def read(archive, wanted):
    with open(archive, "rb") as file:
        magic, _, count, _ = struct.unpack(">4sIII", file.read(16))
        if magic not in (b"BIGF", b"BIG4"):
            raise SystemExit("not an archive: " + archive)
        for _ in range(count):
            offset, size = struct.unpack(">II", file.read(8))
            name = b""
            while True:
                letter = file.read(1)
                if letter == b"\0":
                    break
                name += letter
            if name.decode("cp1252").lower() == wanted:
                file.seek(offset)
                return file.read(size)
    raise SystemExit("no " + wanted + " in " + archive)


def labels(text):
    found, state = [], 0
    for line in text.decode("cp1252").splitlines():
        line = line.strip()
        if state == 0 and line and not line.startswith("//"):
            found.append(line.lower())
            state = 1
        elif state == 1 and line.lower() == "end":
            state = 0
    if state:
        raise SystemExit("the last text has no END")
    return found


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    mod = read(sys.argv[1], "data\\generals.str")
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "contra-english-additions.str"), "rb") as file:
        ours = file.read()
    twice = set(labels(mod)) & set(labels(ours))
    if twice:
        raise SystemExit("in both files: " + ", ".join(sorted(twice)))
    text = mod.rstrip(b"\r\n\t ") + b"\r\n\r\n" + ours
    with open(sys.argv[2], "wb") as file:
        file.write(text)
    print("%d texts of the mod, %d of ours, %d bytes" % (len(labels(mod)), len(labels(ours)), len(text)))


main()
