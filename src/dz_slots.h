// dz_slots.h - Drop Zone 1.2: the nine-slot sample kit.
//
// SPDX-License-Identifier: MIT
//
//   Perc 1 / 2    rolls into the drop: hits speed up (density) and pitch up (rise)
//   Riser 1 / 2   play over the build: stacked voices (density), swell curve, opening filter (bright)
//   Candy 1 / 2   ear candy on a rhythmic grid, random pitch in key (spread), chance per step
//   Impact 1 / 2, Cymbal   at the drop: lowpass, subharmonic generator, drive, echo, reverb,
//                 thunder, optional reversed lead-in and a late offset
// Every slot is One-Shot (natural speed, retriggered) or Loop (varispeed so the loop spans a whole
// number of beats at the MPC tempo; Auto picks the nearest power of two).
// Realtime: no allocation; Sample buffers are owned by the worker thread (see DropZone.cpp).

#ifndef DZ_SLOTS_H
#define DZ_SLOTS_H

#include "dz_params.h"

#include <atomic>
#include <cmath>

namespace dz {

struct KitCtx
{
    bool running = false, inBuild = false, inGap = false, drop = false, post = false;
    double ub0 = -1e9, ub1 = -1e9, up0 = -1, up1 = -1, BB = 8, G = 0, spb = 22050, b0 = 0, db = 0;
    float prog = 0; int key = 9, scale = 1; uint32_t seed = 1;
};

class SlotKit
{
public:
    std::atomic<const Sample*> smp[kNumSlots];
    std::atomic<const Sample*> rev[3];    // reversed copies of Impact 1, Impact 2, Cymbal

    SlotKit() { for (auto& a : smp) a.store(nullptr); for (auto& a : rev) a.store(nullptr); }

    void prepare(float sr) { sr_ = sr; reset(); }
    void reset()
    {
        for (auto& sv : v_) for (auto& x : sv) x.s = nullptr;
        for (auto& x : revV_) x.s = nullptr;
        for (auto& h : hit_) h = HitFx();
        for (auto& f : bright_) { f[0].clear(); f[1].clear(); }
        for (auto& p : pending_) p = -1;
        for (auto& c : candyGate_) c = 1.0f;
        for (auto& a : candyOpen_) a = true;
    }
    // drop voices whose sample the worker swapped out (call at the start of a block)
    void killStale()
    {
        for (int s = 0; s < kNumSlots; ++s) { const Sample* c = smp[s].load(); for (auto& x : v_[s]) if (x.s && x.s != c) x.s = nullptr; }
        for (int h = 0; h < 3; ++h) { const Sample* c = rev[h].load(); if (revV_[h].s && revV_[h].s != c) revV_[h].s = nullptr; }
    }
    void read(const float* v)
    {
        for (int s = 0; s < kNumSlots; ++s)
        {
            const int b = slotBase(s);
            P& p = p_[s];
            p.level = v[b + soLevel]; p.loop = v[b + soMode] >= 0.5f; p.loopLen = (int)std::lround(v[b + soLoopLen]);
            p.pitch = v[b + soPitch]; p.echo = v[b + soEcho]; p.verb = v[b + soVerb];
            for (int k = 0; k < 6; ++k) p.x[k] = (b + soX + k < kNumParams && (slotRole(s) == rHit || k < 4)) ? v[b + soX + k] : 0.0f;
        }
    }

