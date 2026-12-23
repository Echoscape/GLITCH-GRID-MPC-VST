// mpc_clap.cpp - runs an MPC Plugin SDK plugin as a CLAP plugin on desktop (Linux, Windows, macOS).
//
// The SDK turns a plugin into a VST2-style AEffect (framework/mpc_plugin.h, MPC_PLUGIN_ENTRY). This file is
// compiled into the same library and plays the host's part for that AEffect: it opens it, feeds it audio,
// parameters, notes and the CLAP transport (answering audioMasterGetTime), and maps state to CLAP's state
// extension. Nothing is copied from any SDK but the CLAP headers (MIT, github.com/free-audio/clap).
//
// Build settings (defines):
//   MPC_CLAP_ID        reverse-DNS id, e.g. "com.echoscape.glitch-grid"   (required)
//   MPC_CLAP_FEATURES  comma-separated CLAP feature strings, e.g. "audio-effect","multi-effects","stereo"
//   MPC_CLAP_URL       product URL (optional)
//
// Parameters: CLAP id = SDK parameter index (the SDK's parameter order is permanent), values in plain units
// (dB, %, choice index ...). No custom GUI: hosts show their generic parameter editor.
// A plugin with more than one program also gets a "Program" parameter (id kProgramId, listed last) that
// recalls the SDK program, as the MPC's preset popup does.

#include <clap/clap.h>

#include "mpc_plugin.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" AEffect* VSTPluginMain(audioMasterCallback host);

#ifndef MPC_CLAP_ID
#error "define MPC_CLAP_ID"
#endif
#ifndef MPC_CLAP_FEATURES
#define MPC_CLAP_FEATURES "audio-effect", "stereo"
#endif
#ifndef MPC_CLAP_URL
#define MPC_CLAP_URL ""
#endif

namespace {

const clap_id kProgramId = 0x50524F47u;   // 'PROG': fixed, so it never collides with SDK parameter indexes

// ---------------------------------------------------------------------------------------------------------
// Static description, read once from a throwaway instance (CLAP descriptors must outlive every instance).
// ---------------------------------------------------------------------------------------------------------
struct Desc
{
    std::string name, vendor, version;
    bool instrument = false;
    clap_plugin_descriptor_t d{};
    std::vector<const char*> features;
};
Desc g_desc;
bool g_descReady = false;

VstIntPtr probeHost(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    return op == audioMasterVersion ? 2400 : 0;
}

bool buildDescriptor()
{
    if (g_descReady) return true;
    AEffect* e = VSTPluginMain(&probeHost);
    if (e == nullptr) return false;
    mpc::Plugin* p = static_cast<mpc::Plugin*>(e->object);
    const mpc::PluginInfo& info = p->info();
    g_desc.name = info.name;
    g_desc.vendor = info.vendor;
    char v[32];
    const int ver = info.version;   // 1000 = 1.0.0
    std::snprintf(v, sizeof v, "%d.%d.%d", ver / 1000, (ver / 100) % 10, ver % 100);
    g_desc.version = v;
    g_desc.instrument = info.isInstrument;
    e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);

    static const char* feats[] = { MPC_CLAP_FEATURES };
    for (const char* f : feats) g_desc.features.push_back(f);
    g_desc.features.push_back(nullptr);

    clap_plugin_descriptor_t& d = g_desc.d;
    d.clap_version = CLAP_VERSION;
    d.id = MPC_CLAP_ID;
    d.name = g_desc.name.c_str();
    d.vendor = g_desc.vendor.c_str();
    d.url = MPC_CLAP_URL;
    d.manual_url = "";
    d.support_url = "";
    d.version = g_desc.version.c_str();
    d.description = "";
    d.features = g_desc.features.data();
    g_descReady = true;
    return true;
}

// ---------------------------------------------------------------------------------------------------------
// One plugin instance
// ---------------------------------------------------------------------------------------------------------
struct Instance
{
    clap_plugin_t plugin{};
    const clap_host_t* host = nullptr;
    const clap_host_params_t* hostParams = nullptr;
    const clap_host_latency_t* hostLatency = nullptr;
    AEffect* effect = nullptr;
    mpc::Plugin* p = nullptr;

