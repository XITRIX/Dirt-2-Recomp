// The saved resolution the game starts with (platform/saved_resolution.h).
#include "platform/saved_resolution.h"

#include <cassert>
#include <cmath>

using platform::DisplayMode;
using platform::normalise_saved_resolution;

namespace {

struct Screen {
    uint32_t w, h;
};

// The modes of any screen, made the way platform::display_modes does.
std::vector<DisplayMode> modes_of(Screen s, uint32_t hz) {
    std::vector<DisplayMode> out;
    for (const float k : {0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f})
        out.push_back({(uint32_t(s.w * k) + 7) & ~7u, (uint32_t(s.h * k) + 7) & ~7u, hz, k});
    return out;
}

std::string config(uint32_t w, uint32_t h, uint32_t hz) {
    return "<hardware_settings_config>\r\n\t<graphics_card>\r\n\t\t<resolution width=\"" + std::to_string(w) +
           "\" height=\"" + std::to_string(h) +
           "\" aspect=\"normal\" fullscreen=\"true\" vsync=\"0\" multisampling=\"2xmsaa\">\r\n\t\t\t<refreshRate rate=\"" +
           std::to_string(hz) + "\" />\r\n\t\t</resolution>\r\n\t</graphics_card>\r\n</hardware_settings_config>\r\n";
}

DisplayMode expect(std::string xml, const std::vector<DisplayMode>& modes, const std::string& want) {
    const std::string before = xml;
    const auto r = normalise_saved_resolution(xml, modes);
    assert(xml == want);
    assert(r.changed == (before != want));
    // A second start at the same rate has nothing left to fix.
    assert(!normalise_saved_resolution(xml, modes).changed);
    assert(xml == want);
    return r.mode ? *r.mode : DisplayMode{};
}

}  // namespace

int main() {
    // Phones, a tablet, an unfolded foldable and a 16:9 display, at any rate:
    // the display decides both, nothing here knows a particular one.
    for (const Screen s : {Screen{2400, 1080}, {3200, 1440}, {2560, 1600}, {2208, 1840}, {1920, 1080}})
        for (const uint32_t hz : {60u, 90u, 120u, 144u, 165u}) {
            const auto modes = modes_of(s, hz);
            const DisplayMode& native = modes[2];
            for (const auto& m : modes)
                for (const uint32_t saved : {60u, 90u, 120u, 144u, 165u}) {
                    // Whatever rate it was saved at, the chosen size survives.
                    const auto got = expect(config(m.width, m.height, saved), modes, config(m.width, m.height, hz));
                    // So the picture keeps the screen's proportions.
                    assert(std::fabs(double(got.width) / got.height / (double(s.w) / s.h) - 1) < 0.02);
                }
            // First run, and the game's own fallback: native size.
            expect(config(1024, 768, 60), modes, config(native.width, native.height, hz));
        }

    const auto modes = modes_of({1920, 1080}, 60);
    // Without a rate only the size is ours to fix, and other elements' rates are not.
    expect("<resolution width=\"800\" height=\"600\" />\n<refreshRate rate=\"75\" />\n", modes,
           "<resolution width=\"1920\" height=\"1080\" />\n<refreshRate rate=\"75\" />\n");
    // Nothing recognisable: left alone.
    for (const std::string& odd : {std::string{}, std::string("<resolution width=\"800\">"), std::string("<gamma level=\"1.0\" />")})
        expect(odd, modes, odd);
    expect(config(1024, 768, 60), {}, config(1024, 768, 60));
}