    void chunk(const KitCtx& c)
    {
        sr1_ = 1.0f / sr_;
        spb_ = c.spb;
        if (!c.running) { for (auto& sv : v_) for (auto& x : sv) if (x.s && x.fadeStep == 0) x.fadeStep = fadeFast(); return; }
        const double G = c.G;
        // ---------------- build: risers, perc rolls, candy
        for (int s = 0; s < kNumSlots; ++s)
        {
            const P& p = p_[s]; const int role = slotRole(s);
            const Sample* sm = smp[s].load();
            const bool buildRole = role != rHit && !(role == rCandy && (int)std::lround(p.x[1]) == 3);
            // stop build sounds where the gap starts (or at the drop)
            if (buildRole && (!c.inBuild || (G > 0 && c.ub0 >= -G)))
                for (auto& x : v_[s]) if (x.s && x.fadeStep == 0) x.fadeStep = fadeFast();
            if (!sm || sm->L.size() < 64 || p.level <= 0.0f) continue;
            const double N = (double)sm->L.size();
            const double nat = sm->rate / sr_;                                   // natural increment
            const double pr = std::pow(2.0, p.pitch / 12.0);
            const double loopBeats = autoLen(p.loopLen, N / sm->rate * (sr_ / spb_));
            const double loopInc = N / (loopBeats * spb_);
            switch (role)
            {
                case rRiser:
                {
                    if (!c.inBuild && !(c.ub0 < -c.BB && c.ub1 >= -c.BB)) break;
                    double startT = -c.BB, pos0 = 0, inc = p.loop ? loopInc : nat * pr;
                    if (!p.loop)
                    {
                        const double durB = N / inc / spb_;   // ends where the gap starts
                        startT = -G - durB;
                        if (startT < -c.BB) { pos0 = (-c.BB - startT) * spb_ * inc; startT = -c.BB; }
                    }
                    if (c.ub0 < startT && startT <= c.ub1)
                    {
                        const int nv = 1 + (int)std::lround(p.x[0] * 3.0f);
                        for (int k = 0; k < nv; ++k)
                        {
                            const float spread = nv > 1 ? ((float)k / (float)(nv - 1) - 0.5f) * 2.0f : 0.0f;
                            const double cents = spread * (6.0 + 30.0 * p.x[0]);
                            V& x = v_[s][k];
                            start(x, sm, pos0, inc * std::pow(2.0, cents / 1200.0), p.level / std::sqrt((float)nv), p.loop, spread * 0.7f * p.x[0]);
                            x.wait = (int)(k * 0.009f * sr_);
                        }
                    }
                    // rise + per-voice pitch follow
                    const double rr = std::pow(2.0, p.x[2] * c.prog / 12.0);
                    for (auto& x : v_[s]) if (x.s) x.inc = x.base * rr;
                    break;
                }
                case rPerc:
                {
                    static const double regionB[4] = { 1e9, 8, 4, 2 };
                    const double RB = std::min(std::max(0.25, c.BB - G), regionB[std::max(0, std::min(3, (int)std::lround(p.x[3])))]);
                    const double startT = -G - RB;
                    if (!(c.inBuild && c.ub1 > startT && c.ub0 < -G)) break;
                    const double f = std::max(0.0, (c.ub1 - startT) / RB);
                    static const double s0v[3] = { 1.0, 0.5, 0.25 };
                    double st = s0v[std::max(0, std::min(2, (int)std::lround(p.x[0])))];
                    const int halvings = (int)std::lround(p.x[1] * 4.0f);
                    const double marks[4] = { 0.5, 0.75, 0.875, 0.9375 };
                    for (int h = 0; h < halvings; ++h) if (f > marks[h]) st *= 0.5;
                    st = std::max(st, 1.0 / 32.0);
                    const bool first = c.ub0 < startT && c.ub1 >= startT;
                    if (first || std::floor((c.ub1 - startT) / st) > std::floor((c.ub0 - startT) / st))
                    {
                        const float vel = 0.35f + 0.65f * (float)f;
                        const double rise = std::pow(2.0, p.x[2] * f / 12.0);
                        V& x = steal(s);
                        start(x, sm, 0.0, (p.loop ? loopInc : nat * pr) * rise, p.level * vel, false, 0.0f);
                        if (p.loop) for (auto& o : v_[s]) if (&o != &x && o.s && o.fadeStep == 0) o.fadeStep = fadeFast();   // chop the loop
                    }
                    break;
                }
                case rCandy:
                {
                    const int where = (int)std::lround(p.x[1]);
                    const double step = candyRateBeats((int)std::lround(p.x[0]));
                    double u0, u1; bool in;
                    if (where == 3) { in = c.post && c.up0 >= 0 && c.up0 < 4.0; u0 = c.up0; u1 = c.up1; }
                    else
                    {
                        const double lenB = where == 0 ? 4.0 : (where == 1 ? 2.0 : c.BB);
                        in = c.inBuild && c.ub0 >= -G - lenB && c.ub1 < -G;
                        u0 = c.ub0; u1 = c.ub1;
                    }
                    if (!in) { candyOpen_[s - sCandy1] = true; break; }
                    if (std::floor(u1 / step) > std::floor(u0 / step) || (p.loop && !anyActive(s)))
                    {
                        const int64_t idx = (int64_t)std::floor(u1 / step);
                        uint32_t h = (uint32_t)idx * 0x9E3779B1u ^ (c.seed * 7919u + (uint32_t)s * 131u); h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13;
                        const bool on = (float)(h & 0xffff) / 65536.0f < p.x[2];
                        if (p.loop)
                        {
                            candyOpen_[s - sCandy1] = on;
                            if (!anyActive(s)) { V& x = steal(s); start(x, sm, 0.0, loopInc, p.level, true, 0.0f); }
                        }
                        else if (on)
                        {
                            const int sp = (int)std::lround(p.x[3]);
                            int semi = sp > 0 ? (int)((h >> 16) % (uint32_t)(2 * sp + 1)) - sp : 0;
                            semi = snapToScale(semi, c.scale);
                            V& x = steal(s);
                            start(x, sm, 0.0, nat * pr * std::pow(2.0, semi / 12.0), p.level * (0.7f + 0.3f * (float)((h >> 8) & 255) / 255.0f), false,
                                  ((h >> 4) & 1) ? 0.35f : -0.35f);
                        }
                    }
                    break;
                }
                default: break;
            }
        }
        // ---------------- the drop: impacts + cymbal (with optional offset) and their reversed lead-ins
        for (int h = 0; h < 3; ++h)
        {
            const int s = sImp1 + h; const P& p = p_[s];
            const Sample* sm = smp[s].load();
            if (!sm || sm->L.size() < 64 || p.level <= 0.0f) { pending_[h] = -1; continue; }
            const double pr = std::pow(2.0, p.pitch / 12.0);
            // reversed lead-in, ending exactly on the drop
            const double revB = revBeats((int)std::lround(p.x[3]));
            const Sample* rs = rev[h].load();
            if (rs && revB > 0 && c.ub0 < -revB && -revB <= c.ub1 && !revV_[h].s)
            {
                const double inc = rs->rate / sr_ * pr, N = (double)rs->L.size();
                const double pos0 = std::max(0.0, N - revB * spb_ * inc);
                start(revV_[h], rs, pos0, inc, p.level * 0.8f, false, 0.0f);
                revV_[h].fadeIn = 0; revV_[h].fadeInStep = (float)(1.0 / std::max(64.0, (N - pos0) / inc * 0.7));
            }
            if (c.drop) pending_[h] = c.b0 - c.ub0 + hitOffsetBeats((int)std::lround(p.x[4]));
            if (pending_[h] >= 0 && pending_[h] < c.b0 + c.db)
            {
                pending_[h] = -1;
                const double N = (double)sm->L.size();
                const double loopBeats = autoLen(p.loopLen, N / sm->rate * (sr_ / spb_));
                V& x = steal(s);
                start(x, sm, 0.0, p.loop ? N / (loopBeats * spb_) : sm->rate / sr_ * pr, p.level, p.loop, 0.0f);
                x.life = p.loop ? (int)(std::max(4.0, loopBeats) * spb_) : -1;   // looped hits ring for a bar
            }
        }
        // riser swell + bright for this chunk
        for (int r = 0; r < 2; ++r)
        {
            const P& p = p_[sRiser1 + r];
            swellG_[r] = c.inBuild ? std::pow(std::max(0.0f, c.prog), 0.15f + p.x[1] * 3.85f) : 1.0f;
            const float b = p.x[3];
            brightOn_[r] = b > 0.01f;
            if (brightOn_[r])
            {
                const float hz = 20000.0f * std::pow(std::pow(0.015f, b), 1.0f - c.prog);
                bright_[r][0].set(hz, 0.9f, sr_); bright_[r][1].set(hz, 0.9f, sr_);
            }
        }
        for (int h = 0; h < 3; ++h)
        {
            const float lp = p_[sImp1 + h].x[0];
            hit_[h].lpOn = lp < 0.99f;
            if (hit_[h].lpOn) { const float hz = 120.0f * std::pow(20000.0f / 120.0f, lp); hit_[h].f[0].set(hz, 0.8f, sr_); hit_[h].f[1].set(hz, 0.8f, sr_); }
        }
        subA_ = 1.0f - std::exp(-2.0f * kPi * 110.0f / sr_);
        envA_ = 1.0f - std::exp(-2.0f * kPi * 25.0f / sr_);
    }

