// dz_engine.h - Drop Zone audio engine.
//
// SPDX-License-Identifier: MIT
//
// TIMELINE
//   The song is cut into phrases (4-32 bars). The last `Build` bars of each phrase are the BUILD;
//   the downbeat of the next phrase is the DROP; the 2 bars after it are the POST zone.
//   Phrase mode follows the MPC's transport; Free runs on the MPC tempo even when stopped;
//   Manual waits for Fire, starts the build on the next bar line and drops `Build` bars later.
//   Positions are in beats (quarter notes, 4/4 assumed). `ub` = beats until the drop (negative),
//   `up` = beats since the last drop.
//
// SIGNAL FLOW (per 32-sample chunk the timeline is evaluated and events fire; then per sample):
//   input -> history ring -> [Tape Stop | Stutter | Switches] (whichever region is active)
//         -> filter sweep -> build duck -> drop gap -> FX Mix with the dry input
//   generated: noise riser, saw riser, snare roll, reverse swell (build); impact, sub drop,
//              downlifter (drop); laser zaps, chip arp (build or after the drop); shouts A/B
//   sends: shouts, arp, echo throw (input) -> ping-pong echo; impact, wash (input), roll -> reverb
//   out = input + Candy Level * generated + echo + reverb -> soft clip -> Volume

#ifndef DZ_ENGINE_H
#define DZ_ENGINE_H

#include "dz_params.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dz {

constexpr float kPi = 3.14159265358979f;
inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float softclip(float x) { x = clampf(x, -3.0f, 3.0f); return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }
// transparent below 0.8, then rounds off towards 1.0 (output safety clip)
inline float safeclip(float x)
{
    const float a = std::fabs(x);
    if (a <= 0.8f) return x;
    const float y = 0.8f + 0.2f * softclip((a - 0.8f) * 5.0f) / 1.0f;
    return x < 0 ? -std::min(y, 1.0f) : std::min(y, 1.0f);
}
// sin(2*pi*ph) for ph in [0,1), parabolic approximation (no per-sample libm)
inline float fsin(float ph)
{
    const float x = ph * 2.0f - 1.0f;
    float y = 4.0f * x - 4.0f * x * std::fabs(x);
    y = 0.225f * (y * std::fabs(y) - y) + y;
    return -y;
}
inline float midiHz(float m) { return 440.0f * std::pow(2.0f, (m - 69.0f) / 12.0f); }
inline uint32_t hash32(uint32_t a) { a ^= a >> 16; a *= 0x7feb352dU; a ^= a >> 15; a *= 0x846ca68bU; a ^= a >> 16; return a; }

struct Rng
{
    uint32_t s = 0x1234567u;
    inline float bi() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(int32_t)s * (1.0f / 2147483648.0f); }
};

