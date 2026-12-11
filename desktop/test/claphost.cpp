// Minimal CLAP test host: loads a .clap, checks descriptor/params/ports, renders with a playing transport,
// odd block sizes and parameter events, round-trips state into a second instance, writes a WAV.
#include <clap/clap.h>
#include <dlfcn.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c, ...) do { if (c) { std::printf("PASS  "); } else { std::printf("FAIL  "); ++fails; } std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

static int rescans = 0;
static void hRescan(const clap_host_t*, clap_param_rescan_flags) { ++rescans; }
static void hClear(const clap_host_t*, clap_id, clap_param_clear_flags) {}
static void hReqFlush(const clap_host_t*) {}
static const clap_host_params_t hParams = { hRescan, hClear, hReqFlush };
static void hLatChanged(const clap_host_t*) {}
static const clap_host_latency_t hLat = { hLatChanged };
static const void* hGetExt(const clap_host_t*, const char* id)
{
    if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &hParams;
    if (!std::strcmp(id, CLAP_EXT_LATENCY)) return &hLat;
    return nullptr;
}
static void hNop(const clap_host_t*) {}
static int callbacks = 0;
static void hReqCb(const clap_host_t*) { ++callbacks; }
static const clap_host_t host = { CLAP_VERSION, nullptr, "claphost", "test", "", "1.0", hGetExt, hNop, hNop, hReqCb };

struct Events { std::vector<clap_event_param_value_t> ev; };
static uint32_t evSize(const clap_input_events_t* l) { return (uint32_t)static_cast<Events*>(l->ctx)->ev.size(); }
static const clap_event_header_t* evGet(const clap_input_events_t* l, uint32_t i) { return &static_cast<Events*>(l->ctx)->ev[i].header; }
static bool outPush(const clap_output_events_t*, const clap_event_header_t*) { return true; }

struct Buf { std::vector<uint8_t> d; size_t rd = 0; };
static int64_t sWrite(const clap_ostream_t* s, const void* b, uint64_t n) { auto* B = (Buf*)s->ctx; B->d.insert(B->d.end(), (const uint8_t*)b, (const uint8_t*)b + n); return (int64_t)n; }
static int64_t sRead(const clap_istream_t* s, void* b, uint64_t n) { auto* B = (Buf*)s->ctx; size_t k = std::min<size_t>(n, B->d.size() - B->rd); std::memcpy(b, B->d.data() + B->rd, k); B->rd += k; return (int64_t)k; }

static clap_event_param_value_t pv(uint32_t t, clap_id id, double v)
{
    clap_event_param_value_t e{};
    e.header.size = sizeof e; e.header.time = t; e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e.header.type = CLAP_EVENT_PARAM_VALUE; e.param_id = id; e.note_id = -1; e.port_index = -1; e.channel = -1; e.key = -1; e.value = v;
    return e;
}