    double sampleRate = 44100.0;
    uint32_t maxFrames = 512;
    bool active = false;

    VstTimeInfo time{};
    bool timeValid = false;
    double freeRunSamples = 0.0;          // sample position when the host gives no timeline

    std::vector<float> silence;           // input for instruments (no audio inputs)
    std::vector<float> scratchOut[2];     // output when the host gives fewer than 2 channels
    std::vector<VstMidiEvent> midi;       // events for the current sub-block
    std::vector<uint8_t> eventsMem;       // VstEvents header + pointer array
    std::atomic<bool> rescanPending{false};

    bool hasPrograms() const { return p->numPrograms() > 1; }
};

Instance* fromAEffect(AEffect* e) { return e ? static_cast<Instance*>(e->user) : nullptr; }
Instance* self(const clap_plugin_t* p) { return static_cast<Instance*>(p->plugin_data); }

// The SDK plugin calls this for host services.
VstIntPtr hostCallback(AEffect* e, VstInt32 op, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    (void)index; (void)value; (void)ptr; (void)opt;
    Instance* in = fromAEffect(e);
    switch (op)
    {
        case audioMasterVersion: return 2400;
        case audioMasterGetTime: return (in && in->timeValid) ? reinterpret_cast<VstIntPtr>(&in->time) : 0;
        case audioMasterGetSampleRate: return in ? (VstIntPtr)in->sampleRate : 44100;
        case audioMasterGetBlockSize: return in ? (VstIntPtr)in->maxFrames : 512;
        case audioMasterIOChanged:
            if (in && in->hostLatency && in->active) in->hostLatency->changed(in->host);
            return 1;
        case audioMasterUpdateDisplay:
            // may come from the audio thread (e.g. a pattern change re-filling grid cells): rescan on the main thread
            if (in && in->host) { in->rescanPending.store(true); in->host->request_callback(in->host); }
            return 1;
        default: return 0;   // automate/begin/end edit: there is no plugin GUI, so nothing to report
    }
}

// --- parameters (plain values) ---------------------------------------------------------------------------
void setPlain(Instance* in, uint32_t i, double plain)
{
    if ((int)i >= in->p->numParams()) return;
    in->p->set((int)i, (float)plain);
}

void applyEvent(Instance* in, const clap_event_header_t* h, int offset)
{
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    if (h->type == CLAP_EVENT_PARAM_VALUE)
    {
        const clap_event_param_value_t* ev = reinterpret_cast<const clap_event_param_value_t*>(h);
        if (ev->param_id == kProgramId)
        {
            if (!in->hasPrograms()) return;
            const int prog = (int)std::lround(ev->value);
            if (prog == in->p->currentProgram()) return;
            in->p->setProgram(prog);                       // atomics only: safe on the audio thread
            in->rescanPending.store(true);                 // the host learns the new values on the main thread
            in->host->request_callback(in->host);
            return;
        }
        setPlain(in, ev->param_id, ev->value);
        return;
    }
    if (!in->p->info().isInstrument || offset < 0) return;
    uint8_t b[3] = {0, 0, 0};
    if (h->type == CLAP_EVENT_NOTE_ON || h->type == CLAP_EVENT_NOTE_OFF)
    {
        const clap_event_note_t* n = reinterpret_cast<const clap_event_note_t*>(h);
        if (n->key < 0 || n->key > 127) return;
        const int ch = n->channel >= 0 && n->channel < 16 ? n->channel : 0;
        int vel = (int)std::lround(n->velocity * 127.0);
        vel = vel < 0 ? 0 : vel > 127 ? 127 : vel;
        if (h->type == CLAP_EVENT_NOTE_ON) { b[0] = (uint8_t)(0x90 | ch); b[2] = (uint8_t)(vel == 0 ? 1 : vel); }
        else { b[0] = (uint8_t)(0x80 | ch); b[2] = (uint8_t)vel; }
        b[1] = (uint8_t)n->key;
    }
    else if (h->type == CLAP_EVENT_MIDI)
    {
        const clap_event_midi_t* m = reinterpret_cast<const clap_event_midi_t*>(h);
        std::memcpy(b, m->data, 3);
    }
    else return;
    VstMidiEvent me;
    std::memset(&me, 0, sizeof me);
    me.type = kVstMidiType;
    me.byteSize = sizeof(VstMidiEvent);
    me.deltaFrames = offset;
    me.midiData[0] = (char)b[0]; me.midiData[1] = (char)b[1]; me.midiData[2] = (char)b[2];
    if (in->midi.size() < in->midi.capacity()) in->midi.push_back(me);   // capacity reserved at activate
}

