// Glitch Grid - step-sequenced multi-effect for the MPC, by ECHOSCAPE.
//
// SPDX-License-Identifier: MIT
//
// Modelled on the workflow of Sugar Bytes Effectrix 2: 14 effect lanes in series (Looper A, Looper B, Grain,
// Ring, Vinyl, Spectrum, Tonalizer, Crush, Filter, Phaser, Modulation, Delay, Reverb, Level), a 32-step grid
// where blocks of steps switch each effect on, 12 patterns per preset, loop length, step resolution, swing,
// chaos, and an importer for Effectrix 2 presets (.sbe and 2.x .sbe2, category folders included) and Crush
// presets (.scs) dropped into Content/Effectrix Presets/. Original code; no Sugar Bytes code or assets. DSP blocks come from kizuna_fx.h.
//
// Each lane's steps come from one of three sources:
//   Grid   - the stored 12-pattern grid (factory or imported preset, saved with the project)
//   Euclid - generated on the MPC from Hits / Block / Rotate, so lanes can be programmed with Q-Links
//   Hold   - always on
//
// Parameters (193, order is permanent):
//   0 Master . 1 Mix . 2 Mix Mode . 3 Pattern . 4 Resolution . 5 Loop Len . 6 Swing . 7 Chaos . 8 Grid Set
//   9 Clock . 10 Gain
//   then for each lane n = 0..13 (13 each, starting at 11 + n*13):
//   On, Mix, Mode, P1..P4, Src, Hits, Block, Rotate, Chance, Retrig

#include "mpc_plugin.h"
#include "kizuna_fx.h"
#include "effectrix_import.h"

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
#else
  #include <dirent.h>
  #include <sys/stat.h>
#endif
#include <algorithm>
#include <atomic>
#include <functional>
#include <cctype>

namespace {

enum Global { kMaster, kMix, kMixMode, kPattern, kRes, kLoopLen, kSwing, kChaos, kGridSet, kClock, kGain, kNumGlobal };
enum LaneP { lOn, lMix, lMode, lP1, lP2, lP3, lP4, lSrc, lHits, lBlock, lRotate, lChance, lRetrig, kLaneParams };
constexpr int kLanes = efx::kLanes, kPatterns = efx::kPatterns, kSteps = 32;
constexpr int kNumParams = kNumGlobal + kLanes * kLaneParams;   // parameters a program sets
// Step cells for the touch-screen grid, appended after every other parameter: cell (lane l, step s) is
// parameter kCellBase + l * 32 + s. They show and edit the pattern selected by the Pattern parameter.
constexpr int kCellBase = kNumParams, kNumCells = kLanes * 32;
constexpr int kMaxSets = 600;
inline int lp(int lane, int p) { return kNumGlobal + lane * kLaneParams + p; }

struct LaneDef { const char* name; const char* tag; int type; int mode; float p[4]; float mix; };
const LaneDef kLaneDefs[kLanes] = {
    {"Looper A",   "LpA", kz::Looper,       0, {.50f, 0.f, 0.f, 1.f},    1.f},
    {"Looper B",   "LpB", kz::PitchLooper,  0, {.40f, .30f, 0.f, 1.f},   1.f},
    {"Grain",      "Grn", kz::Granulizer,   0, {.15f, .45f, .5f, .5f},   1.f},
    {"Ring",       "Rng", kz::Ringmod,      0, {.45f, 1.f, .15f, 1.f},   1.f},
    {"Vinyl",      "Vnl", kz::Vinylizer,    0, {.50f, 1.f, .6f, .35f},   1.f},
    {"Spectrum",   "Spc", kz::Spectralizer, 0, {.30f, .30f, .6f, 1.f},   .6f},
    {"Tonalizer",  "Ton", kz::Tonalizer,    1, {.50f, .60f, .55f, 0.f},  .7f},
    {"Crush",      "Crs", kz::Levelizer,    1, {.87f, .50f, .65f, .5f},  1.f},
    {"Filter",     "Flt", kz::Filter,       0, {.35f, .50f, .45f, .45f}, 1.f},
    {"Phaser",     "Phs", kz::Phaser,       1, {.08f, .80f, 1.f, .3f},   1.f},
    {"Modulation", "Mod", kz::Flanger,      0, {.15f, .30f, .82f, .5f},  .8f},
    {"Delay",      "Dly", kz::PatternDelay, 0, {.62f, .25f, .5f, .5f},   .5f},
    {"Reverb",     "Rev", kz::Reverb,       0, {.60f, .45f, .5f, 1.f},   .5f},
    {"Level",      "Lvl", kz::Levelizer,    0, {.35f, .50f, 0.f, 0.f},   1.f},
};
const float kResBeats[4] = {.25f, .125f, .5f, 1.f / 6.f};

struct GridSet
{
    std::string name;
    uint32_t m[kPatterns][kLanes] = {};
    uint32_t st[kPatterns][kLanes] = {};
};

inline std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
inline bool has(const std::string& hay, const char* needle) { return lower(hay).find(needle) != std::string::npos; }

// Blocks given as "start-end start-end ..." pairs.
void addBlocks(GridSet& g, int pat, int lane, std::initializer_list<int> se)
{
    const int* a = se.begin();
    for (size_t i = 0; i + 1 < se.size(); i += 2)
    {
        int s = a[i], e = a[i + 1];
        g.st[pat][lane] |= 1u << s;
        for (int k = s; k <= e; ++k) g.m[pat][lane] |= 1u << k;
    }
}

} // namespace