static void writeWav(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen(path, "wb"); if (!f) return;
    uint32_t n = (uint32_t)L.size(), data = n * 4, riff = 36 + data, fmt = 16, rate = sr, br = sr * 4; uint16_t pcm = 1, ch = 2, ba = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmt, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&rate, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&ba, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&data, 4, 1, f);
    for (uint32_t i = 0; i < n; ++i) { int16_t a = (int16_t)std::lround(std::fmax(-1.f, std::fmin(1.f, L[i])) * 32767), b = (int16_t)std::lround(std::fmax(-1.f, std::fmin(1.f, R[i])) * 32767); std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f); }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: claphost plugin.clap [out.wav]\n"); return 1; }
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    CHECK(h != nullptr, "dlopen %s", h ? "" : dlerror());
    if (!h) return 2;
    auto* entry = (const clap_plugin_entry_t*)dlsym(h, "clap_entry");
    CHECK(entry && clap_version_is_compatible(entry->clap_version), "clap_entry found, version %u.%u.%u", entry ? entry->clap_version.major : 0, entry ? entry->clap_version.minor : 0, entry ? entry->clap_version.revision : 0);
    CHECK(entry->init(argv[1]), "entry init");
    auto* fac = (const clap_plugin_factory_t*)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    CHECK(fac && fac->get_plugin_count(fac) == 1, "factory with 1 plugin");
    const clap_plugin_descriptor_t* d = fac->get_plugin_descriptor(fac, 0);
    std::printf("      id=%s name=%s vendor=%s version=%s features=", d->id, d->name, d->vendor, d->version);
    for (auto f = d->features; *f; ++f) std::printf("%s ", *f);
    std::printf("\n");
    CHECK(fac->create_plugin(fac, &host, "wrong.id") == nullptr, "unknown id refused");

    const clap_plugin_t* p = fac->create_plugin(fac, &host, d->id);
    CHECK(p && p->init(p), "create + init");
    auto* params = (const clap_plugin_params_t*)p->get_extension(p, CLAP_EXT_PARAMS);
    auto* ports = (const clap_plugin_audio_ports_t*)p->get_extension(p, CLAP_EXT_AUDIO_PORTS);
    auto* state = (const clap_plugin_state_t*)p->get_extension(p, CLAP_EXT_STATE);
    CHECK(params && ports && state, "params, audio-ports and state extensions");
    CHECK(ports->count(p, true) == 1 && ports->count(p, false) == 1, "1 input port, 1 output port");
    clap_audio_port_info_t api; ports->get(p, 0, false, &api);
    CHECK(api.channel_count == 2, "stereo output");

    const uint32_t np = params->count(p);
    int bad = 0, textOk = 0; clap_id idProg = CLAP_INVALID_ID; int progShrine = -1, nprog = 0; clap_id idPattern = CLAP_INVALID_ID, idMix = CLAP_INVALID_ID, idChaos = CLAP_INVALID_ID, idClock = CLAP_INVALID_ID;
    for (uint32_t i = 0; i < np; ++i)
    {
        clap_param_info_t pi; if (!params->get_info(p, i, &pi)) { ++bad; continue; }
        double v; params->get_value(p, pi.id, &v);
        if (pi.min_value > pi.max_value || v < pi.min_value - 1e-6 || v > pi.max_value + 1e-6 || pi.default_value < pi.min_value - 1e-6 || pi.default_value > pi.max_value + 1e-6) ++bad;
        char t[256]; if (params->value_to_text(p, pi.id, v, t, sizeof t) && t[0]) ++textOk;
        double back; if (params->text_to_value(p, pi.id, t, &back) == false) { /* text with units may not parse: fine */ }
        std::string n = pi.name;
        if (n == "Program") { idProg = pi.id; for (int k = 0; k <= (int)pi.max_value; ++k) { char nm[128]; params->value_to_text(p, pi.id, k, nm, sizeof nm); if (!std::strcmp(nm, "Shrine Stutter")) progShrine = k; } nprog = (int)pi.max_value + 1; }
        if (n == "Pattern") idPattern = pi.id; if (n == "Mix") idMix = pi.id; if (n == "Chaos") idChaos = pi.id; if (n == "Clock") idClock = pi.id;
    }
    CHECK(idProg != CLAP_INVALID_ID && progShrine >= 0, "Program parameter lists %d programs, 'Shrine Stutter' = %d", nprog, progShrine);
    CHECK(np > 100 && bad == 0, "%u parameters with sane ranges/defaults (%d bad)", np, bad);
    CHECK(textOk == (int)np, "value_to_text for every parameter");
    char t[64]; params->value_to_text(p, idPattern, 4, t, sizeof t); std::printf("      Pattern=4 -> '%s'\n", t);
    params->value_to_text(p, idClock, 0, t, sizeof t); std::printf("      Clock=0 -> '%s'\n", t);

    const int sr = 44100; const uint32_t maxF = 1024;
    CHECK(p->activate(p, sr, 1, maxF), "activate 44.1 kHz, max %u frames", maxF);
    p->start_processing(p);

    // input: a 120 BPM drum-like loop (kick thump + hats) so the glitch lanes have something to chew
    const int seconds = 8; const int total = sr * seconds;
    std::vector<float> inL(total), inR(total), outL(total), outR(total);
    for (int i = 0; i < total; ++i)
    {
        double tt = (double)i / sr, beat = std::fmod(tt * 2.0, 1.0), e = std::fmod(tt * 4.0, 1.0);
        float k = (float)(0.6 * std::sin(2 * M_PI * (50 + 80 * std::exp(-beat * 30)) * beat / 2.0) * std::exp(-beat * 8));
        float hh = (float)(0.15 * ((std::rand() / (double)RAND_MAX) * 2 - 1) * std::exp(-e * 40));
        float pad = (float)(0.12 * std::sin(2 * M_PI * 220 * tt) + 0.08 * std::sin(2 * M_PI * 330 * tt));
        inL[i] = k + hh + pad; inR[i] = k + hh * 0.8f + pad;
    }
    const uint32_t blocks[] = { 1024, 37, 512, 1000, 64, 777, 256 };
    int pos = 0, bi = 0; bool nan = false; float peak = 0; int64_t beats = 0;
    while (pos < total)
    {
        uint32_t n = std::min<uint32_t>(blocks[bi++ % 7], (uint32_t)(total - pos));
        Events evs; if (pos == 0) { evs.ev.push_back(pv(0, idProg, progShrine)); evs.ev.push_back(pv(1, idMix, 100)); evs.ev.push_back(pv(n / 2, idPattern, 4)); }
        if (pos <= sr * 4 && pos + (int)n > sr * 4) evs.ev.push_back(pv(0, idChaos, 30));
        clap_input_events_t in = { &evs, evSize, evGet };
        clap_output_events_t out = { nullptr, outPush };
        clap_event_transport_t tr{}; tr.header.size = sizeof tr; tr.header.type = CLAP_EVENT_TRANSPORT;
        tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_HAS_SECONDS_TIMELINE | CLAP_TRANSPORT_HAS_TIME_SIGNATURE | CLAP_TRANSPORT_IS_PLAYING;
        tr.tempo = 120; double beatPos = pos / (double)sr * 2.0;
        tr.song_pos_beats = (clap_beattime)std::llround(beatPos * CLAP_BEATTIME_FACTOR);
        tr.song_pos_seconds = (clap_sectime)std::llround(pos / (double)sr * CLAP_SECTIME_FACTOR);
        tr.bar_start = (clap_beattime)std::llround(std::floor(beatPos / 4) * 4 * CLAP_BEATTIME_FACTOR);
        tr.tsig_num = 4; tr.tsig_denom = 4;
        float* ip[2] = { inL.data() + pos, inR.data() + pos }; float* op[2] = { outL.data() + pos, outR.data() + pos };
        clap_audio_buffer_t ib{}; ib.data32 = ip; ib.channel_count = 2;
        clap_audio_buffer_t ob{}; ob.data32 = op; ob.channel_count = 2;
        clap_process_t pr{}; pr.steady_time = pos; pr.frames_count = n; pr.transport = &tr;
        pr.audio_inputs = &ib; pr.audio_inputs_count = 1; pr.audio_outputs = &ob; pr.audio_outputs_count = 1; pr.in_events = &in; pr.out_events = &out;
        p->process(p, &pr);
        for (uint32_t k = 0; k < n; ++k) { float a = op[0][k], b = op[1][k]; if (!std::isfinite(a) || !std::isfinite(b)) nan = true; peak = std::fmax(peak, std::fmax(std::fabs(a), std::fabs(b))); }
        pos += (int)n; (void)beats;
    }
    double diff = 0, energy = 0;
    for (int i = 0; i < total; ++i) { diff += std::fabs(outL[i] - inL[i]); energy += std::fabs(outL[i]); }
    CHECK(!nan, "no NaN/Inf over %d s with block sizes 37..1024", seconds);
    CHECK(peak > 0.01f && peak <= 1.0f, "output audible and under 0 dBFS (peak %.2f dBFS)", 20 * std::log10(peak + 1e-12));
    CHECK(diff / total > 0.005, "the effect changes the signal (mean |out-in| %.4f)", diff / total);
    double v; params->get_value(p, idProg, &v); CHECK((int)v == progShrine, "Program switched to Shrine Stutter (now %d)", (int)v);
    { int r0 = rescans; CHECK(callbacks > 0, "plugin asked for a main-thread callback"); p->on_main_thread(p); CHECK(rescans > r0, "main-thread callback rescans the parameters"); }
    params->get_value(p, idPattern, &v); CHECK(std::fabs(v - 4) < 1e-6, "Pattern event applied (now %.0f)", v);
    params->get_value(p, idChaos, &v); CHECK(std::fabs(v - 30) < 0.5, "mid-render Chaos event applied (now %.1f)", v);

    // flush outside processing
    { Events evs; evs.ev.push_back(pv(0, idPattern, 7)); clap_input_events_t in = { &evs, evSize, evGet }; clap_output_events_t out = { nullptr, outPush };
      params->flush(p, &in, &out); params->get_value(p, idPattern, &v); CHECK(std::fabs(v - 7) < 1e-6, "params.flush applies values (Pattern %.0f)", v); }

    // state round trip into a fresh instance
    Buf b; clap_ostream_t os = { &b, sWrite };
    CHECK(state->save(p, &os) && b.d.size() > 16, "state save (%zu bytes)", b.d.size());
    const clap_plugin_t* q = fac->create_plugin(fac, &host, d->id); q->init(q);
    auto* qp = (const clap_plugin_params_t*)q->get_extension(q, CLAP_EXT_PARAMS);
    auto* qs = (const clap_plugin_state_t*)q->get_extension(q, CLAP_EXT_STATE);
    clap_istream_t is = { &b, sRead }; int r0 = rescans;
    CHECK(qs->load(q, &is), "state load into a second instance");
    int mism = 0; for (uint32_t i = 0; i < np; ++i) { double a, c; params->get_value(p, i, &a); qp->get_value(q, i, &c); if (std::fabs(a - c) > 1e-4 * (1 + std::fabs(a))) ++mism; }
    CHECK(mism == 0, "all %u parameter values match after load", np);
    CHECK(rescans > r0, "host asked to rescan params after load");
    Buf b2; clap_ostream_t os2 = { &b2, sWrite }; qs->save(q, &os2);
    CHECK(b2.d == b.d, "re-save is byte-identical");
    Buf junk; junk.d = { 1, 2, 3 }; clap_istream_t js = { &junk, sRead };
    CHECK(!qs->load(q, &js), "garbage state refused");

    p->stop_processing(p); p->deactivate(p);
    CHECK(p->activate(p, 48000, 1, 256), "re-activate at 48 kHz");
    p->deactivate(p);
    p->destroy(p); q->destroy(q); entry->deinit();
    if (argc > 2) writeWav(argv[2], outL, outR, sr);
    std::printf("\nResult: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
