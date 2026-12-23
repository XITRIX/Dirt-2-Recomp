#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "platform.h"

namespace platform {

struct SavedResolution {
    uint32_t width = 0, height = 0;   // as saved by the game
    std::string refresh;              // as saved; empty when the config has none
    const DisplayMode* mode = nullptr;  // the offered mode the config now names
    bool changed = false;
};

// Makes the game's hardware_settings_config.xml name a mode we offer. The game
// accepts its saved mode only when the width, the height and the refresh rate
// all match one in the list, and falls back to another otherwise: the largest
// (x2, supersampling), or 1024x768 stretched to the screen. Every offered mode
// has the display's rate at launch, which varies on phones, so the saved rate
// follows the display, whatever it is. An unknown size, e.g. the first-run
// 1024x768, becomes the native (x1) mode.
inline SavedResolution normalise_saved_resolution(std::string& xml, const std::vector<DisplayMode>& modes) {
    SavedResolution r;
    // The value of an attribute of the element whose tag starts at `tag`.
    auto attr = [&](size_t tag, const char* name, size_t& pos, size_t& len) {
        const std::string key = std::string(" ") + name + "=\"";
        const size_t end = xml.find('>', tag);
        pos = xml.find(key, tag);
        if (pos == std::string::npos || end == std::string::npos || pos > end) return false;
        pos += key.size();
        len = xml.find('"', pos) - pos;
        return true;
    };
    const size_t tag = xml.find("<resolution ");
    size_t wp, wl, hp, hl;
    if (tag == std::string::npos || !attr(tag, "width", wp, wl) || !attr(tag, "height", hp, hl)) return r;
    r.width = uint32_t(std::stoul(xml.substr(wp, wl)));
    r.height = uint32_t(std::stoul(xml.substr(hp, hl)));
    const DisplayMode* native = nullptr;
    for (const auto& m : modes) {
        if (m.width == r.width && m.height == r.height) r.mode = &m;  // already one of ours
        if (m.scale == 1.0f) native = &m;
    }
    const bool resize = !r.mode;
    if (resize) r.mode = native;
    if (!r.mode) return r;
    // Last value first: replacing one would move the offsets of those after it.
    const size_t rate = xml.find("<refreshRate ", tag), close = xml.find("</resolution>", tag);
    size_t rp, rl;
    if (close != std::string::npos && rate < close && attr(rate, "rate", rp, rl)) {
        r.refresh = xml.substr(rp, rl);
        const std::string now = std::to_string(r.mode->refresh);
        if (r.refresh != now) {
            xml.replace(rp, rl, now);
            r.changed = true;
        }
    }
    if (resize) {
        xml.replace(hp, hl, std::to_string(r.mode->height));
        xml.replace(wp, wl, std::to_string(r.mode->width));
        r.changed = true;
    }
    return r;
}

}  // namespace platform