class GlitchGrid : public mpc::Plugin
{
public:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Glitch Grid";
        i.vendor = "ECHOSCAPE";
        i.uniqueId = MPC_FOURCC('E', 'J', 'R', 'X');
        i.version = 1200;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        return i;
    }

    GlitchGrid() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        addParam(floatParam("master", "Master", -60.f, 6.f, 0.f, "dB", 1));
        addParam(floatParam("mix", "Mix", 0.f, 100.f, 100.f, "%", 0));
        addParam(choiceParam("mixmode", "Mix Mode", {"Linear", "Equal", "Dry+Wet", "Wet Only"}, 0));
        addParam(intParam("pattern", "Pattern", 1, kPatterns, 1));
        addParam(choiceParam("res", "Resolution", {"1/16", "1/32", "1/8", "1/16T"}, 0));
        addParam(intParam("looplen", "Loop Len", 1, kSteps, kSteps));
        addParam(floatParam("swing", "Swing", 0.f, 100.f, 0.f, "%", 0));
        addParam(floatParam("chaos", "Chaos", 0.f, 100.f, 0.f, "%", 0));
        addParam(intParam("gridset", "Grid Set", 0, kMaxSets - 1, 0));
        addParam(choiceParam("clock", "Clock", {"Host", "Free"}, 0));
        addParam(floatParam("gain", "Gain", -24.f, 24.f, 0.f, "dB", 1));
        for (int l = 0; l < kLanes; ++l)
        {
            const LaneDef& d = kLaneDefs[l];
            const std::string t = d.tag, id = lower(t) + "_";
            addParam(boolParam((id + "on").c_str(), (t + " On").c_str(), true));
            addParam(floatParam((id + "mix").c_str(), (t + " Mix").c_str(), 0.f, 100.f, d.mix * 100.f, "%", 0));
            addParam(choiceParam((id + "mode").c_str(), (t + " Mode").c_str(), {"Mode 1", "Mode 2", "Mode 3", "Mode 4"}, d.mode));
            for (int j = 0; j < 4; ++j)
                addParam(floatParam((id + "p" + std::to_string(j + 1)).c_str(), (t + " P" + std::to_string(j + 1)).c_str(), 0.f, 1.f, d.p[j], "", 2));
            addParam(choiceParam((id + "src").c_str(), (t + " Src").c_str(), {"Grid", "Euclid", "Hold"}, 0));
            addParam(intParam((id + "hits").c_str(), (t + " Hits").c_str(), 0, kSteps, 4));
            addParam(intParam((id + "block").c_str(), (t + " Block").c_str(), 1, 8, 2));
            addParam(intParam((id + "rotate").c_str(), (t + " Rotate").c_str(), 0, kSteps - 1, 0));
            addParam(floatParam((id + "chance").c_str(), (t + " Chance").c_str(), 0.f, 100.f, 100.f, "%", 0));
            addParam(choiceParam((id + "retrig").c_str(), (t + " Retrig").c_str(), {"Block", "Step"}, 0));
        }
        for (int l = 0; l < kLanes; ++l)
            for (int st = 0; st < kSteps; ++st)
            {
                const std::string id = "cell_" + lower(kLaneDefs[l].tag) + "_" + std::to_string(st + 1);
                const std::string nm = std::string(kLaneDefs[l].tag) + " Step " + std::to_string(st + 1);
                mpc::Param cp = mpc::boolParam(id.c_str(), nm.c_str(), false);
                cp.automatable = false;
                addParam(cp);
            }
        if (numParams() != kNumParams + kNumCells) mpc::log("Glitch Grid: parameter count mismatch (%d)", numParams());
        for (int p = 0; p < kPatterns; ++p) for (int l = 0; l < kLanes; ++l) { gm_[p][l].store(0); gs_[p][l].store(0); }
        addFactoryPrograms();
        importPresets();
        applySet(0);
        syncCells(false);
        slots_.resize(kLanes);
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate;
        for (int l = 0; l < kLanes; ++l)
        {
            kz::Slot& s = slots_[(size_t)l];
            if (s.bufL.empty()) s.alloc();
            s.type = kLaneDefs[l].type; s.active = s.tailing = false; s.fade = 0;
        }
    }

    void reset() override
    {
        if (staged_.exchange(false))
            for (int p = 0; p < kPatterns; ++p) for (int l = 0; l < kLanes; ++l) { gm_[p][l].store(stM_[p][l]); gs_[p][l].store(stS_[p][l]); }
        for (int l = 0; l < kLanes && l < (int)slots_.size(); ++l)
        {
            kz::Slot& s = slots_[(size_t)l];
            s.type = kLaneDefs[l].type; s.active = s.tailing = false; s.fade = 0; s.wantActive = false;
            lane_[l] = LaneRun();
        }
        lastStep_ = -1; freeBeat_ = 0; lim_ = 1.f;
        syncCells(true);
    }

    void parameterChanged(int index, float plain) override
    {
        if (index == kGridSet) { applySet((int)std::lround(plain)); syncCells(true); }
        else if (index == kPattern) syncCells(true);
        else if (index >= kCellBase && index < kCellBase + kNumCells && !syncing_)
        {   // a tap on the grid: switch one step of the selected pattern, keeping block starts consistent
            const int c = index - kCellBase, l = c / kSteps, st = c % kSteps;
            const int pat = editPattern();
            const uint32_t bit = 1u << st;
            const uint32_t m = plain >= .5f ? (gm_[pat][l].fetch_or(bit) | bit) : (gm_[pat][l].fetch_and(~bit) & ~bit);
            gs_[pat][l].store(((gs_[pat][l].load() & m) | (m & ~(m << 1))) & m);
        }
    }

    int editPattern() const { return mpc::clamp((int)std::lround(get(kPattern)), 1, kPatterns) - 1; }

    // Write the selected pattern into the grid cells. With notify, tell the host about the cells that changed so
    // the touch screen redraws them.
    void syncCells(bool notify)
    {
        const int pat = editPattern();
        bool any = false;
        syncing_ = true;
        for (int l = 0; l < kLanes; ++l)
        {
            const uint32_t m = gm_[pat][l].load();
            for (int st = 0; st < kSteps; ++st)
            {
                const int idx = kCellBase + l * kSteps + st;
                const bool on = (m >> st & 1u) != 0;
                if ((getNormalised(idx) >= .5f) == on) continue;
                const float v = on ? 1.f : 0.f;
                setNormalised(idx, v);
                if (notify) notifyHostParameterChanged(idx);
                any = true;
            }
        }
        syncing_ = false;
        if (any && notify) requestDisplayUpdate();
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char buf[48];
        if (index == kGridSet)
        {
            const int k = (int)std::lround(plain);
            out = (k >= 0 && k < (int)sets_.size()) ? sets_[(size_t)k].name : "-";
            if (out.size() > 14) out.resize(14);
            return true;
        }
        if (index < kNumGlobal || index >= kCellBase) return false;
        const int l = (index - kNumGlobal) / kLaneParams, p = (index - kNumGlobal) % kLaneParams;
        const kz::FxDef& d = kz::kFx[kLaneDefs[l].type];
        if (p >= lP1 && p <= lP4) { kz::formatCtrl(d.p[p - lP1], plain, buf, sizeof buf); out = buf; return true; }
        if (p == lMode) { int m = mpc::clamp((int)std::lround(plain), 0, 3); out = (m < d.nModes && d.modes[m]) ? d.modes[m] : "-"; return true; }
        return false;
    }

    void saveExtraState(std::vector<uint8_t>& out) override
    {
        out.clear();
        const uint32_t magic = 0x47474431u; // "GGD1"
        auto put = [&](uint32_t v) { for (int b = 0; b < 4; ++b) out.push_back((uint8_t)(v >> (8 * b))); };
        put(magic);
        for (int p = 0; p < kPatterns; ++p) for (int l = 0; l < kLanes; ++l) { put(gm_[p][l].load()); put(gs_[p][l].load()); }
    }

    void loadExtraState(const uint8_t* data, size_t size) override
    {
        const size_t need = 4 + (size_t)kPatterns * kLanes * 8;
        if (size < need) return;
        auto get32 = [&](size_t off) { uint32_t v = 0; for (int b = 0; b < 4; ++b) v |= (uint32_t)data[off + b] << (8 * b); return v; };
        if (get32(0) != 0x47474431u) return;
        size_t o = 4;
        for (int p = 0; p < kPatterns; ++p) for (int l = 0; l < kLanes; ++l) { stM_[p][l] = get32(o); stS_[p][l] = get32(o + 4); o += 8; }
        staged_.store(true);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        const bool freeClock = getInt(kClock) == 1;
        const double bpm = (ctx.transport.tempoValid && ctx.transport.bpm > 20.0) ? ctx.transport.bpm : 120.0;
        kz::BlockCtx bc; bc.sr = (float)ctx.sampleRate; bc.spb = 60.0 / bpm * ctx.sampleRate; bc.playing = ctx.transport.playing;
        const bool running = freeClock || ctx.transport.playing;
        const bool ppq = !freeClock && ctx.transport.ppqValid && ctx.transport.playing;
        double beat = ppq ? ctx.transport.ppqPos : freeBeat_;
        const double beatInc = 1.0 / bc.spb;

        const int pat = mpc::clamp(getInt(kPattern), 1, kPatterns) - 1;
        const double sb = kResBeats[mpc::clamp(getInt(kRes), 0, 3)];
        const int loopLen = mpc::clamp(getInt(kLoopLen), 1, kSteps);
        const double swing = get(kSwing) * .01 * .66;
        const float chaos = get(kChaos) * .01f;
        const float mixAmt = get(kMix) * .01f;
        const int mixMode = getInt(kMixMode);
        const float gain = std::pow(10.f, (get(kGain) + get(kMaster)) / 20.f);
        const float eqDry = std::cos(mixAmt * kz::kPi * .5f), eqWet = std::sin(mixAmt * kz::kPi * .5f);

        // per-block: lane masks, controls, coefficients
        for (int l = 0; l < kLanes; ++l)
        {
            kz::Slot& s = slots_[(size_t)l];
            LaneRun& r = lane_[l];
            r.on = getBool(lp(l, lOn));
            r.mix = get(lp(l, lMix)) * .01f;
            r.mode = std::min(getInt(lp(l, lMode)), kz::kFx[s.type].nModes - 1);
            r.chance = get(lp(l, lChance)) * .01f;
            r.retrigStep = getInt(lp(l, lRetrig)) == 1;
            const int src = getInt(lp(l, lSrc));
            if (src == 0) { r.mask = gm_[pat][l].load(std::memory_order_relaxed); r.starts = gs_[pat][l].load(std::memory_order_relaxed); }
            else if (src == 2) { r.mask = 0xFFFFFFFFu; r.starts = 1u; }
            else euclid(getInt(lp(l, lHits)), getInt(lp(l, lBlock)), getInt(lp(l, lRotate)), loopLen, r.mask, r.starts);
            for (int j = 0; j < 4; ++j) s.v[j] = kz::clampf(get(lp(l, lP1 + j)), 0.f, 1.f);
            if (s.active || s.tailing || s.fade > 0.f) kz::slotBlock(s, r.mode, bc);
        }

        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        const float fadeStep = 1.f / (.004f * bc.sr);
        const float limRel = 1.f - std::exp(-1.f / (.12f * bc.sr));

        for (int i = 0; i < n; ++i)
        {
            const float dl = inL[i], dr = inR[i];   // read before writing (in-place buffers)

            // ---------- sequencer ----------
            int step = -1;
            if (running)
            {
                double b = beat < 0 ? 0 : beat;
                const double pair = std::floor(b / (2.0 * sb));
                const double inPair = b - pair * 2.0 * sb;
                long long idx = (long long)pair * 2 + (inPair >= sb * (1.0 + swing) ? 1 : 0);
                step = (int)(idx % loopLen);
            }
            if (step != lastStep_)
            {
                stepChanged(step, chaos, bc);
                lastStep_ = step;
            }

            // ---------- effect chain ----------
            float xl = dl, xr = dr;
            for (int l = 0; l < kLanes; ++l)
            {
                kz::Slot& s = slots_[(size_t)l];
                LaneRun& r = lane_[l];
                const bool tailType = kz::kFx[s.type].tail;
                if (s.wantActive && !s.active)
                {
                    s.active = true; s.vinylRelease = false;
                    if (!(s.tailing && tailType)) { kz::slotActivate(s); kz::slotBlock(s, r.mode, bc); }
                    s.tailing = false; r.retrig = false;
                }
                else if (s.wantActive && s.active && r.retrig)
                {
                    r.retrig = false;
                    if (!tailType) { kz::slotActivate(s); kz::slotBlock(s, r.mode, bc); }
                }
                else if (!s.wantActive && s.active)
                {
                    s.active = false;
                    if (s.type == kz::Vinylizer) s.vinylRelease = true;
                    if (tailType) { s.tailing = true; s.tailQuiet = 0; }
                }
                const bool hold = s.vinylRelease && s.speed < .985f;
                const float target = (s.active || hold) ? 1.f : 0.f;
                s.fade = target > s.fade ? std::min(1.f, s.fade + fadeStep) : std::max(0.f, s.fade - fadeStep);
                float wl, wr;
                if (tailType && (s.fade > 0.f || s.tailing))
                {
                    kz::slotSample(s, r.mode, bc, xl * s.fade, xr * s.fade, wl, wr);
                    xl += wl * r.mix; xr += wr * r.mix;     // send-style: dry passes, wet added (with tail)
                    if (!s.active && s.fade <= 0.f)
                    {
                        if (std::fabs(wl) + std::fabs(wr) < 1e-4f) { if (++s.tailQuiet > (int)(bc.sr * .5f)) s.tailing = false; }
                        else s.tailQuiet = 0;
                    }
                }
                else if (s.fade > 0.f)
                {
                    kz::slotSample(s, r.mode, bc, xl, xr, wl, wr);
                    const float g = s.fade * r.mix;
                    xl += (wl - xl) * g; xr += (wr - xr) * g;
                }
                else { s.write(xl, xr); s.advance(); s.tailing = false; s.vinylRelease = false; }
            }

            float yl, yr;
            switch (mixMode)
            {
            case 1: yl = dl * eqDry + xl * eqWet; yr = dr * eqDry + xr * eqWet; break;
            case 2: yl = dl + (xl - dl) * mixAmt * 1.4f; yr = dr + (xr - dr) * mixAmt * 1.4f; break;   // emphasised difference
            case 3: yl = xl * mixAmt; yr = xr * mixAmt; break;
            default: yl = dl + (xl - dl) * mixAmt; yr = dr + (xr - dr) * mixAmt; break;
            }
            float ol = yl * gain, orr = yr * gain;
            // output limiter: instant attack, ~120 ms release, ceiling -0.5 dBFS (stacked lanes can add up)
            const float pk = std::max(std::fabs(ol), std::fabs(orr)) * lim_;
            if (pk > .94f) lim_ *= .94f / pk; else lim_ += (1.f - lim_) * limRel;
            ol *= lim_; orr *= lim_;
            ol = std::fabs(ol) > 1.f ? kz::ftanh(ol) : ol;
            orr = std::fabs(orr) > 1.f ? kz::ftanh(orr) : orr;
            if (!std::isfinite(ol) || !std::isfinite(orr)) { ol = orr = 0.f; }
            outL[i] = ol; outR[i] = orr;
            beat += beatInc;
        }
        if (!ppq) freeBeat_ = running ? beat : 0.0;
    }

