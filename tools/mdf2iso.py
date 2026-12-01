"""Извлекает дорожку данных (Mode 1 или Mode 2 Form 1, 2352 байта на сектор) из образа .mdf в ISO."""
import sys

SYNC = bytes([0x00] + [0xFF] * 10 + [0x00])


def convert(src, dst):
    n = 0
    with open(src, "rb") as f, open(dst, "wb") as o:
        while True:
            sec = f.read(2352)
            if len(sec) < 2352 or sec[:12] != SYNC:
                break
            mode = sec[15]
            if mode == 1:
                o.write(sec[16:2064])
            elif mode == 2:
                o.write(sec[24:2072])
            else:
                break
            n += 1
    return n


if __name__ == "__main__":
    count = convert(sys.argv[1], sys.argv[2])
    print("%d data sectors" % count)