void sendMidi(Instance* in)
{
    if (in->midi.empty()) return;
    VstEvents* evs = reinterpret_cast<VstEvents*>(in->eventsMem.data());
    evs->numEvents = (VstInt32)in->midi.size();
    evs->reserved = 0;
    for (size_t k = 0; k < in->midi.size(); ++k) evs->events[k] = reinterpret_cast<VstEvent*>(&in->midi[k]);
    in->effect->dispatcher(in->effect, effProcessEvents, 0, 0, evs, 0.0f);
    in->midi.clear();
}

// --- transport -------------------------------------------------------------------------------------------
void fillTime(Instance* in, const clap_event_transport_t* t, uint32_t frames)
{
    VstTimeInfo& ti = in->time;
    std::memset(&ti, 0, sizeof ti);
    ti.sampleRate = in->sampleRate;
    ti.timeSigNumerator = 4;
    ti.timeSigDenominator = 4;
    ti.tempo = 120.0;
    ti.flags = kVstTempoValid | kVstTimeSigValid;
    ti.samplePos = in->freeRunSamples;
    if (t != nullptr)
    {
        if (t->flags & CLAP_TRANSPORT_IS_PLAYING) ti.flags |= kVstTransportPlaying;
        if (t->flags & CLAP_TRANSPORT_IS_RECORDING) ti.flags |= kVstTransportRecording;
        if (t->flags & CLAP_TRANSPORT_HAS_TEMPO) ti.tempo = t->tempo;
        if (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE)
        {
            ti.ppqPos = (double)t->song_pos_beats / (double)CLAP_BEATTIME_FACTOR;
            ti.barStartPos = (double)t->bar_start / (double)CLAP_BEATTIME_FACTOR;
            ti.flags |= kVstPpqPosValid | kVstBarsValid;
        }
        if (t->flags & CLAP_TRANSPORT_IS_LOOP_ACTIVE)
        {
            ti.flags |= kVstTransportCycleActive | kVstCyclePosValid;
            ti.cycleStartPos = (double)t->loop_start_beats / (double)CLAP_BEATTIME_FACTOR;
            ti.cycleEndPos = (double)t->loop_end_beats / (double)CLAP_BEATTIME_FACTOR;
        }
        if (t->flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE)
        {
            ti.timeSigNumerator = t->tsig_num;
            ti.timeSigDenominator = t->tsig_denom;
        }
        if (t->flags & CLAP_TRANSPORT_HAS_SECONDS_TIMELINE)
            ti.samplePos = (double)t->song_pos_seconds / (double)CLAP_SECTIME_FACTOR * in->sampleRate;
    }
    in->timeValid = true;
    in->freeRunSamples += frames;
}

// Advance the transport by `frames` inside one CLAP block (for sub-blocks after the first).
void advanceTime(Instance* in, uint32_t frames)
{
    VstTimeInfo& ti = in->time;
    ti.samplePos += frames;
    if ((ti.flags & kVstTransportPlaying) && (ti.flags & kVstPpqPosValid))
        ti.ppqPos += frames / in->sampleRate * ti.tempo / 60.0;
}

