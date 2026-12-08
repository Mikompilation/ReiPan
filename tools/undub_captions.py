"""Time the European voice captions to the Japanese voices, for the undub.

python tools/undub_captions.py EU JP [--out src/reipan/io/reipan_undub_captions.inc]

EU: the European disc (SLES-53825), JP: the Japanese one (SLPS-25544) -- each
a disc image (.iso) or the folder holding its IMG_BD.BIN and ZERO3.FHD.  Needs
numpy.  Writes the table reipan_undub.cpp applies to subtitle.obj when the
undub is on (see ReiPan_Undub_RetimeCaptions).

Every caption of subtitle.obj runs its lines -- a message, or a blank (-2), for
so many 30 Hz game frames -- against one voice stream.  The English captions
end about a tenth of a second after the English speech does; the Japanese
recordings run 0.44 to 3.1 times as long and pause in other places, and the
Japanese disc captions almost none of them.  So both recordings are decoded
(PS-ADPCM), their speech found (the level against the recording's own noise
floor), and each line boundary of the caption moved from the English recording
to the Japanese one, by three methods:

  * pauses: a boundary in an English pause goes to the Japanese pause that has
    spoken about the same share of the recording's speech, matched in order and
    one to one (a dynamic programme over the two lists of pauses), at the same
    place within it; any other boundary goes where the Japanese speech has
    reached the same share;
  * share: every boundary by the share of speech alone;
  * scaled: every boundary scaled by the ratio of the two recordings' lengths.

A boundary past the end of the English speech keeps its distance from the end
of the speech, and a line keeps at least min(its English length, 24 frames).
Each caption takes the method whose lines cover the most Japanese speech and
the least silence.
"""
import argparse
import json
import os
import struct
import sys
from pathlib import Path

import numpy as np

FPS = 30.0              # SubTitleMain counts game frames
HOP = 0.01              # speech envelope resolution, seconds
MIN_TEXT = 24           # frames a message line keeps at least
SKIP = 0.12             # cost of an English pause left unmatched
MAXD = 0.25             # pause matches further apart (share of speech) are not taken
KIND_ROWS = (45, 40, 12, 7, 108)    # subtitle.c's subtitle_data_num


# ---------------------------------------------------------------------------
#  Discs
# ---------------------------------------------------------------------------

