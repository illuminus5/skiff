# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
"""Minimal LZ4 *block* format (no frame), written for the Felucca loader
wrapper: exact backward-DP optimal compressor and a decoder for self-checks.
Spec: https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md
(min match 4, last 5 bytes literals, last match starts >= 12 bytes before the end)."""


def _len_bytes(n):
    out = bytearray()
    while n >= 255:
        out.append(255)
        n -= 255
    out.append(n)
    return out


def _ext_len(n: int) -> int:
    return 0 if n < 15 else 1 + (n - 15) // 255


def compress(src: bytes) -> bytes:
    n = len(src)
    limit = max(0, n - 11)                          # last legal match start is n - 12 inclusive
    end_lim = n - 5                                 # last 5 bytes stay literals
    # For each position i < limit, find the longest valid match (1 <= off <= 65535,
    # overlapping allowed). Every offset costs 2 bytes, so any prefix length
    # 4 <= m <= max_ml[i] can reuse best_off[i] at the exact same cost.
    heads = {}
    max_ml = [0] * limit
    best_off = [0] * limit
    for i in range(limit):
        key = src[i:i + 4]
        prev = heads.get(key)
        if prev is not None:
            best_m = 0
            best_c = 0
            cap = end_lim - i
            for k in range(len(prev) - 1, -1, -1):
                c = prev[k]
                if i - c > 65535:
                    break
                if best_m and src[c + best_m] != src[i + best_m]:
                    continue
                m = 4
                while m < cap and src[c + m] == src[i + m]:
                    m += 1
                if m > best_m:
                    best_m = m
                    best_c = c
                    if m == cap:
                        break
            if best_m >= 4:
                max_ml[i] = best_m
                best_off[i] = i - best_c
            prev.append(i)
        else:
            heads[key] = [i]

    # Exact backward DP: dp[pos] = min encoded bytes for src[pos:n] starting a new
    # sequence at anchor=pos. Monotonic stack holds undominated match starts (v, i, m, off)
    # where v = i + match_cost[i]: if i1 < i2 and v1 <= v2, i1 dominates i2 for all pos <= i1.
    dp = [1 + _ext_len(n - pos) + (n - pos) for pos in range(n + 1)]
    choice = [None] * (n + 1)
    stack = []
    for pos in range(limit - 1, -1, -1):
        ml_max = max_ml[pos]
        if ml_max:
            off = best_off[pos]
            best_mc = 1 << 30
            best_m = 4
            for m in range(4, ml_max + 1):
                mc = 2 + _ext_len(m - 4) + dp[pos + m]
                if mc < best_mc:
                    best_mc = mc
                    best_m = m
            v = pos + best_mc
            while stack and stack[-1][0] >= v:
                stack.pop()
            stack.append((v, pos, best_m, off))
        best_c = dp[pos]
        best_ch = None
        for v, i, m, off in stack:
            c = 1 + _ext_len(i - pos) + v - pos
            if c < best_c:
                best_c = c
                best_ch = (i, m, off)
        dp[pos] = best_c
        choice[pos] = best_ch

    out = bytearray()
    pos = 0
    while True:
        ch = choice[pos]
        if ch is None:
            lit = src[pos:]                         # final literal run
            out.append(min(len(lit), 15) << 4)
            if len(lit) >= 15:
                out += _len_bytes(len(lit) - 15)
            out += lit
            break
        i, m, off = ch
        lit = src[pos:i]
        out.append((min(len(lit), 15) << 4) | min(m - 4, 15))
        if len(lit) >= 15:
            out += _len_bytes(len(lit) - 15)
        out += lit
        out += bytes((off & 0xFF, off >> 8))
        if m - 4 >= 15:
            out += _len_bytes(m - 4 - 15)
        pos = i + m
    return bytes(out)


def decompress(blk: bytes, prefix: bytes = b"") -> bytes:
    out, i = bytearray(prefix), 0
    while i < len(blk):
        tok = blk[i]
        i += 1
        ll = tok >> 4
        if ll == 15:
            while True:
                b = blk[i]
                i += 1
                ll += b
                if b != 255:
                    break
        out += blk[i:i + ll]
        i += ll
        if i >= len(blk):
            break
        off = blk[i] | blk[i + 1] << 8
        i += 2
        ml = tok & 15
        if ml == 15:
            while True:
                b = blk[i]
                i += 1
                ml += b
                if b != 255:
                    break
        ml += 4
        for _ in range(ml):
            out.append(out[-off])
    return bytes(out[len(prefix):])