// ---------------------------------------------------------------------------------------------------------
// clap_plugin callbacks
// ---------------------------------------------------------------------------------------------------------
bool CLAP_ABI pInit(const clap_plugin_t* plugin)
{
    Instance* in = self(plugin);
    in->hostParams = static_cast<const clap_host_params_t*>(in->host->get_extension(in->host, CLAP_EXT_PARAMS));
    in->hostLatency = static_cast<const clap_host_latency_t*>(in->host->get_extension(in->host, CLAP_EXT_LATENCY));
    in->effect = VSTPluginMain(&hostCallback);
    if (in->effect == nullptr) return false;
    in->effect->user = in;
    in->p = static_cast<mpc::Plugin*>(in->effect->object);
    in->effect->dispatcher(in->effect, effOpen, 0, 0, nullptr, 0.0f);
    // Start on program 0, as the MPC and VST2 hosts do when they open a plugin: some plugins keep their
    // patterns or sounds in programs, and their bare parameter defaults are a blank (silent) starting point.
    if (in->p->numPrograms() > 0) in->effect->dispatcher(in->effect, effSetProgram, 0, 0, nullptr, 0.0f);
    return true;
}

void CLAP_ABI pDestroy(const clap_plugin_t* plugin)
{
    Instance* in = self(plugin);
    if (in->effect) in->effect->dispatcher(in->effect, effClose, 0, 0, nullptr, 0.0f);
    delete in;
}

bool CLAP_ABI pActivate(const clap_plugin_t* plugin, double sr, uint32_t minFrames, uint32_t maxFrames)
{
    (void)minFrames;
    Instance* in = self(plugin);
    in->sampleRate = sr;
    in->maxFrames = maxFrames > 0 ? maxFrames : 512;
    if (in->maxFrames > 512) in->maxFrames = 512;     // the SDK's plugins expect blocks of at most 512
    in->silence.assign(in->maxFrames, 0.0f);
    in->scratchOut[0].assign(in->maxFrames, 0.0f);
    in->scratchOut[1].assign(in->maxFrames, 0.0f);
    in->midi.clear();
    in->midi.reserve(1024);
    in->eventsMem.assign(sizeof(VstEvents) + 1024 * sizeof(VstEvent*), 0);
    in->effect->dispatcher(in->effect, effSetSampleRate, 0, 0, nullptr, (float)sr);
    in->effect->dispatcher(in->effect, effSetBlockSize, 0, (VstIntPtr)in->maxFrames, nullptr, 0.0f);
    in->effect->dispatcher(in->effect, effMainsChanged, 0, 1, nullptr, 0.0f);
    in->freeRunSamples = 0.0;
    in->active = true;
    return true;
}

void CLAP_ABI pDeactivate(const clap_plugin_t* plugin)
{
    Instance* in = self(plugin);
    in->effect->dispatcher(in->effect, effMainsChanged, 0, 0, nullptr, 0.0f);
    in->active = false;
}

bool CLAP_ABI pStartProcessing(const clap_plugin_t*) { return true; }
void CLAP_ABI pStopProcessing(const clap_plugin_t*) {}
void CLAP_ABI pReset(const clap_plugin_t* plugin)
{
    Instance* in = self(plugin);
    in->effect->dispatcher(in->effect, effMainsChanged, 0, 0, nullptr, 0.0f);
    in->effect->dispatcher(in->effect, effMainsChanged, 0, 1, nullptr, 0.0f);
}