    // one sample: adds the kit into the generated bus and its sends
    inline void tick(float& gl, float& gr, float& echoIn, float& vl, float& vr, float& thIn)
    {
        for (int s = 0; s < kNumSlots; ++s)
        {
            float l = 0, r = 0; bool any = false;
            for (auto& x : v_[s]) { float a, b; if (play(x, a, b)) { l += a; r += b; any = true; } }
            const int role = slotRole(s);
            if (role == rHit) { float a, b; if (play(revV_[s - sImp1], a, b)) { l += a; r += b; any = true; } }
            if (!any && !(role == rHit && hit_[s - sImp1].env > 1e-4f)) continue;
            const P& p = p_[s];
            if (role == rRiser)
            {
                const int k = s - sRiser1;
                if (brightOn_[k]) { l = bright_[k][0].lp(l); r = bright_[k][1].lp(r); }
                l *= swellG_[k]; r *= swellG_[k];
            }
            else if (role == rCandy && p.loop)
            {
                const int k = s - sCandy1;
                candyGate_[k] += ((candyOpen_[k] ? 1.0f : 0.0f) - candyGate_[k]) * 0.01f;
                l *= candyGate_[k]; r *= candyGate_[k];
            }
            else if (role == rHit)
            {
                HitFx& hf = hit_[s - sImp1];
                if (hf.lpOn) { l = hf.f[0].lp(l); r = hf.f[1].lp(r); }
                const float sub = p.x[1];
                if (sub > 0.001f)
                {
                    // subharmonic generator: octave-divide the low band (flip on each upward zero crossing)
                    const float m = 0.5f * (l + r);
                    hf.lo1 += (m - hf.lo1) * subA_; hf.lo2 += (hf.lo1 - hf.lo2) * subA_;
                    const bool pos = hf.lo2 > 0.0f;
                    if (pos && !hf.wasPos) hf.flip = -hf.flip;
                    hf.wasPos = pos;
                    hf.env += (std::fabs(hf.lo2) - hf.env) * envA_;
                    const float raw = hf.flip * hf.env * 2.2f;
                    hf.s1 += (raw - hf.s1) * subA_ * 0.7f; hf.s2 += (hf.s1 - hf.s2) * subA_ * 0.7f;
                    l += hf.s2 * sub * 2.5f; r += hf.s2 * sub * 2.5f;
                }
                const float dr = p.x[2];
                if (dr > 0.001f) { const float g = 1.0f + dr * 6.0f; l = softclip(l * g) / (1.0f + dr * 1.5f); r = softclip(r * g) / (1.0f + dr * 1.5f); }
                thIn += 0.5f * (l + r) * p.x[5];
            }
            gl += l; gr += r;
            const float m = 0.5f * (l + r);
            echoIn += m * p.echo; vl += l * p.verb * 0.6f; vr += r * p.verb * 0.6f;
        }
    }

private:
    struct V
    {
        const Sample* s = nullptr; double pos = 0, inc = 1, base = 1; float gain = 0, fade = 1, fadeStep = 0, fadeIn = 1, fadeInStep = 0, pan = 0;
        bool loop = false; int wait = 0; int life = -1; uint32_t age = 0;
    };
    struct P { float level = 0; bool loop = false; int loopLen = 0; float pitch = 0, echo = 0, verb = 0; float x[6] = { 0 }; };
    struct HitFx { Svf f[2]; bool lpOn = false; float lo1 = 0, lo2 = 0, env = 0, s1 = 0, s2 = 0, flip = 1.0f; bool wasPos = false; };