private:
    struct LaneRun
    {
        uint32_t mask = 0, starts = 0;
        bool on = true, prevAct = false, muted = false, retrig = false, retrigStep = false;
        float mix = 1.f, chance = 1.f; int mode = 0;
    };

    static void euclid(int hits, int block, int rot, int len, uint32_t& mask, uint32_t& starts)
    {
        mask = starts = 0;
        hits = mpc::clamp(hits, 0, len); block = mpc::clamp(block, 1, 8);
        for (int k = 0; k < hits; ++k)
        {
            const int pos = (k * len / hits + rot) % len;
            starts |= 1u << pos;
            for (int b = 0; b < block; ++b) mask |= 1u << ((pos + b) % len);
        }
    }

    void stepChanged(int step, float chaos, const kz::BlockCtx&)
    {
        int chaosLane = -1;
        if (step >= 0 && chaos > 0.f && rng_.uni() < chaos * .4f) chaosLane = (int)(rng_.uni() * kLanes) % kLanes;
        for (int l = 0; l < kLanes; ++l)
        {
            LaneRun& r = lane_[l];
            kz::Slot& s = slots_[(size_t)l];
            bool act = step >= 0 && r.on && (r.mask >> step & 1u);
            bool startBit = step >= 0 && (r.starts >> step & 1u);
            if (l == chaosLane) { act = !act; startBit = true; }
            const bool isStart = act && (!r.prevAct || startBit || r.retrigStep);
            if (isStart) { r.muted = rng_.uni() >= r.chance; if (!r.muted && r.prevAct) r.retrig = true; }
            r.prevAct = act;
            s.wantActive = act && !r.muted;
        }
    }

    void applySet(int k)
    {
        if (k < 0 || k >= (int)sets_.size()) return;
        const GridSet& g = sets_[(size_t)k];
        for (int p = 0; p < kPatterns; ++p) for (int l = 0; l < kLanes; ++l) { gm_[p][l].store(g.m[p][l]); gs_[p][l].store(g.st[p][l]); }
    }

    // ---------- programs ----------
    std::vector<float> baseValues(int setIndex) const
    {
        std::vector<float> v((size_t)kNumParams, 0.f);
        v[kMaster] = 0.f; v[kMix] = 100.f; v[kMixMode] = 0.f; v[kPattern] = 1.f; v[kRes] = 0.f; v[kLoopLen] = 32.f;
        v[kSwing] = 0.f; v[kChaos] = 0.f; v[kGridSet] = (float)setIndex; v[kClock] = 0.f; v[kGain] = 0.f;
        for (int l = 0; l < kLanes; ++l)
        {
            const LaneDef& d = kLaneDefs[l];
            v[(size_t)lp(l, lOn)] = 1.f; v[(size_t)lp(l, lMix)] = d.mix * 100.f; v[(size_t)lp(l, lMode)] = (float)d.mode;
            for (int j = 0; j < 4; ++j) v[(size_t)lp(l, lP1 + j)] = d.p[j];
            v[(size_t)lp(l, lSrc)] = 0.f; v[(size_t)lp(l, lHits)] = 4.f; v[(size_t)lp(l, lBlock)] = 2.f; v[(size_t)lp(l, lRotate)] = 0.f;
            v[(size_t)lp(l, lChance)] = 100.f; v[(size_t)lp(l, lRetrig)] = 0.f;
        }
        return v;
    }

    void setP(std::vector<float>& v, int lane, float a, float b, float c, float d, int mode = -1) const
    {
        v[(size_t)lp(lane, lP1)] = a; v[(size_t)lp(lane, lP2)] = b; v[(size_t)lp(lane, lP3)] = c; v[(size_t)lp(lane, lP4)] = d;
        if (mode >= 0) v[(size_t)lp(lane, lMode)] = (float)mode;
    }

    // derive patterns 2..12 from pattern 1 for factory sets: shifted, thinned and doubled variants
    static void derivePatterns(GridSet& g)
    {
        for (int p = 1; p < kPatterns; ++p)
            for (int l = 0; l < kLanes; ++l)
            {
                uint32_t m = g.m[0][l], s = g.st[0][l];
                const int rot = (p % 4) * 4;
                if (p >= 4) { m = (m << rot) | (m >> ((32 - rot) & 31)); s = (s << rot) | (s >> ((32 - rot) & 31)); }
                if (p >= 8) { m &= 0x00FF00FFu ^ (p & 1 ? 0xFFFFFFFFu : 0u); s &= m; }
                if (p > 0 && p < 4) { const uint32_t half = m & 0x0000FFFFu, hs = s & 0x0000FFFFu; m = half | (half << 16); s = hs | (hs << 16); if (p == 2) { m &= 0x55555555u | (m & (m >> 1)); } }
                g.m[p][l] = m; g.st[p][l] = s & m;
            }
    }

    void addFactoryPrograms()
    {
        enum { LA, LB, GR, RG, VN, SP, TN, CR, FL, PH, MD, DL, RV, LV };
        auto make = [&](const char* name, auto&& fill, auto&& tweak) {
            GridSet g; g.name = name; fill(g); derivePatterns(g);
            sets_.push_back(g);
            std::vector<float> v = baseValues((int)sets_.size() - 1);
            tweak(v);
            addProgram(name, v);
        };
        auto none = [](std::vector<float>&) {};

        make("Grid Init", [&](GridSet&) {}, none);
        make("Shrine Stutter", [&](GridSet& g) {
            addBlocks(g, 0, LA, {6, 7, 14, 15, 22, 23, 28, 31});
            addBlocks(g, 0, LB, {12, 13, 30, 31});
            addBlocks(g, 0, FL, {24, 31});
            addBlocks(g, 0, DL, {7, 7, 15, 15, 23, 23});
        }, [&](std::vector<float>& v) { setP(v, LA, .3f, 0, 0, 1); setP(v, FL, .3f, .5f, .55f, .55f, 0); });
        make("Tape Ghost", [&](GridSet& g) {
            addBlocks(g, 0, VN, {12, 15, 28, 31});
            addBlocks(g, 0, CR, {0, 31});
            addBlocks(g, 0, RV, {14, 15, 30, 31});
        }, [&](std::vector<float>& v) { setP(v, CR, .87f, .5f, .35f, .25f, 0); v[(size_t)lp(CR, lMix)] = 60.f; setP(v, VN, .45f, 1, .7f, .35f, 0); });
        make("Neon Rain", [&](GridSet& g) {
            addBlocks(g, 0, GR, {4, 7, 20, 23});
            addBlocks(g, 0, TN, {8, 11, 24, 27});
            addBlocks(g, 0, MD, {0, 31});
            addBlocks(g, 0, RV, {7, 7, 11, 11, 23, 23, 27, 27});
            addBlocks(g, 0, DL, {3, 3, 19, 19});
        }, [&](std::vector<float>& v) { v[(size_t)lp(MD, lMode)] = 1.f; v[(size_t)lp(MD, lMix)] = 45.f; setP(v, RV, .85f, .7f, .5f, 1); });
        make("Hyperpop Grit", [&](GridSet& g) {
            addBlocks(g, 0, CR, {2, 3, 10, 11, 18, 19, 26, 27});
            addBlocks(g, 0, RG, {14, 15, 30, 31});
            addBlocks(g, 0, LB, {28, 31});
            addBlocks(g, 0, LV, {4, 4, 12, 12, 20, 20, 28, 28});
        }, [&](std::vector<float>& v) { setP(v, CR, .9f, .5f, .9f, .75f, 2); setP(v, RG, .7f, 1, .3f, .8f, 2); setP(v, LV, .15f, .5f, 0, 0); });
        make("Slice Arcade", [&](GridSet& g) {
            addBlocks(g, 0, LA, {4, 5, 12, 13, 20, 21});
            addBlocks(g, 0, LB, {8, 9, 24, 27});
            addBlocks(g, 0, GR, {30, 31});
            addBlocks(g, 0, SP, {16, 19});
            addBlocks(g, 0, PH, {0, 15});
        }, [&](std::vector<float>& v) { v[(size_t)lp(LA, lRetrig)] = 1.f; setP(v, LA, .2f, 0, 0, 1); });
        make("Dream Gate", [&](GridSet& g) {
            addBlocks(g, 0, LV, {2, 3, 6, 7, 10, 11, 14, 15, 18, 19, 22, 23, 26, 27, 30, 31});
            addBlocks(g, 0, RV, {0, 31});
            addBlocks(g, 0, FL, {0, 31});
        }, [&](std::vector<float>& v) { setP(v, LV, .05f, .5f, 0, 0); setP(v, FL, .5f, .5f, .3f, .3f, 0); setP(v, RV, .9f, .8f, .6f, .6f, 2); v[(size_t)lp(RV, lMix)] = 35.f; });
        make("Scratch Tokyo", [&](GridSet& g) {
            addBlocks(g, 0, VN, {6, 7, 14, 15, 22, 23, 30, 31});
            addBlocks(g, 0, LA, {28, 29});
            addBlocks(g, 0, DL, {31, 31});
        }, [&](std::vector<float>& v) { setP(v, VN, .3f, .6f, .3f, .3f, 1); v[(size_t)lp(LA, lRetrig)] = 1.f; });
        make("Euclid Machine", [&](GridSet&) {}, [&](std::vector<float>& v) {
            const int lanes[4] = {LA, CR, FL, DL}; const int hits[4] = {3, 5, 2, 4}; const int blk[4] = {2, 1, 4, 1}; const int rot[4] = {2, 1, 8, 3};
            for (int k = 0; k < 4; ++k) { v[(size_t)lp(lanes[k], lSrc)] = 1.f; v[(size_t)lp(lanes[k], lHits)] = (float)hits[k]; v[(size_t)lp(lanes[k], lBlock)] = (float)blk[k]; v[(size_t)lp(lanes[k], lRotate)] = (float)rot[k]; }
            setP(v, CR, .87f, .5f, .7f, .6f, 1); v[kLoopLen] = 16.f; });
    }

    // Glitch Grid's own voicing for an Effectrix per-effect preset name (the knob values in the file are
    // Effectrix parameters with no 1:1 counterpart here; the grid, loop and lanes are imported exactly).
    void voice(std::vector<float>& v, int lane, const std::string& name) const
    {
        if (name.empty() || lower(name) == "default") return;
        switch (lane)
        {
        case 0: if (has(name, "holy")) setP(v, 0, .45f, 0, 0, 1); break;
        case 1: if (has(name, "fade") || has(name, "fluffy")) setP(v, 1, .5f, .3f, 0, .6f); break;
        case 4:
            if (has(name, "stop")) setP(v, 4, has(name, "short") ? .3f : .6f, 1, has(name, "slow") ? .9f : .5f, .35f, 0);
            else if (has(name, "reverse")) setP(v, 4, .4f, .6f, .4f, .4f, 1);
            else setP(v, 4, .35f, .7f, .35f, .35f, 1);
            break;
        case 8:
            if (has(name, "low")) setP(v, 8, .3f, .5f, .5f, .5f, 0);
            else if (has(name, "deep") || has(name, "sweep")) setP(v, 8, .15f, .5f, .6f, .6f, 0);
            else if (has(name, "high")) setP(v, 8, .55f, .5f, .4f, .4f, 1);
            break;
        case 9: if (has(name, "comb")) setP(v, 9, .2f, .9f, 1, .5f, 2); break;
        case 10: if (has(name, "robo")) setP(v, 10, .05f, .2f, .95f, .5f, 0); else if (has(name, "ear")) { v[(size_t)lp(10, lMode)] = 1.f; } break;
        case 11: if (has(name, "rais")) setP(v, 11, .62f, .25f, .8f, .55f); break;
        case 12: if (has(name, "standard") || has(name, "just")) setP(v, 12, .6f, .45f, .5f, 1); break;
        default: break;
        }
    }

    // Crush voicing from an Effectrix .scs Crush preset (ids 69..74).
    static void crushFromScs(std::vector<float>& v, const efx::Scs& c)
    {
        float val[8] = {0, 0, 1, 1, 0, 0, 0, 0};
        for (int i = 0; i < c.n; ++i) if (c.ids[i] >= 69 && c.ids[i] <= 74) val[c.ids[i] - 69] = c.vals[i];
        v[(size_t)lp(7, lMode)] = val[0] > .5f ? 2.f : 1.f;            // hard / absurd
        v[(size_t)lp(7, lP3)] = .25f + .7f * val[1];                    // crush amount
        v[(size_t)lp(7, lP4)] = kz::clampf(1.f - val[3], 0.f, 1.f);     // sample-rate reduction
        v[(size_t)lp(7, lMix)] = 100.f * (.5f + .5f * val[2]);
    }

    void importPresets()
    {
        const std::string dir = mpc::contentPath("Effectrix Presets");
        std::vector<std::string> sbe, scs;   // paths relative to dir; .sbe and .sbe2 both go in sbe
        auto consider = [&](const std::string& rel)
        {
            const std::string l = lower(rel);
            auto ends = [&](const char* e) { const size_t n = std::strlen(e); return l.size() > n && l.compare(l.size() - n, n, e) == 0; };
            if (ends(".sbe") || ends(".sbe2")) sbe.push_back(rel);
            else if (ends(".scs")) scs.push_back(rel);
        };
        // Effectrix 2 keeps its presets in category folders, so look two folders deep
        std::function<void(const std::string&, int)> scan = [&](const std::string& rel, int depth)
        {
            const std::string full = rel.empty() ? dir : dir + "/" + rel;
#if defined(_WIN32)
            WIN32_FIND_DATAA fd;
            HANDLE fh = FindFirstFileA((full + "/*").c_str(), &fd);
            if (fh == INVALID_HANDLE_VALUE) return;
            do {
                const std::string nm = fd.cFileName;
                if (nm == "." || nm == "..") continue;
                const std::string r = rel.empty() ? nm : rel + "/" + nm;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 2) scan(r, depth + 1); }
                else consider(r);
            } while (FindNextFileA(fh, &fd));
            FindClose(fh);