clap_process_status CLAP_ABI pProcess(const clap_plugin_t* plugin, const clap_process_t* proc)
{
    Instance* in = self(plugin);
    const uint32_t total = proc->frames_count;
    const uint32_t nEv = proc->in_events ? proc->in_events->size(proc->in_events) : 0;
    uint32_t evIdx = 0;

    fillTime(in, proc->transport, total);

    const bool hasIn = !in->p->info().isInstrument && proc->audio_inputs_count > 0 && proc->audio_inputs[0].data32;
    const bool hasOut = proc->audio_outputs_count > 0 && proc->audio_outputs[0].data32;

    uint32_t done = 0;
    while (done < total)
    {
        // a sub-block runs to the next event or to the block-size limit; events at its start apply first
        uint32_t end = total;
        if (end - done > in->maxFrames) end = done + in->maxFrames;
        while (evIdx < nEv)
        {
            const clap_event_header_t* h = proc->in_events->get(proc->in_events, evIdx);
            if (h->time > done) { if (h->time < end) end = h->time; break; }
            applyEvent(in, h, 0);
            ++evIdx;
        }
        const uint32_t n = end - done;
        sendMidi(in);

        float* ins[2];
        float* outs[2];
        for (int c = 0; c < 2; ++c)
        {
            if (hasIn)
            {
                const uint32_t chs = proc->audio_inputs[0].channel_count;
                ins[c] = proc->audio_inputs[0].data32[chs > (uint32_t)c ? c : 0] + done;
            }
            else ins[c] = in->silence.data();
            if (hasOut && proc->audio_outputs[0].channel_count > (uint32_t)c) outs[c] = proc->audio_outputs[0].data32[c] + done;
            else outs[c] = in->scratchOut[c].data();
        }
        in->effect->processReplacing(in->effect, ins, outs, (VstInt32)n);
        if (hasOut && proc->audio_outputs[0].channel_count == 1)   // mono out: average
            for (uint32_t k = 0; k < n; ++k) outs[0][k] = 0.5f * (outs[0][k] + in->scratchOut[1][k]);

        done = end;
        if (done < total) advanceTime(in, n);
    }
    while (evIdx < nEv) applyEvent(in, proc->in_events->get(proc->in_events, evIdx++), -1);
    in->timeValid = false;
    return CLAP_PROCESS_CONTINUE;
}

