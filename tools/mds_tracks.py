"""Разбор Alcohol .mds и вырезание CD-аудиодорожек из парного .mdf."""
from __future__ import annotations

import os
import struct
import sys

SESSION_FMT = "<iiHBBHHII"
TRACK_BLOCK = 80
CD_AUDIO_SECTOR = 2352
MODE_AUDIO = 0xA9


def _session_off(mds: bytes) -> int:
    if len(mds) < 0x54:
        raise ValueError("mds too short")
    return struct.unpack_from("<I", mds, 0x50)[0]


def parse_blocks(mds: bytes) -> list[dict]:
    """Все блоки дорожек сессии (включая lead-in/out 0xA0..0xA2)."""
    sess = _session_off(mds)
    need = sess + struct.calcsize(SESSION_FMT)
    if need > len(mds):
        raise ValueError("session header past end of mds")
    (_start, _end, _num, total, _b5, _first, _last, _pad, tracks_off) = struct.unpack_from(
        SESSION_FMT, mds, sess
    )
    base = tracks_off  # absolute file offset (Alcohol MDS)
    out: list[dict] = []
    for i in range(total):
        bo = base + i * TRACK_BLOCK
        if bo + TRACK_BLOCK > len(mds):
            break
        b = mds[bo : bo + TRACK_BLOCK]
        out.append(
            {
                "mode": b[0],
                "point": b[4],
                "sector_size": struct.unpack_from("<H", b, 0x10)[0],
                "lba": struct.unpack_from("<I", b, 0x24)[0],
                "offset": struct.unpack_from("<Q", b, 0x28)[0],
            }
        )
    return out


def read_tracks(mds_bytes: bytes) -> list[dict]:
    """Дорожки с 1 <= point <= 99, по возрастанию point."""
    blocks = parse_blocks(mds_bytes)
    tracks = [dict(b, number=b["point"]) for b in blocks if 1 <= b["point"] <= 99]
    tracks.sort(key=lambda t: t["number"])
    return tracks


def _next_offset(blocks: list[dict], offset: int, mdf_size: int) -> int:
    greater = [b["offset"] for b in blocks if b["offset"] > offset]
    if greater:
        return min(greater)
    return mdf_size


def _sectors_for_track(track: dict, tracks: list[dict], blocks: list[dict], mdf_size: int) -> int:
    if track["mode"] == MODE_AUDIO and track["sector_size"] == CD_AUDIO_SECTOR:
        end = _next_offset(blocks, track["offset"], mdf_size)
        return (end - track["offset"]) // CD_AUDIO_SECTOR
    n = track["number"]
    nxt = [t for t in tracks if t["number"] > n]
    if not nxt:
        raise ValueError("no following track for data sector count")
    return nxt[0]["lba"] - track["lba"]


def extract(mds_path: str, mdf_path: str, out_dir: str) -> None:
    mds = open(mds_path, "rb").read()
    mdf_size = os.path.getsize(mdf_path)
    blocks = parse_blocks(mds)
    tracks = read_tracks(mds)
    os.makedirs(out_dir, exist_ok=True)
    lines: list[str] = []
    for t in tracks:
        lines.append("%d %d %d" % (t["number"], t["lba"], _sectors_for_track(t, tracks, blocks, mdf_size)))
        if t["mode"] == MODE_AUDIO and t["sector_size"] == CD_AUDIO_SECTOR:
            start = t["offset"]
            end = _next_offset(blocks, start, mdf_size)
            name = "track%02d.pcm" % t["number"]
            with open(mdf_path, "rb") as mdf, open(os.path.join(out_dir, name), "wb") as pcm:
                mdf.seek(start)
                left = end - start
                while left > 0:
                    chunk = mdf.read(min(left, 1 << 20))
                    if not chunk:
                        break
                    pcm.write(chunk)
                    left -= len(chunk)
    open(os.path.join(out_dir, "tracks.txt"), "w", encoding="ascii").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    extract(sys.argv[1], sys.argv[2], sys.argv[3])