#else
            DIR* dp = opendir(full.c_str());
            if (!dp) return;
            std::vector<std::string> sub;
            while (dirent* de = readdir(dp))
            {
                const std::string nm = de->d_name;
                if (nm.empty() || nm[0] == '.') continue;
                const std::string r = rel.empty() ? nm : rel + "/" + nm;
                struct stat stt;
                if (stat((dir + "/" + r).c_str(), &stt) == 0 && S_ISDIR(stt.st_mode)) { if (depth < 2) sub.push_back(r); }
                else consider(r);
            }
            closedir(dp);
            for (const auto& r : sub) scan(r, depth + 1);
#endif
        };
        scan("", 0);
        std::sort(sbe.begin(), sbe.end()); std::sort(scs.begin(), scs.end());

        // Crush presets first, so .sbe presets can pick them up by name
        std::vector<std::pair<std::string, efx::Scs>> crush;
        for (const auto& f : scs)
        {
            std::vector<uint8_t> bytes; efx::Scs c;
            if (!mpc::readFile(dir + "/" + f, bytes) || !efx::parseScs(bytes, c)) continue;
            std::string nm = f.substr(f.find_last_of('/') == std::string::npos ? 0 : f.find_last_of('/') + 1);
            nm = nm.substr(0, nm.size() - 4); std::replace(nm.begin(), nm.end(), '_', ' ');
            crush.emplace_back(nm, c);
        }
        int added = 0;
        for (const auto& f : sbe)
        {
            if ((int)sets_.size() >= kMaxSets - 1 || added >= 540) break;
            std::vector<uint8_t> bytes; efx::Preset ep;
            if (!mpc::readFile(dir + "/" + f, bytes)) continue;
            const bool v2 = lower(f).size() > 5 && lower(f).compare(f.size() - 5, 5, ".sbe2") == 0;
            if (!(v2 ? efx::parseSbe2(bytes, ep) : efx::parseSbe(bytes, ep))) continue;
            GridSet g;
            std::string title = ep.title;
            if (title.empty() || lower(title) == "default")
            {
                const size_t sl = f.find_last_of('/');
                title = f.substr(sl == std::string::npos ? 0 : sl + 1);
                title = title.substr(0, title.find_last_of('.'));
                std::replace(title.begin(), title.end(), '_', ' ');
            }
            g.name = title;
            std::memcpy(g.m, ep.mask, sizeof g.m); std::memcpy(g.st, ep.start, sizeof g.st);
            int res = 0, loop = ep.loopLen;
            if (v2)
            {   // Effectrix 2 resolution: 0 = 1/2, 1 = 1/4, 2 = 1/8, 3 = 1/16, 4 = 1/32. Glitch Grid's slowest step
                // is 1/8, so 1/4 and 1/2 patterns are written out at 1/8 with each step held for 2 or 4 steps.
                int factor = 1;
                switch (ep.res)
                {
                case 0: res = 2; factor = loop <= 8 ? 4 : loop <= 16 ? 2 : 1; break;
                case 1: res = 2; factor = loop <= 16 ? 2 : 1; break;
                case 2: res = 2; break;
                case 4: res = 1; break;
                default: res = 0; break;
                }
                if (factor > 1)
                {
                    for (int p = 0; p < kPatterns; ++p) for (int l = 0; l < kLanes; ++l)
                    {
                        uint32_t m = 0, st = 0;
                        for (int s = 0; s * factor < kSteps; ++s)
                        {
                            if (g.m[p][l] >> s & 1) for (int k = 0; k < factor; ++k) m |= 1u << (s * factor + k);
                            if (g.st[p][l] >> s & 1) st |= 1u << (s * factor);
                        }
                        g.m[p][l] = m; g.st[p][l] = st;
                    }
                    loop *= factor;
                }
            }
            sets_.push_back(g);
            std::vector<float> v = baseValues((int)sets_.size() - 1);
            v[kLoopLen] = (float)mpc::clamp(loop, 1, kSteps);
            if (v2) { v[kRes] = (float)res; v[kPattern] = (float)(ep.selPattern + 1); }
            for (int l = 0; l < kLanes; ++l)
            {
                voice(v, l, ep.fxName[l]);
                if (l == 7) for (const auto& c : crush) if (lower(c.first) == lower(ep.fxName[l])) crushFromScs(v, c.second);
            }
            addProgram(("E: " + title).c_str(), v);
            ++added;
        }
        // each Crush preset as a ready-made program: crunch on the off-beats over Grid Init's empty grid
        if ((int)sets_.size() < kMaxSets - 1 && !crush.empty())
        {
            GridSet g; g.name = "Crush Beats";
            addBlocks(g, 0, 7, {4, 7, 12, 15, 20, 23, 28, 31});
            derivePatterns(g);
            sets_.push_back(g);
            for (const auto& c : crush)
            {
                std::vector<float> v = baseValues((int)sets_.size() - 1);
                crushFromScs(v, c.second);
                addProgram(("C: " + c.first).c_str(), v);
                ++added;
            }
        }
        if (added) mpc::log("Glitch Grid: imported %d Effectrix presets", added);
    }

    std::vector<kz::Slot> slots_;
    LaneRun lane_[kLanes];
    std::vector<GridSet> sets_;
    std::atomic<uint32_t> gm_[kPatterns][kLanes], gs_[kPatterns][kLanes];
    uint32_t stM_[kPatterns][kLanes] = {}, stS_[kPatterns][kLanes] = {};
    std::atomic<bool> staged_{false};
    bool syncing_ = false;
    kz::Rng rng_;
    int lastStep_ = -1;
    double freeBeat_ = 0;
    float sr_ = 44100.f;
    float lim_ = 1.f;
};

MPC_PLUGIN_ENTRY(GlitchGrid)