// TPT state-variable filter; coefficients are set once per chunk.
struct Svf
{
    float ic1 = 0, ic2 = 0, a1 = 1, a2 = 0, a3 = 0, k = 1;
    void set(float hz, float q, float sr)
    {
        hz = clampf(hz, 12.0f, sr * 0.45f);
        const float g = std::tan(kPi * hz / sr);
        k = 1.0f / std::max(0.3f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick(float x, float& lp, float& bp, float& hp)
    {
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    inline float lp(float x) { float l, b, h; tick(x, l, b, h); return l; }
    void clear() { ic1 = ic2 = 0; }
};

// A loaded vocal one-shot (stereo, peak-normalised). Owned by the plugin's worker thread.
struct Sample
{
    std::vector<float> L, R;
    double rate = 44100.0;
};

} // namespace dz
#include "dz_slots.h"
namespace dz {

class Engine
{
public:
    std::atomic<const Sample*> shoutA{ nullptr }, shoutB{ nullptr };
    std::atomic<const Sample*> fxSample{ nullptr }, impSample{ nullptr }, impRev{ nullptr };   // 1.1: DropZone_Samples
    SlotKit kit;                                                                                   // 1.2: nine-slot sample kit
    std::atomic<int> progressOut{ 0 }, statusOut{ 0 };   // status: 0 stopped 1 waiting 2 armed 3 build 4 gap 5 drop
    std::atomic<float> barsToDrop{ 0 };
    std::atomic<bool> fireDone{ false };
    std::atomic<uint32_t> blockCount{ 0 };
    std::atomic<bool> inProcess{ false };

    void prepare(double sr)
    {
        sr_ = (float)sr;
        int n = 1; while (n < (int)(sr * 4.2)) n <<= 1;
        histL_.assign((size_t)n, 0.0f); histR_.assign((size_t)n, 0.0f); hmask_ = n - 1;
        echoL_.assign((size_t)n, 0.0f); echoR_.assign((size_t)n, 0.0f);
        static const int cl[4] = { 1116, 1188, 1277, 1356 }, al[2] = { 556, 441 };
        const float s = sr_ / 44100.0f;
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < 4; ++i) comb_[c][i].b.assign((size_t)std::max(8, (int)((cl[i] + c * 23) * s)), 0.0f);
            for (int i = 0; i < 2; ++i) ap_[c][i].b.assign((size_t)std::max(8, (int)((al[i] + c * 23) * s)), 0.0f);
            static const int tl[4] = { 2311, 2687, 2953, 3361 }, tal[2] = { 773, 557 };   // thunder: longer, darker
            for (int i = 0; i < 4; ++i) thComb_[c][i].b.assign((size_t)std::max(8, (int)((tl[i] + c * 37) * s)), 0.0f);
            for (int i = 0; i < 2; ++i) thAp_[c][i].b.assign((size_t)std::max(8, (int)((tal[i] + c * 37) * s)), 0.0f);
        }
        rackL_.assign((size_t)n, 0.0f); rackR_.assign((size_t)n, 0.0f);
        thPre_.assign((size_t)std::max(64, (int)(sr * 0.05)), 0.0f);
        for (auto& ps : pshift_) ps.prepare(sr_);
        kit.prepare(sr_);
        reset();
    }

    void reset()
    {
        std::fill(histL_.begin(), histL_.end(), 0.0f); std::fill(histR_.begin(), histR_.end(), 0.0f);
        std::fill(echoL_.begin(), echoL_.end(), 0.0f); std::fill(echoR_.begin(), echoR_.end(), 0.0f);
        for (auto& ch : comb_) for (auto& c : ch) { std::fill(c.b.begin(), c.b.end(), 0.0f); c.store = 0; c.i = 0; }
        for (auto& ch : ap_) for (auto& a : ch) { std::fill(a.b.begin(), a.b.end(), 0.0f); a.i = 0; }
        wp_ = 0; ewp_ = 0; echoLp_[0] = echoLp_[1] = 0; echoDelay_ = -1;
        timelineReset(); manualActive_ = false;
        for (auto& v : shout_) v.s = nullptr;
        for (auto& z : zap_) z.env = 0;
        arp_.env = 0; snare_.env = 0; impact_.env = 0; sub_.on = false; down_.on = false;
        gapG_ = buildG_ = duckG_ = 1.0f;
        for (auto& ch : thComb_) for (auto& c : ch) { std::fill(c.b.begin(), c.b.end(), 0.0f); c.store = 0; c.i = 0; }
        for (auto& ch : thAp_) for (auto& a : ch) { std::fill(a.b.begin(), a.b.end(), 0.0f); a.i = 0; }
        std::fill(rackL_.begin(), rackL_.end(), 0.0f); std::fill(rackR_.begin(), rackR_.end(), 0.0f); std::fill(thPre_.begin(), thPre_.end(), 0.0f);
        rwp_ = 0; thPreI_ = 0; thLow_[0] = thLow_[1] = 0;
        fxP_.s = nullptr; impP_.s = nullptr; revP_.s = nullptr;
        for (auto& ps : pshift_) ps.clear();
        rptActive_ = false; glIdx_ = -1; gateG_ = 1.0f;
        kit.reset();
    }

    void process(float* L, float* R, int n, const float* pv, double bpm, double ppq, bool playing)
    {
        inProcess.store(true);
        blockCount.fetch_add(1);
        const Sample* sa = shoutA.load(); const Sample* sb = shoutB.load();
        for (auto& v : shout_) if (v.s && v.s != sa && v.s != sb) v.s = nullptr;   // sample swapped by the worker
        { const Sample* fs = fxSample.load(); const Sample* is = impSample.load(); const Sample* ir = impRev.load();
          if (fxP_.s && fxP_.s != fs) fxP_.s = nullptr; if (impP_.s && impP_.s != is) impP_.s = nullptr; if (revP_.s && revP_.s != ir) revP_.s = nullptr; }
        kit.killStale();
        readParams(pv);
        kit.read(pv);
        bpm = std::max(30.0, std::min(300.0, bpm));
        spb_ = sr_ * 60.0 / bpm;
        for (int off = 0; off < n; off += 32)
        {
            const int m = std::min(32, n - off);
            chunk(L + off, R + off, m, ppq + off / spb_, playing, sa, sb);
        }
        inProcess.store(false);
    }

private:
    // ------------------------------------------------------------------ parameters (plain values)
    struct Pv
    {
        float vol, mix, candy, hype; int trig; double PB, BB; bool fire; int key, scale; uint32_t seed; bool clip;
        float noise, noiseTone, curveExp, saw, sawRange, sawDet, roll; double rollStep; float rollPitch;
        float swell; double swellLen; float impact, impDecay, impTone, sub, subGlide; double subLen; int subOct; float down; double downLen;
        float aLvl, aPitch; int aWhen; float bLvl, bPitch; int bWhen, chop; float shoutEcho;
        double echoBeats; float echoFb, echoTone, echoWidth, verbSize, verbLvl;
        float zap; double zapStep; int zapWhere; float zapSweep;
        float arp; int arpChord; double arpStep; int arpOct, arpPat, arpWhere; float arpEcho;
        int sweep; float sweepAmt, sweepRes, duck, wash, thr; double thrLen;
        float stut; double stutLen; float stutPitch; float sw; int swWhere; double swStep; double tapeLen, gap;
        float fxLvl; int fxMode; float fxPitch, fxRise, fxEcho;
        int impSrc; float impLvl, impPitch, thunder, thSize, impEcho; double revLen;
        float shep, shepSpeed, width;
        int rampRegion, rampBus; bool fxOn[3]; float fxMix[3]; float gateSmooth;
        float lane[3][3][kLanePts];
    } p_{};
    void readParams(const float* v)
    {
        auto I = [&](int i) { return (int)std::lround(v[i]); };
        Pv& p = p_;
        p.vol = v[kVolume]; p.mix = v[kMix]; p.candy = v[kCandy]; p.hype = v[kHype];
        p.trig = I(kTrigger); p.PB = phraseBeats(I(kPhrase)); p.BB = std::min(buildBeats(I(kBuild)), p.PB); p.fire = v[kFire] >= 0.5f;
        p.key = I(kKey); p.scale = I(kScale); p.seed = (uint32_t)I(kSeed); p.clip = v[kSoftClip] >= 0.5f;
        p.noise = v[kNoiseLvl]; p.noiseTone = v[kNoiseTone]; p.curveExp = 0.5f * std::pow(8.0f, v[kCurve]);
        p.saw = v[kSawLvl]; p.sawRange = v[kSawRange]; p.sawDet = v[kSawDetune];
        p.roll = v[kRollLvl]; p.rollStep = I(kRollStart) == 0 ? 1.0 : (I(kRollStart) == 1 ? 0.5 : 0.25); p.rollPitch = v[kRollPitch];
        p.swell = v[kSwellLvl]; p.swellLen = swellBeats(I(kSwellLen));
        p.impact = v[kImpactLvl]; p.impDecay = v[kImpactDecay]; p.impTone = v[kImpactTone];
        p.sub = v[kSubLvl]; p.subGlide = v[kSubGlide]; p.subLen = subBeats(I(kSubLen)); p.subOct = I(kSubOct);
        p.down = v[kDownLvl]; p.downLen = downBeats(I(kDownLen));
        p.aLvl = v[kShoutALvl]; p.aPitch = v[kShoutAPitch]; p.aWhen = I(kShoutAWhen);
        p.bLvl = v[kShoutBLvl]; p.bPitch = v[kShoutBPitch]; p.bWhen = I(kShoutBWhen); p.chop = I(kShoutChop); p.shoutEcho = v[kShoutEcho];
        p.echoBeats = echoBeats(I(kEchoTime)); p.echoFb = std::min(0.92f, v[kEchoFb]); p.echoTone = v[kEchoTone]; p.echoWidth = v[kEchoWidth];
        p.verbSize = v[kVerbSize]; p.verbLvl = v[kVerbLvl];
        p.zap = v[kZapLvl]; p.zapStep = zapBeats(I(kZapRate)); p.zapWhere = I(kZapWhere); p.zapSweep = v[kZapSweep];
        p.arp = v[kArpLvl]; p.arpChord = I(kArpChord); p.arpStep = arpBeats(I(kArpRate)); p.arpOct = std::max(1, std::min(3, I(kArpOct)));
        p.arpPat = I(kArpPat); p.arpWhere = I(kArpWhere); p.arpEcho = v[kArpEcho];
        p.sweep = I(kSweepType); p.sweepAmt = v[kSweepAmt]; p.sweepRes = v[kSweepRes]; p.duck = v[kDuck]; p.wash = v[kWash];
        p.thr = v[kThrow]; p.thrLen = throwBeats(I(kThrowLen));
        p.stut = v[kStutAmt]; p.stutLen = stutBeats(I(kStutLen)); p.stutPitch = v[kStutPitch];
        p.sw = v[kSwitchAmt]; p.swWhere = I(kSwitchWhere); p.swStep = switchBeats(I(kSwitchRate));
        p.tapeLen = tapeBeats(I(kTape)); p.gap = gapBeats(I(kGap));
        // a gap can't eat the whole build
        p.gap = std::min(p.gap, p.BB * 0.5);
        p.fxLvl = v[kFxLevel]; p.fxMode = I(kFxMode); p.fxPitch = v[kFxPitch]; p.fxRise = v[kFxRise]; p.fxEcho = v[kFxEcho];
        p.impSrc = I(kImpSource); p.impLvl = v[kImpLevel]; p.impPitch = v[kImpPitch]; p.thunder = v[kThunder]; p.thSize = v[kThunderSize]; p.impEcho = v[kImpEcho];
        p.revLen = revBeats(I(kRevIn));
        p.shep = v[kShepLvl]; p.shepSpeed = v[kShepSpeed]; p.width = v[kWidth];
        p.rampRegion = I(kRampRegion); p.rampBus = I(kRampBus);
        p.fxOn[0] = v[kGateOn] >= 0.5f; p.fxOn[1] = v[kRepeatOn] >= 0.5f; p.fxOn[2] = v[kGlitchOn] >= 0.5f;
        p.fxMix[0] = v[kGateMix]; p.fxMix[1] = v[kRepeatMix]; p.fxMix[2] = v[kGlitchMix]; p.gateSmooth = v[kGateSmooth];
        for (int f = 0; f < 3; ++f) for (int l = 0; l < 3; ++l) for (int i = 0; i < kLanePts; ++i) p.lane[f][l][i] = v[kLaneBase + (f * 3 + l) * kLanePts + i];
    }
    float laneAt(int f, int l, float r) const
    {
        const float x = clampf(r, 0.0f, 1.0f) * (float)(kLanePts - 1);
        const int i = std::min(kLanePts - 2, (int)x); const float fr = x - (float)i;
        return p_.lane[f][l][i] + (p_.lane[f][l][i + 1] - p_.lane[f][l][i]) * fr;
    }

    // ------------------------------------------------------------------ voices
    struct Comb { std::vector<float> b; int i = 0; float store = 0;
        inline float tick(float x, float fb, float damp) { const float y = b[(size_t)i]; store = y * (1.0f - damp) + store * damp; b[(size_t)i] = x + store * fb; if (++i >= (int)b.size()) i = 0; return y; } };
    struct Allp { std::vector<float> b; int i = 0;
        inline float tick(float x) { const float y = b[(size_t)i]; b[(size_t)i] = x + y * 0.5f; if (++i >= (int)b.size()) i = 0; return y - x; } };
    struct ShoutV { const Sample* s = nullptr; double pos = 0, inc = 1, chopLen = 0; int chopLeft = 0; float gain = 0, fade = 1, fadeStep = 0; };
    struct Snare { float env = 0, dec = 0.999f, tph = 0, tinc = 0, tenv = 0, tdec = 0.99f; Svf bp; };
    struct Impact { float env = 0, dec = 0.9999f, nenv = 0, ndec = 0.999f, ph = 0, pitchEnv = 0, lp = 0, lpA = 0.5f; };
    struct Sub { bool on = false; double t = 0, len = 1; float ph = 0, f0 = 55, inc = 0, glide = 24; };
    struct Down { bool on = false; double t = 0, len = 1; Svf f[2]; };
    struct Zap { float env = 0, dec = 0.999f, ph = 0, f = 0, fr = 0.999f, pan = 0; };
    struct Arp { float env = 0, dec = 0.999f, ph = 0, inc = 0, pan = 0; };

    ShoutV shout_[4];
    // 1.1 sample players
    struct Player { const Sample* s = nullptr; double pos = 0, inc = 1, base = 1; float gain = 0, fade = 1, fadeStep = 0, fadeIn = 1, fadeInStep = 0; bool loop = false; };
    Player fxP_, impP_, revP_;
    // 1.1 delay-line pitch shifter (two crossfaded taps)
    struct PitchShift
    {
        std::vector<float> L, R; int mask = 0; int64_t w = 0; float ph = 0, win = 1200;
        void prepare(float sr) { int n = 1; while (n < (int)(sr * 0.1f)) n <<= 1; L.assign((size_t)n, 0.0f); R.assign((size_t)n, 0.0f); mask = n - 1; win = sr * 0.028f; }
        void clear() { std::fill(L.begin(), L.end(), 0.0f); std::fill(R.begin(), R.end(), 0.0f); ph = 0; }
        inline float tap(const std::vector<float>& b, float d) const
        { const float pos = (float)(w - 1) - d; const float fl = std::floor(pos); const int64_t i = (int64_t)fl; const float fr = pos - fl; const float a = b[(size_t)(i & mask)], c = b[(size_t)((i + 1) & mask)]; return a + (c - a) * fr; }
        inline void run(float& l, float& r, float ratio)
        {
            L[(size_t)(w & mask)] = l; R[(size_t)(w & mask)] = r; ++w;
            if (std::fabs(ratio - 1.0f) < 0.002f) return;
            ph += 1.0f - ratio; while (ph < 0) ph += win; while (ph >= win) ph -= win;
            float d2 = ph + win * 0.5f; if (d2 >= win) d2 -= win;
            const float g1 = 1.0f - std::fabs(2.0f * ph / win - 1.0f), g2 = 1.0f - g1;
            l = tap(L, ph + 2.0f) * g1 + tap(L, d2 + 2.0f) * g2; r = tap(R, ph + 2.0f) * g1 + tap(R, d2 + 2.0f) * g2;
        }
    };
    PitchShift pshift_[2];   // 0 = glitch, 1 = gate
    std::vector<float> rackL_, rackR_; int64_t rwp_ = 0;
    bool rptActive_ = false; int64_t rptAnchor_ = 0; double rptE_ = 0, rptPh_ = 0;
    int64_t glIdx_ = -1, glStart_ = 0; double glE_ = 0, glLen_ = 1; int glAct_ = 0; float glHold_[2] = { 0, 0 }; int glCnt_ = 0;
    float gateG_ = 1.0f;
    // rack values for the current chunk
    bool rackOn_ = false; float rk_[3][3] = { { 0 } };
    // thunder reverb + endless riser
    Comb thComb_[2][4]; Allp thAp_[2][2]; std::vector<float> thPre_; int thPreI_ = 0; float thLow_[2] = { 0, 0 };
    double shepPos_ = 0;
    Snare snare_;
    Impact impact_;
    Sub sub_;
    Down down_;
    Zap zap_[4]; int zapNext_ = 0;
    Arp arp_;
    Svf noiseF_[2], sweepF_[2];
    float sawPh_[5] = { 0, 0.21f, 0.47f, 0.63f, 0.88f };
    float sawLp_[2] = { 0, 0 };
    float swellLp_[2] = { 0, 0 };
    Rng rng_;

    // ------------------------------------------------------------------ timeline state
    double internalBeat_ = 0, prevEnd_ = 0; bool prevValid_ = false;
    bool manualActive_ = false, firePrev_ = false; double manualDrop_ = 0;
    bool postActive_ = false; double postBeat_ = 0;
    int fxMode_ = 0;            // 0 pass 1 switch 2 stutter 3 tape
    int64_t stutAnchor_ = 0, tapeAnchor_ = 0, swStart_ = 0; double stutE_ = 0, stutPh_ = 0, tapePos_ = 0, swE_ = 0, swLen_ = 1; int swAction_ = 0; int64_t swIdx_ = -1;
    bool inBuildPrev_ = false;
    int64_t arpIdx_ = 0;
    void timelineReset() { prevValid_ = false; postActive_ = false; fxMode_ = 0; swIdx_ = -1; inBuildPrev_ = false; }

    // ------------------------------------------------------------------ buffers
    float sr_ = 44100.0f; double spb_ = 22050.0;
    std::vector<float> histL_, histR_, echoL_, echoR_;
    int hmask_ = 0; int64_t wp_ = 0, ewp_ = 0;
    float echoLp_[2] = { 0, 0 }; double echoDelay_ = -1;
    Comb comb_[2][4]; Allp ap_[2][2];
    float gapG_ = 1, buildG_ = 1, duckG_ = 1, sweepComp_ = 1;

    inline float hist(const std::vector<float>& h, double idx) const
    {
        const double fl = std::floor(idx); const int64_t i = (int64_t)fl; const float fr = (float)(idx - fl);
        const float a = h[(size_t)(i & hmask_)], b = h[(size_t)((i + 1) & hmask_)];
        return a + (b - a) * fr;
    }
    static inline bool grid(double u0, double u1, double s) { return std::floor(u1 / s) > std::floor(u0 / s); }
    static inline float wrap01f(float x) { return x - std::floor(x); }
    float shepPh_[6] = { 0, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f };

    // one sample from a WAV player (linear interpolation, fades, optional loop)
    inline bool play(Player& v, float& l, float& r)
    {
        if (!v.s) return false;
        const Sample& smp = *v.s;
        const size_t N = smp.L.size();
        size_t k = (size_t)v.pos;
        if (k + 1 >= N) { if (v.loop && N > 2) { v.pos = std::fmod(v.pos, (double)(N - 1)); k = (size_t)v.pos; } else { v.s = nullptr; return false; } }
        const float fr = (float)(v.pos - (double)k);
        if (v.fadeInStep > 0) { v.fadeIn += v.fadeInStep; if (v.fadeIn >= 1.0f) { v.fadeIn = 1.0f; v.fadeInStep = 0; } }
        const float g = v.gain * v.fade * v.fadeIn * v.fadeIn;
        l = (smp.L[k] + (smp.L[k + 1] - smp.L[k]) * fr) * g; r = (smp.R[k] + (smp.R[k + 1] - smp.R[k]) * fr) * g;
        v.pos += v.inc;
        if (v.fadeStep > 0) { v.fade -= v.fadeStep; if (v.fade <= 0) v.s = nullptr; }
        return true;
    }

    // Ramp rack: Repeat -> Glitch -> Gate, each driven by its drawn Volume / Intensity / Pitch lanes.
    inline void rackRun(float& l, float& r, double beat, bool on)
    {
        rackL_[(size_t)(rwp_ & hmask_)] = l; rackR_[(size_t)(rwp_ & hmask_)] = r;
        if (on)
        {
            const Pv& p = p_;
            auto st = [](float lane) { return std::pow(2.0f, (lane - 0.5f) * 24.0f / 12.0f); };   // pitch lane: -12..+12 st
            // REPEAT: beat repeats, slice from Intensity, varispeed from Pitch
            if (p.fxOn[1])
            {
                const float in = rk_[1][1];
                if (in > 0.02f)
                {
                    static const double sl[5] = { 0.5, 0.25, 0.125, 0.0625, 0.03125 };
                    if (!rptActive_) { rptActive_ = true; rptAnchor_ = rwp_; rptE_ = 0; rptPh_ = 0; }
                    const double Lc = std::max(64.0, sl[std::min(4, (int)std::lround(in * 4.0f))] * spb_);
                    float wl = l, wr = r;
                    if (rptE_ >= Lc)
                    {
                        const double rd = (double)rptAnchor_ + rptPh_;
                        const float env = (float)std::min(1.0, std::min(rptPh_ / 64.0, (Lc - rptPh_) / 64.0));
                        wl = hist(rackL_, rd) * env; wr = hist(rackR_, rd) * env;
                        rptPh_ += st(rk_[1][2]); while (rptPh_ >= Lc) rptPh_ -= Lc;
                    }
                    rptE_ += 1;
                    const float vol = rk_[1][0] * 1.25f, m = p.fxMix[1];
                    l += (wl * vol - l) * m; r += (wr * vol - r) * m;
                }
                else rptActive_ = false;
            }
            // GLITCH: per-1/16 reverse / roll / drop-outs + bit crush, Pitch shifts
            if (p.fxOn[2])
            {
                const float in = rk_[2][1];
                if (in > 0.02f)
                {
                    const int64_t idx = (int64_t)std::floor(beat / 0.25 + 1e-9);
                    if (idx != glIdx_)
                    {
                        glIdx_ = idx; glStart_ = rwp_; glE_ = 0; glLen_ = 0.25 * spb_;
                        uint32_t h = (uint32_t)idx * 0x9E3779B1u ^ (p.seed * 7919u + 5u); h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13;
                        glAct_ = (float)(h & 0xffff) / 65536.0f < in * 0.75f ? 1 + (int)((h >> 16) % 3u) : 0;
                    }
                    float wl = l, wr = r;
                    if (glAct_ == 1) { const double rd = (double)glStart_ - 1.0 - glE_; wl = hist(rackL_, rd); wr = hist(rackR_, rd); }
                    else if (glAct_ == 2) { const double rd = (double)glStart_ - glLen_ + std::fmod(glE_, std::max(32.0, glLen_ * 0.5)); wl = hist(rackL_, rd); wr = hist(rackR_, rd); }
                    else if (glAct_ == 3) { wl = 0; wr = 0; }
                    if (glAct_) { const float env = (float)clampf((float)std::min(glE_ / 48.0, (glLen_ - glE_) / 48.0), 0.0f, 1.0f); wl = wl * env + l * (1.0f - env) * (glAct_ == 3 ? 0.0f : 1.0f); wr = wr * env + r * (1.0f - env) * (glAct_ == 3 ? 0.0f : 1.0f); }
                    glE_ += 1;
                    const float steps = std::pow(2.0f, 15.0f - in * 11.0f); const int hold = 1 + (int)(in * in * 12.0f);
                    if (++glCnt_ >= hold) { glCnt_ = 0; glHold_[0] = std::round(wl * steps) / steps; glHold_[1] = std::round(wr * steps) / steps; }
                    wl = glHold_[0]; wr = glHold_[1];
                    pshift_[0].run(wl, wr, st(rk_[2][2]));
                    const float vol = rk_[2][0] * 1.25f, m = p.fxMix[2];
                    l += (wl * vol - l) * m; r += (wr * vol - r) * m;
                }
            }
            // GATE: rhythmic gate, rate from Intensity (1/4 .. 1/64), Pitch shifts
            if (p.fxOn[0])
            {
                const float in = rk_[0][1];
                float target = 1.0f;
                if (in > 0.02f)
                {
                    static const double rb[5] = { 1.0, 0.5, 0.25, 0.125, 0.0625 };
                    const double rate = rb[std::min(4, (int)std::lround(in * 4.0f))];
                    const double ph = beat / rate - std::floor(beat / rate);
                    target = ph < 0.5 ? 1.0f : 0.0f;
                }
                const float a = 1.0f - std::exp(-1.0f / ((0.0004f + p.gateSmooth * 0.012f) * sr_));
                gateG_ += (target - gateG_) * a;
                float wl = l, wr = r;
                pshift_[1].run(wl, wr, st(rk_[0][2]));
                const float vol = rk_[0][0] * 1.25f, m = p.fxMix[0];
                const float g = (1.0f - m * (1.0f - gateG_)) * vol;
                l = wl * g; r = wr * g;
            }
        }
        else gateG_ = 1.0f;
        ++rwp_;
    }

    // ------------------------------------------------------------------ triggers
    void fireShout(const Sample* s, float lvl, float pitch)
    {
        if (!s || s->L.empty() || lvl <= 0.0f) return;
        int k = 0;
        for (int i = 0; i < 4; ++i) if (!shout_[i].s) { k = i; break; } else if (shout_[i].gain * shout_[i].fade < shout_[k].gain * shout_[k].fade) k = i;
        for (auto& v : shout_) if (v.s && v.fadeStep == 0) v.fadeStep = 1.0f / (0.012f * sr_);   // cut the previous shout quickly
        ShoutV& v = shout_[k];
        v.s = s; v.pos = 0; v.inc = s->rate / sr_ * std::pow(2.0, pitch / 12.0); v.gain = lvl; v.fade = 1; v.fadeStep = 0;
        v.chopLeft = p_.chop > 0 ? p_.chop : 0;   // "h-h-hey": repeat the first 1/32 note
        v.chopLen = std::max(64.0, spb_ * 0.125 * s->rate / sr_);
    }
    void fireSnare(float vel, float semis)
    {
        snare_.env = vel; snare_.dec = std::exp(-1.0f / (0.075f * sr_));
        snare_.tenv = vel; snare_.tdec = std::exp(-1.0f / (0.03f * sr_));
        snare_.tinc = 185.0f * std::pow(2.0f, semis / 12.0f) / sr_;
        snare_.bp.set(1700.0f * std::pow(2.0f, semis / 24.0f), 0.9f, sr_);
    }
    void fireDrop()
    {
        const Pv& p = p_;
        if (p.impSrc != 0)
        {
            const Sample* is = impSample.load();
            if (is && !is->L.empty() && p.impLvl > 0)
            { impP_.s = is; impP_.pos = 0; impP_.inc = impP_.base = is->rate / sr_ * std::pow(2.0, p.impPitch / 12.0); impP_.gain = p.impLvl; impP_.fade = 1; impP_.fadeStep = 0; impP_.fadeIn = 1; impP_.fadeInStep = 0; impP_.loop = false; }
        }
        if (p.impact > 0 && p.impSrc != 1)
        {
            impact_.env = 1; impact_.dec = std::exp(-1.0f / ((0.3f * std::pow(10.0f, p.impDecay)) * sr_));
            impact_.nenv = 1; impact_.ndec = std::exp(-1.0f / (0.12f * sr_)); impact_.pitchEnv = 1;
            const float fc = 400.0f * std::pow(30.0f, p.impTone);
            impact_.lpA = 1.0f - std::exp(-2.0f * kPi * fc / sr_);
        }
        if (p.sub > 0) { sub_.on = true; sub_.t = 0; sub_.len = p.subLen; sub_.f0 = midiHz((float)(24 + 12 * p.subOct + p.key)); sub_.glide = p.subGlide; }
        if (p.down > 0) { down_.on = true; down_.t = 0; down_.len = p.downLen; down_.f[0].clear(); down_.f[1].clear(); }
        if (p.bWhen == 1 || p.bWhen == 2) fireShout(shoutB.load(), p.bLvl, p.bPitch);
    }
    void fireZap(float lvl)
    {
        Zap& z = zap_[zapNext_]; zapNext_ = (zapNext_ + 1) & 3;
        const float d = 0.03f + 0.25f * p_.zapSweep;
        z.env = lvl; z.dec = std::exp(-1.0f / (d * 1.2f * sr_));
        z.f = 3200.0f; z.fr = std::pow(150.0f / 3200.0f, 1.0f / (d * sr_)); z.ph = 0;
        z.pan = (zapNext_ & 1) ? -0.7f : 0.7f;
    }
    void fireArp(int64_t n)
    {
        const Pv& p = p_;
        static const int maj[6][4] = { { 0, 4, 7, -1 }, { 0, 4, 7, 11 }, { 0, 2, 7, -1 }, { 0, 5, 7, -1 }, { 0, 7, 12, -1 }, { 0, 4, 7, 14 } };
        static const int mnr[6][4] = { { 0, 3, 7, -1 }, { 0, 3, 7, 10 }, { 0, 2, 7, -1 }, { 0, 5, 7, -1 }, { 0, 7, 12, -1 }, { 0, 3, 7, 14 } };
        const int* ch = (p.scale == 1 ? mnr : maj)[std::max(0, std::min(5, p.arpChord))];
        int notes[16]; int N = 0;
        for (int o = 0; o < p.arpOct; ++o) for (int i = 0; i < 4 && ch[i] >= 0; ++i) if (N < 16) notes[N++] = ch[i] + 12 * o;
        if (N == 0) return;
        int idx;
        switch (p.arpPat)
        {
            case 1: idx = N - 1 - (int)(n % N); break;
            case 2: { const int per = std::max(1, 2 * N - 2); const int q = (int)(n % per); idx = q < N ? q : per - q; break; }
            case 3: idx = (int)(hash32((uint32_t)n * 2654435761u ^ p.seed) % (uint32_t)N); break;
            default: idx = (int)(n % N); break;
        }
        const float hz = midiHz((float)(72 + p.key + notes[idx]));
        arp_.inc = hz / sr_; arp_.env = 1.0f;
        arp_.dec = std::exp(-1.0f / ((float)(p.arpStep * spb_) * 0.35f));
        arp_.pan = (n & 1) ? 0.35f : -0.35f;
    }

    // ------------------------------------------------------------------ one chunk
    void chunk(float* L, float* R, int m, double hostBeat, bool playing, const Sample* sa, const Sample* sb)
    {
        const Pv& p = p_;
        const float g = 0.3f + 0.7f * p.hype;           // hype scales the build
        const double db = m / spb_;
        bool running = true; double b0;
        if (p.trig == 0) { running = playing; b0 = hostBeat; }
        else b0 = playing ? hostBeat : internalBeat_;
        internalBeat_ = b0 + db;

        if (!running) { timelineReset(); manualActive_ = false; }
        else if (prevValid_ && (b0 < prevEnd_ - 1e-3 || b0 > prevEnd_ + 0.5)) { timelineReset(); }   // locate / loop jump
        prevValid_ = running; prevEnd_ = b0 + db;

        // ---- where are we?
        bool inBuild = false; double ub0 = -1e9, ub1 = -1e9;
        int status = running ? 1 : 0;
        if (running)
        {
            if (p.trig == 1)
            {
                if (p.fire && !firePrev_ && !manualActive_)
                {
                    const double start = std::ceil(b0 / 4.0 - 1e-6) * 4.0;
                    manualDrop_ = start + p.BB; manualActive_ = true;
                }
                if (manualActive_) { ub0 = b0 - manualDrop_; status = 2; }
            }
            else
            {
                const double nextDrop = (std::floor(b0 / p.PB + 1e-9) + 1.0) * p.PB;
                ub0 = b0 - nextDrop;
            }
            ub1 = ub0 + db;
            inBuild = ub0 >= -p.BB && ub0 < 0.0;
            barsToDrop.store((float)(-ub0 / 4.0), std::memory_order_relaxed);
        }
        firePrev_ = p.fire;

        // ---- events
        const double G = p.gap;
        if (inBuild || (ub0 < -p.BB && ub1 >= -p.BB))
        {
            const double bu0 = std::max(ub0, -p.BB - 1e-9);
            const double prog = 1.0 + ub1 / p.BB;
            // snare roll: the step halves at 1/2, 3/4 and 7/8 of the build
            if (p.roll > 0 && ub1 < -G)
            {
                double st = p.rollStep;
                if (prog > 0.5) st *= 0.5; if (prog > 0.75) st *= 0.5; if (prog > 0.875) st *= 0.5;
                st = std::max(st, 0.0625);
                if (grid(bu0 - 1e-9, ub1 - 1e-9, st) || (ub0 < -p.BB && ub1 >= -p.BB)) fireSnare((0.3f + 0.7f * (float)prog) * g, p.rollPitch * (float)prog);
            }
            // shout A
            auto at = [&](double t) { return ub0 < t && t <= ub1; };
            switch (p.aWhen)
            {
                case 1: if (at(G > 0 ? -G : -0.5)) fireShout(sa, p.aLvl, p.aPitch); break;
                case 2: if (at(-1.0 - G)) fireShout(sa, p.aLvl, p.aPitch); break;
                case 3: for (int k = 4; k >= 1; --k) if (at(-(double)k - G)) fireShout(sa, p.aLvl, p.aPitch); break;
                case 4: if (at(-p.BB)) fireShout(sa, p.aLvl, p.aPitch); break;
                default: break;
            }
            // zaps / arp inside the build
            auto inRegion = [&](int where, double lastBar, double last2) {
                if (where == 0) return ub0 >= -lastBar; if (where == 1) return ub0 >= -last2; if (where == 2) return true; return false; };
            if (inBuild && ub1 < -G)
            {
                if (p.zap > 0 && inRegion(p.zapWhere, 4.0, 2.0) && grid(ub0 - 1e-9, ub1 - 1e-9, p.zapStep)) fireZap(p.zap * g);
                const bool arpIn = p.arpWhere == 0 ? ub0 >= -1.0 - G : (p.arpWhere == 1 ? ub0 >= -4.0 : p.arpWhere == 2);
                if (p.arp > 0 && arpIn && grid(ub0 - 1e-9, ub1 - 1e-9, p.arpStep)) fireArp(arpIdx_++);
                if (!arpIn) arpIdx_ = 0;
            }
        }
        // 1.1 sample layer (riser/FX WAV) and the reversed impact lead-in
        if (running && ub0 > -1e8)
        {
            const Sample* fs = fxSample.load();
            if (fs && !fs->L.empty() && p.fxMode > 0 && p.fxLvl > 0 && !fxP_.s)
            {
                const double pr = std::pow(2.0, p.fxPitch / 12.0);
                const double N = (double)fs->L.size();
                const double avail = std::max(0.25, p.BB - G);
                double startT = -p.BB, pos0 = 0, inc = fs->rate / sr_ * pr;
                if (p.fxMode == 1)
                {
                    const double durB = N / inc / spb_;   // natural length in beats; it ends where the gap starts
                    startT = -G - durB;
                    if (startT < -p.BB) { pos0 = (-p.BB - startT) * spb_ * inc; startT = -p.BB; }
                }
                else if (p.fxMode == 2) inc = N / (avail * spb_) * pr;   // stretched (varispeed) to fill the build
                if (ub0 < startT && startT <= ub1)
                {
                    fxP_.s = fs; fxP_.pos = pos0; fxP_.inc = fxP_.base = inc; fxP_.gain = p.fxLvl; fxP_.fade = 1; fxP_.fadeStep = 0;
                    fxP_.fadeIn = 1; fxP_.fadeInStep = 0; fxP_.loop = p.fxMode == 3;
                }
            }
            const Sample* rs = impRev.load();
            if (rs && !rs->L.empty() && p.revLen > 0 && p.impSrc != 0 && !revP_.s && ub0 < -p.revLen && -p.revLen <= ub1)
            {
                const double inc = rs->rate / sr_ * std::pow(2.0, p.impPitch / 12.0);
                const double N = (double)rs->L.size();
                const double pos0 = std::max(0.0, N - p.revLen * spb_ * inc);
                revP_.s = rs; revP_.pos = pos0; revP_.inc = revP_.base = inc; revP_.gain = p.impLvl; revP_.fade = 1; revP_.fadeStep = 0; revP_.loop = false;
                revP_.fadeIn = 0; revP_.fadeInStep = (float)(1.0 / std::max(64.0, (N - pos0) / inc * 0.7));
            }
        }
        bool dropNow = false;
        if (running && ub0 < 0.0 && ub1 >= 0.0 && ub0 >= -p.BB)
        {
            dropNow = true;
            fireDrop(); postActive_ = true; postBeat_ = b0 - ub0; arpIdx_ = 0;
            if (p.trig == 1) { manualActive_ = false; }
        }
        double up0 = -1, up1 = -1;
        if (postActive_)
        {
            up0 = b0 - postBeat_; up1 = up0 + db;
            if (up0 > 8.0) { postActive_ = false; if (p.trig == 1) fireDone.store(true); }
            else
            {
                auto at = [&](double t) { return up0 < t && t <= up1; };
                if (p.bWhen == 2 && at(2.0)) fireShout(sb, p.bLvl, p.bPitch);
                if (p.bWhen == 3 && at(4.0)) fireShout(sb, p.bLvl, p.bPitch);
                if (up0 < 4.0)
                {
                    if (p.zap > 0 && p.zapWhere == 3 && grid(up0 - 1e-9, up1 - 1e-9, p.zapStep)) fireZap(p.zap);
                    if (p.arp > 0 && p.arpWhere == 3 && grid(up0 - 1e-9, up1 - 1e-9, p.arpStep)) fireArp(arpIdx_++);
                }
            }
        }
        if (inBuild) status = ub0 >= -G && G > 0 ? 4 : 3;
        if (postActive_ && up0 < 4.0) status = 5;
        statusOut.store(status, std::memory_order_relaxed);
        {
            int pr = 0;
            if (inBuild) pr = 1 + std::min(31, (int)((1.0 + ub0 / p.BB) * 32.0));
            if (postActive_ && up0 < 4.0) pr = 33;
            progressOut.store(pr, std::memory_order_relaxed);
        }

        // ---- continuous build values for this chunk
        const float prog = inBuild ? (float)(1.0 + ub0 / p.BB) : 0.0f;
        const float pc = std::pow(prog, p.curveExp);
        const bool inGap = inBuild && ub0 >= -G && G > 0;
        const float gapT = inGap ? 0.0f : 1.0f;
        const float buildT = (inBuild && !inGap) ? 1.0f : 0.0f;
        const float duckT = inBuild ? 1.0f - p.duck * g * std::pow(prog, 1.5f) : 1.0f;
        const float sm = 1.0f - std::exp(-1.0f / (0.002f * sr_));   // ~2 ms gain smoothing

        // input FX region
        int mode = 0;
        if (inBuild && !inGap)
        {
            const double gEnd = -G;
            if (p.tapeLen > 0 && ub0 >= gEnd - p.tapeLen) mode = 3;
            else if (p.stutLen > 0 && p.stut > 0 && ub0 >= gEnd - p.stutLen) mode = 2;
            else if (p.sw > 0 && p.swWhere > 0 && p.swWhere < 4 && ub0 >= (p.swWhere == 1 ? -4.0 : (p.swWhere == 2 ? -8.0 : -p.BB))) mode = 1;
        }
        else if (!inBuild && postActive_ && up0 < 4.0 && p.sw > 0 && p.swWhere == 4) mode = 1;
        if (mode != fxMode_)
        {
            if (mode == 2) { stutAnchor_ = wp_; stutE_ = 0; stutPh_ = 0; }
            if (mode == 3) { tapeAnchor_ = wp_; tapePos_ = 0; }
            if (mode == 1) swIdx_ = -1;
            fxMode_ = mode;
        }
        // stutter geometry
        double stutL0 = 0, stutL = 0; float stutRate = 1;
        if (mode == 2)
        {
            stutL0 = std::max(0.0625, std::min(0.5, p.stutLen / 4.0)) * spb_;
            const double f = (ub0 - (-G - p.stutLen)) / p.stutLen;
            stutL = stutL0 / (f < 0.5 ? 1.0 : (f < 0.75 ? 2.0 : 4.0));
            stutL = std::max(256.0, stutL);
            stutRate = std::pow(2.0f, p.stutPitch * (float)f * g / 12.0f);
        }
        float tapeSpeed = 1, tapeGain = 1;
        if (mode == 3)
        {
            const double f = clampf((float)((ub0 - (-G - p.tapeLen)) / p.tapeLen), 0.0f, 1.0f);
            tapeSpeed = std::pow(1.0f - (float)f, 1.4f); tapeGain = std::sqrt(1.0f - (float)f);
        }
        // switches: new step?
        if (mode == 1)
        {
            const int64_t idx = (int64_t)std::floor(b0 / p.swStep + 1e-9);
            if (idx != swIdx_)
            {
                swIdx_ = idx; swStart_ = wp_; swE_ = 0; swLen_ = p.swStep * spb_;
                const uint32_t h = hash32((uint32_t)idx * 0x9E3779B1u ^ (p.seed * 7919u + 17u));
                const float r = (float)(h & 0xffff) / 65536.0f;
                swAction_ = r < p.sw * (0.5f + 0.5f * g) ? 1 + (int)((h >> 16) % 5u) : 0;
            }
        }

        // filter sweep coefficients
        const bool sweepOn = inBuild && p.sweep > 0 && p.sweepAmt > 0;
        if (sweepOn)
        {
            const float a = p.sweepAmt * g, q = 0.7f + p.sweepRes * (p.sweep == 3 ? 4.0f : 1.4f);
            sweepComp_ = p.sweep == 3 ? 1.0f : 1.0f / std::sqrt(q / 0.7f);
            float hz;
            if (p.sweep == 1) hz = 25.0f * std::pow(200.0f * std::pow(30.0f, a) / 25.0f, prog);
            else if (p.sweep == 2) hz = 20000.0f * std::pow(std::pow(0.01f, a), prog);
            else hz = 150.0f * std::pow(std::max(1.01f, 4000.0f * a / 150.0f + 1.0f), prog);
            sweepF_[0].set(hz, q, sr_); sweepF_[1].set(hz, q, sr_);
        }
        else { sweepF_[0].clear(); sweepF_[1].clear(); }

        // generator coefficients
        const float noiseAmp = p.noise * g * 0.45f * pc;
        if (noiseAmp > 0) { const float top = 1500.0f * std::pow(10.0f, p.noiseTone); const float hz = 150.0f * std::pow(top / 150.0f, pc); noiseF_[0].set(hz, 1.8f, sr_); noiseF_[1].set(hz * 1.07f, 1.8f, sr_); }
        const float sawAmp = p.saw * g * 0.07f * pc;
        float sawInc[5] = { 0, 0, 0, 0, 0 };
        if (sawAmp > 0)
        {
            const float base = midiHz((float)(48 + p.key)) * std::pow(2.0f, p.sawRange * pc / 12.0f);
            static const float sp[5] = { 0.0f, -1.0f, 1.0f, -0.5f, 0.5f };
            for (int i = 0; i < 5; ++i) sawInc[i] = base * std::pow(2.0f, sp[i] * (0.05f + 0.35f * p.sawDet) / 12.0f) / sr_;
        }
        const float sawLpA = 1.0f - std::exp(-2.0f * kPi * (800.0f + 9000.0f * pc) / sr_);
        float swellAmp = 0;
        if (inBuild && p.swell > 0 && ub0 >= -G - p.swellLen && ub0 < -G)
        {
            const float x = (float)((ub0 - (-G - p.swellLen)) / p.swellLen);
            swellAmp = p.swell * 0.35f * x * x * x;
        }
        // 1.1: sample layer pitch rise + end at the gap
        if (fxP_.s)
        {
            fxP_.inc = fxP_.base * std::pow(2.0, p.fxRise * prog / 12.0);
            if (fxP_.fadeStep == 0 && (!inBuild || (G > 0 && ub0 >= -G))) fxP_.fadeStep = 1.0f / (0.012f * sr_);
        }
        // 1.2: sample kit events for this chunk
        {
            KitCtx kc;
            kc.running = running; kc.inBuild = inBuild; kc.inGap = inGap; kc.drop = dropNow; kc.post = postActive_;
            kc.ub0 = ub0; kc.ub1 = ub1; kc.up0 = up0; kc.up1 = up1; kc.BB = p.BB; kc.G = G; kc.spb = spb_; kc.b0 = b0; kc.db = db;
            kc.prog = prog; kc.key = p.key; kc.scale = p.scale; kc.seed = p.seed;
            kit.chunk(kc);
        }
        // 1.1: endless (Shepard) riser
        float shepInc[6] = { 0 }, shepAmp[6] = { 0 };
        float shepLvl = 0;
        if (inBuild && p.shep > 0)
        {
            shepPos_ += (0.04 + 0.5 * p.shepSpeed) * db;
            for (int k = 0; k < 6; ++k)
            {
                const double o = std::fmod(shepPos_ + k, 6.0);
                shepInc[k] = (float)(32.0 * std::pow(2.0, o) / sr_);
                shepAmp[k] = 0.5f - 0.5f * std::cos(2.0f * kPi * (float)o / 6.0f);
            }
            shepLvl = p.shep * 0.11f * (0.35f + 0.65f * prog);
        }
        // 1.1: ramp rack values for this chunk
        rackOn_ = false;
        if (inBuild && !inGap && (p.fxOn[0] || p.fxOn[1] || p.fxOn[2]))
        {
            const double RB = rampRegionBeats(p.rampRegion, std::max(0.25, p.BB - G));
            const double start = -G - RB;
            if (ub0 >= start)
            {
                const float r = (float)((ub0 - start) / RB);
                for (int f = 0; f < 3; ++f) for (int l = 0; l < 3; ++l) rk_[f][l] = laneAt(f, l, r);
                rackOn_ = true;
            }
        }
        if (!rackOn_) rptActive_ = false;
        const float thFb = 0.86f + 0.125f * p.thSize, thLowA = 1.0f - std::exp(-2.0f * kPi * 1800.0f / sr_);
        // impact boom pitch / sub glide / downlifter per chunk
        float boomInc = 0;
        if (impact_.env > 1e-4f) { boomInc = (38.0f + 150.0f * impact_.pitchEnv) / sr_; impact_.pitchEnv *= std::exp(-(float)m / (0.035f * sr_)); }
        float subAmp = 0;
        if (sub_.on)
        {
            const double x = sub_.t / sub_.len;
            if (x >= 1.0) sub_.on = false;
            else
            {
                sub_.inc = sub_.f0 * std::pow(2.0f, -sub_.glide * (float)std::pow(x, 0.6) / 12.0f) / sr_;
                subAmp = p.sub * 0.38f * (x < 0.7 ? 1.0f : 0.5f + 0.5f * std::cos(kPi * (float)((x - 0.7) / 0.3)));
                sub_.t += db;
            }
        }
        float downAmp = 0;
        if (down_.on)
        {
            const double x = down_.t / down_.len;
            if (x >= 1.0) down_.on = false;
            else
            {
                const float hz = 8000.0f * std::pow(200.0f / 8000.0f, (float)x);
                down_.f[0].set(hz, 2.0f, sr_); down_.f[1].set(hz * 1.1f, 2.0f, sr_);
                downAmp = p.down * 0.3f * (1.0f - (float)x) * (1.0f - (float)x);
                down_.t += db;
            }
        }
        // echo time (smoothed toward the target so tempo changes don't click)
        const double eTarget = std::min((double)hmask_ - 4.0, p.echoBeats * spb_);
        if (echoDelay_ < 0) echoDelay_ = eTarget;
        const float eLpA = 1.0f - std::exp(-2.0f * kPi * (600.0f * std::pow(25.0f, p.echoTone)) / sr_);
        const bool throwOn = inBuild && p.thr > 0 && ub0 >= -G - p.thrLen && ub0 < -G;
        const float vFb = 0.72f + 0.26f * p.verbSize, vDamp = 0.25f;
        const float washSend = inBuild ? p.wash * prog * 0.5f : 0.0f;
        const float candy = p.candy;

        for (int i = 0; i < m; ++i)
        {
            echoDelay_ += (eTarget - echoDelay_) * 0.0005;
            const float xl = L[i], xr = R[i];
            histL_[(size_t)(wp_ & hmask_)] = xl; histR_[(size_t)(wp_ & hmask_)] = xr;

            // ---------------- input FX
            float yl = xl, yr = xr;
            if (fxMode_ == 2)
            {
                if (stutE_ >= stutL0)
                {
                    const double rd = (double)stutAnchor_ + stutPh_;
                    const float env = (float)std::min(1.0, std::min(stutPh_ / 96.0, (stutL - stutPh_) / 96.0));
                    const float wl = hist(histL_, rd) * env, wr = hist(histR_, rd) * env;
                    yl = xl + (wl - xl) * p.stut; yr = xr + (wr - xr) * p.stut;
                    stutPh_ += stutRate; if (stutPh_ >= stutL) stutPh_ -= stutL;
                }
                stutE_ += 1;
            }
            else if (fxMode_ == 3)
            {
                const double rd = (double)tapeAnchor_ + tapePos_;
                yl = hist(histL_, rd) * tapeGain; yr = hist(histR_, rd) * tapeGain;
                tapePos_ += tapeSpeed;
            }
            else if (fxMode_ == 1 && swAction_ != 0)
            {
                const double e = swE_, Ls = swLen_;
                double rd = 0; float wl = 0, wr = 0;
                switch (swAction_)
                {
                    case 1: break;                                                                  // mute
                    case 2: rd = (double)swStart_ - 1.0 - e; break;                                 // reverse last step
                    case 3: rd = (double)swStart_ - Ls + e; break;                                  // repeat last step
                    case 4: rd = (double)swStart_ - Ls + e * 0.5; break;                            // octave down
                    default: rd = (double)swStart_ + std::fmod(e, std::max(64.0, Ls * 0.25)); break; // 4x roll
                }
                if (swAction_ != 1) { wl = hist(histL_, rd); wr = hist(histR_, rd); }
                const float env = (float)clampf((float)std::min(e / 64.0, (Ls - e) / 64.0), 0.0f, 1.0f);
                yl = wl * env + xl * (1.0f - env); yr = wr * env + xr * (1.0f - env);
            }
            if (fxMode_ == 1) swE_ += 1;
            if (sweepOn)
            {
                float lp, bp, hp;
                sweepF_[0].tick(yl, lp, bp, hp); yl = (p.sweep == 1 ? hp : (p.sweep == 2 ? lp : bp * 1.4f)) * sweepComp_;
                sweepF_[1].tick(yr, lp, bp, hp); yr = (p.sweep == 1 ? hp : (p.sweep == 2 ? lp : bp * 1.4f)) * sweepComp_;
            }
            if (p.rampBus == 0) rackRun(yl, yr, b0 + (double)i / spb_, rackOn_);
            gapG_ += (gapT - gapG_) * sm; duckG_ += (duckT - duckG_) * sm; buildG_ += (buildT - buildG_) * sm;
            const float throwL = throwOn ? yl * p.thr : 0.0f, throwR = throwOn ? yr * p.thr : 0.0f;
            yl *= gapG_ * duckG_; yr *= gapG_ * duckG_;
            float outL = xl + (yl - xl) * p.mix, outR = xr + (yr - xr) * p.mix;

            // ---------------- generators
            float thIn = 0;
            float gl = 0, gr = 0, echoIn = (throwL + throwR) * 0.5f * p.mix, vl = (xl + xr) * 0.5f * washSend * p.mix, vr = vl;
            const float bg = buildG_;
            if (noiseAmp > 0 && bg > 0)
            {
                float lp, bp, hp;
                noiseF_[0].tick(rng_.bi(), lp, bp, hp); gl += (lp * 0.8f + bp * 0.6f) * noiseAmp * bg;
                noiseF_[1].tick(rng_.bi(), lp, bp, hp); gr += (lp * 0.8f + bp * 0.6f) * noiseAmp * bg;
            }
            if (sawAmp > 0 && bg > 0)
            {
                float sl = 0, sr = 0;
                for (int k = 0; k < 5; ++k)
                {
                    float& ph = sawPh_[k]; const float dt = sawInc[k];
                    ph += dt; if (ph >= 1.0f) ph -= 1.0f;
                    float s = 2.0f * ph - 1.0f;
                    if (ph < dt) { const float t = ph / dt; s -= t + t - t * t - 1.0f; }
                    else if (ph > 1.0f - dt) { const float t = (ph - 1.0f) / dt; s -= t * t + t + t + 1.0f; }
                    const float pan = (k == 0) ? 0.5f : ((k & 1) ? 0.15f : 0.85f);
                    sl += s * (1.0f - pan); sr += s * pan;
                }
                sawLp_[0] += (sl - sawLp_[0]) * sawLpA; sawLp_[1] += (sr - sawLp_[1]) * sawLpA;
                gl += sawLp_[0] * sawAmp * bg; gr += sawLp_[1] * sawAmp * bg;
            }
            if (snare_.env > 1e-4f)
            {
                float lp, bp, hp; snare_.bp.tick(rng_.bi(), lp, bp, hp);
                snare_.tph += snare_.tinc; if (snare_.tph >= 1.0f) snare_.tph -= 1.0f;
                const float s = (bp * 1.6f * snare_.env + fsin(snare_.tph) * 0.5f * snare_.tenv) * p.roll * 0.55f * bg;
                gl += s; gr += s; vl += s * 0.15f; vr += s * 0.15f;
                snare_.env *= snare_.dec; snare_.tenv *= snare_.tdec;
            }
            if (swellAmp > 0)
            {
                const float nl = rng_.bi(), nr = rng_.bi();
                swellLp_[0] += (nl - swellLp_[0]) * 0.25f; swellLp_[1] += (nr - swellLp_[1]) * 0.25f;
                gl += (nl - swellLp_[0]) * swellAmp * bg; gr += (nr - swellLp_[1]) * swellAmp * bg;
            }
            if (impact_.env > 1e-4f)
            {
                impact_.ph += boomInc; if (impact_.ph >= 1.0f) impact_.ph -= 1.0f;
                impact_.lp += (rng_.bi() - impact_.lp) * impact_.lpA;
                const float s = (softclip(fsin(impact_.ph) * 1.8f) * 0.5f * impact_.env + impact_.lp * 0.5f * impact_.nenv) * p.impact;
                gl += s; gr += s; vl += s * 0.45f; vr += s * 0.45f; thIn += s * p.thunder;
                impact_.env *= impact_.dec; impact_.nenv *= impact_.ndec;
            }
            if (subAmp > 0)
            {
                sub_.ph += sub_.inc; if (sub_.ph >= 1.0f) sub_.ph -= 1.0f;
                const float s = softclip(fsin(sub_.ph) * 1.7f) * subAmp;
                gl += s; gr += s;
            }
            if (downAmp > 0)
            {
                float lp, bp, hp;
                down_.f[0].tick(rng_.bi(), lp, bp, hp); gl += bp * downAmp;
                down_.f[1].tick(rng_.bi(), lp, bp, hp); gr += bp * downAmp;
                vl += bp * downAmp * 0.2f; vr += bp * downAmp * 0.2f;
            }
            for (auto& z : zap_)
            {
                if (z.env < 1e-4f) continue;
                z.ph += z.f / sr_; if (z.ph >= 1.0f) z.ph -= 1.0f;
                const float s = (z.ph < 0.5f ? 0.16f : -0.16f) * z.env;
                gl += s * (1.0f - z.pan) * 0.7f; gr += s * (1.0f + z.pan) * 0.7f;
                echoIn += s * 0.25f;
                z.env *= z.dec; if (z.f > 120.0f) z.f *= z.fr;
            }
            if (arp_.env > 1e-4f)
            {
                arp_.ph += arp_.inc; if (arp_.ph >= 1.0f) arp_.ph -= 1.0f;
                const float s = (arp_.ph < 0.25f ? 0.13f : -0.13f) * arp_.env * p.arp;
                gl += s * (1.0f - arp_.pan); gr += s * (1.0f + arp_.pan);
                echoIn += s * p.arpEcho;
                arp_.env *= arp_.dec;
            }
            for (auto& v : shout_)
            {
                if (!v.s) continue;
                const Sample& smp = *v.s;
                const size_t N = smp.L.size();
                const size_t k = (size_t)v.pos;
                if (k + 1 >= N) { v.s = nullptr; continue; }
                const float fr = (float)(v.pos - (double)k);
                float env = v.gain * v.fade;
                if (v.chopLeft > 0) env *= clampf((float)((v.chopLen - v.pos) / 48.0), 0.0f, 1.0f);
                const float sl = (smp.L[k] + (smp.L[k + 1] - smp.L[k]) * fr) * env, sr = (smp.R[k] + (smp.R[k + 1] - smp.R[k]) * fr) * env;
                gl += sl * 0.8f; gr += sr * 0.8f; echoIn += (sl + sr) * 0.5f * p.shoutEcho;
                v.pos += v.inc;
                if (v.chopLeft > 0 && v.pos >= v.chopLen) { v.pos = 0; --v.chopLeft; }
                if (v.fadeStep > 0) { v.fade -= v.fadeStep; if (v.fade <= 0) v.s = nullptr; }
            }
            // 1.1 sample players
            {
                float pl, pr;
                if (play(fxP_, pl, pr)) { gl += pl * bg; gr += pr * bg; echoIn += (pl + pr) * 0.5f * p.fxEcho; }
                if (play(impP_, pl, pr)) { gl += pl; gr += pr; thIn += (pl + pr) * 0.5f * p.thunder; echoIn += (pl + pr) * 0.5f * p.impEcho; vl += pl * 0.2f; vr += pr * 0.2f; }
                if (play(revP_, pl, pr)) { gl += pl; gr += pr; thIn += (pl + pr) * 0.25f * p.thunder; }
            }
            kit.tick(gl, gr, echoIn, vl, vr, thIn);
            if (shepLvl > 0)
            {
                float o = 0;
                for (int k = 0; k < 6; ++k) { shepPh_[k] += shepInc[k]; if (shepPh_[k] >= 1.0f) shepPh_[k] -= 1.0f; o += (fsin(shepPh_[k]) + 0.25f * fsin(wrap01f(shepPh_[k] * 2.0f))) * shepAmp[k]; }
                gl += o * shepLvl * bg; gr += o * shepLvl * bg;
            }
            // width (mid/side on everything Drop Zone generates)
            { const float mid = 0.5f * (gl + gr), side = 0.5f * (gl - gr) * (p.width * 2.0f); gl = mid + side; gr = mid - side; }

            // ---------------- echo (ping-pong)
            float el, er;
            {
                const double rd = (double)ewp_ - echoDelay_;
                el = hist(echoL_, rd); er = hist(echoR_, rd);
                echoLp_[0] += (el - echoLp_[0]) * eLpA; echoLp_[1] += (er - echoLp_[1]) * eLpA;
                echoL_[(size_t)(ewp_ & hmask_)] = echoIn * candy + echoLp_[1] * p.echoFb;
                echoR_[(size_t)(ewp_ & hmask_)] = echoLp_[0] * p.echoFb;
                ++ewp_;
            }
            const float w = p.echoWidth;
            const float eoL = el * (0.5f + 0.5f * w) + er * (0.5f - 0.5f * w), eoR = er * (0.5f + 0.5f * w) + el * (0.5f - 0.5f * w);

            // ---------------- reverb
            float rl = 0, rr = 0;
            {
                const float inL = (vl + gl * 0.05f) * 0.2f, inR = (vr + gr * 0.05f) * 0.2f;
                for (int c = 0; c < 4; ++c) { rl += comb_[0][c].tick(inL, vFb, vDamp); rr += comb_[1][c].tick(inR, vFb, vDamp); }
                for (int c = 0; c < 2; ++c) { rl = ap_[0][c].tick(rl); rr = ap_[1][c].tick(rr); }
            }

            // thunder: long dark reverb with a pre-delay, for impacts
            float tl = 0, tr = 0;
            {
                const float pre = thPre_[(size_t)thPreI_]; thPre_[(size_t)thPreI_] = thIn * 0.16f; if (++thPreI_ >= (int)thPre_.size()) thPreI_ = 0;
                for (int c = 0; c < 4; ++c) { tl += thComb_[0][c].tick(pre, thFb, 0.18f); tr += thComb_[1][c].tick(pre, thFb, 0.18f); }
                for (int c = 0; c < 2; ++c) { tl = thAp_[0][c].tick(tl); tr = thAp_[1][c].tick(tr); }
                thLow_[0] += (tl - thLow_[0]) * thLowA; thLow_[1] += (tr - thLow_[1]) * thLowA;
                tl = (tl * 0.3f + thLow_[0] * 0.5f) * 0.8f; tr = (tr * 0.3f + thLow_[1] * 0.5f) * 0.8f;   // darker, heavier
            }
            float ml = outL + gl * candy, mr = outR + gr * candy;
            if (p.rampBus == 1) rackRun(ml, mr, b0 + (double)i / spb_, rackOn_);
            outL = ml + eoL + rl * p.verbLvl * candy + tl * candy;
            outR = mr + eoR + rr * p.verbLvl * candy + tr * candy;
            const float vol = p.vol * 2.0f;
            if (p.clip) { outL = safeclip(outL); outR = safeclip(outR); }
            L[i] = outL * vol; R[i] = outR * vol;
            ++wp_;
        }
        inBuildPrev_ = inBuild;
    }
};

} // namespace dz

#endif
