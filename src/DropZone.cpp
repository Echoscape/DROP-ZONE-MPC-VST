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
        i.version = 1200;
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
        engine_->fxSample.store(nullptr); engine_->impSample.store(nullptr); engine_->impRev.store(nullptr);
        for (auto& a : engine_->kit.smp) a.store(nullptr); for (auto& a : engine_->kit.rev) a.store(nullptr);
        for (Sample* c : cur_) delete c; delete curRev_; for (Sample* c : curRevK_) delete c;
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
            case kShoutA: case kShoutB: return libName(0, plain, out);
            case kFxSample: case kImpSample: return libName(1, plain, out);
            default: break;
        }
        if (index >= kSlotBase && index < kNumParams)
        {
            int sl = 0; while (sl + 1 < kNumSlots && index >= slotBase(sl + 1)) ++sl;
            const int off = index - slotBase(sl), role = slotRole(sl);
            if (off == soSample) return libName(slotKind(4 + sl), plain, out);
            if (off == soPitch) { std::snprintf(t, sizeof t, "%+d st", (int)std::lround(plain)); out = t; return true; }
            if ((role == rPerc || role == rRiser) && off == soX + 2) { std::snprintf(t, sizeof t, "+%d st", (int)std::lround(plain)); out = t; return true; }
            if (role == rCandy && off == soX + 3) { std::snprintf(t, sizeof t, "+/-%d st", (int)std::lround(plain)); out = t; return true; }
            if (role == rHit && off == soX)
            {
                if (plain >= 0.99f) { out = "Open"; return true; }
                const float hz = 120.0f * std::pow(20000.0f / 120.0f, plain);
                if (hz >= 1000.0f) std::snprintf(t, sizeof t, "%.1f kHz", hz / 1000.0f); else std::snprintf(t, sizeof t, "%d Hz", (int)hz);
                out = t; return true;
            }
        }
        switch (index)
        {
            case kFxRise: std::snprintf(t, sizeof t, "+%d st", (int)std::lround(plain)); out = t; return true;
            case kFxPitch: case kImpPitch: std::snprintf(t, sizeof t, "%+d st", (int)std::lround(plain)); out = t; return true;
            case kWidth: std::snprintf(t, sizeof t, "%d%%", (int)std::lround(plain * 200.0f)); out = t; return true;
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
        if (index >= kLaneBase && index < kLaneBase + 9 * kLanePts)
        {
            const int lane = ((index - kLaneBase) / kLanePts) % 3;
            if (lane == 2) std::snprintf(t, sizeof t, "%+.1f st", (plain - 0.5f) * 24.0f);
            else if (lane == 0) std::snprintf(t, sizeof t, "%d%%", (int)std::lround(plain * 125.0f));
            else std::snprintf(t, sizeof t, "%d%%", (int)std::lround(plain * 100.0f));
            out = t; return true;
        }
        const mpc::Param& pr = param(index);
        if (pr.kind == mpc::Param::Kind::Float && pr.min == 0.0f && pr.max == 1.0f) return pct(plain);
        return false;
    }

    // Saves the chosen WAV names (2 shouts, FX sample, impact sample) so a project finds the same
    // files even if the folders changed.
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        std::lock_guard<std::mutex> lk(nameMutex_);
        out.assign({ 'D', 'Z', 'N', '3' });
        for (const std::string& s : nameS_)
        {
            const size_t n = std::min<size_t>(s.size(), 250);
            out.push_back((uint8_t)n); out.insert(out.end(), s.begin(), s.begin() + (long)n);
        }
    }
    void loadExtraState(const uint8_t* d, size_t n) override
    {
        if (n < 6) return;
        const int count = std::memcmp(d, "DZN3", 4) == 0 ? kWavSlots : (std::memcmp(d, "DZN2", 4) == 0 ? 4 : (std::memcmp(d, "DZN1", 4) == 0 ? 2 : 0));
        if (!count) return;
        size_t p = 4; std::string w[kWavSlots];
        for (int i = 0; i < count; ++i)
        {
            if (p >= n) return;
            const size_t l = d[p++]; if (p + l > n) return;
            w[i].assign((const char*)d + p, l); p += l;
        }
        std::lock_guard<std::mutex> lk(nameMutex_);
        for (int i = 0; i < kWavSlots; ++i) wantS_[i] = w[i];
        restore_.store(true);
    }

