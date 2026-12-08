// render.cpp - desktop harness: runs a synthetic 128 BPM drum loop through a factory program and
// writes a WAV plus a per-beat level map (B = build, G = gap, D = drop zone).
//   render <program> out.wav [bars] [phrase choice] [build choice]
// Set DZ_SHOUT_PATH to a folder of WAVs to hear shouts.
#include "../src/DropZone.cpp"
#include <cstdio>
static void wav(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen(path, "wb"); if (!f) return; const uint32_t n = (uint32_t)L.size();
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + n * 4); std::fwrite("WAVEfmt ", 1, 8, f); w32(16); w16(1); w16(2); w32((uint32_t)sr); w32((uint32_t)sr * 4); w16(4); w16(16); std::fwrite("data", 1, 4, f); w32(n * 4);
    for (uint32_t i = 0; i < n; ++i) { int16_t a = (int16_t)std::max(-32767.f, std::min(32767.f, L[i] * 32767.f)), b = (int16_t)std::max(-32767.f, std::min(32767.f, R[i] * 32767.f)); std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f); }
    std::fclose(f);
}
int main(int argc, char** argv)
{
    if (argc < 3) { std::printf("usage: render <program> out.wav [bars] [phrase] [build]\n"); return 1; }
    const int sr = 44100, B = 256; const double bpm = 128;
    DropZone* pl = new DropZone();
    pl->setProgram(std::atoi(argv[1]));
    const int bars = argc > 3 ? std::atoi(argv[3]) : 8;
    if (argc > 4) pl->set(dz::kPhrase, (float)std::atoi(argv[4]));
    if (argc > 5) pl->set(dz::kBuild, (float)std::atoi(argv[5]));
    for (int a = 6; a < argc; ++a) { int i; float v; if (std::sscanf(argv[a], "%d=%f", &i, &v) == 2) pl->set(i, v); }
    if (pl->getInt(dz::kTrigger) == 1) pl->set(dz::kFire, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));   // let the worker load shouts
    pl->prepare(sr, B); pl->reset();
    const double spb = 60.0 / bpm * sr;
    const int total = (int)(bars * 4 * spb);
    std::vector<float> dl(total), ol(total), orr(total);
    uint32_t rs = 1; auto rnd = [&]() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (float)(int32_t)rs / 2147483648.f; };
    for (int i = 0; i < total; ++i)
    {
        const double beat = i / spb; const double fb = beat - std::floor(beat); const int bi = (int)beat % 4;
        const double t = fb * spb / sr; float x = 0;
        x += std::sin(2 * M_PI * (50 + 120 * std::exp(-t * 30)) * t) * std::exp(-t * 6) * 0.6f;
        if (bi == 1 || bi == 3) x += rnd() * std::exp(-t * 18) * 0.35f;
        const double fe = std::fmod(beat * 2, 1.0) * spb / 2 / sr; x += rnd() * std::exp(-fe * 60) * 0.1f;
        const double ph = std::fmod(i * 220.0 / sr, 1.0); x += (float)(ph * 2 - 1) * 0.06f;
        dl[i] = x;
    }
    float a[B], b[B]; float* outs[2] = { a, b };
    double ppq = 0;
    for (int pos = 0; pos < total; pos += B)
    {
        const int n = std::min(B, total - pos);
        for (int i = 0; i < n; ++i) { a[i] = dl[pos + i]; b[i] = dl[pos + i]; }
        mpc::ProcessContext ctx; ctx.inputs = outs; ctx.numInputs = 2; ctx.outputs = outs; ctx.numOutputs = 2; ctx.numFrames = n; ctx.sampleRate = sr;
        ctx.transport.valid = true; ctx.transport.tempoValid = true; ctx.transport.bpm = bpm; ctx.transport.playing = true; ctx.transport.ppqValid = true; ctx.transport.ppqPos = ppq;
        pl->process(ctx); ppq += n * bpm / 60.0 / sr;
        for (int i = 0; i < n; ++i) { ol[pos + i] = a[i]; orr[pos + i] = b[i]; }
    }
    wav(argv[2], ol, orr, sr);
    double peak = 0;
    std::printf("%-22s ", pl->programName(std::atoi(argv[1])));
    for (int bt = 0; bt < bars * 4; ++bt)
    {
        double s = 0, d = 0; const int i0 = (int)(bt * spb), i1 = (int)((bt + 1) * spb);
        for (int i = i0; i < i1 && i < total; ++i) { s += ol[i] * ol[i] + orr[i] * orr[i]; d += 2 * dl[i] * dl[i]; peak = std::max(peak, (double)std::max(std::fabs(ol[i]), std::fabs(orr[i]))); }
        const double db = 10 * std::log10(s / d + 1e-12);
        std::printf("%c", bt % 4 == 0 ? '|' : ' ');
        std::printf("%+3.0f", db);
    }
    std::printf("  peak %.1f dBFS\n", 20 * std::log10(peak + 1e-9));
    delete pl; return 0;
}
