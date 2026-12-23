// effectrix_import.h - reads Sugar Bytes Effectrix 2 preset files for Glitch Grid.
//
// SPDX-License-Identifier: MIT
//
// Reverse-engineered from user-supplied preset files; no Sugar Bytes code is used.
//
// .sbe (full preset), little-endian 32-bit words:
//   word0 = file length in words, word1 = format version (2..9 seen), word2 = tempo (float), word3 = 44100.0f
//   15 lane blocks, each:  [laneId][size][0x0007D31B][1][12][0]  then 12 pattern entries:
//                          [1][0x0007F29C][count] then count x [0][0][firstStep][lastStep]
//   Lanes 0..12 are Looper A, Looper B, Grain, Ring, Vinyl, Spectrum, Tonalizer, Crush, Filter, Phaser,
//   Modulation, Delay, Reverb; lane 13 is the global loop lane (pattern 1 holds one block 0..loopEnd);
//   lane 14 is Level. Parameter triples (id, 1, value) and modulation records sit between the lanes.
//   The file ends with length-prefixed strings: the preset title, then the 14 per-effect preset names,
//   optionally followed by the clock source ("Host").
// .scs (single-effect preset, here Crush): [len][2][tempo][44100][...] then triples (69..74, 1, value).
//
// .sbe2 (Effectrix 2.x full preset): 24-byte header [fileWords][24][tempo f][sampleRate f][magic][rawBytes]
//   followed by a zlib stream. Inflated, it is 32-bit words: [5][24][0][version][12] then 168 lane records,
//   pattern-major (pattern p, lane l at index p*14 + l; lanes in Glitch Grid order, Level last):
//     empty lane:  [-1][0][0][369 parameter words]                    (372 words)
//     with blocks: [count] then count x ([first][last][369 parameter words][blockId])
//   Then 14 lane-order pairs, the selected pattern index, and 12 x [loopStart][loopLen][resolution]
//   (resolution 1 = 1/4, 2 = 1/8, ...). The preset title is the last length-prefixed string.

