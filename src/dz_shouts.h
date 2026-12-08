// dz_shouts.h - finds and loads the user's vocal one-shots ("hey!", "yeah!", "go!").
//
// SPDX-License-Identifier: MIT
//
// Drop Zone ships no vocals. It looks for .wav files (2 folder levels deep) in, merged:
//   $DZ_SHOUT_PATH, the plugin's Content/Shouts folder, and on every MPC drive:
//   <drive>/DropZone_Shouts, <drive>/Drop Zone Shouts, <drive>/Samples/DropZone_Shouts.
// Not realtime-safe: the plugin's worker thread calls this.

#ifndef DZ_SHOUTS_H
#define DZ_SHOUTS_H

#include "dz_engine.h"
#include "dsp/wav.h"
#include "mpc_resources.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace dz {

struct ShoutFile { std::string path, name; };

class ShoutLibrary
{
public:
    std::vector<ShoutFile> files;
    std::vector<std::string> roots;

    // kind 0: shouts (DropZone_Shouts, Content/Shouts); kind 1: samples (DropZone_Samples, Content/Samples)
    int kind = 0;
    void scan()
    {
        files.clear(); roots.clear();
        for (const std::string& r : candidates(kind)) if (isDir(r)) { roots.push_back(r); walk(r, "", 0); }
        std::sort(files.begin(), files.end(), [](const ShoutFile& a, const ShoutFile& b) { return lower(a.name) < lower(b.name); });
        files.erase(std::unique(files.begin(), files.end(), [](const ShoutFile& a, const ShoutFile& b) { return a.path == b.path; }), files.end());
        if (files.size() > 512) files.resize(512);
    }
    int index(float norm) const
    {
        if (files.empty()) return -1;
        return std::max(0, std::min((int)files.size() - 1, (int)std::lround(norm * (float)(files.size() - 1))));
    }
    // Loads, mixes to stereo, trims to 6 s and normalises the peak to -1 dBFS.
    static Sample* load(const std::string& path, double maxSec = 6.0)
    {
        dsp::WavData w;
        if (!dsp::loadWav(path, w) || w.numFrames() < 16) return nullptr;
        Sample* s = new Sample();
        const size_t n = std::min(w.numFrames(), (size_t)(w.sampleRate * maxSec));
        s->rate = w.sampleRate;
        s->L.assign(w.channels[0].begin(), w.channels[0].begin() + (long)n);
        s->R.assign(w.channels[w.numChannels() > 1 ? 1 : 0].begin(), w.channels[w.numChannels() > 1 ? 1 : 0].begin() + (long)n);
        float pk = 1e-6f;
        for (size_t i = 0; i < n; ++i) pk = std::max(pk, std::max(std::fabs(s->L[i]), std::fabs(s->R[i])));
        const float k = 0.89f / pk;
        for (size_t i = 0; i < n; ++i) { s->L[i] *= k; s->R[i] *= k; }
        const size_t f = std::min<size_t>(n, 64);   // tiny fade-out so a cut file can't click
        for (size_t i = 0; i < f; ++i) { const float g = (float)i / (float)f; s->L[n - 1 - i] *= g; s->R[n - 1 - i] *= g; }
        return s;
    }
    static Sample* reversed(const Sample* src)
    {
        if (!src) return nullptr;
        Sample* s = new Sample(); s->rate = src->rate;
        s->L.assign(src->L.rbegin(), src->L.rend()); s->R.assign(src->R.rbegin(), src->R.rend());
        return s;
    }

private:
    static std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); return s; }
    static bool isDir(const std::string& p)
    {
#if defined(_WIN32)
        (void)p; return false;
#else
        struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
    }
    void walk(const std::string& dir, const std::string& prefix, int depth)
    {
#if !defined(_WIN32)
        DIR* d = opendir(dir.c_str()); if (!d) return;
        std::vector<std::string> sub;
        while (dirent* e = readdir(d))
        {
            const std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            const std::string full = dir + "/" + n;
            if (isDir(full)) { sub.push_back(n); continue; }
            const std::string l = lower(n);
            if (l.size() > 4 && l.substr(l.size() - 4) == ".wav") files.push_back({ full, prefix + n.substr(0, n.size() - 4) });
        }
        closedir(d);
        if (depth < 2) for (const std::string& s : sub) walk(dir + "/" + s, prefix + s + " / ", depth + 1);
#else
        (void)dir; (void)prefix; (void)depth;
#endif
    }
    static std::vector<std::string> candidates(int kind)
    {
        std::vector<std::string> c;
        if (const char* env = std::getenv(kind ? "DZ_SAMPLE_PATH" : "DZ_SHOUT_PATH")) c.push_back(env);
        c.push_back(mpc::contentPath(kind ? "Samples" : "Shouts"));
        const char* f1 = kind ? "/DropZone_Samples" : "/DropZone_Shouts";
        const char* f2 = kind ? "/Drop Zone Samples" : "/Drop Zone Shouts";
        auto addDrive = [&](const std::string& d) {
            c.push_back(d + f1); c.push_back(d + f2); c.push_back(d + "/Samples" + f1); };
        const std::string pf = mpc::pluginFolder();
        if (!pf.empty())
        {
            std::string drive = pf;   // <drive>/VST2 Plugins/<plugin folder>
            for (int i = 0; i < 2; ++i) { const size_t k = drive.find_last_of('/'); if (k == std::string::npos || k == 0) break; drive = drive.substr(0, k); }
            addDrive(drive);
#if !defined(_WIN32)
            const size_t k = drive.find_last_of('/');
            if (k != std::string::npos && k > 0)
            {
                const std::string parent = drive.substr(0, k);
                if (DIR* d = opendir(parent.c_str()))
                {
                    while (dirent* e = readdir(d)) { const std::string n = e->d_name; if (!n.empty() && n[0] != '.' && parent + "/" + n != drive) addDrive(parent + "/" + n); }
                    closedir(d);
                }
            }
#endif
        }
        return c;
    }
};

} // namespace dz

#endif
