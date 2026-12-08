// dz_params.h - Drop Zone parameter layout.
//
// SPDX-License-Identifier: MIT
//
// The skin generator finds parameters by NAME (tools/params.json from `host_sim dump`), so keep
// names stable. Order and ids are permanent once released: append new parameters at the end.

#ifndef DZ_PARAMS_H
#define DZ_PARAMS_H

#include "mpc_plugin.h"

#include <cstdio>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace dz {

enum P {
    // ---- main
    kVolume = 0, kMix, kCandy, kHype, kTrigger, kPhrase, kBuild, kFire, kKey, kScale, kSeed, kSoftClip,
    kProgress, kStatus,
    // ---- rise (generated, plays over the build)
    kNoiseLvl, kNoiseTone, kCurve, kSawLvl, kSawRange, kSawDetune, kRollLvl, kRollStart, kRollPitch,
    // ---- drop (generated, at and after the drop)
    kSwellLvl, kSwellLen, kImpactLvl, kImpactDecay, kImpactTone, kSubLvl, kSubGlide, kSubLen, kSubOct, kDownLvl, kDownLen,
    // ---- shouts (the user's own vocal one-shots)
    kShoutA, kShoutALvl, kShoutAPitch, kShoutAWhen, kShoutB, kShoutBLvl, kShoutBPitch, kShoutBWhen, kShoutChop, kShoutEcho, kRescan,
    // ---- echo / reverb
    kEchoTime, kEchoFb, kEchoTone, kEchoWidth, kVerbSize, kVerbLvl,
    // ---- candy (generated ear candy)
    kZapLvl, kZapRate, kZapWhere, kZapSweep, kArpLvl, kArpChord, kArpRate, kArpOct, kArpPat, kArpWhere, kArpEcho,
    // ---- input FX
    kSweepType, kSweepAmt, kSweepRes, kDuck, kWash, kThrow, kThrowLen,
    kStutAmt, kStutLen, kStutPitch, kSwitchAmt, kSwitchWhere, kSwitchRate, kTape, kGap,
    // ---- 1.1: sample layer (the user's WAVs in DropZone_Samples)
    kFxSample, kFxLevel, kFxMode, kFxPitch, kFxRise, kFxEcho,
    // ---- 1.1: impact designer
    kImpSource, kImpSample, kImpLevel, kImpPitch, kThunder, kThunderSize, kImpEcho, kRevIn,
    // ---- 1.1: endless riser + width
    kShepLvl, kShepSpeed, kWidth,
    // ---- 1.1: ramp FX rack (Gate, Repeat, Glitch) with drawn lanes
    kRampRegion, kRampBus, kGateOn, kGateMix, kGateSmooth, kRepeatOn, kRepeatMix, kGlitchOn, kGlitchMix,
    kShapeBase,                       // 9 shape pickers: fx * 3 + lane
    kLaneBase = kShapeBase + 9,       // 9 lanes x 16 points: (fx * 3 + lane) * 16 + i
    // ---- 1.2: nine-slot sample kit (see slotBase / the So* offsets below)
    kSlotBase = kLaneBase + 9 * 16,
    kNumParams = kSlotBase + 105
};
// slot ids
enum Slot { sPerc1 = 0, sPerc2, sRiser1, sRiser2, sCandy1, sCandy2, sImp1, sImp2, sCym, kNumSlots };
enum SlotRole { rPerc = 0, rRiser, rCandy, rHit };
inline int slotRole(int s) { static const int r[9] = { 0, 0, 1, 1, 2, 2, 3, 3, 3 }; return r[s]; }
inline int slotBase(int s) { static const int b[9] = { 0, 11, 22, 33, 44, 55, 66, 79, 92 }; return kSlotBase + b[s]; }
inline const char* slotName(int s) { static const char* n[9] = { "Perc 1", "Perc 2", "Riser 1", "Riser 2", "Candy 1", "Candy 2", "Impact 1", "Impact 2", "Cymbal" }; return n[s]; }
inline const char* slotFolder(int role, bool cym) { if (role == rHit) return cym ? "Cymbals" : "Impacts"; static const char* f[3] = { "Percussion", "Risers", "Candy" }; return f[role]; }
// common offsets
enum SlotOff { soSample = 0, soLevel, soMode, soLoopLen, soPitch, soEcho, soVerb, soX };
// role extras (from soX): perc: start, density, rise, where | riser: density, swell, rise, bright
// candy: rate, where, chance, spread | hit: lowpass, sub, drive, reverse in, offset, thunder
inline double loopLenBeats(int c) { static const double v[6] = { 0, 1, 2, 4, 8, 16 }; return v[c < 0 ? 0 : (c > 5 ? 5 : c)]; }
inline double hitOffsetBeats(int c) { static const double v[4] = { 0, 0.125, 0.25, 0.5 }; return v[c < 0 ? 0 : (c > 3 ? 3 : c)]; }
inline double candyRateBeats(int c) { static const double v[5] = { 1.0, 0.5, 0.25, 1.0 / 3.0, 0.125 }; return v[c < 0 ? 0 : (c > 4 ? 4 : c)]; }
constexpr int kLanePts = 16;
inline const char* rampFxName(int f) { static const char* n[] = { "Gate", "Repeat", "Glitch" }; return n[f < 0 ? 0 : (f > 2 ? 2 : f)]; }
inline const char* laneName(int l) { static const char* n[] = { "Vol", "Int", "Pitch" }; return n[l < 0 ? 0 : (l > 2 ? 2 : l)]; }
inline double revBeats(int c) { static const double v[] = { 0, 0.5, 1, 2, 4 }; return v[c < 0 ? 0 : (c > 4 ? 4 : c)]; }
inline double rampRegionBeats(int c, double build) { static const double v[] = { 1e9, 8, 4, 2 }; return std::min(build, v[c < 0 ? 0 : (c > 3 ? 3 : c)]); }
// lane shape presets (index 0 = Custom: leave the points alone)
inline float laneShape(int shape, int i, uint32_t seed)
{
    const float x = (float)i / (float)(kLanePts - 1);
    switch (shape)
    {
        case 1: return x;
        case 2: return 1.0f - x;
        case 3: return x * x * x;
        case 4: return (1.0f - x) * (1.0f - x) * (1.0f - x);
        case 5: return x * x * (3.0f - 2.0f * x);
        case 6: return 1.0f;
        case 7: return 0.5f;
        case 8: { const float q = (float)(i % 4) / 3.0f; return q; }
        case 9: return (float)(i / 4) / 3.0f;
        case 10: return 1.0f - std::fabs(2.0f * x - 1.0f);
        case 11: { uint32_t h = (uint32_t)i * 2654435761u ^ (seed * 40503u + 7u); h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; return (float)(h & 1023) / 1023.0f; }
        default: return 0.5f;
    }
}

