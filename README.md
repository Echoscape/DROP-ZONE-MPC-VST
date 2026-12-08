# Drop Zone

**An ear-candy fill and drop machine for Akai MPC standalone: risers, rolls, sweeps, stutters, quick switches, gaps, echo throws, impacts, sub drops, laser zaps, chip arps and your own echoed shouts, with a laser-warehouse GUI.**

![Drop Zone](images/drop_zone.png)

## Download

Download **[`drop-zone-1.0.0-mpc.zip`](https://github.com/Echoscape/Drop-Zone-MPC/raw/main/download/drop-zone-1.0.0-mpc.zip)** (also in the [`download`](download/) folder). Unzip it and copy the
`ECHOSCAPE - VST - Drop Zone` folder into **VST2 Plugins** on your MPC drive.

## Screenshots

**Rise: noise and saw risers, snare roll, reverse swell**

![Rise: noise and saw risers, snare roll, reverse swell](images/rise.png)

**Drop: impact, sub drop, downlifter, gap and throw**

![Drop: impact, sub drop, downlifter, gap and throw](images/drop.png)

**Candy: laser zaps and chip arp**

![Candy: laser zaps and chip arp](images/candy.png)

**Shouts: your own vocal one-shots**

![Shouts: your own vocal one-shots](images/shouts.png)

**Space: ping-pong echo and reverb**

![Space: ping-pong echo and reverb](images/space.png)

**Sweep: filter sweep, duck, wash**

![Sweep: filter sweep, duck, wash](images/sweep.png)

**Chop: stutter, quick switches, tape stop**

![Chop: stutter, quick switches, tape stop](images/chop.png)

## Details

An ear-candy fill and drop machine for the Akai MPC, with a laser-warehouse GUI. Put it on a track
or a bus. Over the last bars of every phrase it builds tension and then hits a drop. It adds its own
sounds and processes the track you insert it on, all locked to the MPC's tempo.

**The build:**
- noise riser, supersaw riser, an accelerating snare roll and a reverse swell
- filter sweeps, build ducking and reverb wash on your track
- stutters that speed up and rise in pitch, and quick switches (mute, reverse, repeat, octave down, 4x roll)
- a tape stop

**The drop:**
- a gap of silence before the drop, and an echo throw of the track's last moment
- impact, sub drop and downlifter
- laser zaps and a chiptune pulse arp, in your key
- your own vocal shouts, pitched, chopped ("h-h-hey") and echoed

All sounds are synthesized in the plugin, except the shouts. Drop Zone ships no vocals: you load your own.


## How the timeline works

- **Phrase** (4 / 8 / 16 / 32 bars): a drop lands on bar 1 of every phrase.
- **Build** (1/2 to 8 bars): how long the build before each drop lasts.
- **Trigger** has three modes:
  - **Phrase:** follows the MPC transport.
  - **Manual:** waits for **FIRE**. Map FIRE to a Q-Link or automate it. The build starts on the next
    bar, and the drop lands Build bars later.
  - **Free:** keeps running at the MPC tempo even while the transport is stopped.
- **Hype** scales the whole build: riser levels, sweep depth, duck, stutter pitch and switch density.
- The **build meter** at the bottom of every page fills up as the drop gets closer. The DROP lamp
  lights for the first bar after the drop.

## Pages

| Key | Page | What's on it |
| --- | --- | --- |
| F1 | DROP ZONE | Trigger, Phrase, Build, Hype · Key, Scale, Seed · Candy Level, FX Mix, Volume, Verb · FIRE |
| F2 | RISE | Noise riser, saw riser, snare roll, reverse swell |
| F2 | DROP | Impact, sub drop (glide down), downlifter, gap, throw and tape stop |
| F2 | CANDY | Laser zaps, chip arp (chord, rate, octaves, pattern, where) |
| F3 | SHOUTS | Shout A (before the drop) and Shout B (on the drop): sample, level, pitch, when · chop, echo, rescan |
| F3 | SPACE | Ping-pong echo, reverb, echo sends |
| F4 | SWEEP | Filter sweep (HP rise / LP close / BP), duck, wash, gap, throw |
| F4 | CHOP | Stutter, quick switches, tape stop |

Notes on the track FX:
- When regions overlap, tape stop wins over stutter, and stutter wins over switches.
- The **Seed** picks which switch moves happen. The same seed always gives the same chops.
- **FX Mix** controls only the track processing. **Candy Level** controls everything Drop Zone
  generates.

## Built-in programs

Mainstage Build · Laser Warehouse · Chip Sparkle Drop · Brostep Switches · Electro House Classic ·
Hyper Glitch Fill · Future Bass Wash · Echo Throw Gap · Sub Quake · Manual Fire (1 Bar)

## Honest notes

- It assumes 4/4.
- The gap is limited to half the build length.
- The echo throw's level follows Candy Level as well as Echo Throw.
- Shouts are trimmed to 6 seconds and normalised. Projects remember shouts by file name, so a project
  still finds the same vocal after you add more files.
- CPU: about 0.3% of a desktop core in the test host. On the MPC, expect a few percent per instance
  during a build and less when idle.

## Requirements

- MPC OS 3.10.1 or newer.
- On the MPC, go to **Preferences → Enhancements (Beta)** and turn on **Enable Enhancements** and
  **External Plugin Support**.
- On the **MPC Sample**, it runs as a Knob FX: firmware v1.4.0+, then **MIDI Config → Dev
  Enhancements (Beta) → Custom Plug-In Support**.
- Shouts: put your own WAV one-shots in a `DropZone_Shouts` folder at the root of your MPC drive.

## Building from source

These are plugins for Akai's MPC plugin builder SDK.

1. Copy this repository's contents into `plugins/Drop Zone/` inside the SDK.
2. Build with `python3 tools/build.py "plugins/Drop Zone"`.
3. Package with `python3 tools/package.py "plugins/Drop Zone"`.

The skin is generated by `tools/make_skin.py`, and `tools/preview.py` renders the mock-ups in
`images/`. `tools/render.cpp` is a desktop harness for offline renders.

## About

Made by **ECHOSCAPE**: [thumpermusic.us](https://www.thumpermusic.us/)

Akai and MPC are trademarks of inMusic Brands. Drop Zone is an independent plugin and isn't affiliated with or endorsed by inMusic.
