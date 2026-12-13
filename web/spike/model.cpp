// Model-passing experiment: how fast can the worklet side get a Song from JS?
//  (a) JSON text (the .dawproj format) parsed in C++      (b) a flat Float64 array written by JS
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include "../../engine/Core.h"

namespace
{
    // Minimal JSON reader, just enough for the project format (throwaway: the real one comes with ProjectFile).
    struct J
    {
        const char* p; const char* end;
        void ws() { while (p < end && std::isspace((unsigned char) *p)) ++p; }
        bool eat(char c) { ws(); if (p < end && *p == c) { ++p; return true; } return false; }
        double num() { ws(); char* e; double v = std::strtod(p, &e); p = e; return v; }
        std::string str() { ws(); std::string s; ++p; while (p < end && *p != '"') { if (*p == '\\') ++p; s += *p++; } ++p; return s; }
        void skip()
        {
            ws();
            if (*p == '"') { str(); return; }
            if (*p == '{' || *p == '[') { const char open = *p, close = open == '{' ? '}' : ']'; ++p; if (eat(close)) return;
                do { if (open == '{') { str(); eat(':'); } skip(); } while (eat(',')); eat(close); return; }
            while (p < end && *p != ',' && *p != '}' && *p != ']') ++p;
        }
    };

    Instrument instrumentOf(const std::string& s)
    {
        if (s == "drums") return Instrument::drums;
        if (s == "piano") return Instrument::piano;
        return Instrument::synth;
    }

    bool parseSong(const char* text, int len, Song& song)
    {
        J j { text, text + len };
        if (!j.eat('{')) return false;
        do {
            const auto key = j.str(); j.eat(':');
            if (key == "bpm") song.bpm = j.num();
            else if (key == "tracks") {
                j.eat('[');
                if (!j.eat(']')) do {
                    Track t; j.eat('{');
                    do {
                        const auto k = j.str(); j.eat(':');
                        if (k == "instrument") t.instrument = instrumentOf(j.str());
                        else if (k == "volume") t.volume = (float) j.num();
                        else if (k == "clips") {
                            j.eat('[');
                            if (!j.eat(']')) do {
                                Clip c; j.eat('{');
                                do {
                                    const auto ck = j.str(); j.eat(':');
                                    if (ck == "start") c.start = j.num();
                                    else if (ck == "length") c.length = j.num();
                                    else if (ck == "loop") c.patternLength = j.num();
                                    else if (ck == "notes") {
                                        j.eat('[');
                                        if (!j.eat(']')) do {
                                            j.eat('['); Note n; n.start = j.num(); j.eat(','); n.length = j.num(); j.eat(','); n.pitch = (int) j.num(); j.eat(','); n.velocity = (float) j.num(); j.eat(']');
                                            c.notes.push_back(n);
                                        } while (j.eat(','));
                                        j.eat(']');
                                    } else j.skip();
                                } while (j.eat(','));
                                j.eat('}'); t.clips.push_back(std::move(c));
                            } while (j.eat(','));
                            j.eat(']');
                        } else j.skip();
                    } while (j.eat(','));
                    j.eat('}'); song.tracks.push_back(std::move(t));
                } while (j.eat(','));
                j.eat(']');
            } else j.skip();
        } while (j.eat(','));
        return true;
    }
}

extern "C"
{
    engine::Core* spike_core_ptr();

    // (a) JSON text in wasm memory -> Song -> core.
    int spike_load_json(const char* text, int len)
    {
        auto song = std::make_shared<Song>();
        if (!parseSong(text, len, *song)) return 0;
        spike_core_ptr()->setSong(song);
        return (int) song->tracks.size();
    }

    // (b) flat array: [bpm, nTracks, then per track: instrument, volume, nClips, per clip: start, length, loop, nNotes, then 4 numbers per note]
    int spike_load_flat(const double* d)
    {
        auto song = std::make_shared<Song>();
        int i = 0;
        song->bpm = d[i++];
        const int nt = (int) d[i++];
        for (int t = 0; t < nt; ++t)
        {
            Track tr; tr.instrument = (Instrument) (int) d[i++]; tr.volume = (float) d[i++];
            const int nc = (int) d[i++];
            for (int c = 0; c < nc; ++c)
            {
                Clip cl; cl.start = d[i++]; cl.length = d[i++]; cl.patternLength = d[i++];
                const int nn = (int) d[i++];
                cl.notes.reserve((size_t) nn);
                for (int k = 0; k < nn; ++k) { Note n; n.start = d[i]; n.length = d[i + 1]; n.pitch = (int) d[i + 2]; n.velocity = (float) d[i + 3]; i += 4; cl.notes.push_back(n); }
                tr.clips.push_back(std::move(cl));
            }
            song->tracks.push_back(std::move(tr));
        }
        spike_core_ptr()->setSong(song);
        return nt;
    }
}
