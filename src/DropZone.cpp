// DropZone.cpp - ECHOSCAPE Drop Zone: an ear-candy fill and drop machine for the MPC.
//
// SPDX-License-Identifier: MIT
//
// Insert it on a track (or a bus). Over the last bars of every phrase it builds tension -
// noise and supersaw risers, an accelerating snare roll, filter sweeps, stutters and quick
// switches - then cuts to a gap, throws an echo and slams a drop: impact, sub drop, downlifter,
// laser zaps, a chiptune arp and your own echoed vocal shouts.
// The audio engine and signal flow are described in dz_engine.h.
//
// Threads: the audio thread only reads parameters and two Sample pointers. A worker thread
// scans the shout folders, loads/swaps WAVs, resets Fire after a manual drop and feeds the
// read-only Progress/Status parameters that drive the skin's LED meter.

#include "mpc_plugin.h"

#include "dz_params.h"
#include "dz_engine.h"
#include "dz_shouts.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

using namespace dz;

class DropZone : public mpc::Plugin
{
public:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Drop Zone";
        i.vendor = "ECHOSCAPE";
        i.uniqueId = MPC_FOURCC('E', '6', 'K', 'K');   // == plugin.json "uid"
        i.version = 1000;
        i.isInstrument = false;
        i.numInputs = 2; i.numOutputs = 2;
        return i;
    }

    DropZone() : mpc::Plugin(makeInfo())
    {
        engine_.reset(new Engine());
        registerParams(*this);
        if (numParams() != kNumParams) mpc::log("Drop Zone: parameter count mismatch %d vs %d", numParams(), (int)kNumParams);
        addFactoryPrograms();
        worker_ = std::thread([this] { workerMain(); });
    }
    ~DropZone() override
    {
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
        engine_->shoutA.store(nullptr); engine_->shoutB.store(nullptr);
        delete curA_; delete curB_;
    }

    void prepare(double sr, int) override { engine_->prepare(sr); }
    void reset() override { engine_->reset(); }

    void process(mpc::ProcessContext& ctx) override
    {
        for (int i = 0; i < kNumParams; ++i) pv_[i] = get(i);
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        const int n = ctx.numFrames;
        // copy input to output (in place on the MPC; this is a no-op there)
        for (int ch = 0; ch < 2; ++ch)
        {
            float* o = ch == 0 ? L : R;
            if (ch == 1 && R == L) break;
            const float* in = (ctx.inputs != nullptr && ch < ctx.numInputs && ctx.inputs[ch] != nullptr) ? ctx.inputs[ch]
                            : ((ctx.inputs != nullptr && ctx.numInputs > 0 && ctx.inputs[0] != nullptr) ? ctx.inputs[0] : nullptr);
            if (in != o) for (int i = 0; i < n; ++i) o[i] = in ? in[i] : 0.0f;
        }
        const bool playing = ctx.transport.playing && ctx.transport.ppqValid;
        const double bpm = ctx.transport.tempoValid ? ctx.transport.bpm : 120.0;
        if (R == L)
        {
            static thread_local float tmp[8192];
            const int m = std::min(n, 8192);
            for (int i = 0; i < m; ++i) tmp[i] = L[i];
            engine_->process(L, tmp, m, pv_, bpm, ctx.transport.ppqPos, playing);
            for (int i = 0; i < m; ++i) L[i] = 0.5f * (L[i] + tmp[i]);
            return;
        }
        engine_->process(L, R, n, pv_, bpm, ctx.transport.ppqPos, playing);
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char t[96];
        auto pct = [&](float v) { std::snprintf(t, sizeof t, "%d%%", (int)std::lround(v * 100.0f)); out = t; return true; };
        switch (index)
        {
            case kVolume: std::snprintf(t, sizeof t, "%d%%", (int)std::lround(plain * 200.0f)); out = t; return true;
            case kSawRange: case kRollPitch: case kSubGlide: case kStutPitch: std::snprintf(t, sizeof t, "+%d st", (int)std::lround(plain)); out = t; return true;
            case kShoutAPitch: case kShoutBPitch: std::snprintf(t, sizeof t, "%+d st", (int)std::lround(plain)); out = t; return true;
            case kArpOct: std::snprintf(t, sizeof t, "%d oct", (int)std::lround(plain)); out = t; return true;
            case kSeed: std::snprintf(t, sizeof t, "%d", (int)std::lround(plain)); out = t; return true;
            case kCurve: std::snprintf(t, sizeof t, "%.1fx", 0.5f * std::pow(8.0f, plain)); out = t; return true;
            case kNoiseTone: { const float hz = 1500.0f * std::pow(10.0f, plain); std::snprintf(t, sizeof t, "%.1f kHz", hz / 1000.0f); out = t; return true; }
            case kImpactDecay: std::snprintf(t, sizeof t, "%.2f s", 0.3f * std::pow(10.0f, plain)); out = t; return true;
            case kShoutA: case kShoutB: return shoutName(plain, out);
            case kProgress:
            {
                const int pr = (int)std::lround(plain * 33.0f);
                if (pr == 0) out = "-"; else if (pr == 33) out = "DROP"; else { std::snprintf(t, sizeof t, "%d%%", (pr * 100) / 32); out = t; }
                return true;
            }
            case kStatus:
            {
                const int st = engine_->statusOut.load(std::memory_order_relaxed);
                const float bars = engine_->barsToDrop.load(std::memory_order_relaxed);
                switch (st)
                {
                    case 0: out = "STOPPED  -  press play"; break;
                    case 1: std::snprintf(t, sizeof t, "WAITING  -  drop in %.1f bars", (double)bars); out = t; break;
                    case 2: std::snprintf(t, sizeof t, "ARMED  -  drop in %.1f bars", (double)bars); out = t; break;
                    case 3: std::snprintf(t, sizeof t, "BUILDING  -  %.1f bars to the drop", (double)bars); out = t; break;
                    case 4: out = "GAP  -  hold your breath"; break;
                    default: out = "DROP !!!"; break;
                }
                if (getInt(kTrigger) == 1 && st == 1) out = "MANUAL  -  hit FIRE";
                return true;
            }
            default: break;
        }
        const mpc::Param& pr = param(index);
        if (pr.kind == mpc::Param::Kind::Float && pr.min == 0.0f && pr.max == 1.0f) return pct(plain);
        return false;
    }

    // Saves the shout file names so a project finds the same vocals even if the folder changed.
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        std::lock_guard<std::mutex> lk(nameMutex_);
        out.assign({ 'D', 'Z', 'N', '1' });
        for (const std::string* s : { &nameA_, &nameB_ })
        {
            const size_t n = std::min<size_t>(s->size(), 250);
            out.push_back((uint8_t)n); out.insert(out.end(), s->begin(), s->begin() + (long)n);
        }
    }
    void loadExtraState(const uint8_t* d, size_t n) override
    {
        if (n < 6 || std::memcmp(d, "DZN1", 4) != 0) return;
        size_t p = 4; std::string a, b;
        for (std::string* s : { &a, &b })
        {
            if (p >= n) return;
            const size_t l = d[p++]; if (p + l > n) return;
            s->assign((const char*)d + p, l); p += l;
        }
        std::lock_guard<std::mutex> lk(nameMutex_);
        wantA_ = a; wantB_ = b; restore_.store(true);
    }

