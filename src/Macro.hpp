#pragma once
// Pure C++ (no Geode) so it can be unit-tested off-game.
#include <gdr/gdr.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>

namespace cc {

struct MacroInput {
    uint64_t frame = 0;
    bool down = false;
    bool player2 = false;
    uint8_t button = 1;
};

struct Macro {
    std::vector<MacroInput> inputs; // sorted by frame (stable)
    double tps = 240.0;
    uint32_t levelId = 0;
    std::string levelName;
    std::string author;
    std::string botName;
    int gameVersion = 0;
    std::string fileName;
};

struct MacroParse {
    bool ok = false;
    std::string error;
    Macro macro;
};

using GdrReplay = gdr::Replay<void, gdr::Input<>>;

inline MacroParse parseMacroFile(std::filesystem::path const& path) {
    MacroParse out;
    try {
        auto res = GdrReplay::importData(path);
        if (res.isErr()) {
            out.error = res.unwrapErr();
            return out;
        }
        auto const& r = res.unwrap();

        if (r.platformer) {
            out.error = "Platformer macros are not supported (classic levels only).";
            return out;
        }
        if (r.framerate < 239.99 || r.framerate > 240.01) {
            out.error = "Macro was recorded at a TPS other than 240; this mod only supports 240 TPS.";
            return out;
        }
        if (r.inputs.empty()) {
            out.error = "Macro contains no inputs.";
            return out;
        }

        Macro m;
        m.tps = r.framerate;
        m.levelId = r.levelInfo.id;
        m.levelName = r.levelInfo.name;
        m.author = r.author;
        m.botName = r.botInfo.name;
        m.gameVersion = r.gameVersion;
        m.fileName = path.filename().string();
        for (auto const& in : r.inputs) {
            MacroInput mi;
            mi.frame = in.frame;
            mi.down = in.down;
            mi.player2 = in.player2;
            mi.button = in.button;
            m.inputs.push_back(mi);
        }
        std::stable_sort(m.inputs.begin(), m.inputs.end(),
                         [](MacroInput const& a, MacroInput const& b) { return a.frame < b.frame; });

        out.macro = std::move(m);
        out.ok = true;
        return out;
    } catch (std::exception const& e) {
        out.error = std::string("Failed to read macro: ") + e.what();
    } catch (...) {
        out.error = "Failed to read macro (corrupt or unsupported file).";
    }
    return out;
}

} // namespace cc
