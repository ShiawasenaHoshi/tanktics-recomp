import os
import struct
import tempfile

from tools.mds_tracks import SESSION_FMT, TRACK_BLOCK, CD_AUDIO_SECTOR, MODE_AUDIO, extract, read_tracks

PREGAP = 150


def _track_block(mode, point, sector_size, lba, offset):
    b = bytearray(TRACK_BLOCK)
    b[0] = mode
    b[4] = point
    struct.pack_into("<H", b, 0x10, sector_size)
    struct.pack_into("<I", b, 0x24, lba)
    struct.pack_into("<Q", b, 0x28, offset)
    return bytes(b)


def _build_mds(tracks, extra_blocks=()):
    """tracks: list of (mode, point, sector_size, lba, offset); session at 0x60, blocks at 0x78."""
    sess = 0x60
    tracks_off = 0x78  # absolute, as in the real TANKTICS.mds
    base = tracks_off
    all_blocks = list(extra_blocks) + list(tracks)
    total = len(all_blocks)
    mds = bytearray(base + total * TRACK_BLOCK)
    struct.pack_into("<I", mds, 0x50, sess)
    struct.pack_into(
        SESSION_FMT,
        mds,
        sess,
        0,  # start
        0,  # end
        1,  # num
        total,  # total blocks (byte at +0x0a, as in the real disc)
        0,
        1,  # first track
        tracks[-1][1] if tracks else 1,  # last track
        0,  # pad
        tracks_off,
    )
    for i, spec in enumerate(all_blocks):
        mds[base + i * TRACK_BLOCK : base + (i + 1) * TRACK_BLOCK] = _track_block(*spec)
    return bytes(mds)


def test_read_tracks_and_extract():
    # Дорожки 1..3; lba 0 / 160 / 170 (= сдвиг 150 + 10 и + 20 секторов).
    lba1, lba2, lba3 = 0, PREGAP + 10, PREGAP + 20
    off2 = (lba2 - PREGAP) * CD_AUDIO_SECTOR
    off3 = (lba3 - PREGAP) * CD_AUDIO_SECTOR
    sec2, sec3 = 10, 7
    mds = _build_mds(
        [
            (0xEC, 1, 2352, lba1, 0),
            (MODE_AUDIO, 2, CD_AUDIO_SECTOR, lba2, off2),
            (MODE_AUDIO, 3, CD_AUDIO_SECTOR, lba3, off3),
        ]
    )
    tracks = read_tracks(mds)
    assert [t["number"] for t in tracks] == [1, 2, 3]
    assert tracks[1]["lba"] == lba2
    assert tracks[1]["offset"] == off2

    mdf_len = off3 + sec3 * CD_AUDIO_SECTOR
    mdf = bytearray(mdf_len)
    mdf[off2 : off2 + 4] = b"AUD2"
    mdf[off3 : off3 + 4] = b"AUD3"

    with tempfile.TemporaryDirectory() as tmp:
        mdf_path = os.path.join(tmp, "t.mdf")
        mds_path = os.path.join(tmp, "t.mds")
        open(mdf_path, "wb").write(mdf)
        open(mds_path, "wb").write(mds)
        out = os.path.join(tmp, "audio")
        extract(mds_path, mdf_path, out)

        assert os.path.getsize(os.path.join(out, "track02.pcm")) == sec2 * CD_AUDIO_SECTOR
        assert os.path.getsize(os.path.join(out, "track03.pcm")) == sec3 * CD_AUDIO_SECTOR
        assert open(os.path.join(out, "track02.pcm"), "rb").read(4) == b"AUD2"
        lines = open(os.path.join(out, "tracks.txt"), encoding="ascii").read().strip().splitlines()
        assert lines == [
            "1 %d %d" % (lba1, lba2 - lba1),
            "2 %d %d" % (lba2, sec2),
            "3 %d %d" % (lba3, sec3),
        ]


def test_next_offset_ignores_non_increasing_leadout():
    """Lead-out 0xA2 с offset 0 не обрезает последнюю аудиодорожку."""
    lba2, lba3 = PREGAP + 5, PREGAP + 15
    off2 = (lba2 - PREGAP) * CD_AUDIO_SECTOR
    off3 = (lba3 - PREGAP) * CD_AUDIO_SECTOR
    sec3 = 4
    mds = _build_mds(
        [(0xEC, 1, 2352, 0, 0), (MODE_AUDIO, 2, CD_AUDIO_SECTOR, lba2, off2), (MODE_AUDIO, 3, CD_AUDIO_SECTOR, lba3, off3)],
        extra_blocks=[(0, 0xA2, 0, 0, 0)],
    )
    mdf_len = off3 + sec3 * CD_AUDIO_SECTOR
    with tempfile.TemporaryDirectory() as tmp:
        open(os.path.join(tmp, "t.mdf"), "wb").write(b"\x00" * mdf_len)
        open(os.path.join(tmp, "t.mds"), "wb").write(mds)
        out = os.path.join(tmp, "audio")
        extract(os.path.join(tmp, "t.mds"), os.path.join(tmp, "t.mdf"), out)
        assert os.path.getsize(os.path.join(out, "track03.pcm")) == sec3 * CD_AUDIO_SECTOR