class Disc:
    """IMG_BD.BIN and ZERO3.FHD of a disc image or a folder."""

    def __init__(self, where):
        where = Path(where)
        if where.is_dir():
            self.f = open(where / 'IMG_BD.BIN', 'rb')
            self.base = 0
            fhd = (where / 'ZERO3.FHD').read_bytes()
        else:
            self.f = open(where, 'rb')
            root = self._root()
            self.base = root['IMG_BD.BIN'][0]
            off, size = root['ZERO3.FHD']
            self.f.seek(off)
            fhd = self.f.read(size)
        self.entries = self._parse(fhd)
        self.by_path = {(e['path']): e for e in self.entries}

    def _root(self):
        f = self.f
        f.seek(16 * 2048)
        pvd = f.read(2048)
        if pvd[1:6] != b'CD001':
            raise SystemExit('not an ISO 9660 image')
        rec = pvd[156:156 + 34]
        lba, size = struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
        f.seek(lba * 2048)
        d = f.read(size)
        out, p = {}, 0
        while p < len(d):
            ln = d[p]
            if ln == 0:
                p = (p // 2048 + 1) * 2048
                continue
            flba, fsize = struct.unpack_from('<I', d, p + 2)[0], struct.unpack_from('<I', d, p + 10)[0]
            name = d[p + 33:p + 33 + d[p + 32]].decode('ascii', 'replace').split(';')[0]
            out[name] = (flba * 2048, fsize)
            p += ln
        return out

    @staticmethod
    def _parse(data):
        sig, _ver, _size, n, b_dec, _b_ext, b_stored, b_name, b_lba = struct.unpack_from('<9I', data, 0)
        if sig != 0x46484400:
            raise SystemExit('not a ZERO3.FHD')

        def cstr(off):
            return data[off:data.index(b'\0', off)].decode('ascii', 'replace') if off else ''
        out = []
        for i in range(n):
            fo, no = struct.unpack_from('<II', data, b_name + 8 * i)
            stored, = struct.unpack_from('<I', data, b_stored + 4 * i)
            out.append({'id': i, 'name': cstr(no), 'path': (cstr(fo) + cstr(no)).lower(),
                        'lba': struct.unpack_from('<I', data, b_lba + 4 * i)[0],
                        'size': struct.unpack_from('<I', data, b_dec + 4 * i)[0],
                        'stored': stored >> 1})
        return out

    def read(self, e):
        self.f.seek(self.base + e['lba'] * 2048)
        return self.f.read(e['stored'])


# ---------------------------------------------------------------------------
#  Captions and voices
# ---------------------------------------------------------------------------

def parse_captions(b):
    """{(kind, row): (stream file, [(msg, frames)...])}, the terminator left out."""
    out = {}
    for kind in range(5):
        table, = struct.unpack_from('<I', b, 4 * kind)
        for row in range(KIND_ROWS[kind]):
            at, = struct.unpack_from('<I', b, table + 4 * row)
            stream, = struct.unpack_from('<h', b, at)
            lines, p = [], at + 4
            while p + 4 <= len(b):
                msg, frames = struct.unpack_from('<hh', b, p)
                p += 4
                if msg in (-1, -3, -4):
                    break
                lines.append((msg, frames))
            out[(kind, row)] = (stream, lines)
    return out


F0 = (0, 60, 115, 98, 122)
F1 = (0, 0, -52, -55, -60)


def decode_mono(b):
    out = np.zeros(len(b) // 16 * 28)
    s1 = s2 = 0.0
    o = 0
    for i in range(0, len(b) - 15, 16):
        shift, f = b[i] & 15, (b[i] >> 4) & 7
        if f > 4:
            f = 0
        for j in range(14):
            byte = b[i + 2 + j]
            for nib in (byte & 15, byte >> 4):
                v = (((nib - 16) if nib >= 8 else nib) << 12) >> shift
                v = max(-32768.0, min(32767.0, v + (s1 * F0[f] + s2 * F1[f]) / 64.0))
                out[o] = v
                o += 1
                s2, s1 = s1, v
    return out[:o]


def decode_stream(hxd, body):
    """The stream's channels mixed down, and its rate."""
    num, = struct.unpack_from('<i', hxd, 8)
    interleave, = struct.unpack_from('<i', hxd, 0x14)
    rate, = struct.unpack_from('<i', hxd, 0x20)
    chans = [bytearray() for _ in range(num)]
    for k in range(0, len(body), interleave * num):
        for c in range(num):
            chans[c] += body[k + c * interleave:k + (c + 1) * interleave]
    pcm = [decode_mono(bytes(c)) for c in chans]
    m = min(len(p) for p in pcm)
    return np.mean([p[:m] for p in pcm], axis=0), rate


def speech(pcm, rate, rel=0.06, floor_mul=4.0, gap=0.18, minlen=0.06):
    hop = int(rate * HOP)
    n = len(pcm) // hop
    if n == 0:
        return []
    x = pcm[:n * hop].reshape(n, hop)
    env = np.sqrt((x * x).mean(axis=1))
    if env.max() <= 0:
        return []
    thr = max(env.max() * rel, np.percentile(env, 15) * floor_mul, 60.0)
    on = env > thr
    segs, i = [], 0
    while i < n:
        if on[i]:
            j = i
            while j < n and on[j]:
                j += 1
            segs.append([i * HOP, j * HOP])
            i = j
        else:
            i += 1
    merged = []
    for s in segs:
        if merged and s[0] - merged[-1][1] < gap:
            merged[-1][1] = s[1]
        else:
            merged.append(s)
    return [s for s in merged if s[1] - s[0] >= minlen]


# ---------------------------------------------------------------------------
#  Moving the boundaries
# ---------------------------------------------------------------------------

def pauses(segs):
    out, acc = [], 0.0
    for i in range(len(segs) - 1):
        acc += segs[i][1] - segs[i][0]
        out.append((segs[i][1], segs[i + 1][0], acc))
    return out


def speech_at(segs, t):
    s = 0.0
    for a, b in segs:
        if t <= a:
            break
        s += min(t, b) - a
    return s


def time_for(segs, s):
    acc = 0.0
    for a, b in segs:
        if acc + (b - a) >= s:
            return a + (s - acc)
        acc += b - a
    return segs[-1][1]


def match_pauses(pe, pj, tot_e, tot_j, maxd):
    n, m = len(pe), len(pj)
    dp = np.full((n + 1, m + 1), 1e9)
    dp[0, :] = 0.0
    back = {}
    for i in range(1, n + 1):
        fe = pe[i - 1][2] / tot_e
        for j in range(m + 1):
            best, how = dp[i - 1, j] + SKIP, ('skip', j)
            if j > 0:
                if dp[i, j - 1] < best:
                    best, how = dp[i, j - 1], ('carry', j - 1)
                d = abs(fe - pj[j - 1][2] / tot_j)
                if d <= maxd and dp[i - 1, j - 1] + d < best:
                    best, how = dp[i - 1, j - 1] + d, ('match', j - 1)
            dp[i, j] = best
            back[(i, j)] = how
    res, i, j = [None] * n, n, m
    while i > 0:
        how, k = back[(i, j)]
        if how == 'skip':
            i, j = i - 1, k
        elif how == 'carry':
            j = k
        else:
            res[i - 1] = k
            i, j = i - 1, k
    return res


def by_speech(lines, E, J, maxd):
    if not E or not J:
        return None
    tot_e = sum(b - a for a, b in E)
    tot_j = sum(b - a for a, b in J)
    PE, PJ = pauses(E), pauses(J)
    bounds, t = [], 0.0
    for _, f in lines:
        t += f / FPS
        bounds.append(t)
    used = sorted({k for k, (a, b, _) in enumerate(PE) for t in bounds if a <= t <= b})
    match = match_pauses([PE[k] for k in used], PJ, tot_e, tot_j, maxd) if maxd >= 0 else [None] * len(used)
    pmap = {k: match[i] for i, k in enumerate(used)}
    e_end, j_end = E[-1][1], J[-1][1]
    times = []
    for t in bounds:
        if t >= e_end:
            x = j_end + (t - e_end)
        else:
            x = None
            for k, (a, b, _) in enumerate(PE):
                if a <= t <= b and pmap.get(k) is not None:
                    aj, bj, _ = PJ[pmap[k]]
                    x = aj + ((t - a) / (b - a) if b > a else 0.5) * (bj - aj)
                    break
            if x is None:
                if t <= E[0][0]:
                    x = t * (J[0][0] / E[0][0]) if E[0][0] > 0 else 0.0
                else:
                    x = time_for(J, speech_at(E, t) / tot_e * tot_j)
        times.append(x)
    return to_frames(lines, times)


def to_frames(lines, times):
    out, prev = [], 0
    for (msg, f), x in zip(lines, times):
        least = min(f, MIN_TEXT) if msg >= 0 else 1
        n = max(least, int(round(x * FPS)) - prev, 1)
        out.append(min(n, 0x7fff))
        prev += n
    return out


def scaled(lines, ratio):
    out, prev, t = [], 0, 0
    for _, f in lines:
        t += f
        n = max(1, int(round(t * ratio)) - prev)
        out.append(min(n, 0x7fff))
        prev += n
    return out


def score(lines, frames, J):
    """Japanese speech under a message line, less the message time over silence."""
    if not J:
        return -1.0
    total_speech = sum(b - a for a, b in J)
    covered = shown = 0.0
    t = 0
    for (msg, _), f in zip(lines, frames):
        if msg >= 0:
            s, e = t / FPS, (t + f) / FPS
            shown += e - s
            covered += sum(max(0.0, min(b, e) - max(a, s)) for a, b in J)
        t += f
    return covered / total_speech - 0.5 * (shown - covered) / max(shown, 1e-9)


# ---------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('eu')
    ap.add_argument('jp')
    ap.add_argument('--out', default=str(Path(__file__).resolve().parent.parent /
                                         'src' / 'reipan' / 'io' / 'reipan_undub_captions.inc'))
    args = ap.parse_args()

    eu, jp = Disc(args.eu), Disc(args.jp)
    sub = next(e for e in eu.entries if e['name'] == 'subtitle.obj')
    captions = parse_captions(eu.read(sub))

    voices = {}

    def voice(disc, tag, stream):
        key = (tag, stream['path'])
        if key not in voices:
            header = disc.by_path[stream['path'][:-4] + '.hxd']
            pcm, rate = decode_stream(disc.read(header), disc.read(stream))
            voices[key] = speech(pcm, rate)
        return voices[key]

    rows = []
    picks = {}
    for (kind, row), (stream_no, lines) in sorted(captions.items()):
        if stream_no < 0 or not lines:
            continue
        mine = eu.entries[stream_no]
        theirs = jp.by_path.get(mine['path'])
        if mine['size'] == 0xffffffff or theirs is None or theirs['size'] == 0xffffffff:
            continue
        E, J = voice(eu, 'eu', mine), voice(jp, 'jp', theirs)
        cands = {'scaled': scaled(lines, theirs['size'] / mine['size'])}
        for name, maxd in (('pauses', MAXD), ('share', -1)):
            frames = by_speech(lines, E, J, maxd)
            if frames:
                cands[name] = frames
        best = max(cands, key=lambda k: (score(lines, cands[k], J), k == 'pauses'))
        picks[best] = picks.get(best, 0) + 1
        rows.append((kind, row, mine['name'], best, [f for _, f in lines], cands[best]))

    out = Path(args.out)
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// GENERATED by tools/undub_captions.py from the European and the Japanese\n'
                '// discs; do not edit by hand.  See that script for how the lines are timed.\n'
                '//\n'
                '// One entry per line of a caption of subtitle.obj, in order: its kind and\n'
                '// row, the line, its English frame count (as subtitle.obj has it, checked\n'
                '// before anything is changed) and the Japanese one.  The caption\'s voice\n'
                '// and the method that timed it follow the first line.\n')
        for kind, row, name, how, english, japanese in rows:
            for line, (a, b) in enumerate(zip(english, japanese)):
                note = f'  // {name}: {how}' if line == 0 else ''
                f.write(f'{{{kind}, {row}, {line}, {a}, {b}}},{note}\n')
    print(f'{len(rows)} captions ({", ".join(f"{k} {v}" for k, v in sorted(picks.items()))}) -> {out}')


if __name__ == '__main__':
    main()
