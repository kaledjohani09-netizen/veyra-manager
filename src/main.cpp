// Veyra Manager: the picture and the icon of each profile, on the console.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console's side: display, controller, sounds and the console's log. What is on the screen is screen/screen.cpp;
// what the app does is manager/store.cpp, through the service (servico/servico.c). After the Themes App of PS5 Themes by Blaze414 (app/src/main.cpp).

#include "audio/cues.hpp"
#include "audio/mixer.hpp"
#include "core/input.hpp"
#include "core/save_file.hpp"
#include "gfx/renderer.hpp"
#include "manager/store.hpp"
#include "platform/ps5/audio_out.hpp"
#include "platform/ps5/display_egl.hpp"
#include "platform/ps5/pad.hpp"
#include "platform/ps5/system.hpp"
#include "screen/screen.hpp"
#include "ui/feedback.hpp"
#include "ui/fonts.hpp"

#include <GL/glcorearb.h>

#include <algorithm>
#include <optional>
#include <span>
#include <string>

namespace
{

using namespace hui;

constexpr const char *kAssets = "/app0/assets";

class App
{
  public:
    [[noreturn]] void run();

  private:
    void open();

    ps5::Display display_;
    gfx::Renderer renderer_;
    std::string regular_data_, semibold_data_;
    gfx::Font regular_, semibold_;
    ui::Fonts fonts_;
    ps5::Pad pad_;
    InputTracker tracker_;
    gfx::DrawList scene_;
    audio::Mixer mixer_;
    ps5::AudioOut audio_out_;
    audio::SoundBank sounds_;
    manager::Store store_;
    std::optional<screen::Screen> screen_;
};

void App::open()
{
    if (!display_.open(1920, 1080))
    {
        sys::log("[VEYRA] fatal: display open failed");
        sys::park();
    }
    if (!renderer_.init() || !save::read_file(std::string(kAssets) + "/fonts/inter-regular.huifont", &regular_data_) ||
        !regular_.load(regular_data_) ||
        !save::read_file(std::string(kAssets) + "/fonts/inter-semibold.huifont", &semibold_data_) ||
        !semibold_.load(semibold_data_))
    {
        sys::log("[VEYRA] fatal: renderer or fonts failed");
        sys::park();
    }
    const ui::FontRef regular{&regular_, renderer_.batch().create_font_texture(regular_)};
    const ui::FontRef semibold{&semibold_, renderer_.batch().create_font_texture(semibold_)};
    fonts_.regular = fonts_.mono = fonts_.pixel = fonts_.hand = fonts_.serif = regular;
    fonts_.semibold = fonts_.display = semibold;
    pad_.open();
    sounds_.load(std::string(kAssets) + "/audio/sfx");
    mixer_.set_bus_gain(audio::Bus::ui, 0.49f);
    audio_out_.start(mixer_);

    screen::Screen::Pictures pictures;
    save::read_file(std::string(kAssets) + "/logo.png", &pictures.logo);
    save::read_file(std::string(kAssets) + "/icons/verificado.png", &pictures.verified);
    screen_.emplace(
        fonts_, store_, pictures, [this](const gfx::ArtworkCache::Pixels &p)
        { return renderer_.batch().create_texture(p.width, p.height, p.rgba.data()); },
        [](std::uint32_t texture) { glDeleteTextures(1, &texture); });
    if (!store_.start())
        sys::log("[VEYRA] fatal: could not start the thread that does the work");
    sys::log("[VEYRA] ready");
}

void App::run()
{
    open();
    const std::int64_t first = sys::monotonic_us();
    std::int64_t before = first;
    bool splash_hidden = false;
    PadSample samples[64];
    for (;;)
    {
        const std::int64_t now = sys::monotonic_us();
        const std::size_t count = pad_.read(samples);
        const InputFrame input = tracker_.update(std::span<const PadSample>(samples, count), static_cast<std::uint64_t>(now));
        const float dt = std::min(static_cast<float>(now - before) / 1e6f, 0.05f);
        before = now;

        ui::Feedback feedback;
        screen_->update(input, dt, feedback);
        for (const audio::CueEvent &event : feedback.cues)
            if (event.cue < audio::Cue::count)
                sounds_.play(mixer_, screen::theme().sounds, event);

        scene_.clear();
        screen_->draw(scene_, static_cast<float>(now - first) / 1e6f);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, display_.width(), display_.height());
        renderer_.begin();
        renderer_.backdrop({});
        renderer_.draw(scene_);
        renderer_.present(0, display_.width(), display_.height());
        if (!display_.swap())
        {
            sys::log("[VEYRA] fatal: swap failed: %s", ps5::egl_error_name(display_.last_error()));
            sys::park();
        }
        if (!splash_hidden)
        {
            splash_hidden = true;
            sys::hide_splash_screen();
        }
    }
}

} // namespace

int main()
{
    sys::log("[VEYRA] entry");
    static App app; // big, and run() never returns: closing is the system's (PS button)
    app.run();
}