private:
    // WAV slots: 0-1 shouts, 2 legacy FX sample, 3 legacy impact sample, 4-12 the 1.2 kit
    static constexpr int kWavSlots = 4 + kNumSlots;
    static int slotParam(int w) { static const int f[4] = { kShoutA, kShoutB, kFxSample, kImpSample }; return w < 4 ? f[w] : slotBase(w - 4) + soSample; }
    // library kinds: 0 shouts, 1 all samples, 2 Percussion, 3 Risers, 4 Candy, 5 Impacts, 6 Cymbals
    static int slotKind(int w)
    {
        if (w < 2) return 0; if (w < 4) return 1;
        const int sl = w - 4, role = slotRole(sl);
        return role == rPerc ? 2 : (role == rRiser ? 3 : (role == rCandy ? 4 : (sl == sCym ? 6 : 5)));
    }
    bool libName(int kind, float norm, std::string& out)
    {
        if (!libReady_.load(std::memory_order_acquire)) { out = "scanning..."; return true; }
        std::lock_guard<std::mutex> lk(libMutex_);
        const ShoutLibrary& L = lib_[kind];
        const int k = L.index(norm);
        if (k < 0) { out = kind ? "(no WAVs - add a DropZone_Samples folder)" : "(no WAVs - add a DropZone_Shouts folder)"; return true; }
        out = L.files[(size_t)k].name;
        if (kind >= 2) { const size_t c = out.find(" / "); if (c != std::string::npos) out = out.substr(c + 3); }   // category already known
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
            ShoutLibrary f0, f1; f0.kind = 0; f1.kind = 1; f0.scan(); f1.scan();
            // category views: files whose first folder is that category (any library root)
            static const char* cat[5][3] = { { "percussion", "perc", "drums" }, { "risers", "riser", "sweeps" }, { "candy", "ear candy", "fx" },
                                             { "impacts", "impact", "hits" }, { "cymbals", "cymbal", "crashes" } };
            ShoutLibrary cl[5];
            for (int c = 0; c < 5; ++c)
            {
                for (const ShoutFile& f : f1.files)
                {
                    std::string first = f.name.substr(0, f.name.find(" / ")); for (char& ch : first) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
                    if (f.name.find(" / ") == std::string::npos) continue;
                    for (const char* k : cat[c]) if (first == k) { cl[c].files.push_back(f); break; }
                }
                if (cl[c].files.empty()) cl[c].files = f1.files;   // no category folder: offer everything
            }
            std::lock_guard<std::mutex> lk(libMutex_);
            lib_[0] = std::move(f0); lib_[1] = std::move(f1);
            for (int c = 0; c < 5; ++c) lib_[2 + c] = std::move(cl[c]);
        };
        doScan();
        libReady_.store(true, std::memory_order_release);
        mpc::log("Drop Zone: %d shout WAVs, %d sample WAVs found", (int)lib_[0].files.size(), (int)lib_[1].files.size());
        std::string loaded[kWavSlots]; for (auto& l : loaded) l = "\x01";
        std::atomic<const Sample*>* slotPtr[kWavSlots] = { &engine_->shoutA, &engine_->shoutB, &engine_->fxSample, &engine_->impSample };
        for (int k = 0; k < kNumSlots; ++k) slotPtr[4 + k] = &engine_->kit.smp[k];
        float tick = 0; int lastPr = -1, lastSt = -1, tickN = 0; uint32_t shapeSalt = 1;
        while (!quit_.load(std::memory_order_acquire))
        {
            if (getBool(kRescan)) { doScan(); set(kRescan, 0); for (auto& l : loaded) l = "\x01"; }
            if (restore_.exchange(false))
            {
                std::string w[kWavSlots]; { std::lock_guard<std::mutex> lk(nameMutex_); for (int i = 0; i < kWavSlots; ++i) w[i] = wantS_[i]; }
                std::lock_guard<std::mutex> lk(libMutex_);
                for (int slot = 0; slot < kWavSlots; ++slot)
                {
                    if (w[slot].empty()) continue;
                    const ShoutLibrary& L = lib_[slotKind(slot)];
                    const int n = (int)L.files.size();
                    for (int i = 0; i < n; ++i)
                        if (L.files[(size_t)i].name == w[slot]) { setNormalised(slotParam(slot), n > 1 ? (float)i / (float)(n - 1) : 0.0f); break; }
                }
            }
            // load the selected WAVs when a choice changes
            for (int slot = 0; slot < kWavSlots; ++slot)
            {
                // a kit slot at Level 0 needs no audio loaded
                if (slot >= 4 && get(slotBase(slot - 4) + soLevel) <= 0.0f && loaded[slot] == "\x01") continue;
                std::string path, name;
                {
                    std::lock_guard<std::mutex> lk(libMutex_);
                    const ShoutLibrary& L = lib_[slotKind(slot)];
                    const int k = L.index(get(slotParam(slot)));
                    if (k >= 0) { path = L.files[(size_t)k].path; name = L.files[(size_t)k].name; }
                }
                if (path == loaded[slot]) continue;
                loaded[slot] = path;
                const int kind = slotKind(slot);
                const double maxSec = kind == 0 ? 6.0 : (kind == 1 && slot == 2 ? 30.0 : (kind == 3 || kind == 4 || kind == 2 ? 30.0 : 12.0));
                Sample* smp = path.empty() ? nullptr : ShoutLibrary::load(path, maxSec);
                if (slot == 3) swapSample(engine_->impRev, curRev_, ShoutLibrary::reversed(smp));
                if (slot >= 4 + sImp1) { const int h = slot - 4 - sImp1; swapSample(engine_->kit.rev[h], curRevK_[h], ShoutLibrary::reversed(smp)); }
                swapSample(*slotPtr[slot], cur_[slot], smp);
                std::lock_guard<std::mutex> lk(nameMutex_);
                nameS_[slot] = smp ? name : std::string();
            }
            // lane shape pickers: draw the preset into the 16 points, then go back to Custom
            for (int k = 0; k < 9; ++k)
            {
                const int sh = getInt(kShapeBase + k);
                if (sh <= 0) continue;
                ++shapeSalt;
                for (int i = 0; i < kLanePts; ++i) set(kLaneBase + k * kLanePts + i, laneShape(sh, i, shapeSalt * 7919u + (uint32_t)k));
                set(kShapeBase + k, 0);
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
        Prog& k(int sl, int off, float x) { v[(size_t)(slotBase(sl) + off)] = x; return *this; }
        Prog& lane(int fx, int ln, int shape) { for (int i = 0; i < kLanePts; ++i) v[(size_t)(kLaneBase + (fx * 3 + ln) * kLanePts + i)] = laneShape(shape, i, 99); return *this; }
        // starter WAVs (Content/Samples, alphabetical): index / 8 picks one while only those 9 files are there
        static float wav(int i) { return (float)i / 8.0f; }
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
        // 1.1 / 1.2: sample kit (starter WAVs, picked by position inside each category folder), impacts, ramp FX
        // category sizes of the starter set: Percussion 5, Risers 4, Candy 6, Impacts 4, Cymbals 3
        auto pc = [](int i) { return (float)i / 4.0f; }; auto rs = [](int i) { return (float)i / 3.0f; }; auto cd = [](int i) { return (float)i / 5.0f; };
        auto im = [](int i) { return (float)i / 3.0f; }; auto cy = [](int i) { return (float)i / 2.0f; };
        { Prog p(*this);
          p.k(sRiser1, soSample, rs(3)).k(sRiser1, soLevel, 0.7f).k(sRiser1, soX + 1, 0.6f).k(sRiser1, soVerb, 0.45f)
           .k(sRiser2, soSample, rs(1)).k(sRiser2, soLevel, 0.5f)
           .k(sPerc1, soSample, pc(3)).k(sPerc1, soLevel, 0.7f).k(sPerc1, soX + 3, 1).k(sPerc1, soX + 1, 0.8f)
           .k(sImp1, soSample, im(0)).k(sImp1, soLevel, 0.8f).k(sImp1, soX + 1, 0.5f).k(sImp1, soX + 5, 0.55f).k(sImp1, soX + 3, 2)
           .k(sImp2, soSample, im(1)).k(sImp2, soLevel, 0.6f).k(sCym, soSample, cy(1)).k(sCym, soLevel, 0.6f)
           .s(kGateOn, 1).s(kRampRegion, 1).s(kNoiseLvl, 0.3f).s(kRollLvl, 0.2f).s(kStutLen, 0).s(kGap, 4).s(kImpactLvl, 0.4f).s(kThunderSize, 0.9f);
          add("Thunder Drop (Kit)", p); }
        { Prog p(*this);
          p.s(kGateOn, 1).s(kGateMix, 1).s(kGateSmooth, 0.2f).lane(0, 1, 1).lane(0, 2, 1).s(kRampRegion, 0).s(kStutLen, 0).s(kSwitchWhere, 0).s(kRampBus, 1)
           .k(sPerc1, soSample, pc(0)).k(sPerc1, soLevel, 0.6f).k(sPerc1, soX + 3, 2)
           .k(sImp1, soSample, im(1)).k(sImp1, soLevel, 0.85f).k(sImp1, soEcho, 0.4f).k(sCym, soSample, cy(0)).k(sCym, soLevel, 0.55f);
          add("Gate Ramp Build", p); }
        { Prog p(*this);
          p.s(kGlitchOn, 1).lane(2, 1, 3).lane(2, 2, 11).s(kRepeatOn, 1).lane(1, 1, 9).lane(1, 2, 1).s(kRampBus, 1).s(kStutLen, 0).s(kSwitchWhere, 0).s(kGap, 2)
           .k(sCandy1, soSample, cd(5)).k(sCandy1, soLevel, 0.5f).k(sCandy1, soX, 2).k(sCandy1, soX + 1, 2).k(sCandy1, soX + 2, 0.5f)
           .k(sCandy2, soSample, cd(3)).k(sCandy2, soLevel, 0.5f).k(sCandy2, soX, 2).k(sCandy2, soX + 1, 3).k(sCandy2, soX + 3, 7)
           .k(sImp1, soSample, im(3)).k(sImp1, soLevel, 0.8f).k(sImp2, soSample, im(0)).k(sImp2, soLevel, 0.6f).k(sImp2, soX, 0.35f)
           .k(sCym, soSample, cy(2)).k(sCym, soLevel, 0.5f);
          add("Glitch Storm", p); }
        { Prog p(*this);
          p.s(kShepLvl, 0.7f).s(kShepSpeed, 0.6f).s(kSawLvl, 0.0f).s(kBuild, 3).s(kSweepType, 1).s(kWidth, 0.85f).s(kStutLen, 0)
           .k(sRiser1, soSample, rs(2)).k(sRiser1, soLevel, 0.6f).k(sRiser1, soX, 0.5f).k(sRiser1, soX + 1, 0.4f)
           .k(sRiser2, soSample, rs(3)).k(sRiser2, soLevel, 0.5f).k(sRiser2, soX, 0.8f).k(sRiser2, soX + 3, 0.6f).k(sRiser2, soVerb, 0.6f)
           .k(sImp1, soSample, im(0)).k(sImp1, soLevel, 0.85f).k(sImp1, soX + 5, 0.6f).k(sCym, soSample, cy(0)).k(sCym, soLevel, 0.6f);
          add("Endless Lift", p); }
        { Prog p(*this);
          p.s(kRepeatOn, 1).s(kRampRegion, 2).lane(1, 2, 1).s(kStutLen, 0).s(kEchoTime, 3).s(kEchoFb, 0.6f).s(kImpactLvl, 0.3f)
           .k(sPerc1, soSample, pc(4)).k(sPerc1, soLevel, 0.75f).k(sPerc1, soX, 0).k(sPerc1, soX + 1, 1.0f).k(sPerc1, soX + 2, 12)
           .k(sImp1, soSample, im(2)).k(sImp1, soLevel, 0.9f).k(sImp1, soEcho, 0.55f).k(sImp1, soX + 3, 1)
           .k(sImp2, soSample, im(0)).k(sImp2, soLevel, 0.7f).k(sImp2, soX, 0.3f).k(sImp2, soX + 1, 0.6f)
           .k(sCym, soSample, cy(1)).k(sCym, soLevel, 0.6f);
          add("Metal Slam Drop", p); }
        { Prog p(*this);
          p.s(kArpLvl, 0.4f).s(kArpRate, 2).s(kRepeatOn, 1).lane(1, 1, 1).lane(1, 2, 3).s(kRampRegion, 2).s(kStutLen, 0)
           .k(sCandy1, soSample, cd(1)).k(sCandy1, soLevel, 0.6f).k(sCandy1, soMode, 1).k(sCandy1, soX + 1, 0).k(sCandy1, soX + 2, 0.9f)
           .k(sCandy2, soSample, cd(3)).k(sCandy2, soLevel, 0.55f).k(sCandy2, soX, 2).k(sCandy2, soX + 1, 3).k(sCandy2, soX + 3, 7)
           .k(sRiser1, soSample, rs(0)).k(sRiser1, soLevel, 0.5f).k(sPerc1, soSample, pc(2)).k(sPerc1, soLevel, 0.6f).k(sPerc1, soX + 1, 1.0f)
           .k(sImp1, soSample, im(1)).k(sImp1, soLevel, 0.8f).k(sCym, soSample, cy(2)).k(sCym, soLevel, 0.5f);
          add("Chip Rush", p); }
        { Prog p(*this);
          p.s(kNoiseLvl, 0.2f).s(kSawLvl, 0.1f).s(kRollLvl, 0.0f).s(kArpLvl, 0.0f).s(kZapLvl, 0.0f).s(kImpactLvl, 0.25f).s(kSubLvl, 0.5f).s(kStutLen, 0).s(kGap, 3)
           .k(sPerc1, soSample, pc(3)).k(sPerc1, soLevel, 0.7f).k(sPerc1, soX + 3, 1)
           .k(sPerc2, soSample, pc(1)).k(sPerc2, soLevel, 0.55f).k(sPerc2, soMode, 1).k(sPerc2, soX, 1).k(sPerc2, soX + 3, 2)
           .k(sRiser1, soSample, rs(3)).k(sRiser1, soLevel, 0.65f).k(sRiser2, soSample, rs(2)).k(sRiser2, soLevel, 0.45f).k(sRiser2, soX, 0.6f)
           .k(sCandy1, soSample, cd(4)).k(sCandy1, soLevel, 0.45f).k(sCandy1, soX + 2, 0.6f)
           .k(sCandy2, soSample, cd(5)).k(sCandy2, soLevel, 0.45f).k(sCandy2, soX + 1, 3).k(sCandy2, soX, 2)
           .k(sImp1, soSample, im(0)).k(sImp1, soLevel, 0.9f).k(sImp1, soX + 1, 0.45f)
           .k(sImp2, soSample, im(2)).k(sImp2, soLevel, 0.6f).k(sImp2, soX + 4, 2)
           .k(sCym, soSample, cy(0)).k(sCym, soLevel, 0.6f);
          add("Full Kit Drop", p); }
    }

    std::unique_ptr<Engine> engine_;
    float pv_[kNumParams] = {};
    ShoutLibrary lib_[7];
    std::mutex libMutex_, nameMutex_;
    std::atomic<bool> libReady_{ false }, quit_{ false }, restore_{ false };
    Sample* cur_[kWavSlots] = {}; Sample* curRev_ = nullptr; Sample* curRevK_[3] = { nullptr, nullptr, nullptr };
    std::string nameS_[kWavSlots], wantS_[kWavSlots];
    std::thread worker_;
};

MPC_PLUGIN_ENTRY(DropZone)