private:
    bool shoutName(float norm, std::string& out)
    {
        if (!libReady_.load(std::memory_order_acquire)) { out = "scanning..."; return true; }
        std::lock_guard<std::mutex> lk(libMutex_);
        const int k = lib_.index(norm);
        if (k < 0) { out = "(no WAVs - add a DropZone_Shouts folder)"; return true; }
        out = lib_.files[(size_t)k].name;
        if (out.size() > 34) out = out.substr(0, 33) + "~";
        return true;
    }

    // ------------------------------------------------------------------ worker
    void swapSample(std::atomic<const Sample*>& slot, Sample*& cur, Sample* next)
    {
        const Sample* old = cur;
        cur = next;
        slot.store(next);
        if (!old) return;
        // free the old one once no process() call that could still hold it is running
        const uint32_t c0 = engine_->blockCount.load();
        for (int i = 0; i < 200 && engine_->inProcess.load() && engine_->blockCount.load() == c0; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        delete old;
    }

    void workerMain()
    {
        auto doScan = [&] {
            ShoutLibrary fresh; fresh.scan();
            std::lock_guard<std::mutex> lk(libMutex_);
            lib_ = std::move(fresh);
        };
        doScan();
        libReady_.store(true, std::memory_order_release);
        mpc::log("Drop Zone: %d shout WAVs found", (int)lib_.files.size());
        std::string loadedA = "\x01", loadedB = "\x01";
        float tick = 0; int lastPr = -1, lastSt = -1, tickN = 0;
        while (!quit_.load(std::memory_order_acquire))
        {
            if (getBool(kRescan)) { doScan(); set(kRescan, 0); loadedA = loadedB = "\x01"; }
            if (restore_.exchange(false))
            {
                std::string a, b; { std::lock_guard<std::mutex> lk(nameMutex_); a = wantA_; b = wantB_; }
                std::lock_guard<std::mutex> lk(libMutex_);
                const int n = (int)lib_.files.size();
                for (int i = 0; i < n; ++i)
                {
                    const float norm = n > 1 ? (float)i / (float)(n - 1) : 0.0f;
                    if (!a.empty() && lib_.files[(size_t)i].name == a) setNormalised(kShoutA, norm);
                    if (!b.empty() && lib_.files[(size_t)i].name == b) setNormalised(kShoutB, norm);
                }
            }
            // load the selected shouts when the choice changes
            for (int slot = 0; slot < 2; ++slot)
            {
                std::string path, name;
                {
                    std::lock_guard<std::mutex> lk(libMutex_);
                    const int k = lib_.index(get(slot == 0 ? kShoutA : kShoutB));
                    if (k >= 0) { path = lib_.files[(size_t)k].path; name = lib_.files[(size_t)k].name; }
                }
                std::string& loaded = slot == 0 ? loadedA : loadedB;
                if (path == loaded) continue;
                loaded = path;
                Sample* s = path.empty() ? nullptr : ShoutLibrary::load(path);
                if (slot == 0) swapSample(engine_->shoutA, curA_, s); else swapSample(engine_->shoutB, curB_, s);
                std::lock_guard<std::mutex> lk(nameMutex_);
                (slot == 0 ? nameA_ : nameB_) = s ? name : std::string();
            }
            // manual fill finished: release Fire
            if (engine_->fireDone.exchange(false)) set(kFire, 0);
            // LED meter + status text
            const int pr = engine_->progressOut.load(std::memory_order_relaxed);
            if (pr != lastPr) { lastPr = pr; setNormalised(kProgress, (float)pr / 33.0f); }
            const int st = engine_->statusOut.load(std::memory_order_relaxed);
            if (st != lastSt || ++tickN >= 20) { lastSt = st; tickN = 0; tick += 0.0137f; if (tick > 1) tick -= 1; setNormalised(kStatus, tick); }
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    // ------------------------------------------------------------------ factory programs
    struct Prog
    {
        std::vector<float> v;
        explicit Prog(DropZone& pl) : v((size_t)kNumParams) { for (int i = 0; i < kNumParams; ++i) v[(size_t)i] = pl.param(i).def; }
        Prog& s(int i, float x) { v[(size_t)i] = x; return *this; }
    };
    void addFactoryPrograms()
    {
        auto add = [&](const char* n, Prog& p) { addProgram(n, p.v); };
        // choice values are the index of the option (see dz_params.h)
        { Prog p(*this); add("Mainstage Build", p); }
        { Prog p(*this); p.s(kZapLvl, 0.55f).s(kZapWhere, 2).s(kZapRate, 1).s(kSweepType, 2).s(kSweepAmt, 0.75f).s(kSwitchAmt, 0.45f).s(kSwitchWhere, 1)
              .s(kImpactDecay, 0.75f).s(kVerbLvl, 0.65f).s(kArpLvl, 0).s(kSawLvl, 0.3f).s(kGap, 2); add("Laser Warehouse", p); }
        { Prog p(*this); p.s(kArpLvl, 0.7f).s(kArpRate, 2).s(kArpOct, 3).s(kArpWhere, 1).s(kArpEcho, 0.45f).s(kZapWhere, 3).s(kZapRate, 2)
              .s(kSawLvl, 0.25f).s(kRollStart, 1).s(kGap, 2).s(kShoutChop, 2).s(kStutLen, 1).s(kStutPitch, 12); add("Chip Sparkle Drop", p); }
        { Prog p(*this); p.s(kSwitchAmt, 0.85f).s(kSwitchWhere, 3).s(kSwitchRate, 1).s(kStutLen, 2).s(kStutPitch, 12).s(kTape, 1).s(kGap, 2)
              .s(kSubGlide, 36).s(kSubLvl, 0.85f).s(kSubLen, 3).s(kImpactTone, 0.25f).s(kArpLvl, 0).s(kNoiseTone, 0.4f); add("Brostep Switches", p); }
        { Prog p(*this); p.s(kBuild, 3).s(kRollStart, 0).s(kRollLvl, 0.75f).s(kSweepType, 1).s(kSweepAmt, 0.7f).s(kDuck, 0.45f).s(kWash, 0.45f)
              .s(kShoutAWhen, 3).s(kArpLvl, 0.3f).s(kGap, 3).s(kStutLen, 0); add("Electro House Classic", p); }
        { Prog p(*this); p.s(kBuild, 1).s(kSwitchAmt, 0.9f).s(kSwitchWhere, 3).s(kSwitchRate, 2).s(kArpRate, 2).s(kArpPat, 3).s(kArpWhere, 2)
              .s(kZapRate, 2).s(kZapWhere, 2).s(kStutLen, 1).s(kStutPitch, 24).s(kGap, 1).s(kRollStart, 2).s(kShoutChop, 3); add("Hyper Glitch Fill", p); }
        { Prog p(*this); p.s(kBuild, 3).s(kSawLvl, 0.6f).s(kSawRange, 36).s(kSawDetune, 0.8f).s(kWash, 0.7f).s(kSweepType, 2).s(kSweepAmt, 0.5f)
              .s(kArpPat, 2).s(kArpRate, 1).s(kArpWhere, 1).s(kSwellLen, 3).s(kSwellLvl, 0.7f).s(kGap, 4).s(kSubGlide, 12).s(kRollLvl, 0.35f)
              .s(kVerbSize, 0.85f).s(kStutLen, 0); add("Future Bass Wash", p); }
        { Prog p(*this); p.s(kThrow, 0.85f).s(kThrowLen, 3).s(kGap, 5).s(kShoutAWhen, 1).s(kShoutEcho, 0.85f).s(kEchoFb, 0.7f).s(kEchoTime, 3)
              .s(kStutLen, 0).s(kArpLvl, 0.2f); add("Echo Throw Gap", p); }
        { Prog p(*this); p.s(kSawLvl, 0).s(kRollLvl, 0.3f).s(kArpLvl, 0).s(kZapLvl, 0).s(kSubLvl, 1.0f).s(kSubGlide, 36).s(kSubLen, 3).s(kSubOct, 1)
              .s(kImpactDecay, 0.9f).s(kImpactTone, 0.2f).s(kGap, 3).s(kStutLen, 0).s(kSweepType, 2); add("Sub Quake", p); }
        { Prog p(*this); p.s(kTrigger, 1).s(kBuild, 1).s(kArpWhere, 1).s(kZapWhere, 3); add("Manual Fire (1 Bar)", p); }
    }

    std::unique_ptr<Engine> engine_;
    float pv_[kNumParams] = {};
    ShoutLibrary lib_;
    std::mutex libMutex_, nameMutex_;
    std::atomic<bool> libReady_{ false }, quit_{ false }, restore_{ false };
    Sample* curA_ = nullptr; Sample* curB_ = nullptr;
    std::string nameA_, nameB_, wantA_, wantB_;
    std::thread worker_;
};

MPC_PLUGIN_ENTRY(DropZone)
