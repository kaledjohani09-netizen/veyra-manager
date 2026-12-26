// Veyra Manager - its screens drawn on the PC (app/shots.sh) on Mesa's software OpenGL, used by a made-up
// controller, on the service built for the PC (test.sh). After
// PS5 Themes' app/host/shots.cpp by Blaze414.
// SPDX-License-Identifier: GPL-3.0-or-later
//   shots <fonts> <assets> <photos> <out> <service>

#include "core/save_file.hpp"
#include "gfx/renderer.hpp"
#include "screen/screen.hpp"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third_party/stb/stb_image_write.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <unistd.h>

using namespace hui;

int main(int argc, char **argv)
{
    if (argc != 6)
        return 2;
    const std::string fonts_dir = argv[1], assets = argv[2], photos = argv[3], out = argv[4], servico = argv[5];
    auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay display = get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK,
                                 EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    if (!eglInitialize(display, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_API) ||
        !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attributes)))
        return 1;
    gfx::Renderer renderer;
    std::string a, b;
    gfx::Font regular, semibold;
    if (!renderer.init() || !save::read_file(fonts_dir + "/inter-regular.huifont", &a) || !regular.load(a) ||
        !save::read_file(fonts_dir + "/inter-semibold.huifont", &b) || !semibold.load(b))
        return 1;
    ui::Fonts fonts;
    fonts.regular = fonts.mono = fonts.pixel = fonts.hand = fonts.serif = {&regular, renderer.batch().create_font_texture(regular)};
    fonts.semibold = fonts.display = {&semibold, renderer.batch().create_font_texture(semibold)};
    constexpr int width = 1920, height = 1080;
    GLuint framebuffer = 0, colour = 0;
    glGenFramebuffers(1, &framebuffer);
    glGenRenderbuffers(1, &colour);
    glBindRenderbuffer(GL_RENDERBUFFER, colour);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colour);

    const auto file = [&](const char *name)
    {
        std::string data;
        if (!save::read_file(assets + "/" + name, &data))
            std::exit(1);
        return data;
    };
    manager::Store store;
    screen::Screen app(fonts, store, {file("logo.png"), file("icons/verificado.png")},
                       [&](const gfx::ArtworkCache::Pixels &p) { return renderer.batch().create_texture(p.width, p.height, p.rgba.data()); },
                       [](std::uint32_t texture) { glDeleteTextures(1, &texture); });
    if (!store.start())
        return 1;
    float time = 0.0f;
    const auto step = [&](const InputFrame &input)
    {
        ui::Feedback feedback;
        app.update(input, 1.0f / 60.0f, feedback);
        gfx::DrawList list;
        app.draw(list, time += 1.0f / 60.0f);
        usleep(16000);
    };
    const auto wait = [&](int frames) { while (frames-- > 0) step({}); };
    const auto press = [&](Action a) { InputFrame f; f.pressed = action_bit(a); step(f); wait(20); };
    const auto nav = [&](Direction d) { InputFrame f; f.nav = d; step(f); wait(20); };
    const auto until = [&](const char *what, auto check)
    {
        for (int i = 0; i < 600; ++i)
        {
            if (check(*store.view()))
                return wait(40);
            step({});
        }
        std::printf("FAILED %s (%s)\n", what, store.view()->notice.c_str());
        std::fflush(stdout);
        std::_Exit(1);
    };
    const auto shot = [&](const char *name)
    {
        gfx::DrawList list;
        app.draw(list, time);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glViewport(0, 0, width, height);
        renderer.begin();
        renderer.backdrop({});
        renderer.draw(list);
        renderer.present(framebuffer, width, height);
        std::vector<unsigned char> pixels(width * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        for (std::size_t i = 3; i < pixels.size(); i += 4)
            pixels[i] = 255;
        stbi_flip_vertically_on_write(1);
        std::printf("%s %s\n", stbi_write_png((out + "/" + name + ".png").c_str(), width, height, 4, pixels.data(), width * 4) ? "drew" : "FAILED",
                    name);
    };

    until("no service", [](const manager::View &v) { return !v.loading && !v.service; });
    shot("0-desligado");
    if (std::system((servico + " > /tmp/servico.txt 2>&1 &").c_str()) != 0) // (tests/shots_console.py made its console)
        return 1;
    until("the service", [](const manager::View &v) { return v.users.size() >= 3; });
    shot("1-perfis");
    if (store.view()->users.size() > 3) // only the list of many
        std::_Exit(0);
    press(Action::confirm);
    shot("2-perfil-original");
    press(Action::confirm);
    press(Action::confirm); // "Enviar do celular"
    shot("3-celular");
    if (std::system(("for f in " + photos + "/*; do curl -sf -H 'X-Veyra: 1' --data-binary @$f http://127.0.0.1:8097/api/foto >/dev/null || exit 1; done").c_str()) != 0)
        return 1;
    until("the photos", [](const manager::View &v) { return v.photos.size() >= 8; }); // and by itself, back to the photos
    press(Action::confirm);
    until("the photo in use", [](const manager::View &v) { return v.users[0].photo == v.photos[0].id; });
    shot("4-fotos");
    nav(Direction::right);
    press(Action::west);
    shot("5-apagar");
    press(Action::confirm);
    until("one less", [](const manager::View &v) { return v.photos.size() == 7; });
    press(Action::back);
    shot("2b-perfil-fotos");
    nav(Direction::right);
    press(Action::confirm); // the name
    for (int i = 0; i < 5; ++i)
        press(Action::west); // delete
    press(Action::jump_prev); // a capital
    press(Action::confirm);   // the key in focus
    press(Action::jump_next); // the accents
    nav(Direction::down);
    press(Action::confirm);
    shot("10-nome");
    press(Action::menu);
    until("the name", [](const manager::View &v) { return v.users[0].name == "1á" && v.users[0].before == "Akira"; }); // (every letter of the old one went)
    std::printf("renamed to %s\n", store.view()->users[0].name.c_str());
    nav(Direction::down);
    press(Action::confirm);
    nav(Direction::right);
    press(Action::confirm);
    until("verified", [](const manager::View &v) { return v.users[0].icon && !v.users[1].icon; });
    shot("6-icones");
    press(Action::back);
    shot("7-perfil");
    nav(Direction::down);
    nav(Direction::down);
    nav(Direction::right);
    nav(Direction::right);
    press(Action::confirm);
    shot("8-voltar");
    press(Action::back);
    press(Action::back);
    shot("9-perfis");
    press(Action::confirm);
    nav(Direction::down);
    nav(Direction::down);
    nav(Direction::right);
    nav(Direction::right);
    press(Action::confirm);
    press(Action::confirm);
    until("the original", [](const manager::View &v) { return !v.users[0].icon && v.users[0].photo.empty() && v.users[0].name == "Akira"; });
    const auto saves = [&](int user, std::size_t games)
    {
        const int id = store.view()->users[static_cast<std::size_t>(user)].id;
        nav(Direction::down);
        press(Action::confirm);
        until("the saves", [&](const manager::View &v) { return v.saves_of == id && v.games.size() == games; });
    };
    const auto game = [&](const char *id) // the controller goes to it
    {
        const auto view = store.view();
        for (std::size_t i = 0; i < view->games.size() && view->games[i].id != id; ++i)
            nav(Direction::right);
        press(Action::confirm);
    };
    nav(Direction::up);
    nav(Direction::up);
    nav(Direction::left);
    saves(0, 7);
    wait(60);
    shot("11-saves");
    game("PPSA00001");
    shot("12-jogo");
    press(Action::confirm);
    shot("13-para-quem");
    press(Action::confirm);
    shot("14-copiar");
    press(Action::confirm);
    until("copied", [](const manager::View &v) { return v.notice == "Save copiado para Luna." && v.busy.empty(); });
    shot("15-copiado");
    press(Action::back);
    press(Action::back);
    press(Action::page_next); // to the next profile
    until("the next profile", [](const manager::View &v) { return v.saves_of == v.users[1].id; });
    shot("17-outro-perfil");
    saves(1, 1);
    until("can go back", [](const manager::View &v) { return v.games[0].undo; });
    press(Action::confirm);
    nav(Direction::down);
    nav(Direction::down);
    press(Action::confirm);
    shot("16-voltar-save");
    press(Action::confirm);
    until("back to it", [](const manager::View &v) { return v.games.size() == 1 && !v.games[0].undo && v.notice == "O save de antes voltou."; });

    const auto run = [](const char *command)
    {
        if (std::system(command) != 0)
            std::_Exit(1);
    };
    press(Action::back);
    press(Action::back);
    press(Action::page_prev);
    until("the first profile", [](const manager::View &v) { return v.saves_of == v.users[0].id && v.games.size() == 7; });
    nav(Direction::down);
    press(Action::confirm);
    press(Action::west);
    shot("18-todos-para-quem");
    press(Action::confirm);
    shot("19-copiar-todos");
    press(Action::confirm);
    until("all copied", [](const manager::View &v) { return v.notice == "6 jogos copiados para Luna." && !v.trouble && v.busy.empty(); });
    press(Action::back);
    nav(Direction::down);
    press(Action::confirm);
    until("no drive", [](const manager::View &v) { return v.usb_known && !v.usb; });
    shot("20-sem-usb");
    run("mkdir /tmp/t/fake/usb");
    until("the drive, by itself", [](const manager::View &v) { return v.usb; });
    press(Action::confirm);
    until("the backup", [](const manager::View &v) { return v.notice == "Backup pronto no USB." && v.backups.size() == 1 && v.backups[0].games.size() == 7; });
    shot("21-backup");
    nav(Direction::down);
    press(Action::confirm);
    wait(40);
    shot("22-restaurar");
    press(Action::confirm);
    shot("23-restaurar-tudo");
    unsigned said = store.view()->notices;
    press(Action::confirm);
    until("all restored", [&](const manager::View &v) { return v.notices > said && !v.trouble && v.busy.empty(); });
    nav(Direction::down);
    press(Action::confirm);
    press(Action::confirm);
    until("one restored", [](const manager::View &v) { return v.notice == "Backup restaurado."; });
    press(Action::back);
    press(Action::back);
    nav(Direction::up);
    nav(Direction::right);
    press(Action::confirm);
    until("no trophies without the module", [](const manager::View &v) { return v.sets_of != 0 && !v.trophies_why.empty(); });
    shot("24-sem-trofeus");
    press(Action::back);
    run("python3 /tests/modulo_falso.py > /tmp/modulo.txt 2>&1 &");
    until("the module", [](const manager::View &v) { return v.state == 1; });
    until("the sets, by themselves, on the card", [](const manager::View &v) { return v.sets.size() == 3 && v.trophies_why.empty(); });
    press(Action::confirm);
    until("the sets", [](const manager::View &v) { return v.sets.size() == 3; });
    shot("25-trofeus");
    press(Action::confirm);
    until("the trophies", [](const manager::View &v) { return v.trophies.size() == 11; });
    shot("26-um-jogo");
    nav(Direction::down);
    press(Action::confirm);
    shot("27-desbloquear");
    press(Action::confirm);
    until("only that one", [](const manager::View &v) { return v.sets[0].earned == 3 && v.trophies[1].earned && !v.trophies[0].earned && v.busy.empty(); });
    shot("28-desbloqueado");
    press(Action::west);
    shot("29-desbloquear-todos");
    press(Action::confirm);
    until("all of them", [](const manager::View &v) { return v.sets[0].earned == 11 && v.busy.empty(); });
    press(Action::back);
    press(Action::back);
    shot("30-perfil");
    press(Action::page_prev); // to one with no saves: the others' are offered
    until("what the others have", [](const manager::View &v) { return v.saves_of == v.users[2].id && v.games.empty() && v.offers.size() > 2; });
    wait(60);
    shot("31-sem-saves");
    nav(Direction::down);
    press(Action::confirm);
    nav(Direction::right);
    wait(60);
    shot("32-de-outros-perfis");
    const manager::Game wanted = store.view()->offers[1];
    said = store.view()->notices;
    InputFrame twice; // (pressed again before it is done: still one copy)
    twice.pressed = action_bit(Action::confirm);
    step(twice);
    step({});
    step(twice);
    until("it came", [&](const manager::View &v) { return v.notice == "Save copiado para Convidado." && v.busy.empty() && v.games.size() == 1 && v.games[0].id == wanted.id; });
    wait(120);
    if (store.view()->notices != said + 1 || store.view()->saves_of != store.view()->users[2].id)
    {
        std::puts("FAILED only that one came");
        std::fflush(stdout);
        std::_Exit(1);
    }
    for (const manager::Game &g : store.view()->offers)
        if (g.id == wanted.id)
            std::puts("FAILED it is still offered"), std::fflush(stdout), std::_Exit(1);
    shot("33-veio");
    std::puts("PASS the app, by the controller, on the real service");
    std::fflush(stdout);
    std::_Exit(0);
}
