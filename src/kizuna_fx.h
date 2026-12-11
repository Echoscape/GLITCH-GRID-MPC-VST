// kizuna_fx.h - the 24 effect algorithms and the slot engine for Overdrive Kizuna.
//
// SPDX-License-Identifier: MIT
//
// Signal flow (per sample):
//   input -> slot[order[0]] -> slot[order[1]] -> ... -> slot[order[7]] -> global dry/wet -> gain -> master
// Each slot: effective knob k = knob + LFO*depth + envelope*amount (+ Dictator), per block.
//            k > threshold activates the slot (optionally quantised to the beat grid).
//            Each effect control value v[j] = clamp(ctrl[j] + amt[j]*k, 0, 1).
//            out = in + (wet - in) * fade * mix.   Delay/reverb types keep ringing (tail) after deactivation.
// All memory is allocated in prepare(); process paths never allocate.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>
#include <cstdio>

namespace kz {

constexpr int   kSlots = 8;
constexpr int   kNumFx = 24;
constexpr int   kBufLen = 1 << 17;          // 2.97 s at 44.1 kHz per channel per slot
constexpr int   kBufMask = kBufLen - 1;
constexpr int   kAuxLen = 8192;
constexpr int   kAuxMask = kAuxLen - 1;
constexpr float kPi = 3.14159265358979f, kTwoPi = 6.28318530717959f;

inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline float ftanh(float x) { x = clampf(x, -3.f, 3.f); float x2 = x * x; return x * (27.f + x2) / (27.f + 9.f * x2); }
inline float mtof(float m) { return 440.f * std::exp2((m - 69.f) / 12.f); }

// ------------------------------------------------------------------ musical tables
static const float kDivBeats[12] = {1.f / 16, 1.f / 8, 1.f / 6, 1.f / 4, 1.f / 3, 3.f / 8, 1.f / 2, 2.f / 3, 3.f / 4, 1.f, 2.f, 4.f};
static const char* kDivNames[12] = {"1/64", "1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4", "1/2", "1 Bar"};
static const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

// ------------------------------------------------------------------ effect definitions
enum Kind { KLin, KLog, KDiv, KSemi, KNote, KPct, KIdx, KPan, KSw, KDb, KArp, KVowel };
struct PDef { const char* ab; const char* full; Kind kind; float a, b; };
struct FxDef {
    const char* name; const char* modes[4]; int nModes;
    PDef p[4]; float defP[4]; float defA[4]; int defMode; float defMix; bool tail;
};
enum Fx { PatternDelay, ReverseDelay, PitchDelay, Flanger, Phaser, Tonalizer, Reverb, Freezeverb, Ringmod, Vocodizer,
          Levelizer, GuitarAmp, Looper, PitchLooper, PanLooper, Reactor, SliceArranger, Granulizer, Stutter, Vinylizer,
          Filter, FilterPattern, VowelFilter, Spectralizer };

static const FxDef kFx[kNumFx] = {
    {"PtrnDelay",  {"Straight", "PingPong", "Swing", nullptr}, 3, {{"Tm", "Time", KDiv, 1, 9}, {"Pt", "Pattern", KIdx, 1, 8}, {"Pi", "Pitch", KSemi, -12, 12}, {"Dc", "Decay", KPct, 0, 1}}, {.62f, .25f, .5f, .5f}, {0, 0, 0, .45f}, 1, .5f, true},
    {"RevDelay",   {"Normal", nullptr, nullptr, nullptr}, 1, {{"TL", "Time L", KDiv, 4, 10}, {"TR", "Time R", KDiv, 4, 10}, {"Fd", "Fade", KPct, 0, 1}, {"Fb", "Feedback", KPct, 0, 1}}, {.6f, .5f, .3f, .25f}, {0, 0, 0, .5f}, 0, .6f, true},
    {"PitchDly",   {"Semi", "Octave", "Free", nullptr}, 3, {{"TL", "Time L", KDiv, 2, 10}, {"TR", "Time R", KDiv, 2, 10}, {"Fb", "Feedback", KPct, 0, 1}, {"Pi", "Pitch", KSemi, -12, 12}}, {.5f, .62f, .4f, .79f}, {0, 0, .45f, 0}, 0, .55f, true},
    {"Flanger",    {"Flanger", "Chorus", nullptr, nullptr}, 2, {{"Dl", "Delay", KLog, .3f, 12}, {"Sp", "Spread", KPct, 0, 1}, {"Fb", "Feedback", KPan, -1, 1}, {"Fi", "Filter", KPan, -1, 1}}, {.15f, .3f, .82f, .5f}, {.75f, 0, 0, 0}, 0, .5f, false},
    {"Phaser",     {"4 Stage", "6 Stage", "8 Stage", nullptr}, 3, {{"Ph", "Phase", KLog, 80, 9000}, {"Fb", "Feedback", KPan, -1, 1}, {"Dp", "Depth", KPct, 0, 1}, {"Wd", "Width", KPct, 0, 1}}, {.08f, .8f, 1, .3f}, {.85f, 0, 0, 0}, 1, 1, false},
    {"Tonalizer",  {"Chromatic", "Major", "Minor", "Penta"}, 4, {{"NL", "Note L", KNote, 36, 84}, {"NR", "Note R", KNote, 36, 84}, {"Fb", "Feedback", KPct, 0, 1}, {"Hd", "Hold", KSw, 0, 1}}, {.5f, .6f, .55f, 0}, {0, 0, .4f, 0}, 1, .7f, true},
    {"Reverb",     {"Hall", "Bright", "Dark", nullptr}, 3, {{"Sz", "Size", KPct, 0, 1}, {"Tm", "Time", KLog, .3f, 15}, {"Rf", "Reflect", KPct, 0, 1}, {"In", "Input", KPct, 0, 1}}, {.6f, .45f, .5f, 1}, {0, .45f, 0, 0}, 0, .5f, true},
    {"Freezevrb",  {"Normal", nullptr, nullptr, nullptr}, 1, {{"Sz", "Size", KPct, 0, 1}, {"Dp", "Damp", KPct, 0, 1}, {"Wd", "Width", KPct, 0, 1}, {"Fz", "Freeze", KSw, 0, 1}}, {.7f, .35f, .8f, 0}, {0, 0, 0, .6f}, 0, .55f, true},
    {"Ringmod",    {"Sine", "Triangle", "Pulse", "Saw"}, 4, {{"Fq", "Freq", KLog, 20, 4000}, {"Dp", "Depth", KPct, 0, 1}, {"Sp", "Spread", KPct, 0, 1}, {"Tn", "Tone", KLog, 500, 18000}}, {.45f, 1, .15f, 1}, {.4f, 0, 0, 0}, 0, 1, false},
    {"Vocodizer",  {"Major", "Minor", "Fifths", "Octaves"}, 4, {{"Sd", "Sound", KPct, 0, 1}, {"Nt", "Note", KNote, 36, 72}, {"Vc", "Voices", KIdx, 1, 4}, {"Ar", "Arp", KArp, 0, 6}}, {.55f, .5f, 1, 0}, {.3f, 0, 0, 0}, 0, 1, false},
    {"Levelizer",  {"Normal", "Hard", "Absurd", nullptr}, 3, {{"Vo", "Volume", KDb, -40, 6}, {"Pn", "Pan", KPan, -1, 1}, {"Cr", "Crush", KPct, 0, 1}, {"SR", "Rate Rdx", KPct, 0, 1}}, {.87f, .5f, 0, 0}, {0, 0, .65f, .5f}, 0, 1, false},
    {"GuitarAmp",  {"Stereo", "Mono", nullptr, nullptr}, 2, {{"Dr", "Drive", KPct, 0, 1}, {"Lo", "Low", KDb, -12, 12}, {"Md", "Mid", KDb, -12, 12}, {"Hi", "High", KDb, -12, 12}}, {.25f, .55f, .5f, .58f}, {.65f, 0, 0, 0}, 0, 1, false},
    {"Looper",     {"Sync", "Free", nullptr, nullptr}, 2, {{"Sz", "Size", KDiv, 1, 11}, {"Sw", "Swing", KPct, 0, 1}, {"Tr", "Trigger", KSw, 0, 1}, {"Am", "Amp", KPct, 0, 1}}, {.8f, 0, 0, 1}, {-.6f, 0, 0, 0}, 0, 1, false},
    {"PitchLoop",  {"Step", "Glide", nullptr, nullptr}, 2, {{"Sz", "Size", KDiv, 1, 11}, {"Pt", "Pattern", KIdx, 1, 8}, {"Tr", "Trigger", KSw, 0, 1}, {"Dc", "Decay", KPct, 0, 1}}, {.8f, .3f, 0, 1}, {-.4f, 0, 0, 0}, 0, 1, false},
    {"PanLooper",  {"Normal", nullptr, nullptr, nullptr}, 1, {{"Sz", "Size", KDiv, 1, 11}, {"Am", "Amp", KPct, 0, 1}, {"Pn", "Pan", KPct, 0, 1}, {"Pi", "Pitch", KSemi, -12, 12}}, {.8f, 1, .8f, .5f}, {-.5f, 0, 0, 0}, 0, 1, false},
    {"Reactor",    {"Freeze", "Repeat", nullptr, nullptr}, 2, {{"Ac", "Active", KPct, 0, 1}, {"Ho", "Holdtime", KDiv, 1, 10}, {"Sp", "Speed", KDiv, 0, 6}, {"Pi", "Pitch", KSemi, -12, 12}}, {.5f, .6f, .5f, .5f}, {.4f, 0, 0, 0}, 0, 1, false},
    {"SliceArr",   {"1/16", "1/8", nullptr, nullptr}, 2, {{"Pt", "Pattern", KIdx, 1, 12}, {"F1", "Fill 1", KPct, 0, 1}, {"F2", "Fill 2", KPct, 0, 1}, {"Dc", "Decay", KPct, 0, 1}}, {.15f, 0, 0, 1}, {.5f, 0, 0, 0}, 0, 1, false},
    {"Granulizr",  {"Forward", "Backward", "PingPong", nullptr}, 3, {{"Ps", "Position", KPct, 0, 1}, {"Gs", "Grainsize", KLog, 10, 250}, {"Ds", "Distance", KPct, 0, 1}, {"Pi", "Pitch", KSemi, -12, 12}}, {.15f, .45f, .5f, .5f}, {.5f, 0, 0, 0}, 0, 1, false},
    {"Stutter",    {"Straight", "Shuffle", "Swing", nullptr}, 3, {{"Sz", "Size", KDiv, 0, 9}, {"Dc", "Decay", KPct, 0, 1}, {"Sh", "Shape", KPan, -1, 1}, {"Pn", "Pan", KPct, 0, 1}}, {.7f, 1, .5f, 0}, {-.55f, 0, 0, 0}, 0, 1, false},
    {"Vinylizer",  {"Stop", "Scratch", nullptr, nullptr}, 2, {{"Sz", "Size", KDiv, 3, 11}, {"Sl", "Slow Down", KPct, 0, 1}, {"Dn", "Downslope", KDiv, 1, 11}, {"Up", "Upslope", KDiv, 1, 11}}, {.5f, 1, .6f, .35f}, {0, 0, 0, 0}, 0, 1, false},
    {"Filter",     {"Low Pass", "High Pass", "Band Pass", "Comb"}, 4, {{"CL", "Cutoff", KLog, 30, 18000}, {"Sp", "Cutoff R", KPan, -1, 1}, {"RL", "Reso L", KPct, 0, 1}, {"RR", "Reso R", KPct, 0, 1}}, {1, .5f, .3f, .3f}, {-.7f, 0, 0, 0}, 0, 1, false},
    {"FiltPtrn",   {"Low Pass", "Band Pass", "High Pass", nullptr}, 3, {{"Pt", "Pattern", KIdx, 1, 10}, {"Rs", "Resonance", KPct, 0, 1}, {"Sp", "Sweepspeed", KDiv, 1, 9}, {"Rg", "Sweeprange", KPct, 0, 1}}, {.3f, .55f, .45f, .7f}, {0, 0, 0, .3f}, 0, 1, false},
    {"Vowel",      {"Female", "Male", "Robot", nullptr}, 3, {{"VA", "Vowel A", KVowel, 0, 4}, {"VB", "Vowel B", KVowel, 0, 4}, {"Mx", "Mix", KPct, 0, 1}, {"Rs", "Resonance", KPct, 0, 1}}, {0, .75f, 0, .5f}, {0, 0, 1, 0}, 0, 1, false},
    {"Spectral",   {"Harmonic", "Major", "Minor", "Fifths"}, 4, {{"Dt", "Detune", KPct, 0, 1}, {"Fq", "Frequency", KLog, 60, 2000}, {"Rs", "Resonance", KPct, 0, 1}, {"Bd", "Bands", KIdx, 2, 8}}, {.3f, .3f, .7f, 1}, {0, .5f, 0, 0}, 0, .8f, true},
};

// real value of control j for a 0..1 position
inline float pval(const PDef& d, float v) {
    v = clampf(v, 0.f, 1.f);
    switch (d.kind) {
    case KLin: case KDb: case KVowel: return d.a + (d.b - d.a) * v;
    case KLog: return d.a * std::pow(d.b / d.a, v);
    case KDiv: case KSemi: case KNote: case KIdx: case KArp: return std::round(d.a + (d.b - d.a) * v);
    case KPct: return v;
    case KPan: return v * 2.f - 1.f;
    case KSw: return v >= .5f ? 1.f : 0.f;
    }
    return v;
}

inline void formatCtrl(const PDef& d, float v, char* out, int n) {
    float x = pval(d, v);
    switch (d.kind) {
    case KDiv: std::snprintf(out, n, "%s %s", d.ab, kDivNames[(int)x]); break;
    case KSemi: std::snprintf(out, n, "%s %+d", d.ab, (int)x); break;
    case KNote: std::snprintf(out, n, "%s %s%d", d.ab, kNoteNames[(int)x % 12], (int)x / 12 - 2); break;
    case KIdx: std::snprintf(out, n, "%s %d", d.ab, (int)x); break;
    case KArp: if (x < .5f) std::snprintf(out, n, "%s Off", d.ab); else std::snprintf(out, n, "%s %s", d.ab, kDivNames[(int)x - 1 + 1]); break;
    case KPan: std::snprintf(out, n, "%s %+d", d.ab, (int)std::lround(x * 100)); break;
    case KSw: std::snprintf(out, n, "%s %s", d.ab, x > .5f ? "On" : "Off"); break;
    case KDb: std::snprintf(out, n, "%s %+.0fdB", d.ab, x); break;
    case KLog:
        if (d.b > 1000.f) { if (x >= 1000.f) std::snprintf(out, n, "%s %.1fk", d.ab, x / 1000.f); else std::snprintf(out, n, "%s %.0f", d.ab, x); }
        else if (d.b > 20.f) std::snprintf(out, n, "%s %.0fms", d.ab, x);
        else std::snprintf(out, n, "%s %.1f", d.ab, x);
        break;
    case KVowel: { static const char* V = "AEIOU"; int i = (int)std::lround(x); std::snprintf(out, n, "%s %c", d.ab, V[i < 0 ? 0 : (i > 4 ? 4 : i)]); break; }
    default: std::snprintf(out, n, "%s %d%%", d.ab, (int)std::lround(x * 100)); break;
    }
}

// ------------------------------------------------------------------ DSP blocks
struct SVF {
    float a1 = 0, a2 = 0, a3 = 0, k = 1, ic1 = 0, ic2 = 0, lp = 0, bp = 0, hp = 0;
    void set(float fc, float q, float sr) {
        fc = clampf(fc, 10.f, sr * .45f); float g = std::tan(kPi * fc / sr); k = 1.f / std::max(q, .05f);
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick(float x) {
        float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    void reset() { ic1 = ic2 = lp = bp = hp = 0; }
};

struct Rng { uint32_t s = 22222; inline uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
             inline float uni() { return (next() >> 8) * (1.f / 16777216.f); } };

// Granular two-head pitch shifter on its own small ring.
struct Shifter {
    float buf[4096]; int w = 0; float ph = 0;
    void reset() { std::memset(buf, 0, sizeof(buf)); w = 0; ph = 0; }
    inline float rd(float d) const { float rp = (float)w - 1.f - d; while (rp < 0) rp += 4096.f; int i = (int)rp; float f = rp - i; return buf[i & 4095] + (buf[(i + 1) & 4095] - buf[i & 4095]) * f; }
    inline float tick(float x, float ratio) {
        buf[w] = x; w = (w + 1) & 4095;
        if (std::fabs(ratio - 1.f) < 1e-4f) return rd(0);
        const float win = 1600.f;
        ph += (1.f - ratio) / win; if (ph >= 1.f) ph -= 1.f; if (ph < 0.f) ph += 1.f;
        float p2 = ph + .5f; if (p2 >= 1.f) p2 -= 1.f;
        return rd(ph * win + 2.f) * std::sin(kPi * ph) + rd(p2 * win + 2.f) * std::sin(kPi * p2);
    }
};

// ------------------------------------------------------------------ per-slot state
struct Slot {
    std::vector<float> bufL, bufR, auxL, auxR, rv[4], ap[2];
    int w = 0, auxW = 0, rvW[4] = {0, 0, 0, 0}, apW[2] = {0, 0};
    float rvLp[4] = {0, 0, 0, 0};
    Shifter shL, shR;
    SVF f[26];
    float env[13];
    float z[32];
    double ph[8];
    int64_t cnt = 0, rep = 0, repStart = 0, loopStart = 0, recorded = 0;
    bool active = false, tailing = false, wantActive = false, lastTrig = false;
    float fade = 0.f, tailE = 0.f; int tailQuiet = 0;
    int64_t actTime = 0;
    int type = -1;
    float kPrev = 0, kCur = 0;
    float v[4] = {0, 0, 0, 0};
    double readPos = 0; float speed = 1.f; bool vinylRelease = false;
    Rng rng;
    void alloc() {
        bufL.assign(kBufLen, 0.f); bufR.assign(kBufLen, 0.f); auxL.assign(kAuxLen, 0.f); auxR.assign(kAuxLen, 0.f);
        for (auto& r : rv) r.assign(4096, 0.f);
        for (auto& a : ap) a.assign(1024, 0.f);
    }
    void clearState() {
        std::fill(auxL.begin(), auxL.end(), 0.f); std::fill(auxR.begin(), auxR.end(), 0.f);
        for (auto& r : rv) std::fill(r.begin(), r.end(), 0.f);
        for (auto& a : ap) std::fill(a.begin(), a.end(), 0.f);
        for (auto& x : f) x.reset();
        std::memset(env, 0, sizeof(env)); std::memset(z, 0, sizeof(z)); std::memset(ph, 0, sizeof(ph));
        for (int i = 0; i < 4; ++i) rvLp[i] = 0;
        shL.reset(); shR.reset();
        cnt = rep = repStart = 0; recorded = 0; speed = 1.f; vinylRelease = false; tailE = 0; tailQuiet = 0;
    }
    inline void write(float l, float r) { bufL[(size_t)w] = l; bufR[(size_t)w] = r; }
    inline void advance() { w = (w + 1) & kBufMask; }
    inline float rdL(double back) const { double p = (double)w - back; while (p < 0) p += kBufLen; int i = (int)p; float fr = (float)(p - i); return bufL[(size_t)(i & kBufMask)] + (bufL[(size_t)((i + 1) & kBufMask)] - bufL[(size_t)(i & kBufMask)]) * fr; }
    inline float rdR(double back) const { double p = (double)w - back; while (p < 0) p += kBufLen; int i = (int)p; float fr = (float)(p - i); return bufR[(size_t)(i & kBufMask)] + (bufR[(size_t)((i + 1) & kBufMask)] - bufR[(size_t)(i & kBufMask)]) * fr; }
    inline float absL(double p) const { while (p < 0) p += kBufLen; while (p >= kBufLen) p -= kBufLen; int i = (int)p; float fr = (float)(p - i); return bufL[(size_t)i] + (bufL[(size_t)((i + 1) & kBufMask)] - bufL[(size_t)i]) * fr; }
    inline float absR(double p) const { while (p < 0) p += kBufLen; while (p >= kBufLen) p -= kBufLen; int i = (int)p; float fr = (float)(p - i); return bufR[(size_t)i] + (bufR[(size_t)((i + 1) & kBufMask)] - bufR[(size_t)i]) * fr; }
    inline float auxRd(const std::vector<float>& a, float d) const { float rp = (float)auxW - 1.f - d; while (rp < 0) rp += kAuxLen; int i = (int)rp; float fr = rp - i; return a[(size_t)(i & kAuxMask)] + (a[(size_t)((i + 1) & kAuxMask)] - a[(size_t)(i & kAuxMask)]) * fr; }
};

// ------------------------------------------------------------------ pattern tables
static const uint8_t kDelayPatterns[8] = {0xFF, 0x55, 0x33, 0x49, 0x0F, 0x93, 0x2D, 0x87};
static const int kPitchPatterns[8][8] = {{0, 0, 12, 0, 7, 0, 12, 7}, {0, -12, 0, -12, 0, -12, 0, -12}, {0, 2, 4, 5, 7, 9, 11, 12}, {12, 7, 5, 0, -5, -7, -12, -12},
                                          {0, 7, 12, 19, 24, 19, 12, 7}, {0, 3, 7, 10, 12, 10, 7, 3}, {0, 0, 0, -12, 0, 0, 12, 0}, {0, 5, -2, 7, -5, 10, -7, 12}};
static const int8_t kSlicePatterns[12][16] = {
    {0, 1, 2, 3, 0, 1, 2, 3, 8, 9, 10, 11, 8, 9, 14, 15}, {0, 1, 0, 1, 4, 5, 4, 5, 8, 9, 8, 9, 12, 13, 12, 13},
    {0, 0, 2, 2, 4, 4, 6, 6, 8, 8, 10, 10, 12, 12, 14, 14}, {0, 3, 6, 9, 12, 15, 2, 5, 8, 11, 14, 1, 4, 7, 10, 13},
    {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0}, {0, 1, 2, 3, 4, 5, 6, 7, 4, 5, 6, 7, 4, 5, 6, 7},
    {0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15}, {0, 1, 2, 0, 1, 2, 0, 1, 8, 9, 10, 8, 9, 10, 14, 15},
    {4, 5, 6, 7, 0, 1, 2, 3, 12, 13, 14, 15, 8, 9, 10, 11}, {0, 0, 0, 0, 4, 4, 4, 4, 8, 8, 8, 8, 12, 12, 12, 12},
    {0, 2, 1, 3, 4, 6, 5, 7, 8, 10, 9, 11, 12, 14, 13, 15}, {0, 1, 2, 3, 4, 5, 6, 7, 15, 13, 11, 9, 7, 5, 3, 1}};
static const float kFiltPatterns[10][16] = {
    {0, .2f, .4f, .6f, .8f, 1, .8f, .6f, .4f, .2f, 0, .2f, .4f, .6f, .8f, 1}, {1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0},
    {0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 1, 1, 0}, {1, .9f, .8f, .7f, .6f, .5f, .4f, .3f, .2f, .1f, 0, 0, 1, .5f, 1, .5f},
    {.2f, .8f, .4f, 1, .2f, .6f, .4f, .9f, .3f, .7f, .5f, 1, .2f, .8f, .6f, .4f}, {0, .5f, 1, .5f, 0, .5f, 1, .5f, 0, .5f, 1, .5f, 0, 1, 0, 1},
    {1, 1, 0, 0, .5f, .5f, 0, 0, 1, 1, 0, 0, .5f, 0, .5f, 0}, {0, .1f, .3f, .6f, 1, .6f, .3f, .1f, 0, .1f, .3f, .6f, 1, 1, 1, 1},
    {.6f, 0, .6f, 0, .8f, 0, .8f, 0, 1, 0, 1, 0, .4f, .2f, .4f, .2f}, {0, 1, .3f, .9f, .1f, .7f, .4f, .8f, 0, 1, .2f, .6f, .5f, .9f, .1f, .3f}};
static const float kFormants[5][3] = {{800, 1150, 2900}, {400, 1600, 2700}, {350, 2300, 3000}, {450, 800, 2830}, {325, 700, 2530}};
static const float kChords[4][4] = {{0, 4, 7, 12}, {0, 3, 7, 12}, {0, 7, 12, 19}, {0, 12, 24, 36}};
static const float kSpecRatios[4][8] = {{1, 2, 3, 4, 5, 6, 7, 8}, {1, 1.25f, 1.5f, 2, 2.5f, 3, 4, 5}, {1, 1.2f, 1.5f, 2, 2.4f, 3, 4, 4.8f}, {1, 1.5f, 2, 3, 4, 6, 8, 12}};
static const int kScaleMasks[4] = {0xFFF, 0xAB5, 0x5AD, 0x295};   // chromatic, major, natural minor, major pentatonic (bit n = semitone n allowed)

inline int quantizeNote(int n, int mode) {
    int mask = kScaleMasks[mode & 3];
    for (int d = 0; d < 12; ++d) { int a = n - d; if (mask & (1 << (((a % 12) + 12) % 12))) return a; }
    return n;
}

// ------------------------------------------------------------------ effect context (per block)
struct BlockCtx {
    float sr = 44100.f; double spb = 22050.0; double beat = 0; bool playing = false;
};

// Called once per block for an active slot: refresh coefficients that depend on v[] and tempo.
inline void slotBlock(Slot& s, int mode, const BlockCtx& c) {
    const FxDef& d = kFx[s.type];
    float v[4]; for (int j = 0; j < 4; ++j) v[j] = pval(d.p[j], s.v[j]);
    const float sr = c.sr;
    switch (s.type) {
    case PatternDelay: { const float dec = .25f + .7f * s.v[3]; uint8_t pat = kDelayPatterns[((int)v[1] - 1) & 7];
        float g = 1.f; for (int k = 0; k < 8; ++k) { s.z[k] = (pat >> k & 1) ? g : 0.f; g *= dec; } break; }
    case Flanger: { float t = v[3]; float lpf = t < 0 ? 18000.f * std::pow(.05f, -t) : 20000.f, hpf = t > 0 ? 20.f + 2000.f * t * t : 20.f;
        s.f[0].set(lpf, .7f, sr); s.f[1].set(hpf, .7f, sr); s.f[2].set(lpf, .7f, sr); s.f[3].set(hpf, .7f, sr); break; }
    case Phaser: { float f = v[0]; float fr = f * std::exp2((s.v[3]) * 2.f);
        auto coef = [&](float hz) { float t = std::tan(kPi * clampf(hz, 20.f, sr * .45f) / sr); return (t - 1.f) / (t + 1.f); };
        s.z[0] = coef(f); s.z[1] = coef(fr); break; }
    case Reverb: case Freezeverb: { float size = .35f + 1.05f * s.v[0]; static const float base[4] = {1557, 1617, 1491, 1422};
        bool freeze = s.type == Freezeverb && v[3] > .5f;
        float rt = s.type == Reverb ? v[1] : (.5f + 10.f * s.v[0]);
        for (int k = 0; k < 4; ++k) { s.z[k] = std::min(base[k] * size * sr / 44100.f, 4000.f); s.z[4 + k] = freeze ? .9999f : std::pow(10.f, -3.f * s.z[k] / (sr * rt)); }
        float damp = s.type == Reverb ? (mode == 1 ? .1f : mode == 2 ? .7f : .4f) * (1.2f - s.v[2]) : s.v[1] * .8f;
        s.z[8] = clampf(damp, 0.f, .95f); s.z[9] = freeze ? 0.f : (s.type == Reverb ? .3f + .7f * v[3] : 1.f); break; }
    case Ringmod: s.f[0].set(v[3], .7f, sr); s.f[1].set(v[3], .7f, sr); break;
    case Vocodizer: { if (s.z[31] == 0.f) { for (int b = 0; b < 12; ++b) { float fq = 140.f * std::pow(50.f, b / 11.f); s.f[b].set(fq, 6.f, sr); s.f[12 + b].set(fq, 6.f, sr); } s.z[31] = 1.f; } break; }
    case GuitarAmp: s.f[0].set(700.f, .7f, sr); s.f[1].set(700.f, .7f, sr); s.f[2].set(6000.f, .7f, sr); s.f[3].set(6000.f, .7f, sr); s.f[4].set(80.f, .7f, sr); s.f[5].set(80.f, .7f, sr); break;
    case Filter: { float fc = v[0], fcR = fc * std::exp2(v[1] * 2.f), qL = .6f + s.v[2] * 18.f, qR = .6f + s.v[3] * 18.f;
        s.f[0].set(fc, qL, sr); s.f[1].set(fcR, qR, sr); s.z[0] = sr / clampf(fc, 30.f, 8000.f); s.z[1] = sr / clampf(fcR, 30.f, 8000.f); break; }
    case VowelFilter: { float sc = mode == 1 ? .85f : 1.f, q = 4.f + s.v[3] * 16.f * (mode == 2 ? 2.f : 1.f);
        float a = v[0], b = v[1], mx = s.v[2];
        auto fmt = [&](float pos, int k) { int i = (int)pos; float fr = pos - i; int j = std::min(i + 1, 4); i = std::min(i, 4); return kFormants[i][k] + (kFormants[j][k] - kFormants[i][k]) * fr; };
        for (int k = 0; k < 3; ++k) { float f = (fmt(a, k) * (1 - mx) + fmt(b, k) * mx) * sc; s.f[k].set(f, q, sr); s.f[3 + k].set(f, q, sr); } break; }
    case Spectralizer: { int bands = (int)v[3]; float base = v[1], det = s.v[0] * .03f, q = 5.f + s.v[2] * 55.f;
        for (int b = 0; b < 8; ++b) { float fq = base * kSpecRatios[mode & 3][b]; s.f[b].set(fq * (1.f - det), q, sr); s.f[8 + b].set(fq * (1.f + det), q, sr); }
        s.z[0] = (float)bands; break; }
    default: break;
    }
}

inline bool usesRecordBuffer(int t) { return t != Flanger && t != Phaser && t != Tonalizer && t != Ringmod && t != Vocodizer && t != Levelizer && t != GuitarAmp && t != Filter && t != FilterPattern && t != VowelFilter; }

// Process one sample of an active (or tailing) slot. inL/inR = signal fed to the effect; returns wet in oL/oR.
inline void slotSample(Slot& s, int mode, const BlockCtx& c, float inL, float inR, float& oL, float& oR) {
    const FxDef& d = kFx[s.type];
    const float sr = c.sr;
    float v0 = pval(d.p[0], s.v[0]), v1 = pval(d.p[1], s.v[1]), v2 = pval(d.p[2], s.v[2]), v3 = pval(d.p[3], s.v[3]);
    oL = inL; oR = inR;
    switch (s.type) {
    // ------------------------------------------------ delays
    case PatternDelay: {
        s.write(inL, inR);
        double T = std::min((double)kDivBeats[(int)v0] * c.spb, (double)(kBufLen - 8) / 8.0);
        float wl = 0, wr = 0;
        for (int k = 0; k < 8; ++k) {
            float g = s.z[k]; if (g == 0.f) continue;
            double dl = T * (k + 1) + (mode == 2 && (k & 1) ? T / 3.0 : 0.0);
            float l = s.rdL(dl), r = s.rdR(dl);
            if (mode == 1) { if (k & 1) wr += (l + r) * .5f * g; else wl += (l + r) * .5f * g; } else { wl += l * g; wr += r * g; }
        }
        float ratio = std::exp2(v2 / 12.f);
        oL = s.shL.tick(wl, ratio); oR = s.shR.tick(wr, ratio);
        break; }
    case ReverseDelay: {
        int NL = (int)std::min((double)kDivBeats[(int)v0] * c.spb, (double)kBufLen / 3), NR = (int)std::min((double)kDivBeats[(int)v1] * c.spb, (double)kBufLen / 3);
        NL = std::max(NL, 64); NR = std::max(NR, 64);
        float &cL = s.z[0], &cR = s.z[1];
        float fl = std::max(32.f, s.v[2] * NL * .5f), fr = std::max(32.f, s.v[2] * NR * .5f);
        float yL = s.rdL(2.0 * cL + 1.0) * std::min(1.f, std::min(cL / fl, (NL - cL) / fl));
        float yR = s.rdR(2.0 * cR + 1.0) * std::min(1.f, std::min(cR / fr, (NR - cR) / fr));
        s.write(inL + yL * v3 * .9f, inR + yR * v3 * .9f);
        cL += 1.f; if (cL >= NL) cL = 0; cR += 1.f; if (cR >= NR) cR = 0;
        oL = yL; oR = yR; break; }
    case PitchDelay: {
        double dL = std::min((double)kDivBeats[(int)v0] * c.spb, (double)kBufLen - 8), dR = std::min((double)kDivBeats[(int)v1] * c.spb, (double)kBufLen - 8);
        float semis = mode == 1 ? 12.f * std::round(v3 / 12.f) : (mode == 2 ? (s.v[3] * 24.f - 12.f) : v3);
        float ratio = std::exp2(semis / 12.f);
        float yL = s.shL.tick(s.rdL(dL), ratio), yR = s.shR.tick(s.rdR(dR), ratio);
        float fb = v2 * .92f;
        s.write(inL + ftanh(yL * fb), inR + ftanh(yR * fb));
        oL = yL; oR = yR; break; }
    // ------------------------------------------------ modulation
    case Flanger: {
        bool chorus = mode == 1;
        s.ph[0] += (chorus ? .7 : .18) / sr; if (s.ph[0] >= 1) s.ph[0] -= 1;
        float base = chorus ? 12.f + v0 * 2.f : v0, dep = chorus ? .35f : .25f;
        float dl = base * (1.f + dep * std::sin(kTwoPi * (float)s.ph[0])) * sr * .001f;
        float dr = base * (1.f + dep * std::sin(kTwoPi * (float)s.ph[0] + kPi * v1)) * sr * .001f;
        float yL = s.auxRd(s.auxL, clampf(dl, 1.f, kAuxLen - 4.f)), yR = s.auxRd(s.auxR, clampf(dr, 1.f, kAuxLen - 4.f));
        s.f[0].tick(yL); s.f[1].tick(s.f[0].lp); float fL = s.f[1].hp; s.f[2].tick(yR); s.f[3].tick(s.f[2].lp); float fR = s.f[3].hp;
        float fb = v2 * (chorus ? .4f : .9f);
        s.auxL[(size_t)s.auxW] = inL + fL * fb; s.auxR[(size_t)s.auxW] = inR + fR * fb; s.auxW = (s.auxW + 1) & kAuxMask;
        oL = yL; oR = yR; break; }
    case Phaser: {
        int stages = mode == 0 ? 4 : (mode == 1 ? 6 : 8);
        float fb = v1 * .85f, aL = s.z[0], aR = s.z[1];
        float xl = inL + s.z[20] * fb, xr = inR + s.z[21] * fb;
        for (int k = 0; k < stages; ++k) { float y = aL * xl + s.z[2 + k]; s.z[2 + k] = xl - aL * y; xl = y; float y2 = aR * xr + s.z[10 + k]; s.z[10 + k] = xr - aR * y2; xr = y2; }
        s.z[20] = xl; s.z[21] = xr;
        oL = (inL + xl * v2) * .5f; oR = (inR + xr * v2) * .5f; break; }
    case Tonalizer: {
        bool hold = v3 > .5f;
        int nl = quantizeNote((int)v0, mode), nr = quantizeNote((int)v1, mode);
        float dl = sr / mtof((float)nl), dr = sr / mtof((float)nr);
        float fb = hold ? .9995f : .5f + .495f * v2;
        float yL = s.auxRd(s.auxL, dl - 1.f), yR = s.auxRd(s.auxR, dr - 1.f);
        s.z[0] += (yL - s.z[0]) * .6f; s.z[1] += (yR - s.z[1]) * .6f;
        float gin = hold ? 0.f : .3f;
        s.auxL[(size_t)s.auxW] = inL * gin + s.z[0] * fb; s.auxR[(size_t)s.auxW] = inR * gin + s.z[1] * fb; s.auxW = (s.auxW + 1) & kAuxMask;
        oL = ftanh(yL * 2.f); oR = ftanh(yR * 2.f); break; }
    // ------------------------------------------------ reverbs
    case Reverb: case Freezeverb: {
        float in = (inL + inR) * .5f * s.z[9];
        for (int a = 0; a < 2; ++a) {   // input diffusion
            std::vector<float>& A = s.ap[(size_t)a]; int len = a ? 379 : 241; int rp = (s.apW[a] - len) & 1023;
            float zz = A[(size_t)rp], y = -.6f * in + zz; A[(size_t)s.apW[a]] = in + .6f * y; s.apW[a] = (s.apW[a] + 1) & 1023; in = y;
        }
        float o[4], sum = 0;
        for (int k = 0; k < 4; ++k) {
            int rp = (int)((float)s.rvW[k] - s.z[k]); rp &= 4095;
            float y = s.rv[(size_t)k][(size_t)rp]; s.rvLp[k] += (y - s.rvLp[k]) * (1.f - s.z[8]); o[k] = s.rvLp[k]; sum += o[k];
        }
        sum *= .5f;
        for (int k = 0; k < 4; ++k) { s.rv[(size_t)k][(size_t)s.rvW[k]] = (o[k] - sum) * s.z[4 + k] + in * ((k & 1) ? .5f : .5f); s.rvW[k] = (s.rvW[k] + 1) & 4095; }
        float wl = (o[0] + o[2]) * .7f, wr = (o[1] + o[3]) * .7f;
        if (s.type == Freezeverb) { float wd = v2; float m = (wl + wr) * .5f; wl = (m + (wl - m) * wd * 1.5f) * .42f; wr = (m + (wr - m) * wd * 1.5f) * .42f; }
        s.write(inL, inR);
        oL = wl; oR = wr; break; }
    // ------------------------------------------------ transformation
    case Ringmod: {
        float fL = v0, fR = v0 * (1.f + v2 * .25f);
        s.ph[0] += fL / sr; if (s.ph[0] >= 1) s.ph[0] -= 1; s.ph[1] += fR / sr; if (s.ph[1] >= 1) s.ph[1] -= 1;
        auto wave = [&](double p) { float x = (float)p; switch (mode) { case 1: return 4.f * std::fabs(x - .5f) - 1.f; case 2: return x < .5f ? 1.f : -1.f; case 3: return 2.f * x - 1.f; default: return std::sin(kTwoPi * x); } };
        float cL = wave(s.ph[0]), cR = wave(s.ph[1]);
        float yL = inL * (1.f - v1 + v1 * cL), yR = inR * (1.f - v1 + v1 * cR);
        s.f[0].tick(yL); s.f[1].tick(yR); oL = s.f[0].lp; oR = s.f[1].lp; break; }
    case Vocodizer: {
        float mono = (inL + inR) * .5f;
        int nv = (int)v2, arp = (int)v3; const float* ch = kChords[mode & 3];
        int arpIdx = 0;
        if (arp > 0) { double ab = kDivBeats[arp]; arpIdx = (int)std::fmod(std::floor(c.beat / ab), (double)nv); }
        float car = 0; float bright = s.v[0];
        for (int k = 0; k < 4; ++k) {
            if (k >= nv || (arp > 0 && k != arpIdx)) continue;
            float f = mtof(v1 + ch[k]);
            s.ph[k] += f / sr; if (s.ph[k] >= 1) s.ph[k] -= 1;
            float p = (float)s.ph[k]; float sawv = 2.f * p - 1.f, pul = p < .5f ? 1.f : -1.f;
            car += sawv * (1.f - bright * .5f) + pul * bright * .5f;
        }
        car = car * .5f + (s.rng.uni() * 2.f - 1.f) * .05f;
        float out = 0;
        for (int b = 0; b < 12; ++b) {
            s.f[b].tick(mono); float e = std::fabs(s.f[b].bp); s.env[b] += (e - s.env[b]) * (e > s.env[b] ? .02f : .002f);
            s.f[12 + b].tick(car); out += s.f[12 + b].bp * s.env[b];
        }
        out *= 2.f; oL = ftanh(out); oR = oL; break; }
    // ------------------------------------------------ amplifier
    case Levelizer: {
        float g = std::pow(10.f, v0 / 20.f), pan = v1;
        float l = inL * g * std::min(1.f, 1.f - pan), r = inR * g * std::min(1.f, 1.f + pan);
        float hold = 1.f + s.v[3] * s.v[3] * (mode == 2 ? 120.f : 40.f);
        s.z[0] += 1.f; if (s.z[0] >= hold) { s.z[0] -= hold; s.z[1] = l; s.z[2] = r; }
        l = s.z[1]; r = s.z[2];
        if (s.v[2] > .001f) { float bits = 16.f - s.v[2] * (mode == 0 ? 13.f : 14.5f); float q = std::exp2(bits);
            l = std::round(l * q) / q; r = std::round(r * q) / q;
            if (mode == 1) { l = ftanh(l * 2.f); r = ftanh(r * 2.f); } }
        oL = l; oR = r; break; }
    case GuitarAmp: {
        float l = inL, r = inR; if (mode == 1) l = r = (l + r) * .5f;
        s.f[4].tick(l); s.f[5].tick(r); l = s.f[4].hp; r = s.f[5].hp;
        float g = 1.f + 60.f * s.v[0] * s.v[0];
        l = ftanh(l * g + .1f) - ftanh(.1f); r = ftanh(r * g + .1f) - ftanh(.1f);
        float gl = std::pow(10.f, v1 / 20.f) - 1.f, gm = std::pow(10.f, v2 / 20.f) - 1.f, gh = std::pow(10.f, v3 / 20.f) - 1.f;
        s.f[0].tick(l); s.f[1].tick(r);
        l += s.f[0].lp * gl + s.f[0].bp * gm + s.f[0].hp * gh; r += s.f[1].lp * gl + s.f[1].bp * gm + s.f[1].hp * gh;
        s.f[2].tick(l); s.f[3].tick(r);
        float out = .4f / (1.f + s.v[0] * 1.5f);
        oL = s.f[2].lp * out; oR = s.f[3].lp * out; break; }
    // ------------------------------------------------ loop effects
    case Looper: case PitchLooper: case PanLooper: case Stutter: {
        double len;
        if (s.type == Looper && mode == 1) len = (30.0 + 1970.0 * s.v[0] * s.v[0]) * sr * .001;
        else len = (double)kDivBeats[(int)v0] * c.spb;
        len = std::max(64.0, std::min(len, (double)kBufLen - 4096));
        bool trig = (s.type == Looper || s.type == PitchLooper) && v2 > .5f;
        if (trig && !s.lastTrig) { s.loopStart = s.w; s.cnt = 0; s.recorded = 0; s.repStart = 0; s.rep = 0; }
        s.lastTrig = trig;
        // record the first pass (live), then freeze the buffer so the loop survives
        bool wrote = false;
        if (s.recorded < (int64_t)len && s.recorded < kBufLen - 4096) { s.write(inL, inR); s.recorded++; wrote = true; }
        else len = std::min(len, (double)std::max<int64_t>(s.recorded, 64));
        double replen = len;
        if (s.type == Looper && v1 > 0.f) replen = len * ((s.rep & 1) ? (1.0 - v1 * .33) : (1.0 + v1 * .33));
        if (s.type == Stutter && mode == 1) replen = len * ((s.rep & 1) ? .667 : 1.333);
        if (s.type == Stutter && mode == 2) replen = len * ((s.rep & 1) ? .85 : 1.15);
        double phase = (double)(s.cnt - s.repStart);
        if (phase >= replen) { s.repStart = s.cnt; s.rep++; phase = 0; }
        float speed = 1.f;
        if (s.type == PitchLooper) { int st = kPitchPatterns[((int)v1 - 1) & 7][s.rep & 7]; float tgt = std::exp2(st / 12.f);
            if (mode == 1) { s.z[0] += (tgt - s.z[0]) * .0008f; speed = s.z[0]; } else { speed = tgt; s.z[0] = tgt; } }
        if (s.type == PanLooper) speed = std::exp2(v3 / 12.f);
        double src = phase * speed; if (src >= len) src = std::fmod(src, len);
        float l = s.absL((double)s.loopStart + src), r = s.absR((double)s.loopStart + src);
        float fe = 88.f, win = (float)std::min(1.0, std::min(phase / fe, (replen - phase) / fe));
        float amp = 1.f;
        if (s.type == Looper) amp = std::pow(std::max(v3, .001f), (float)s.rep * .5f);
        if (s.type == PitchLooper) amp = std::pow(std::max(v3, .001f), (float)s.rep * .5f);
        if (s.type == PanLooper) amp = std::pow(std::max(v1, .001f), (float)s.rep * .5f);
        if (s.type == Stutter) { float x = (float)(phase / replen); float sh = v2;
            float envv = sh < 0 ? (1.f - x * -sh) : (1.f - sh + sh * x); amp = .75f * envv * std::pow(std::max(v1, .001f), (float)s.rep * .3f); }
        l *= amp * win; r *= amp * win;
        if (s.type == PanLooper || s.type == Stutter) { float pa = (s.type == PanLooper ? v2 : v3) * ((s.rep & 1) ? 1.f : -1.f);
            float m = (l + r) * .5f; l = m * std::min(1.f, 1.f - pa) + (l - m); r = m * std::min(1.f, 1.f + pa) + (r - m); }
        s.cnt++;
        oL = l; oR = r;
        if (wrote) s.advance();
        return; }
    case Reactor: {
        s.write(inL, inR);
        float e = std::max(std::fabs(inL), std::fabs(inR));
        s.z[0] += (e - s.z[0]) * (e > s.z[0] ? .3f : .003f);            // fast env
        s.z[1] += (e - s.z[1]) * .0005f;                                   // slow env
        float thr = 1.3f + (1.f - v0) * 3.f;
        double hold = (double)kDivBeats[(int)v1] * c.spb, len = std::max(64.0, (double)kDivBeats[(int)v2] * c.spb);
        if (s.z[2] <= 0.f && s.z[0] > s.z[1] * thr && s.z[0] > .02f) { s.z[2] = (float)hold; s.loopStart = s.w; s.cnt = 0; s.rep = 0; s.repStart = 0; }
        if (s.z[2] > 0.f) {
            s.z[2] -= 1.f;
            double ph = (double)(s.cnt - s.repStart); if (ph >= len) { s.repStart = s.cnt; s.rep++; ph = 0; }
            double src = ph * std::exp2(v3 / 12.f); if (src >= len) src = std::fmod(src, len);
            float amp = mode == 1 ? std::pow(.75f, (float)s.rep) : 1.f;
            float win = (float)std::min(1.0, std::min(ph / 64.0, (len - ph) / 64.0));
            oL = s.absL((double)s.loopStart + src) * amp * win; oR = s.absR((double)s.loopStart + src) * amp * win;
            s.cnt++;
        }
        s.advance(); return; }
    case SliceArranger: {
        s.write(inL, inR);
        int nsl = mode == 1 ? 8 : 16;
        double bar = 4.0 * c.spb; bar = std::min(bar, (double)kBufLen / 2 - 8);
        double slen = bar / nsl;
        int64_t t = s.cnt;
        int64_t barIdx = (int64_t)((double)t / bar); double inBar = (double)t - barIdx * bar;
        int step = std::min(nsl - 1, (int)(inBar / slen)); double inSl = inBar - step * slen;
        if (inSl < 1.0) {   // new slice: decide fills once per slice
            s.z[0] = (float)kSlicePatterns[((int)v0 - 1) % 12][nsl == 16 ? step : step * 2] / (nsl == 16 ? 1.f : 2.f);
            if (s.rng.uni() < v1 && step > 0) s.z[0] = s.z[3];                 // fill 1: repeat previous slice
            s.z[1] = s.rng.uni() < v2 ? 1.f : 0.f;                             // fill 2: reverse slice
            s.z[3] = s.z[0];
        }
        int src = (int)s.z[0];
        double pos = inSl; if (s.z[1] > .5f) pos = slen - 1 - inSl;
        double back = (double)t - (double)(barIdx - 1) * bar - src * slen - pos;   // distance back into the previous bar
        float amp = v3 >= .999f ? 1.f : std::pow(std::max(v3, .02f), (float)(inSl / slen) * 3.f);
        float win = (float)std::min(1.0, std::min(inSl / 64.0, (slen - inSl) / 64.0));
        oL = s.rdL(back) * amp * win; oR = s.rdR(back) * amp * win;
        s.cnt++; s.advance(); return; }
    // ------------------------------------------------ DJ tools
    case Granulizer: {
        s.write(inL, inR);
        float gs = v1 * sr * .001f, interval = std::max(64.f, gs * (1.f - .8f * v2) * .5f), ratio = std::exp2(v3 / 12.f);
        s.z[0] -= 1.f;
        if (s.z[0] <= 0.f) {     // spawn a grain in the next free voice
            s.z[0] = interval;
            int g = (int)s.z[1]; s.z[1] = (float)((g + 1) & 3);
            float back = v0 * sr * .9f + s.rng.uni() * gs * .3f + gs * (ratio > 1.f ? ratio : 1.f) + 16.f;
            s.ph[g] = (double)s.w - back; s.z[4 + g] = 0.f; s.z[8 + g] = gs;
            int dir = mode == 1 ? -1 : (mode == 2 ? ((s.rng.next() & 1) ? 1 : -1) : 1); s.z[12 + g] = (float)dir;
            if (dir < 0) s.ph[g] += gs * ratio;
        }
        float l = 0, r = 0;
        for (int g = 0; g < 4; ++g) {
            if (s.z[8 + g] <= 0.f) continue;
            float x = s.z[4 + g] / s.z[8 + g]; if (x >= 1.f) { s.z[8 + g] = 0.f; continue; }
            float wv = std::sin(kPi * x); wv *= wv;
            l += s.absL(s.ph[g]) * wv; r += s.absR(s.ph[g]) * wv;
            s.ph[g] += ratio * s.z[12 + g]; s.z[4 + g] += 1.f;
        }
        oL = l * .9f; oR = r * .9f; s.advance(); return; }
    case Vinylizer: {
        s.write(inL, inR);
        float target = s.vinylRelease ? 1.f : 1.f - v1;
        if (mode == 1 && !s.vinylRelease) { s.ph[0] += 1.0 / std::max(1.0, (double)kDivBeats[(int)v0] * c.spb); target = 1.f - v1 * (.5f + .5f * std::sin(kTwoPi * (float)s.ph[0])) * 1.6f; }
        double slope = (double)kDivBeats[(int)(s.vinylRelease ? v3 : v2)] * c.spb;
        s.speed += (target - s.speed) * (float)std::min(1.0, 4.0 / std::max(slope, 1.0));
        double lag = (double)s.w - s.readPos; if (lag < 0) lag += kBufLen;
        if (lag > kBufLen - 8192 && s.speed < 1.f) s.speed = 1.f;
        s.readPos += s.speed; if (s.readPos >= kBufLen) s.readPos -= kBufLen; if (s.readPos < 0) s.readPos += kBufLen;
        oL = s.absL(s.readPos); oR = s.absR(s.readPos);
        s.advance(); return; }
    // ------------------------------------------------ filters
    case Filter: {
        if (mode == 3) {
            float fbL = s.v[2] * .97f, fbR = s.v[3] * .97f;
            float yL = s.auxRd(s.auxL, s.z[0] - 1.f), yR = s.auxRd(s.auxR, s.z[1] - 1.f);
            s.auxL[(size_t)s.auxW] = inL + yL * fbL; s.auxR[(size_t)s.auxW] = inR + yR * fbR; s.auxW = (s.auxW + 1) & kAuxMask;
            oL = (inL + yL) * .5f; oR = (inR + yR) * .5f;
        } else {
            s.f[0].tick(inL); s.f[1].tick(inR);
            oL = mode == 0 ? s.f[0].lp : (mode == 1 ? s.f[0].hp : s.f[0].bp * 1.4f);
            oR = mode == 0 ? s.f[1].lp : (mode == 1 ? s.f[1].hp : s.f[1].bp * 1.4f);
        }
        break; }
    case FilterPattern: {
        double sb = kDivBeats[(int)v2]; int step = (int)std::fmod(std::floor(c.beat / sb), 16.0); if (step < 0) step += 16;
        float lvl = kFiltPatterns[((int)v0 - 1) % 10][step];
        float tgt = 150.f * std::exp2(lvl * v3 * 7.f);
        s.z[0] += (tgt - s.z[0]) * .004f;
        if (((int)s.cnt & 31) == 0) { float q = .7f + s.v[1] * 14.f; s.f[0].set(s.z[0], q, sr); s.f[1].set(s.z[0], q, sr); }
        s.cnt++;
        s.f[0].tick(inL); s.f[1].tick(inR);
        { float g = 1.f / (1.f + s.v[1] * 1.2f);
          oL = (mode == 0 ? s.f[0].lp : (mode == 1 ? s.f[0].bp * 1.5f : s.f[0].hp)) * g;
          oR = (mode == 0 ? s.f[1].lp : (mode == 1 ? s.f[1].bp * 1.5f : s.f[1].hp)) * g; }
        break; }
    case VowelFilter: {
        float l = 0, r = 0; static const float g[3] = {1.f, .7f, .35f};
        for (int k = 0; k < 3; ++k) { s.f[k].tick(inL); s.f[3 + k].tick(inR); l += s.f[k].bp * g[k]; r += s.f[3 + k].bp * g[k]; }
        oL = l * 1.6f; oR = r * 1.6f; break; }
    case Spectralizer: {
        int bands = (int)s.z[0]; float l = 0, r = 0;
        for (int b = 0; b < bands; ++b) { s.f[b].tick(inL); s.f[8 + b].tick(inR); float gb = (b & 1) ? .6f : 1.f; l += s.f[b].bp * gb; r += s.f[8 + b].bp * (1.6f - gb); }
        float norm = .85f / std::sqrt((float)bands);
        oL = l * norm; oR = r * norm; s.write(inL, inR); break; }
    default: break;
    }
    // types that do not use the record buffer still keep it filled with fresh input (for type changes), then advance
    if (!usesRecordBuffer(s.type)) s.write(inL, inR);
    s.advance();
}


// Called when a slot becomes active.
inline void slotActivate(Slot& s) {
    s.clearState();
    s.loopStart = s.w; s.readPos = (double)s.w; s.speed = 1.f; s.z[0] = (s.type == PitchLooper) ? 1.f : 0.f;
    if (s.type == FilterPattern) s.z[0] = 2000.f;
    s.lastTrig = true;   // a trigger switch already "on" at activation does not re-trigger
}

} // namespace kz