    V v_[kNumSlots][4]; V revV_[3];
    P p_[kNumSlots];
    HitFx hit_[3];
    Svf bright_[2][2]; bool brightOn_[2] = { false, false }; float swellG_[2] = { 1, 1 };
    float candyGate_[2] = { 1, 1 }; bool candyOpen_[2] = { true, true };
    double pending_[3] = { -1, -1, -1 };
    float sr_ = 44100, sr1_ = 1.0f / 44100; double spb_ = 22050; float subA_ = 0.01f, envA_ = 0.003f;
    uint32_t ageC_ = 0;

    float fadeFast() const { return 1.0f / (0.015f * sr_); }
    static double autoLen(int choice, double naturalBeats)
    {
        if (choice > 0) return loopLenBeats(choice);
        double best = 1, bd = 1e9;
        for (double b = 0.5; b <= 32.0; b *= 2.0) { const double d = std::fabs(std::log2(std::max(1e-3, naturalBeats) / b)); if (d < bd) { bd = d; best = b; } }
        return best;
    }
    static int snapToScale(int semi, int scale)
    {
        static const int maj[7] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[7] = { 0, 2, 3, 5, 7, 8, 10 };
        const int* sc = scale == 1 ? mnr : maj;
        int best = semi, bd = 99;
        for (int o = -2; o <= 2; ++o) for (int k = 0; k < 7; ++k) { const int c = sc[k] + 12 * o; if (std::abs(c - semi) < bd) { bd = std::abs(c - semi); best = c; } }
        return best;
    }
    bool anyActive(int s) const { for (const auto& x : v_[s]) if (x.s && x.fadeStep == 0) return true; return false; }
    V& steal(int s)
    {
        V* best = &v_[s][0];
        for (auto& x : v_[s]) { if (!x.s) return x; if (x.age < best->age) best = &x; }
        // quick fade on the stolen one is implicit: restart with a short fade-in
        return *best;
    }
    void start(V& x, const Sample* s, double pos, double inc, float gain, bool loop, float pan)
    {
        x.s = s; x.pos = pos; x.inc = x.base = inc; x.gain = gain; x.fade = 1; x.fadeStep = 0; x.loop = loop; x.pan = pan; x.wait = 0; x.life = -1;
        x.fadeIn = 0; x.fadeInStep = 1.0f / (0.002f * sr_);   // 2 ms de-click
        x.age = ++ageC_;
    }
    inline bool play(V& v, float& l, float& r)
    {
        if (!v.s) return false;
        if (v.wait > 0) { --v.wait; return false; }
        const Sample& smp = *v.s;
        const size_t N = smp.L.size();
        size_t k = (size_t)v.pos;
        if (k + 1 >= N) { if (v.loop && N > 2) { v.pos = std::fmod(v.pos, (double)(N - 1)); k = (size_t)v.pos; } else { v.s = nullptr; return false; } }
        const float fr = (float)(v.pos - (double)k);
        if (v.fadeInStep > 0) { v.fadeIn += v.fadeInStep; if (v.fadeIn >= 1.0f) { v.fadeIn = 1.0f; v.fadeInStep = 0; } }
        const float g = v.gain * v.fade * v.fadeIn;
        float a = (smp.L[k] + (smp.L[k + 1] - smp.L[k]) * fr) * g, b = (smp.R[k] + (smp.R[k + 1] - smp.R[k]) * fr) * g;
        if (v.pan != 0.0f) { a *= 1.0f - std::max(0.0f, v.pan); b *= 1.0f + std::min(0.0f, v.pan); }
        l = a; r = b;
        v.pos += v.inc;
        if (v.life > 0 && --v.life == 0 && v.fadeStep == 0) v.fadeStep = 1.0f / (0.08f * sr_);
        if (v.fadeStep > 0) { v.fade -= v.fadeStep; if (v.fade <= 0) v.s = nullptr; }
        return true;
    }
};

} // namespace dz

#endif
