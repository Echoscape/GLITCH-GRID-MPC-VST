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