#ifndef GG_EFFECTRIX_IMPORT_H
#define GG_EFFECTRIX_IMPORT_H

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace efx {

constexpr int kLanes = 14, kPatterns = 12;

struct Preset {
    std::string title;
    std::string fxName[kLanes];          // per-effect preset names ("default" when unnamed)
    uint32_t mask[kPatterns][kLanes] = {};   // bit s = step s active
    uint32_t start[kPatterns][kLanes] = {};  // bit s = a block starts at step s
    int loopLen = 32;
    float tempo = 120.f;
    // .sbe2 only
    int selPattern = 0;                  // pattern shown when the preset was saved (0-based)
    int res = -1;                        // Effectrix resolution code of that pattern, -1 = unknown
};

inline uint32_t rd32(const std::vector<uint8_t>& d, size_t byteOff)
{
    uint32_t v; std::memcpy(&v, d.data() + byteOff, 4); return v;
}

inline bool isPrintable(const std::vector<uint8_t>& d, size_t a, size_t n)
{
    for (size_t i = 0; i < n; ++i) { uint8_t c = d[a + i]; if (c < 32 || c > 126) return false; }
    return true;
}

// Length-prefixed strings in the last `tailBytes` of the file, scanning byte by byte.
inline std::vector<std::string> tailStrings(const std::vector<uint8_t>& d, size_t tailBytes)
{
    std::vector<std::string> out;
    size_t j = d.size() > tailBytes ? d.size() - tailBytes : 0;
    while (j + 4 < d.size())
    {
        uint32_t L = rd32(d, j);
        if (L >= 2 && L <= 40 && j + 4 + L <= d.size() && isPrintable(d, j + 4, L))
        { out.emplace_back((const char*)d.data() + j + 4, L); j += 4 + L; }
        else ++j;
    }
    return out;
}

inline bool parseSbe(const std::vector<uint8_t>& d, Preset& p)
{
    const size_t n = d.size() / 4;
    if (n < 64) return false;
    auto w = [&](size_t i) -> uint32_t { return i < n ? rd32(d, i * 4) : 0u; };
    if (w(3) != 0x472C4400u) return false;                       // 44100.0f
    { uint32_t t = w(2); std::memcpy(&p.tempo, &t, 4); }
    const uint32_t kLaneTag = 0x0007D31Bu, kPatTag = 0x0007F29Cu;
    int lane = 0;
    size_t i = 0;
    while (i + 6 < n && lane < 15)
    {
        if (!(w(i + 2) == kLaneTag && w(i + 3) == 1 && w(i + 4) == 12)) { ++i; continue; }
        size_t j = i + 6; bool ok = true;
        uint32_t m[kPatterns] = {}, s[kPatterns] = {};
        for (int k = 0; k < kPatterns && ok; ++k)
        {
            if (w(j) != 1 || w(j + 1) != kPatTag || w(j + 2) > 32) { ok = false; break; }
            const uint32_t c = w(j + 2);
            for (uint32_t b = 0; b < c; ++b)
            {
                uint32_t a = w(j + 3 + 4 * b + 2), e = w(j + 3 + 4 * b + 3);
                if (a > 31 || e > 31 || e < a) continue;
                s[k] |= 1u << a;
                for (uint32_t st = a; st <= e; ++st) m[k] |= 1u << st;
            }
            j += 3 + 4 * c;
        }
        if (!ok) { ++i; continue; }
        if (lane == 13)
        {   // global loop lane: pattern 1's last block end = loop length - 1
            int last = -1; for (int st = 31; st >= 0; --st) if (m[0] >> st & 1) { last = st; break; }
            if (last >= 0) p.loopLen = last + 1;
        }
        else
        {
            const int e = lane < 13 ? lane : 13;   // file lane 14 = Level
            for (int k = 0; k < kPatterns; ++k) { p.mask[k][e] = m[k]; p.start[k][e] = s[k]; }
        }
        ++lane; i = j;
    }
    if (lane < 15) return false;
    std::vector<std::string> s = tailStrings(d, 1500);
    if (!s.empty() && s.back() == "Host") s.pop_back();
    if (s.size() >= 15)
    {
        const size_t b = s.size() - 15;
        p.title = s[b];
        for (int e = 0; e < kLanes; ++e) p.fxName[e] = s[b + 1 + (size_t)e];
    }
    return true;
}

// ---- minimal raw-DEFLATE decoder (RFC 1951), for .sbe2 ----
struct Inflater {
    const uint8_t* in; size_t n, pos = 0; uint32_t bitbuf = 0; int bitcnt = 0; bool err = false;
    std::vector<uint8_t>& out; size_t limit;
    Inflater(const uint8_t* i, size_t len, std::vector<uint8_t>& o, size_t lim) : in(i), n(len), out(o), limit(lim) {}
    int bits(int need)
    {
        uint32_t v = bitbuf;
        while (bitcnt < need)
        {
            if (pos >= n) { err = true; return 0; }
            v |= (uint32_t)in[pos++] << bitcnt; bitcnt += 8;
        }
        bitbuf = v >> need; bitcnt -= need;
        return (int)(v & ((1u << need) - 1u));
    }
    struct Huff { short count[16]; short sym[320]; };
    static bool build(Huff& h, const short* len, int nsym)
    {
        short offs[16];
        for (int i = 0; i < 16; ++i) h.count[i] = 0;
        for (int s = 0; s < nsym; ++s) h.count[len[s]]++;
        if (h.count[0] == nsym) return true;
        int left = 1;
        for (int i = 1; i < 16; ++i) { left <<= 1; left -= h.count[i]; if (left < 0) return false; }
        offs[1] = 0;
        for (int i = 1; i < 15; ++i) offs[i + 1] = (short)(offs[i] + h.count[i]);
        for (int s = 0; s < nsym; ++s) if (len[s]) h.sym[offs[len[s]]++] = (short)s;
        return true;
    }
    int decode(const Huff& h)
    {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l)
        {
            code |= bits(1); if (err) return -1;
            const int c = h.count[l];
            if (code - c < first) return h.sym[index + (code - first)];
            index += c; first += c; first <<= 1; code <<= 1;
        }
        err = true; return -1;
    }
    bool codes(const Huff& lc, const Huff& dc)
    {
        static const short lb[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
        static const short le[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
        static const short db[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
        static const short de[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
        for (;;)
        {
            int sym = decode(lc); if (err || sym < 0) return false;
            if (sym < 256) { if (out.size() >= limit) return false; out.push_back((uint8_t)sym); continue; }
            if (sym == 256) return true;
            sym -= 257; if (sym >= 29) return false;
            const int len = lb[sym] + bits(le[sym]);
            const int ds = decode(dc); if (err || ds < 0 || ds >= 30) return false;
            const size_t dist = (size_t)(db[ds] + bits(de[ds]));
            if (err || dist > out.size() || out.size() + (size_t)len > limit) return false;
            for (int i = 0; i < len; ++i) out.push_back(out[out.size() - dist]);
        }
    }
    bool run()
    {
        int last;
        do {
            last = bits(1); const int type = bits(2); if (err) return false;
            if (type == 0)
            {
                bitbuf = 0; bitcnt = 0;
                if (pos + 4 > n) return false;
                const unsigned len = in[pos] | (in[pos + 1] << 8); pos += 4;
                if (pos + len > n || out.size() + len > limit) return false;
                out.insert(out.end(), in + pos, in + pos + len); pos += len;
            }
            else if (type == 1)
            {
                Huff lc, dc;
                {
                    short l[288]; int s = 0;
                    for (; s < 288; ++s) l[s] = s < 144 ? 8 : s < 256 ? 9 : s < 280 ? 7 : 8;
                    build(lc, l, 288); for (s = 0; s < 30; ++s) l[s] = 5; build(dc, l, 30);
                }
                if (!codes(lc, dc)) return false;
            }
            else if (type == 2)
            {
                static const short ord[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                const int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
                if (err || nlen > 286 || ndist > 30) return false;
                short l[320] = {};
                for (int i = 0; i < ncode; ++i) l[ord[i]] = (short)bits(3);
                Huff lc, dc;
                if (!build(lc, l, 19)) return false;
                int i = 0;
                while (i < nlen + ndist)
                {
                    int sym = decode(lc); if (err || sym < 0) return false;
                    if (sym < 16) { l[i++] = (short)sym; continue; }
                    int len = 0, rep;
                    if (sym == 16) { if (i == 0) return false; len = l[i - 1]; rep = 3 + bits(2); }
                    else if (sym == 17) rep = 3 + bits(3);
                    else rep = 11 + bits(7);
                    if (err || i + rep > nlen + ndist) return false;
                    while (rep--) l[i++] = (short)len;
                }
                if (l[256] == 0) return false;
                if (!build(lc, l, nlen) || !build(dc, l + nlen, ndist)) return false;
                if (!codes(lc, dc)) return false;
            }
            else return false;
        } while (!last);
        return true;
    }
};

inline bool parseSbe2(const std::vector<uint8_t>& d, Preset& p)
{
    if (d.size() < 32 || rd32(d, 4) != 24u || d[24] != 0x78) return false;
    const uint32_t raw = rd32(d, 20);
    if (raw < 62000u * 4u || raw > (1u << 24)) return false;
    { uint32_t t = rd32(d, 8); float f; std::memcpy(&f, &t, 4); if (f > 20.f && f < 999.f) p.tempo = f; }
    std::vector<uint8_t> u; u.reserve(raw);
    Inflater inf(d.data() + 26, d.size() - 26, u, raw);
    if (!inf.run() || u.size() < raw) return false;
    const size_t n = u.size() / 4;
    auto w = [&](size_t i) -> int32_t { return i < n ? (int32_t)rd32(u, i * 4) : 0; };
    if (w(0) != 5 || w(1) != 24 || w(4) != kPatterns) return false;
    constexpr size_t kPar = 369;
    size_t pos = 5;
    for (int li = 0; li < kPatterns * kLanes; ++li)
    {
        if (pos + 372 > n) return false;
        const int32_t c = w(pos);
        if (c == -1) { pos += 372; continue; }
        if (c < 1 || c > 32) return false;
        const int pat = li / kLanes, lane = li % kLanes;
        size_t q = pos + 1;
        for (int32_t b = 0; b < c; ++b)
        {
            if (q + 2 + kPar + 1 > n) return false;
            const int32_t a = w(q), e = w(q + 1);
            if (a < 0 || e < a || e > 31) return false;
            p.start[pat][lane] |= 1u << a;
            for (int32_t st = a; st <= e; ++st) p.mask[pat][lane] |= 1u << st;
            q += 2 + kPar + 1;
        }
        pos = q;
    }
    // trailer: 14 lane-order pairs, selected pattern, 12 x [loopStart][loopLen][res]
    if (pos + 29 + 36 > n) return false;
    const int sel = w(pos + 28);
    p.selPattern = (sel >= 0 && sel < kPatterns) ? sel : 0;
    const size_t pt = pos + 29;
    for (int k = 0; k < kPatterns; ++k)
    {
        const int32_t ls = w(pt + 3 * k), ll = w(pt + 3 * k + 1);
        if (ls > 0 && ls < 32)
        {   // rotate so the pattern's loop starts on step 1
            for (int l = 0; l < kLanes; ++l)
            {
                const uint32_t m = p.mask[k][l], s = p.start[k][l];
                p.mask[k][l] = (m >> ls) | (m << (32 - ls));
                p.start[k][l] = (s >> ls) | (s << (32 - ls));
            }
        }
        if (k == p.selPattern)
        {
            if (ll >= 1 && ll <= 32) p.loopLen = ll;
            p.res = w(pt + 3 * k + 2);
        }
    }
    std::vector<std::string> s = tailStrings(u, 400);
    if (!s.empty()) p.title = s.back();
    return true;
}

// .scs single-effect preset: returns up to 8 (id, value) pairs.
struct Scs { int ids[8]; float vals[8]; int n = 0; };
inline bool parseScs(const std::vector<uint8_t>& d, Scs& out)
{
    const size_t n = d.size() / 4;
    if (n < 12 || rd32(d, 12) != 0x472C4400u) return false;
    out.n = 0;
    for (size_t i = 5; i + 2 < n && out.n < 8; ++i)
    {
        uint32_t id = rd32(d, i * 4), one = rd32(d, (i + 1) * 4);
        if (id >= 1 && id < 400 && one == 1)
        {
            float v; uint32_t raw = rd32(d, (i + 2) * 4); std::memcpy(&v, &raw, 4);
            if ((v == 0.f || v > 1e-6f) && v <= 1.f) { out.ids[out.n] = (int)id; out.vals[out.n] = v; ++out.n; i += 2; }
        }
    }
    return out.n > 0;
}

} // namespace efx

#endif
