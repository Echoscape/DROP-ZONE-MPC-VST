// dz_params.h - Drop Zone parameter layout.
//
// SPDX-License-Identifier: MIT
//
// The skin generator finds parameters by NAME (tools/params.json from `host_sim dump`), so keep
// names stable. Order and ids are permanent once released: append new parameters at the end.

#ifndef DZ_PARAMS_H
#define DZ_PARAMS_H

#include "mpc_plugin.h"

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
    kNumParams
};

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
}

} // namespace dz

#endif