// --- audio ports -----------------------------------------------------------------------------------------
uint32_t CLAP_ABI apCount(const clap_plugin_t* plugin, bool isInput)
{
    return isInput ? (self(plugin)->p->info().isInstrument ? 0u : 1u) : 1u;
}
bool CLAP_ABI apGet(const clap_plugin_t* plugin, uint32_t index, bool isInput, clap_audio_port_info_t* info)
{
    if (index != 0 || index >= apCount(plugin, isInput)) return false;
    info->id = isInput ? 0 : 1;
    std::snprintf(info->name, sizeof info->name, "%s", isInput ? "Input" : "Output");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports_t kAudioPorts = { apCount, apGet };

// --- note ports (instruments) ----------------------------------------------------------------------------
uint32_t CLAP_ABI npCount(const clap_plugin_t* plugin, bool isInput)
{
    return (isInput && self(plugin)->p->info().isInstrument) ? 1u : 0u;
}
bool CLAP_ABI npGet(const clap_plugin_t* plugin, uint32_t index, bool isInput, clap_note_port_info_t* info)
{
    if (index != 0 || npCount(plugin, isInput) == 0) return false;
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_MIDI;
    std::snprintf(info->name, sizeof info->name, "Notes");
    return true;
}
const clap_plugin_note_ports_t kNotePorts = { npCount, npGet };

// --- params ----------------------------------------------------------------------------------------------
uint32_t CLAP_ABI prCount(const clap_plugin_t* plugin)
{
    Instance* in = self(plugin);
    return (uint32_t)in->p->numParams() + (in->hasPrograms() ? 1u : 0u);
}

bool CLAP_ABI prInfo(const clap_plugin_t* plugin, uint32_t index, clap_param_info_t* info)
{
    Instance* in = self(plugin);
    if ((int)index == in->p->numParams() && in->hasPrograms())
    {
        std::memset(info, 0, sizeof *info);
        info->id = kProgramId;
        info->flags = CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;
        info->min_value = 0;
        info->max_value = in->p->numPrograms() - 1;
        info->default_value = 0;
        std::snprintf(info->name, sizeof info->name, "%s", "Program");
        return true;
    }
    if ((int)index >= in->p->numParams()) return false;
    const mpc::Param& pr = in->p->param((int)index);
    std::memset(info, 0, sizeof *info);
    info->id = index;
    info->flags = pr.automatable ? CLAP_PARAM_IS_AUTOMATABLE : 0;
    switch (pr.kind)
    {
        case mpc::Param::Kind::Bool:
            info->flags |= CLAP_PARAM_IS_STEPPED; info->min_value = 0; info->max_value = 1; break;
        case mpc::Param::Kind::Choice:
            info->flags |= CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;
            info->min_value = 0; info->max_value = pr.choices.size() > 1 ? (double)(pr.choices.size() - 1) : 0; break;
        case mpc::Param::Kind::Int:
            info->flags |= CLAP_PARAM_IS_STEPPED; info->min_value = pr.min; info->max_value = pr.max; break;
        default:
            info->min_value = pr.min; info->max_value = pr.max; break;
    }
    info->default_value = pr.def;
    std::snprintf(info->name, sizeof info->name, "%s", pr.name.c_str());
    std::snprintf(info->module, sizeof info->module, "%s", "");
    return true;
}

bool CLAP_ABI prValue(const clap_plugin_t* plugin, clap_id id, double* out)
{
    Instance* in = self(plugin);
    if (id == kProgramId && in->hasPrograms()) { *out = in->p->currentProgram(); return true; }
    if ((int)id >= in->p->numParams()) return false;
    *out = in->p->get((int)id);
    return true;
}

bool CLAP_ABI prToText(const clap_plugin_t* plugin, clap_id id, double value, char* buf, uint32_t cap)
{
    Instance* in = self(plugin);
    if (cap == 0) return false;
    if (id == kProgramId && in->hasPrograms())
    {
        const int k = (int)std::lround(value);
        std::snprintf(buf, cap, "%s", in->p->programName(k < 0 ? 0 : k));
        return true;
    }
    if ((int)id >= in->p->numParams()) return false;
    const mpc::Param& pr = in->p->param((int)id);
    const float plain = pr.toPlain(pr.toNormalised((float)value));   // snap to what the plugin would use
    std::string s;
    if (!in->p->formatValue((int)id, plain, s)) s = pr.display(plain);
    std::snprintf(buf, cap, "%s", s.c_str());
    return true;
}

bool CLAP_ABI prFromText(const clap_plugin_t* plugin, clap_id id, const char* text, double* out)
{
    Instance* in = self(plugin);
    if (text == nullptr) return false;
    if (id == kProgramId && in->hasPrograms())
    {
        for (int k = 0; k < in->p->numPrograms(); ++k)
            if (!std::strcmp(in->p->programName(k), text)) { *out = k; return true; }
        return false;
    }
    if ((int)id >= in->p->numParams()) return false;
    const mpc::Param& pr = in->p->param((int)id);
    if (pr.kind == mpc::Param::Kind::Choice)
        for (size_t k = 0; k < pr.choices.size(); ++k)
            if (pr.choices[k] == text) { *out = (double)k; return true; }
    char* endp = nullptr;
    const double v = std::strtod(text, &endp);
    if (endp == text) return false;
    *out = v;
    return true;
}

void CLAP_ABI prFlush(const clap_plugin_t* plugin, const clap_input_events_t* inEv, const clap_output_events_t*)
{
    Instance* in = self(plugin);
    const uint32_t n = inEv ? inEv->size(inEv) : 0;
    for (uint32_t k = 0; k < n; ++k) applyEvent(in, inEv->get(inEv, k), -1);
}
const clap_plugin_params_t kParams = { prCount, prInfo, prValue, prToText, prFromText, prFlush };

// --- state -----------------------------------------------------------------------------------------------
bool CLAP_ABI stSave(const clap_plugin_t* plugin, const clap_ostream_t* stream)
{
    Instance* in = self(plugin);
    void* data = nullptr;
    const VstIntPtr size = in->effect->dispatcher(in->effect, effGetChunk, 0, 0, &data, 0.0f);
    if (size <= 0 || data == nullptr) return false;
    const uint8_t* b = static_cast<const uint8_t*>(data);
    int64_t left = (int64_t)size;
    while (left > 0)
    {
        const int64_t w = stream->write(stream, b, (uint64_t)left);
        if (w <= 0) return false;
        b += w; left -= w;
    }
    return true;
}

bool CLAP_ABI stLoad(const clap_plugin_t* plugin, const clap_istream_t* stream)
{
    Instance* in = self(plugin);
    std::vector<uint8_t> buf;
    uint8_t tmp[8192];
    for (;;)
    {
        const int64_t r = stream->read(stream, tmp, sizeof tmp);
        if (r < 0) return false;
        if (r == 0) break;
        buf.insert(buf.end(), tmp, tmp + r);
        if (buf.size() > (64u << 20)) return false;
    }
    const bool ok = in->effect->dispatcher(in->effect, effSetChunk, 0, (VstIntPtr)buf.size(), buf.data(), 0.0f) != 0;
    if (ok && in->hostParams) in->hostParams->rescan(in->host, CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_TEXT);
    return ok;
}
const clap_plugin_state_t kState = { stSave, stLoad };

// --- latency ---------------------------------------------------------------------------------------------
uint32_t CLAP_ABI latGet(const clap_plugin_t* plugin) { return (uint32_t)self(plugin)->effect->initialDelay; }
const clap_plugin_latency_t kLatency = { latGet };

const void* CLAP_ABI pGetExtension(const clap_plugin_t* plugin, const char* id)
{
    if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &kAudioPorts;
    if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &kParams;
    if (!std::strcmp(id, CLAP_EXT_STATE)) return &kState;
    if (!std::strcmp(id, CLAP_EXT_LATENCY)) return &kLatency;
    if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS) && self(plugin)->p->info().isInstrument) return &kNotePorts;
    return nullptr;
}