// choice tables (beats are quarter notes; the plugin assumes 4/4)
inline double phraseBeats(int c) { static const double v[] = { 16, 32, 64, 128 }; return v[c < 0 ? 0 : (c > 3 ? 3 : c)]; }
inline double buildBeats(int c)  { static const double v[] = { 2, 4, 8, 16, 32 }; return v[c < 0 ? 0 : (c > 4 ? 4 : c)]; }
inline double swellBeats(int c)  { static const double v[] = { 0.5, 1, 2, 4 }; return v[c < 0 ? 0 : (c > 3 ? 3 : c)]; }
inline double subBeats(int c)    { static const double v[] = { 1, 2, 4, 8 }; return v[c < 0 ? 0 : (c > 3 ? 3 : c)]; }
inline double downBeats(int c)   { static const double v[] = { 4, 8, 16 }; return v[c < 0 ? 0 : (c > 2 ? 2 : c)]; }
inline double echoBeats(int c)   { static const double v[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 }; return v[c < 0 ? 0 : (c > 5 ? 5 : c)]; }
inline double zapBeats(int c)    { static const double v[] = { 1.0, 0.5, 0.25, 1.0 / 3.0 }; return v[c < 0 ? 0 : (c > 3 ? 3 : c)]; }
inline double arpBeats(int c)    { static const double v[] = { 0.25, 1.0 / 6.0, 0.125 }; return v[c < 0 ? 0 : (c > 2 ? 2 : c)]; }
inline double throwBeats(int c)  { static const double v[] = { 0.125, 0.25, 0.5, 1.0 }; return v[c < 0 ? 0 : (c > 3 ? 3 : c)]; }
inline double stutBeats(int c)   { static const double v[] = { 0, 0.5, 1, 2, 4 }; return v[c < 0 ? 0 : (c > 4 ? 4 : c)]; }
inline double switchBeats(int c) { static const double v[] = { 0.5, 0.25, 0.125 }; return v[c < 0 ? 0 : (c > 2 ? 2 : c)]; }
inline double tapeBeats(int c)   { static const double v[] = { 0, 0.5, 1, 2 }; return v[c < 0 ? 0 : (c > 3 ? 3 : c)]; }
inline double gapBeats(int c)    { static const double v[] = { 0, 0.25, 0.5, 1.0, 2.0, 4.0 }; return v[c < 0 ? 0 : (c > 5 ? 5 : c)]; }   // note values in beats