void CLAP_ABI pOnMainThread(const clap_plugin_t* plugin)
{
    Instance* in = self(plugin);
    if (in->rescanPending.exchange(false) && in->hostParams)
        in->hostParams->rescan(in->host, CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_TEXT);
}

// ---------------------------------------------------------------------------------------------------------
// Factory and entry
// ---------------------------------------------------------------------------------------------------------
uint32_t CLAP_ABI fCount(const clap_plugin_factory_t*) { return g_descReady ? 1u : 0u; }
const clap_plugin_descriptor_t* CLAP_ABI fDesc(const clap_plugin_factory_t*, uint32_t i)
{
    return (i == 0 && g_descReady) ? &g_desc.d : nullptr;
}
const clap_plugin_t* CLAP_ABI fCreate(const clap_plugin_factory_t*, const clap_host_t* host, const char* id)
{
    if (!g_descReady || !clap_version_is_compatible(host->clap_version) || std::strcmp(id, MPC_CLAP_ID) != 0)
        return nullptr;
    Instance* in = new Instance();
    in->host = host;
    clap_plugin_t& p = in->plugin;
    p.desc = &g_desc.d;
    p.plugin_data = in;
    p.init = pInit;
    p.destroy = pDestroy;
    p.activate = pActivate;
    p.deactivate = pDeactivate;
    p.start_processing = pStartProcessing;
    p.stop_processing = pStopProcessing;
    p.reset = pReset;
    p.process = pProcess;
    p.get_extension = pGetExtension;
    p.on_main_thread = pOnMainThread;
    return &in->plugin;
}
const clap_plugin_factory_t kFactory = { fCount, fDesc, fCreate };

} // namespace

// Entry functions. They are exported under their own names so that a wrapper (clap-wrapper's VST3) can link
// this file statically and build its own clap_entry from them (see mpc_clap_entry.cpp); a plain CLAP build
// defines clap_entry right here.
bool CLAP_ABI mpc_clap_entry_init(const char*) { return buildDescriptor(); }
void CLAP_ABI mpc_clap_entry_deinit() {}
const void* CLAP_ABI mpc_clap_entry_get_factory(const char* id)
{
    return !std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &kFactory : nullptr;
}

#ifndef MPC_CLAP_SEPARATE_ENTRY
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = { CLAP_VERSION, mpc_clap_entry_init,
                                                                mpc_clap_entry_deinit, mpc_clap_entry_get_factory };
#endif