inline void registerParams(mpc::Plugin& pl)
{
    using namespace mpc;
    auto add = [&](Param p) { pl.addParam(p); };
    auto lvl = [&](const char* id, const char* name, float def) { add(floatParam(id, name, 0, 1, def)); };
    // main
    add(floatParam("volume", "Volume", 0, 1, 0.5f));
    lvl("mix", "FX Mix", 1.0f);
    lvl("candy", "Candy Level", 0.7f);
    lvl("hype", "Hype", 0.7f);
    add(choiceParam("trigger", "Trigger", { "Phrase", "Manual", "Free" }, 0));
    add(choiceParam("phrase", "Phrase", { "4 Bars", "8 Bars", "16 Bars", "32 Bars" }, 1));
    add(choiceParam("build", "Build", { "1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "8 Bars" }, 2));
    add(boolParam("fire", "Fire", false));
    add(choiceParam("key", "Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 9));
    add(choiceParam("scale", "Scale", { "Major", "Minor" }, 1));
    add(intParam("seed", "Seed", 0, 9999, 77));
    add(boolParam("softclip", "Soft Clip", true));
    { Param p = floatParam("progress", "Progress", 0, 1, 0); p.automatable = false; add(p); }
    { Param p = floatParam("status", "Status", 0, 1, 0); p.automatable = false; add(p); }
    // rise
    lvl("noise", "Noise Riser", 0.7f);
    lvl("noisetone", "Noise Tone", 0.6f);
    lvl("curve", "Riser Curve", 0.5f);
    lvl("saw", "Saw Riser", 0.4f);
    add(intParam("sawrange", "Saw Range", 0, 48, 24, "st"));
    lvl("sawdetune", "Saw Detune", 0.45f);
    lvl("roll", "Snare Roll", 0.6f);
    add(choiceParam("rollstart", "Roll Start", { "1/4", "1/8", "1/16" }, 0));
    add(intParam("rollpitch", "Roll Pitch", 0, 24, 12, "st"));
    // drop
    lvl("swell", "Reverse Swell", 0.5f);
    add(choiceParam("swelllen", "Swell Length", { "1/2 Beat", "1 Beat", "2 Beats", "1 Bar" }, 1));
    lvl("impact", "Impact", 0.8f);
    lvl("impdecay", "Impact Decay", 0.5f);
    lvl("imptone", "Impact Tone", 0.5f);
    lvl("sub", "Sub Drop", 0.7f);
    add(intParam("subglide", "Sub Glide", 0, 36, 24, "st"));
    add(choiceParam("sublen", "Sub Length", { "1 Beat", "2 Beats", "4 Beats", "8 Beats" }, 2));
    add(choiceParam("suboct", "Sub Octave", { "Oct 1", "Oct 2", "Oct 3" }, 1));
    lvl("down", "Downlifter", 0.5f);
    add(choiceParam("downlen", "Down Length", { "1 Bar", "2 Bars", "4 Bars" }, 0));
    // shouts
    add(floatParam("shouta", "Shout A", 0, 1, 0));
    lvl("shoutalvl", "Shout A Level", 0.8f);
    add(intParam("shoutapitch", "Shout A Pitch", -12, 12, 0, "st"));
    add(choiceParam("shoutawhen", "Shout A When", { "Off", "In Gap", "Last Beat", "Last Bar Beats", "Build Start" }, 1));
    add(floatParam("shoutb", "Shout B", 0, 1, 0));
    lvl("shoutblvl", "Shout B Level", 0.8f);
    add(intParam("shoutbpitch", "Shout B Pitch", -12, 12, 0, "st"));
    add(choiceParam("shoutbwhen", "Shout B When", { "Off", "On Drop", "Drop + Beat 3", "Bar 2" }, 1));
    add(choiceParam("shoutchop", "Shout Chop", { "Off", "2x", "3x", "4x" }, 0));
    lvl("shoutecho", "Shout Echo", 0.6f);
    add(boolParam("rescan", "Rescan", false));
    // echo / verb
    add(choiceParam("echotime", "Echo Time", { "1/16", "1/8", "1/8 Dot", "1/4", "1/4 Dot", "1/2" }, 2));
    lvl("echofb", "Echo Feedback", 0.55f);
    lvl("echotone", "Echo Tone", 0.6f);
    lvl("echowidth", "Echo Width", 0.8f);
    lvl("verbsize", "Verb Size", 0.7f);
    lvl("verblvl", "Verb Level", 0.5f);
    // candy
    lvl("zap", "Laser Zaps", 0.35f);
    add(choiceParam("zaprate", "Zap Rate", { "1/4", "1/8", "1/16", "1/8T" }, 1));
    add(choiceParam("zapwhere", "Zap Where", { "Last Bar", "Last 2 Beats", "Whole Build", "After Drop" }, 0));
    lvl("zapsweep", "Zap Sweep", 0.6f);
    lvl("arp", "Chip Arp", 0.45f);
    add(choiceParam("arpchord", "Arp Chord", { "Triad", "Seventh", "Sus2", "Sus4", "Power", "Ninth" }, 1));
    add(choiceParam("arprate", "Arp Rate", { "1/16", "1/16T", "1/32" }, 0));
    add(intParam("arpoct", "Arp Octaves", 1, 3, 2));
    add(choiceParam("arppat", "Arp Pattern", { "Up", "Down", "Up Down", "Random" }, 0));
    add(choiceParam("arpwhere", "Arp Where", { "Last Beat", "Last Bar", "Whole Build", "After Drop" }, 1));
    lvl("arpecho", "Arp Echo", 0.3f);
    // input FX
    add(choiceParam("sweep", "Sweep", { "Off", "HP Rise", "LP Close", "BP Sweep" }, 1));
    lvl("sweepamt", "Sweep Amount", 0.6f);
    lvl("sweepres", "Sweep Res", 0.4f);
    lvl("duck", "Build Duck", 0.3f);
    lvl("wash", "Wash", 0.3f);
    lvl("throw", "Echo Throw", 0.5f);
    add(choiceParam("throwlen", "Throw Length", { "1/8 Beat", "1/4 Beat", "1/2 Beat", "1 Beat" }, 2));
    lvl("stutter", "Stutter", 0.8f);
    add(choiceParam("stutlen", "Stutter Length", { "Off", "1/2 Beat", "1 Beat", "2 Beats", "1 Bar" }, 2));
    add(intParam("stutpitch", "Stutter Pitch", 0, 24, 7, "st"));
    lvl("switch", "Switches", 0.5f);
    add(choiceParam("switchwhere", "Switch Where", { "Off", "Last Bar", "Last 2 Bars", "Whole Build", "After Drop" }, 1));
    add(choiceParam("switchrate", "Switch Rate", { "1/8", "1/16", "1/32" }, 1));
    add(choiceParam("tape", "Tape Stop", { "Off", "1/2 Beat", "1 Beat", "2 Beats" }, 0));
    add(choiceParam("gap", "Drop Gap", { "Off", "1/16", "1/8", "1/4", "1/2", "1 Bar" }, 3));
    // ---- 1.1 sample layer
    add(floatParam("fxsample", "FX Sample", 0, 1, 0));
    lvl("fxlevel", "FX Sample Level", 0.6f);
    add(choiceParam("fxmode", "FX Sample Mode", { "Off", "End at Drop", "Fit to Build", "Loop" }, 0));
    add(intParam("fxpitch", "FX Sample Pitch", -24, 24, 0, "st"));
    add(intParam("fxrise", "FX Sample Rise", 0, 24, 0, "st"));
    lvl("fxecho", "FX Sample Echo", 0.15f);
    // ---- 1.1 impact designer
    add(choiceParam("impsource", "Impact Source", { "Synth", "Sample", "Both" }, 0));
    add(floatParam("impsample", "Impact Sample", 0, 1, 0));
    lvl("implevel", "Impact Sample Level", 0.8f);
    add(intParam("imppitch", "Impact Sample Pitch", -24, 12, 0, "st"));
    lvl("thunder", "Thunder", 0.25f);
    lvl("thundersize", "Thunder Size", 0.7f);
    lvl("impecho", "Impact Echo", 0.0f);
    add(choiceParam("revin", "Reverse Lead-in", { "Off", "1/2 Beat", "1 Beat", "2 Beats", "1 Bar" }, 0));
    // ---- 1.1 endless riser + width
    lvl("shep", "Endless Riser", 0.0f);
    lvl("shepspeed", "Endless Speed", 0.5f);
    lvl("width", "Width", 0.5f);
    // ---- 1.1 ramp rack
    add(choiceParam("rampregion", "Ramp Region", { "Whole Build", "Last 2 Bars", "Last Bar", "Last 2 Beats" }, 0));
    add(choiceParam("rampbus", "Ramp Bus", { "Track", "Track + Candy" }, 0));
    add(boolParam("gateon", "Gate On", false));
    lvl("gatemix", "Gate Mix", 1.0f);
    lvl("gatesmooth", "Gate Smooth", 0.3f);
    add(boolParam("repeaton", "Repeat On", false));
    lvl("repeatmix", "Repeat Mix", 1.0f);
    add(boolParam("glitchon", "Glitch On", false));
    lvl("glitchmix", "Glitch Mix", 1.0f);
    static const char* shapes[] = { "Custom", "Ramp Up", "Ramp Down", "Exp Up", "Exp Down", "S-Curve", "Max", "Middle", "Saw x4", "Steps x4", "Triangle", "Random" };
    std::vector<std::string> sv(shapes, shapes + 12);
    char id[48], nm[48];
    for (int f = 0; f < 3; ++f)
        for (int l = 0; l < 3; ++l)
        {
            std::snprintf(id, sizeof id, "shape%d%d", f, l); std::snprintf(nm, sizeof nm, "%s %s Shape", rampFxName(f), laneName(l));
            add(choiceParam(id, nm, sv, 0));
        }
    for (int f = 0; f < 3; ++f)
        for (int l = 0; l < 3; ++l)
            for (int i = 0; i < kLanePts; ++i)
            {
                // defaults: volume flat at unity (0.8), intensity ramps up (glitch: exponential), pitch centred
                float def = l == 0 ? 0.8f : (l == 2 ? 0.5f : laneShape(f == 2 ? 3 : 1, i, 0));
                std::snprintf(id, sizeof id, "lane%d%d_%d", f, l, i); std::snprintf(nm, sizeof nm, "%s %s %d", rampFxName(f), laneName(l), i + 1);
                add(floatParam(id, nm, 0, 1, def));
            }
    // ---- 1.2 sample kit: every slot starts at Level 0 (off) so older presets keep their sound
    for (int sl = 0; sl < kNumSlots; ++sl)
    {
        const int role = slotRole(sl);
        const char* sn = slotName(sl);
        auto nm2 = [&](const char* what) { std::snprintf(nm, sizeof nm, "%s %s", sn, what); return std::string(nm); };
        auto id2 = [&](const char* what) { std::snprintf(id, sizeof id, "sl%d%s", sl, what); return std::string(id); };
        add(floatParam(id2("smp").c_str(), nm2("Sample").c_str(), 0, 1, 0));
        add(floatParam(id2("lvl").c_str(), nm2("Level").c_str(), 0, 1, 0));
        add(choiceParam(id2("mode").c_str(), nm2("Mode").c_str(), { "One-Shot", "Loop" }, 0));
        add(choiceParam(id2("len").c_str(), nm2("Loop Len").c_str(), { "Auto", "1 Beat", "2 Beats", "1 Bar", "2 Bars", "4 Bars" }, 0));
        add(intParam(id2("pitch").c_str(), nm2("Pitch").c_str(), -24, 24, 0, "st"));
        add(floatParam(id2("echo").c_str(), nm2("Echo").c_str(), 0, 1, role == rHit ? 0.1f : 0.15f));
        add(floatParam(id2("verb").c_str(), nm2("Verb").c_str(), 0, 1, role == rRiser ? 0.35f : 0.15f));
        switch (role)
        {
            case rPerc:
                add(choiceParam(id2("start").c_str(), nm2("Roll Start").c_str(), { "1/4", "1/8", "1/16" }, 1));
                add(floatParam(id2("dens").c_str(), nm2("Density").c_str(), 0, 1, 0.75f));
                add(intParam(id2("rise").c_str(), nm2("Rise").c_str(), 0, 24, 7, "st"));
                add(choiceParam(id2("where").c_str(), nm2("Where").c_str(), { "Whole Build", "Last 2 Bars", "Last Bar", "Last 2 Beats" }, 2));
                break;
            case rRiser:
                add(floatParam(id2("dens").c_str(), nm2("Density").c_str(), 0, 1, 0.3f));
                add(floatParam(id2("swell").c_str(), nm2("Swell").c_str(), 0, 1, 0.5f));
                add(intParam(id2("rise").c_str(), nm2("Rise").c_str(), 0, 24, 0, "st"));
                add(floatParam(id2("bright").c_str(), nm2("Bright").c_str(), 0, 1, 0.0f));
                break;
            case rCandy:
                add(choiceParam(id2("rate").c_str(), nm2("Rate").c_str(), { "1/4", "1/8", "1/16", "1/8T", "1/32" }, 1));
                add(choiceParam(id2("where").c_str(), nm2("Where").c_str(), { "Last Bar", "Last 2 Beats", "Whole Build", "After Drop" }, 0));
                add(floatParam(id2("chance").c_str(), nm2("Chance").c_str(), 0, 1, 0.7f));
                add(intParam(id2("spread").c_str(), nm2("Spread").c_str(), 0, 12, 5, "st"));
                break;
            default:
                add(floatParam(id2("lp").c_str(), nm2("Lowpass").c_str(), 0, 1, 1.0f));
                add(floatParam(id2("sub").c_str(), nm2("Sub").c_str(), 0, 1, sl == sCym ? 0.0f : 0.3f));
                add(floatParam(id2("drive").c_str(), nm2("Drive").c_str(), 0, 1, 0.1f));
                add(choiceParam(id2("rev").c_str(), nm2("Reverse In").c_str(), { "Off", "1/2 Beat", "1 Beat", "2 Beats", "1 Bar" }, 0));
                add(choiceParam(id2("off").c_str(), nm2("Offset").c_str(), { "On Drop", "+1/32", "+1/16", "+1/8" }, 0));
                add(floatParam(id2("thunder").c_str(), nm2("Thunder").c_str(), 0, 1, sl == sCym ? 0.2f : 0.4f));
                break;
        }
    }
}

} // namespace dz

#endif
