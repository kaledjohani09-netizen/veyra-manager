// Veyra Manager - what is on the screen.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The look is VeyraThemes': black page, neutral greys, white for what is chosen, pictures fading into the page. It
// follows Overdrive, by MyLuxy (overdriveps5.dev), in colours and shapes only.

#include "screen/screen.hpp"

extern "C"
{
#include "qr/qrcodegen.h"
}
#include "third_party/stb/stb_image.h" // built by the kit
#include "ui/glyphs.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <utility>

namespace screen
{
namespace
{

constexpr float kLeft = 48.0f, kRight = 1872.0f;
constexpr float kRoom = 18.0f; // round the grid, for its focus ring

gfx::Color grey(unsigned rgb, float alpha = 1.0f)
{
    return gfx::Color::rgb(rgb, alpha);
}

const gfx::Color kPage = grey(0x000000), kPanel = grey(0x17171a), kPill = grey(0x222225), kLine = grey(0x2a2a2f),
                 kEdge = grey(0x3c3c45), kInk = grey(0xf2f2f3), kSoft = grey(0xa3a3ab), kQuiet = grey(0x8a8a94),
                 kOnInk = grey(0x0d0d0f), kWhite = grey(0xffffff), kTrouble = grey(0xff6b6e), kDone = grey(0x3ddc84), kDoneOnInk = grey(0x0b7a3b), kDonePanel = grey(0x10291b);
const gfx::Color kGrades[] = {grey(0xa9c4e8), grey(0xe0b13c), grey(0xb9bec6), grey(0xc07a45)}; // platinum, gold, silver, bronze
const gfx::Color kGold = grey(0xe0b13c), kGoldLight = grey(0xffe7a3), kGoldDark = grey(0xb07a1c);

constexpr const char *kIconNames[] = {"Nenhum", "Verificado"}, *kIconValues[] = {"", "verificado"};
constexpr float kNoticeSeconds = 10.0f;
constexpr std::size_t kMostName = 16; // bytes: the console's limit
// The open profile's page: what can be changed, each on a card that shows how it is now.
enum Card
{
    kPhoto,
    kName,
    kIcon,
    kSaves,
    kTrophies,
    kBackup,
    kOriginal,
};
constexpr gfx::Rect kCards[] = {{620.0f, 188.0f, 611.0f, 330.0f}, {1261.0f, 188.0f, 611.0f, 150.0f}, {1261.0f, 368.0f, 611.0f, 150.0f},
                                {620.0f, 548.0f, 611.0f, 300.0f}, {1261.0f, 548.0f, 611.0f, 300.0f},
                                {620.0f, 878.0f, 611.0f, 84.0f}, {1261.0f, 878.0f, 611.0f, 84.0f}};
constexpr int kCovers = 3, kSets = 4; // on the saves' card, and on the trophies'
constexpr int kRows = 6; // of a list, in view at once
constexpr float kBeside = 1250.0f; // a list with a picture beside it
constexpr int kColumns = 6, kAround = 18; // photos held either side of the focus

// A button and the controller's button that presses it: white for what the page is for, an outline for the rest.
void action(gfx::DrawList &list, const ui::Fonts &fonts, const gfx::Rect &box, ui::Button button, const char *label, bool main)
{
    constexpr float kSize = 26.0f, kGlyph = 32.0f, kGap = 14.0f;
    if (main)
        list.rounded_rect(box, 7.0f, kInk);
    else
        list.bordered_rect(box, 7.0f, kPage.with_alpha(0.45f), 2.0f, kEdge);
    const float x = box.cx() - (kGlyph + kGap + fonts.semibold.measure(label, kSize)) / 2.0f;
    ui::draw_button(list, fonts, ui::GlyphStyle::mono(kInk, main ? kOnInk : kPill), button, x, box.cy(), kGlyph);
    ui::text(list, fonts.semibold, label, x + kGlyph + kGap, box.cy() + kSize * 0.36f, kSize, main ? kOnInk : kInk);
}

void chevron(gfx::DrawList &list, float x, float cy, float way, const gfx::Color &color)
{
    list.line(x, cy - 8.0f, x + 8.0f * way, cy, 2.5f, color);
    list.line(x + 8.0f * way, cy, x, cy + 8.0f, 2.5f, color);
}

void plus(gfx::DrawList &list, float cx, float cy)
{
    list.line(cx - 25.0f, cy, cx + 25.0f, cy, 5.0f, kInk);
    list.line(cx, cy - 25.0f, cx, cy + 25.0f, 5.0f, kInk);
}

// What the controller is on: a white line round it, with the page between.
void focus_ring(gfx::DrawList &list, const gfx::Rect &box, float radius)
{
    list.bordered_rect(box.inset(-8.0f), radius + 8.0f, kPage.with_alpha(0.0f), 2.0f, kInk);
}

// Dots rising slowly behind the page: the nearer ones are bigger, brighter and faster.
void dots(gfx::DrawList &list, float time)
{
    constexpr int kDots = 56;
    for (int i = 0; i < kDots; ++i)
    {
        const auto n = static_cast<float>(i);
        const float near = std::fmod(n * 0.381966f, 1.0f), radius = 2.0f + 7.0f * near * near, way = 1080.0f + 2.0f * radius;
        const float x = 1920.0f * std::fmod(n * 0.754878f, 1.0f) + 22.0f * std::sin(time * 0.35f + n * 1.7f); // (spread evenly, never in rows)
        const float y = 1080.0f + radius - std::fmod(way * std::fmod(n * 0.569840f, 1.0f) + time * (14.0f + 34.0f * near), way);
        list.circle(x, y, radius, kWhite.with_alpha(0.10f + 0.16f * near));
    }
}

std::string small(const std::string &photo)
{
    return "/api/mini?foto=" + photo;
}

std::string face_path(const manager::User &u)
{
    return u.photo.empty() ? "/api/original?usuario=" + std::to_string(u.id) : small(u.photo);
}

gfx::ArtworkId id_of(const std::string &path)
{
    const auto id = static_cast<gfx::ArtworkId>(std::hash<std::string>{}(path));
    return id == 0 ? 1 : id;
}

gfx::ArtworkCache::Pixels decode(const std::string &file, int limit)
{
    const auto *data = reinterpret_cast<const stbi_uc *>(file.data());
    const int size = static_cast<int>(file.size());
    int width = 0, height = 0, channels = 0;
    // (the size first: a small file can claim a picture that fills the memory)
    if (file.empty() || !stbi_info_from_memory(data, size, &width, &height, &channels) || width < 1 || height < 1 || width > limit ||
        height > limit)
        return {};
    stbi_uc *pixels = stbi_load_from_memory(data, size, &width, &height, &channels, 4);
    if (pixels == nullptr)
        return {};
    gfx::ArtworkCache::Pixels out{width, height, {pixels, pixels + std::size_t{4} * width * height}};
    stbi_image_free(pixels);
    return out;
}

bool original(const manager::User &u)
{
    return u.photo.empty() && u.before.empty() && !u.icon;
}

ui::KeyboardLayout accents()
{
    ui::KeyboardLayout layout = ui::KeyboardLayout::letters();
    const auto row = [](std::initializer_list<std::pair<const char *, const char *>> keys)
    {
        std::vector<ui::KeyboardKey> out;
        for (const auto &[small, capital] : keys)
            out.push_back({ui::KeyKind::character, small, capital, 1, {}});
        return out;
    };
    layout.name = "áç";
    layout.rows[1] = row({{"á", "Á"}, {"à", "À"}, {"â", "Â"}, {"ã", "Ã"}, {"ç", "Ç"}, {"é", "É"}, {"ê", "Ê"}, {"í", "Í"}, {"ó", "Ó"}, {"ô", "Ô"}});
    layout.rows[2] = row({{"õ", "Õ"}, {"ú", "Ú"}, {"ü", "Ü"}, {"ñ", "Ñ"}, {"ä", "Ä"}, {"ö", "Ö"}, {"-", "-"}, {"_", "_"}, {".", "."}, {"!", "!"}});
    layout.rows.erase(layout.rows.begin() + 3);
    return layout;
}

std::string size_of(long long kib)
{
    if (kib < 1024)
        return std::to_string(kib) + " KB";
    const long long tenths = kib < 1024 * 1024 ? kib * 10 / 1024 : kib * 10 / 1024 / 1024;
    return std::to_string(tenths / 10) + (tenths < 1000 && tenths % 10 != 0 ? "," + std::to_string(tenths % 10) : "") + (kib < 1024 * 1024 ? " MB" : " GB");
}

std::string age_of(long long seconds)
{
    const auto say = [](long long n, const char *one, const char *more) { return "há " + std::to_string(n) + (n == 1 ? one : more); };
    if (seconds < 3600)
        return "há pouco";
    if (seconds < 86400)
        return say(seconds / 3600, " hora", " horas");
    if (seconds < 86400 * 60LL)
        return say(seconds / 86400, " dia", " dias");
    if (seconds < 86400 * 730LL)
        return say(seconds / (86400 * 30LL), " mês", " meses");
    return say(seconds / (86400 * 365LL), " ano", " anos");
}

std::string count_of(long long n, const char *one, const char *more)
{
    return std::to_string(n) + (n == 1 ? one : more);
}

std::string saves_of(int n)
{
    return count_of(n, " save", " saves");
}

std::string games_of(const std::vector<manager::Game> &games)
{
    long long kib = 0;
    for (const manager::Game &g : games)
        kib += g.kib;
    return count_of(static_cast<long long>(games.size()), " jogo", " jogos") + "  ·  " + size_of(kib);
}

// As much of `text` as fits.
std::string fit(const ui::Fonts &fonts, std::string text, float size, float width)
{
    if (fonts.regular.measure(text, size) <= width)
        return text;
    while (!text.empty() && fonts.regular.measure(text + "…", size) > width)
    {
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xc0) == 0x80)
            text.pop_back();
        if (!text.empty())
            text.pop_back();
    }
    return text + "…";
}

// `text` as a QR code: black on a white card of `size`, with the empty border that cameras need.
void qr_code(gfx::DrawList &list, const std::string &text, float x, float y, float size)
{
    static std::string made; // (drawn every frame, made once)
    static std::uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(6)];
    if (made != text)
    {
        std::uint8_t work[sizeof(code)];
        made = qrcodegen_encodeText(text.c_str(), work, code, qrcodegen_Ecc_MEDIUM, 1, 6, qrcodegen_Mask_AUTO, true) ? text : "";
    }
    if (made.empty())
        return;
    const int count = qrcodegen_getSize(code);
    const float dot = std::floor(size / static_cast<float>(count + 8)), whole = dot * static_cast<float>(count + 8); // (whole pixels: no seams)
    list.rounded_rect({x, y, whole, whole}, 14.0f, kWhite);
    for (int row = 0; row < count; ++row)
        for (int from = 0, to; from < count; from = to + 1)
        {
            for (to = from; to < count && qrcodegen_getModule(code, to, row);)
                ++to;
            if (to > from)
                list.rounded_rect({x + dot * static_cast<float>(from + 4), y + dot * static_cast<float>(row + 4), dot * static_cast<float>(to - from), dot}, 0.0f,
                                  grey(0x000000));
        }
}

std::string first_letter(const std::string &name)
{
    std::size_t n = name.empty() ? 0 : 1;
    while (n < name.size() && (static_cast<unsigned char>(name[n]) & 0xc0) == 0x80)
        ++n;
    return name.substr(0, n);
}

void back(gfx::DrawList &list, const ui::Fonts &fonts, const std::string &to)
{
    chevron(list, kLeft + 12.0f, 147.0f, -1.0f, kSoft);
    ui::text(list, fonts.regular, to, kLeft + 28.0f, 155.0f, 24.0f, kSoft);
}

void title(gfx::DrawList &list, const ui::Fonts &fonts, const std::string &text, const std::string &more = {})
{
    const float x = kLeft + ui::text(list, fonts.semibold, text, kLeft, 224.0f, 40.0f, kInk);
    ui::text(list, fonts.regular, more, x + 18.0f, 224.0f, 32.0f, kQuiet);
}

} // namespace

const ui::Theme &theme()
{
    static const ui::Theme t = []
    {
        ui::Theme t = *ui::find_theme("tiles"); // flat: no shadows, glass or bevels
        t.page = kPage;
        t.surface = t.surface_high = kPanel;
        t.text = t.page_text = t.primary = t.accent = t.focus = kInk;
        t.text_muted = t.page_text_muted = kSoft;
        t.on_primary = kOnInk;
        t.outline = t.secondary = kLine;
        t.radius = 7.0f;
        t.focus_width = 2.0f;
        t.focus_gap = 6.0f;
        t.caps = false;
        t.tracking = 0.0f;
        t.sounds = audio::SoundSet::glass;
        t.dark = true;
        return t;
    }();
    return t;
}

Screen::Screen(const ui::Fonts &fonts, manager::Store &store, const Pictures &pictures, gfx::ArtworkCache::Upload upload,
               gfx::ArtworkCache::Release release)
    : fonts_(fonts), store_(store), view_(store.view()),
      pictures_(upload, std::move(release), gfx::ArtworkLimits{.texture_bytes = 64u << 20, .requests = 64, .max_dimension = 2048},
                [](const std::string &path, int limit)
                {
                    const auto answer = manager::ask("GET", path);
                    return answer && answer->status == 200 ? decode(answer->body, limit) : gfx::ArtworkCache::Pixels{};
                })
{
    const auto picture = [&](const std::string &file)
    {
        const auto pixels = decode(file, 2048);
        return pixels.rgba.empty() ? 0 : upload(pixels);
    };
    logo_ = picture(pictures.logo);
    verified_ = picture(pictures.verified);

    grid_.style.theme = theme();
    grid_.style.columns = kColumns;
    grid_.style.gap_x = grid_.style.gap_y = 30.0f;
    grid_.style.cell_height = 279.0f;
    grid_.style.padding = kRoom;
    grid_.style.edge_fade = 0.3f;
    grid_.style.scroll_thumb = false;
    grid_.style.card.focus_scale = 1.0f;
    grid_.style.card.lift = 0.0f;
    grid_.style.card.shadow = false;
    grid_.style.card.radius = 12.0f;
    grid_.set_bounds({kLeft - kRoom, 250.0f, kRight - kLeft + 2.0f * kRoom, 750.0f});
    grid_.content = [this](ui::Canvas &canvas, const gfx::Rect &box, const ui::CardItem &, int index, float)
    {
        gfx::DrawList &list = canvas.list;
        if (index == 0)
        {
            list.bordered_rect(box, 12.0f, kPanel, 2.0f, kLine);
            plus(list, box.cx(), box.cy() - 34.0f);
            ui::paragraph(list, fonts_.semibold, "Enviar do celular", box.cx(), box.cy() + 52.0f, 26.0f, box.w - 40.0f, 34.0f, kInk, 2,
                          gfx::Align::center);
            return;
        }
        if (index > static_cast<int>(view_->photos.size()))
            return;
        const manager::Photo &p = view_->photos[static_cast<std::size_t>(index - 1)];
        const gfx::Artwork art = pictures_.get(id_of(small(p.id)));
        list.rounded_rect(box, 12.0f, kPanel);
        if (art.status == gfx::ArtworkStatus::ready)
            list.image(art.texture, box, ui::cover_uv(gfx::kFullUv, art.aspect, box), kWhite, 12.0f);
        float x = box.x + 14.0f;
        const auto tag = [&](const char *words, bool strong)
        {
            const gfx::Rect at{x, box.y + box.h - 54.0f, fonts_.semibold.measure(words, 21.0f) + 32.0f, 40.0f};
            list.rounded_rect(at, 20.0f, strong ? kInk : kPage.with_alpha(0.7f));
            ui::text(list, fonts_.semibold, words, at.cx(), at.cy() + 7.5f, 21.0f, strong ? kOnInk : kInk, gfx::Align::center);
            x += at.w + 8.0f;
        };
        if (const manager::User *u = user(); u != nullptr && u->photo == p.id)
            tag("Em uso", true);
        if (p.frames > 1)
            tag("Animada", false);
    };

    games_.style = grid_.style;
    games_.style.cell_height = 372.0f;
    games_.style.card.radius = 14.0f;
    games_.set_bounds({kLeft - kRoom, 250.0f, kRight - kLeft + 2.0f * kRoom, 750.0f});
    games_.content = [this](ui::Canvas &canvas, const gfx::Rect &box, const ui::CardItem &, int index, float lit)
    {
        if (tile(index) == nullptr)
            return;
        gfx::DrawList &list = canvas.list;
        const manager::Game &g = *tile(index);
        list.rounded_rect(box, 14.0f, kPanel);
        cover(list, g, {box.x, box.y, box.w, box.w});
        if (const manager::User *from = user(g.owner)) // another profile's: a button to bring it
        {
            list.rounded_rect({box.x, box.y, box.w, box.w}, 14.0f, kPage.with_alpha(0.55f - 0.4f * lit));
            const gfx::Rect at{box.x + 12.0f, box.y + box.w - 60.0f, box.w - 24.0f, 48.0f};
            list.rounded_rect(at, 24.0f, gfx::mix(kPill, kInk, lit));
            face(list, *from, at.x + 24.0f, at.cy(), 38.0f);
            const std::string words = coming(g) ? "Copiando…" : g.ps4 ? "Só em " + from->name : "Copiar de " + from->name;
            ui::text(list, fonts_.semibold, fit(fonts_, words, 20.0f, at.w - 70.0f), at.x + 52.0f, at.cy() + 7.0f, 20.0f, gfx::mix(kInk, kOnInk, lit));
        }
        ui::text(list, fonts_.semibold, fit(fonts_, g.name, 24.0f, box.w - 48.0f), box.x + 18.0f, box.y + box.w + 38.0f, 24.0f, kInk);
        ui::text(list, fonts_.regular, fit(fonts_, saves_of(g.parts) + "  ·  " + age_of(g.age), 20.0f, box.w - 36.0f), box.x + 18.0f, box.y + box.w + 70.0f, 20.0f, kSoft);
    };

    keyboard_.style.theme = theme();
    keyboard_.style.space_label = "Espaço";
    keyboard_.style.done_label = "Salvar";
    keyboard_.style.panel = false;
    keyboard_.style.bindings = ui::KeyboardBindings::standard();
    keyboard_.style.bindings.done = Action::menu;
    keyboard_.set_layouts({ui::KeyboardLayout::letters(), accents(), ui::KeyboardLayout::symbols()});
    keyboard_.set_bounds({kLeft, 430.0f, kRight - kLeft, 550.0f});
    keyboard_.on_text = [this](std::string_view letters)
    {
        if (typed_.size() + letters.size() <= kMostName)
            typed_ += letters;
        keyboard_.set_length(static_cast<int>(typed_.size()));
    };
    keyboard_.on_backspace = [this]
    {
        while (!typed_.empty() && (static_cast<unsigned char>(typed_.back()) & 0xc0) == 0x80)
            typed_.pop_back();
        if (!typed_.empty())
            typed_.pop_back(); // (the keyboard takes one off its own count after this: telling it too left the first letter)
    };
}

const manager::User *Screen::user() const
{
    return user(who_);
}

const manager::User *Screen::user(int id) const
{
    for (const manager::User &u : view_->users)
        if (u.id == id)
            return &u;
    return nullptr;
}

int Screen::tiles() const
{
    return view_->saves_of == who_ ? static_cast<int>(view_->games.size() + view_->offers.size()) : 0;
}

const manager::Game *Screen::tile(int i) const
{
    if (i < 0 || i >= tiles())
        return nullptr;
    const auto at = static_cast<std::size_t>(i), own = view_->games.size();
    return at < own ? &view_->games[at] : &view_->offers[at - own];
}

bool Screen::coming(const manager::Game &g) const
{
    return coming_from_ != 0 && coming_from_ == g.owner && coming_ == g.id && coming_since_ == view_->notices;
}

std::string Screen::cover_path(const manager::Game &g) const
{
    return manager::cover_path(g.owner != 0 ? g.owner : who_, g);
}

const manager::Photo *Screen::photo() const
{
    const int i = grid_.focus() - 1;
    return i >= 0 && i < static_cast<int>(view_->photos.size()) ? &view_->photos[static_cast<std::size_t>(i)] : nullptr;
}

const manager::Game *Screen::game() const
{
    if (view_->saves_of == who_)
        for (const manager::Game &g : view_->games)
            if (g.id == game_ && g.ps4 == game_ps4_)
                return &g;
    return nullptr;
}

std::vector<const manager::User *> Screen::others() const
{
    std::vector<const manager::User *> out;
    for (const manager::User &u : view_->users)
        if (u.id != who_)
            out.push_back(&u);
    return out;
}

std::vector<manager::Game> Screen::given(int to) const
{
    std::vector<manager::Game> out;
    if (!all_ && game() != nullptr)
        out.push_back(*game());
    for (const manager::Game &g : view_->games) // (a PS4 game's saves only go where there are some already)
        if (all_ && view_->saves_of == who_ && (!g.ps4 || std::find(g.others.begin(), g.others.end(), to) != g.others.end()))
            out.push_back(g);
    return out;
}

std::vector<const manager::Backup *> Screen::backups() const
{
    std::vector<const manager::Backup *> out;
    for (const manager::Backup &b : view_->backups)
        if (b.user == who_ || std::none_of(view_->users.begin(), view_->users.end(), [&](const manager::User &u) { return u.id == b.user; }))
            out.push_back(&b);
    return out;
}

const manager::Backup *Screen::backup() const
{
    for (const manager::Backup &b : view_->backups)
        if (b.id == backup_)
            return &b;
    return nullptr;
}

const manager::TrophySet *Screen::set() const
{
    if (view_->sets_of == who_)
        for (const manager::TrophySet &s : view_->sets)
            if (s.id == set_)
                return &s;
    return nullptr;
}

void Screen::go(Page page, int focus)
{
    page_ = page;
    focus_ = focus;
    store_.watch(page == Page::backups);
}

void Screen::open(int user)
{
    who_ = user;
    store_.saves(user); // its card shows them
    go(Page::profile, kPhoto);
}

void Screen::update(const InputFrame &input, float dt, ui::Feedback &feedback)
{
    if (auto now = store_.view(); now != view_)
    {
        const std::string first = view_->photos.empty() ? "" : view_->photos.front().id;
        const std::string on = photo() != nullptr ? photo()->id : "";
        const bool knew = view_->service;
        const manager::Game held = tile(games_.focus()) != nullptr ? *tile(games_.focus()) : manager::Game{};
        view_ = std::move(now);
        if (grid_.count() != static_cast<int>(view_->photos.size()) + 1)
            grid_.set_count(static_cast<int>(view_->photos.size()) + 1);
        int at = std::min(grid_.focus(), static_cast<int>(view_->photos.size()));
        for (std::size_t i = 0; i < view_->photos.size(); ++i)
            if (view_->photos[i].id == on)
                at = static_cast<int>(i) + 1;
        // One sent from the phone: straight to it.
        if (knew && !view_->photos.empty() && view_->photos.front().id > first)
        {
            at = 1;
            if (page_ == Page::phone)
                go(Page::photos, 0);
            feedback.play(audio::Cue::notify);
        }
        if (at != grid_.focus())
            grid_.set_focus(std::max(at, 0));
        if (view_->notices != notice_seen_)
        {
            notice_seen_ = view_->notices;
            notice_left_ = kNoticeSeconds;
            feedback.play(view_->trouble ? audio::Cue::error : audio::Cue::notify);
        }
        if (view_->saves_of == who_)
        {
            games_.set_count(tiles());
            // The focus stays on its game, also when that has just come from another profile and is now among this one's.
            int to = -1;
            for (int i = 0; i < tiles(); ++i)
                if (const manager::Game &g = *tile(i); g.id == held.id && g.ps4 == held.ps4 && (g.owner == held.owner || (g.owner == 0 && to < 0)))
                    to = i;
            if (to >= 0 && to != games_.focus())
                games_.set_focus(to);
        }
        const auto leave = [this](Page to)
        {
            question_ = Question::none;
            go(to, 0);
        };
        if ((page_ == Page::game || (page_ == Page::receiver && !all_)) && game() == nullptr) // (the save that came is gone again)
            leave(Page::saves);
        if (page_ == Page::restore && backup() == nullptr) // (the drive was taken out)
            leave(Page::backups);
        if (page_ == Page::trophies && set() == nullptr)
            leave(Page::sets);
        if (page_ == Page::backups)
            focus_ = std::clamp(focus_, 0, static_cast<int>(backups().size()));
        if (page_ == Page::sets)
            focus_ = std::clamp(focus_, 0, std::max(0, static_cast<int>(view_->sets.size()) - 1));
        if (page_ == Page::trophies)
            focus_ = std::clamp(focus_, 0, std::max(0, static_cast<int>(view_->trophies.size()) - 1));
        if (page_ == Page::receiver)
            focus_ = std::clamp(focus_, 0, std::max(0, static_cast<int>(view_->users.size()) - 2));
        if (page_ != Page::profiles && user() == nullptr)
        {
            question_ = Question::none;
            go(Page::profiles, 0);
        }
        if (page_ == Page::profiles)
            focus_ = std::clamp(focus_, 0, std::max(0, static_cast<int>(view_->users.size()) - 1));
    }
    notice_left_ = std::max(0.0f, notice_left_ - dt);
    press(input, feedback);
    // The open profile's trophies, for their card: once, when the home screen can answer and the saves are here (so not for each one passed by).
    if (view_->state != 1)
        asked_ = 0;
    else if (page_ == Page::profile && asked_ != who_ && view_->saves_of == who_)
        store_.sets(asked_ = who_);
    grid_.update(dt);
    games_.update(dt);
    keyboard_.update(dt);

    std::vector<gfx::ArtworkRequest> wanted;
    const auto want = [&](const std::string &path)
    {
        const gfx::ArtworkId id = id_of(path);
        if (std::none_of(wanted.begin(), wanted.end(), [&](const gfx::ArtworkRequest &w) { return w.id == id; }))
            wanted.push_back({id, path});
    };
    for (const manager::User &u : view_->users)
        want(face_path(u));
    for (int n = 0; (page_ == Page::photos || page_ == Page::phone) && n <= 2 * kAround; ++n)
    {
        const int i = grid_.focus() - 1 + (n % 2 == 1 ? (n + 1) / 2 : -n / 2);
        if (i >= 0 && i < static_cast<int>(view_->photos.size()))
            want(small(view_->photos[static_cast<std::size_t>(i)].id));
    }
    if (page_ == Page::profile)
    {
        for (std::size_t i = 0; i < view_->photos.size() && i < 4; ++i)
            want(small(view_->photos[i].id));
        for (int i = 0; i < std::min(tiles(), kCovers); ++i)
            want(cover_path(*tile(i)));
        for (std::size_t i = 0; view_->sets_of == who_ && i < view_->sets.size() && i < kSets; ++i)
            want(manager::icon_path(who_, view_->sets[i], -1));
    }
    for (int n = 0; page_ == Page::saves && view_->saves_of == who_ && n <= 2 * kAround; ++n)
    {
        const int i = games_.focus() + (n % 2 == 1 ? (n + 1) / 2 : -n / 2);
        if (tile(i) != nullptr)
            want(cover_path(*tile(i)));
    }
    if (const manager::Game *g = game(); g != nullptr && (page_ == Page::game || page_ == Page::receiver))
        want(cover_path(*g));
    if (const manager::Backup *b = backup(); b != nullptr && page_ == Page::restore)
        for (int i = focus_ - kRows; i < focus_ + kRows; ++i)
            if (i >= 1 && i <= static_cast<int>(b->games.size()))
                want(cover_path(b->games[static_cast<std::size_t>(i - 1)]));
    for (int n = 0; page_ == Page::sets && view_->sets_of == who_ && n <= 2 * kRows; ++n)
    {
        const int i = focus_ + (n % 2 == 1 ? (n + 1) / 2 : -n / 2);
        if (i >= 0 && i < static_cast<int>(view_->sets.size()))
            want(manager::icon_path(who_, view_->sets[static_cast<std::size_t>(i)], -1));
    }
    if (const manager::TrophySet *s = set(); s != nullptr && page_ == Page::trophies)
    {
        want(manager::icon_path(who_, *s, -1));
        for (int kind = 1; kind <= 4; ++kind)
            want(manager::grade_path(kind));
        for (int n = 0; view_->trophies_of == set_ && n <= 2 * kRows; ++n)
        {
            const int i = focus_ + (n % 2 == 1 ? (n + 1) / 2 : -n / 2);
            if (i >= 0 && i < static_cast<int>(view_->trophies.size()))
                want(manager::icon_path(who_, *s, view_->trophies[static_cast<std::size_t>(i)].id));
        }
    }
    pictures_.select(wanted);
    pictures_.pump();
}

void Screen::press(const InputFrame &input, ui::Feedback &feedback)
{
    const bool yes = input.is_pressed(Action::confirm), no = input.is_pressed(Action::back);
    if (question_ != Question::none)
    {
        if (yes)
            answer(feedback);
        else if (no)
        {
            question_ = Question::none;
            feedback.play(audio::Cue::modal_close);
        }
        return;
    }
    // The focus along a line of `count`.
    const auto move = [&](Direction less, Direction more, int count)
    {
        if (input.nav != less && input.nav != more)
            return;
        const int to = focus_ + (input.nav == more ? 1 : -1);
        if (to < 0 || to >= count)
            return input.nav_repeat ? void() : feedback.play(audio::Cue::error);
        focus_ = to;
        feedback.play(audio::Cue::focus);
    };
    const auto ask = [&](Question q)
    {
        question_ = q;
        feedback.play(audio::Cue::modal_open);
    };
    if (page_ == Page::profiles)
    {
        move(Direction::left, Direction::right, static_cast<int>(view_->users.size()));
        if (yes && focus_ < static_cast<int>(view_->users.size()))
        {
            open(view_->users[static_cast<std::size_t>(focus_)].id);
            feedback.play(audio::Cue::open);
        }
        return;
    }
    const manager::User *u = user();
    if (u == nullptr)
        return;
    if (page_ == Page::name)
    {
        const ui::Event event = keyboard_.handle(input, feedback);
        if (event == ui::Event::cancelled)
            return go(Page::profile, kName);
        if (event != ui::Event::activated)
            return;
        while (!typed_.empty() && typed_.back() == ' ')
            typed_.pop_back();
        while (typed_.starts_with(' '))
            typed_.erase(0, 1);
        keyboard_.set_length(static_cast<int>(typed_.size()));
        if (typed_.empty())
            return feedback.play(audio::Cue::error);
        if (typed_ != u->name)
            store_.rename(who_, typed_);
        return go(Page::profile, kName);
    }
    if (no)
    {
        feedback.play(audio::Cue::back);
        if (page_ == Page::profile)
        {
            int at = 0;
            while (view_->users[static_cast<std::size_t>(at)].id != who_)
                ++at;
            return go(Page::profiles, at);
        }
        if (page_ == Page::phone)
            return go(Page::photos, 0);
        if (page_ == Page::receiver)
            return go(all_ ? Page::saves : Page::game, 0);
        if (page_ == Page::game)
            return go(Page::saves, 0);
        if (page_ == Page::restore)
        {
            const auto all = backups();
            return go(Page::backups, 1 + static_cast<int>(std::find(all.begin(), all.end(), backup()) - all.begin()));
        }
        if (page_ == Page::trophies)
            return go(Page::sets, set() == nullptr ? 0 : static_cast<int>(set() - view_->sets.data()));
        return go(Page::profile, page_ == Page::icons     ? kIcon
                                 : page_ == Page::saves   ? kSaves
                                 : page_ == Page::backups ? kBackup
                                 : page_ == Page::sets    ? kTrophies
                                                          : kPhoto);
    }
    switch (page_)
    {
    case Page::profile:
        if (const int way = input.is_pressed(Action::page_next) ? 1 : input.is_pressed(Action::page_prev) ? -1 : 0; way != 0 && view_->users.size() > 1)
        {
            const int count = static_cast<int>(view_->users.size());
            int at = 0;
            while (view_->users[static_cast<std::size_t>(at)].id != who_)
                ++at;
            open(view_->users[static_cast<std::size_t>((at + way + count) % count)].id);
            return feedback.play(audio::Cue::focus);
        }
        if (input.nav != Direction::none)
        {
            // From each card: up, down, left, right (itself: nothing there).
            static constexpr int kNext[][4] = {{kPhoto, kSaves, kPhoto, kName},
                                               {kName, kIcon, kPhoto, kName},
                                               {kName, kTrophies, kPhoto, kIcon},
                                               {kPhoto, kBackup, kSaves, kTrophies},
                                               {kIcon, kOriginal, kSaves, kTrophies},
                                               {kSaves, kBackup, kBackup, kOriginal},
                                               {kTrophies, kOriginal, kBackup, kOriginal}};
            const int to = kNext[focus_][input.nav == Direction::up ? 0 : input.nav == Direction::down ? 1 : input.nav == Direction::left ? 2 : 3];
            if (to != focus_ || !input.nav_repeat)
                feedback.play(to == focus_ ? audio::Cue::error : audio::Cue::focus);
            focus_ = to;
        }
        if (!yes)
            break;
        if (focus_ == kOriginal)
        {
            if (original(*u))
                return feedback.play(audio::Cue::error);
            return ask(Question::original);
        }
        feedback.play(audio::Cue::open);
        if (focus_ == kName)
        {
            typed_ = u->name;
            keyboard_.set_layout(0);
            keyboard_.set_length(static_cast<int>(typed_.size()));
            keyboard_.enter();
            return go(Page::name, 0);
        }
        if (focus_ == kIcon)
            return go(Page::icons, u->icon);
        if (focus_ == kBackup)
        {
            store_.usb();
            return go(Page::backups, 0);
        }
        if (focus_ == kTrophies)
        {
            store_.sets(who_);
            return go(Page::sets, 0);
        }
        if (focus_ == kSaves)
        {
            store_.saves(who_);
            games_.set_count(tiles());
            games_.set_focus(0);
            games_.enter();
            return go(Page::saves, 0);
        }
        {
            int at = 0;
            for (std::size_t i = 0; i < view_->photos.size(); ++i)
                if (view_->photos[i].id == u->photo)
                    at = static_cast<int>(i) + 1;
            grid_.set_count(static_cast<int>(view_->photos.size()) + 1);
            grid_.set_focus(at);
            grid_.enter();
        }
        return go(Page::photos, 0);
    case Page::photos:
    {
        const bool chosen = grid_.handle(input, feedback) == ui::Event::activated;
        const manager::Photo *p = photo();
        if (chosen && p == nullptr)
            return go(Page::phone, 0);
        if (chosen)
            return store_.use(who_, p->id);
        if (p != nullptr && input.is_pressed(Action::west))
        {
            about_ = p->id;
            return ask(Question::remove);
        }
        break;
    }
    case Page::saves:
        if (view_->saves_of == who_ && !view_->games.empty() && input.is_pressed(Action::west))
        {
            if (view_->users.size() < 2 || !view_->busy.empty())
                return feedback.play(audio::Cue::error);
            all_ = true;
            feedback.play(audio::Cue::open);
            return go(Page::receiver, 0);
        }
        if (games_.count() > 0 && games_.handle(input, feedback) == ui::Event::activated && tile(games_.focus()) != nullptr)
        {
            const manager::Game &g = *tile(games_.focus());
            if (g.owner != 0) // straight here: there is nothing of this profile's to lose
            {
                if (g.ps4 || !view_->busy.empty() || (coming_from_ != 0 && coming_since_ == view_->notices))
                    return feedback.play(audio::Cue::error);
                coming_ = g.id;
                coming_from_ = g.owner;
                coming_since_ = view_->notices;
                return store_.copy(g.owner, *u, {g});
            }
            game_ = g.id;
            game_ps4_ = g.ps4;
            return go(Page::game, 0);
        }
        break;
    case Page::game:
    {
        const manager::Game *g = game();
        move(Direction::up, Direction::down, 3);
        if (!yes || g == nullptr)
            break;
        if (!view_->busy.empty() || (focus_ == 0 && view_->users.size() < 2) || (focus_ == 2 && !g->undo))
            return feedback.play(audio::Cue::error);
        if (focus_ == 2)
            return ask(Question::undo);
        if (focus_ == 1)
        {
            store_.backup(who_, {*g}, false);
            return feedback.play(audio::Cue::select);
        }
        all_ = false;
        feedback.play(audio::Cue::open);
        return go(Page::receiver, 0);
    }
    case Page::receiver:
    {
        const auto people = others();
        move(Direction::up, Direction::down, static_cast<int>(people.size()));
        if (!yes || people.empty())
            break;
        to_ = people[static_cast<std::size_t>(focus_)]->id;
        if (!view_->busy.empty() || given(to_).empty())
            return feedback.play(audio::Cue::error);
        return ask(Question::copy);
    }
    case Page::backups:
    {
        if (!view_->usb)
            break;
        const auto all = backups();
        move(Direction::up, Direction::down, static_cast<int>(all.size()) + 1);
        if (!yes)
            break;
        if (focus_ > 0)
        {
            backup_ = all[static_cast<std::size_t>(focus_ - 1)]->id;
            feedback.play(audio::Cue::open);
            return go(Page::restore, 0);
        }
        if (!view_->busy.empty() || view_->saves_of != who_) // (its games aren't known yet)
            return feedback.play(audio::Cue::error);
        store_.backup(who_, view_->games, true);
        return feedback.play(audio::Cue::select);
    }
    case Page::restore:
    {
        const manager::Backup *b = backup();
        if (b == nullptr)
            break;
        move(Direction::up, Direction::down, static_cast<int>(b->games.size()) + 1);
        if (!yes)
            break;
        if (!view_->busy.empty())
            return feedback.play(audio::Cue::error);
        chosen_ = focus_ - 1;
        return ask(Question::restore);
    }
    case Page::sets:
        if (view_->sets_of != who_ || view_->sets.empty())
            break;
        move(Direction::up, Direction::down, static_cast<int>(view_->sets.size()));
        if (yes)
        {
            const manager::TrophySet &s = view_->sets[static_cast<std::size_t>(focus_)];
            set_ = s.id;
            store_.trophies(who_, s);
            feedback.play(audio::Cue::open);
            return go(Page::trophies, 0);
        }
        break;
    case Page::trophies:
    {
        if (view_->trophies_of != set_ || view_->trophies.empty())
            break;
        const auto &all = view_->trophies;
        move(Direction::up, Direction::down, static_cast<int>(all.size()));
        const bool every = input.is_pressed(Action::west);
        if (!yes && !every)
            break;
        const manager::Trophy &t = all[static_cast<std::size_t>(focus_)];
        if (!view_->busy.empty() || (every ? std::all_of(all.begin(), all.end(), [](const manager::Trophy &o) { return o.earned; }) : t.earned))
            return feedback.play(audio::Cue::error);
        chosen_ = every ? -1 : t.id;
        return ask(Question::unlock);
    }
    case Page::icons:
        move(Direction::left, Direction::right, 2);
        if (yes)
        {
            store_.icon(who_, kIconValues[focus_]);
            feedback.play(audio::Cue::select);
        }
        break;
    default: break;
    }
}

void Screen::answer(ui::Feedback &feedback)
{
    const manager::User *u = user();
    const Question asked = std::exchange(question_, Question::none);
    if (asked == Question::remove)
        store_.remove(about_);
    else if (asked == Question::copy)
    {
        for (const manager::User *to : others())
            if (to->id == to_ && !given(to_).empty())
                store_.copy(who_, *to, given(to_));
        go(all_ ? Page::saves : Page::game, 0);
    }
    else if (asked == Question::undo)
    {
        if (const manager::Game *g = game())
            store_.undo(who_, *g);
        go(Page::game, 0);
    }
    else if (asked == Question::restore)
    {
        const manager::Backup *b = backup();
        if (b != nullptr && chosen_ < 0)
            store_.restore(who_, *b, b->games, b->look);
        else if (b != nullptr && chosen_ < static_cast<int>(b->games.size()))
            store_.restore(who_, *b, {b->games[static_cast<std::size_t>(chosen_)]}, false);
    }
    else if (asked == Question::unlock)
    {
        std::string name;
        for (const manager::Trophy &t : view_->trophies)
            if (t.id == chosen_)
                name = t.name;
        if (const manager::TrophySet *s = set())
            store_.unlock(who_, *s, chosen_, name);
    }
    else if (u != nullptr)
    {
        if (!u->photo.empty())
            store_.use(who_, "");
        if (!u->before.empty())
            store_.rename(who_, u->before);
        if (u->icon)
            store_.icon(who_, "");
    }
    feedback.play(audio::Cue::select);
}

void Screen::draw(gfx::DrawList &list, float time) const
{
    list.rounded_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, kPage);
    const manager::User *u = user();
    if (page_ == Page::profiles || u == nullptr)
        draw_profiles(list, time);
    else if (page_ == Page::profile)
        draw_profile(list, *u, time);
    else if (page_ == Page::photos)
        draw_photos(list, *u, time);
    else if (page_ == Page::phone)
        draw_phone(list);
    else if (page_ == Page::name)
        draw_name(list, *u, time);
    else if (page_ == Page::saves || (page_ == Page::game && game() == nullptr))
        draw_saves(list, *u, time);
    else if (page_ == Page::game)
        draw_game(list, *u, *game());
    else if (page_ == Page::receiver)
        draw_receiver(list, *u);
    else if (page_ == Page::backups || (page_ == Page::restore && backup() == nullptr))
        draw_backups(list, *u);
    else if (page_ == Page::restore)
        draw_restore(list, *backup());
    else if (page_ == Page::sets || (page_ == Page::trophies && set() == nullptr))
        draw_sets(list, *u);
    else if (page_ == Page::trophies)
        draw_trophies(list, *set());
    else
        draw_icons(list, *u);
    draw_header(list);
    if (question_ != Question::none && u != nullptr)
        draw_question(list, *u);
    else
        draw_notice(list);
    draw_hints(list);
}

void Screen::draw_header(gfx::DrawList &list) const
{
    if (logo_ != 0)
        list.image(logo_, {kLeft, 24.0f, 51.0f, 48.0f}, gfx::kFullUv, kWhite); // (assets/logo.png's size)
    const float x = kLeft + 66.0f, end = x + ui::text(list, fonts_.semibold, "Veyra Manager", x, 58.0f, 28.0f, kInk) + 60.0f;
    if (view_->service && view_->state != 1) // (nothing is said when all is well)
        ui::paragraph(list, fonts_.regular, view_->text, kRight, view_->text.size() > 90 ? 44.0f : 56.0f, 22.0f, kRight - end, 30.0f,
                      view_->state == 2 ? kTrouble : kSoft, 2, gfx::Align::right);
}

void Screen::face(gfx::DrawList &list, const manager::User &u, float cx, float cy, float size) const
{
    const gfx::Rect box{cx - size / 2.0f, cy - size / 2.0f, size, size};
    const gfx::Artwork art = pictures_.get(id_of(face_path(u)));
    list.rounded_rect(box, size / 2.0f, kPill);
    if (art.status == gfx::ArtworkStatus::ready)
        list.image(art.texture, box, ui::cover_uv(gfx::kFullUv, art.aspect, box), kWhite, size / 2.0f);
    else
        ui::text(list, fonts_.semibold, first_letter(u.name), cx, cy + size * 0.145f, size * 0.4f, kSoft, gfx::Align::center);
}

// The name with its icon after it, as the PS5 would show them. Returns the width.
float Screen::name(gfx::DrawList &list, const manager::User &u, bool icon, float x, float baseline, float size, bool middle) const
{
    const float words = fonts_.semibold.measure(u.name, size), mark = icon ? size * 0.88f : 0.0f, gap = icon ? size * 0.3f : 0.0f;
    if (middle)
        x -= (words + gap + mark) / 2.0f;
    ui::text(list, fonts_.semibold, u.name, x, baseline, size, kInk);
    if (icon)
        list.image(verified_, {x + words + gap, baseline - size * 0.36f - mark / 2.0f, mark, mark}, gfx::kFullUv, kWhite);
    return words + gap + mark;
}

void Screen::draw_profiles(gfx::DrawList &list, float time) const
{
    dots(list, time);
    constexpr float kMiddle = 510.0f;
    const auto count = static_cast<int>(view_->users.size());
    // Up to eight are all in view, smaller as they are more; past that the one in focus stays in the middle.
    const int across = std::clamp(count, 4, 8);
    const float step = across == 4 ? 460.0f : (kRight - kLeft) / static_cast<float>(across), face_size = step * 0.7f, words = step > 300.0f ? 1.0f : 0.72f;
    if (count == 0)
    {
        const char *head = view_->loading ? "Carregando…" : view_->service ? "Nenhum perfil encontrado" : "O Veyra Manager não está ligado";
        const char *more = view_->loading || view_->service ? "" : "Envie o VeyraManager.elf para a porta 9021. É preciso enviar toda vez que o PS5 é ligado.";
        ui::text(list, fonts_.semibold, head, 960.0f, 510.0f, 38.0f, kInk, gfx::Align::center);
        ui::text(list, fonts_.regular, more, 960.0f, 566.0f, 26.0f, kSoft, gfx::Align::center);
        return;
    }
    ui::text(list, fonts_.semibold, "Qual perfil você quer mudar?", 960.0f, 226.0f, 40.0f, kInk, gfx::Align::center);
    if (count > 1)
        ui::text(list, fonts_.regular, std::to_string(count) + " perfis neste PS5", 960.0f, 268.0f, 26.0f, kQuiet, gfx::Align::center);
    float x = 960.0f - step * (count <= across ? static_cast<float>(count - 1) / 2.0f : static_cast<float>(focus_));
    for (int i = 0; i < count; ++i, x += step)
    {
        const manager::User &u = view_->users[static_cast<std::size_t>(i)];
        const bool on = i == focus_;
        const float size = on ? face_size * 1.06f : face_size;
        list.circle(x, kMiddle, size / 2.0f + (on ? 12.0f : 0.0f), kPage); // (no dots through a faded face, nor inside the ring)
        list.push_opacity(on ? 1.0f : 0.55f);
        face(list, u, x, kMiddle, size);
        const float under = kMiddle + face_size / 2.0f;
        name(list, u, u.icon, x, under + 34.0f + 58.0f * words, 36.0f * words, true);
        ui::text(list, fonts_.regular, original(u) ? "Original do PS5" : "Personalizado", x, under + 34.0f + 102.0f * words, 24.0f * std::max(words, 0.84f),
                 kSoft, gfx::Align::center);
        list.pop_opacity();
        if (on)
            list.ring(x, kMiddle, size / 2.0f + 12.0f, 3.0f, kInk);
    }
}

// A card's box, label and how it is now; what else it shows is drawn over it.
void Screen::card(gfx::DrawList &list, int index, const char *label, const std::string &value, bool can) const
{
    const gfx::Rect &box = kCards[index];
    const bool on = index == focus_;
    list.push_opacity(can ? 1.0f : 0.5f);
    list.bordered_rect(box, 16.0f, on ? kPill : kPanel.with_alpha(0.92f), 2.0f, on ? kEdge : kLine);
    const float y = index >= kBackup ? box.cy() + 9.0f : box.y + 48.0f;
    ui::text(list, fonts_.semibold, label, box.x + 30.0f, y, 27.0f, kInk);
    chevron(list, box.x + box.w - 38.0f, y - 9.0f, 1.0f, on ? kInk : kQuiet);
    ui::text(list, fonts_.regular, value, box.x + box.w - 58.0f, y, 23.0f, kSoft, gfx::Align::right);
    list.pop_opacity();
    if (on)
        focus_ring(list, box, 16.0f);
}

// The one card in gold: a cup inside a ring that fills as the trophies are earned, how many they are, and the games played last.
void Screen::draw_trophy_card(gfx::DrawList &list, float time) const
{
    const gfx::Rect &b = kCards[kTrophies];
    const bool on = focus_ == kTrophies, known = view_->sets_of == who_ && view_->trophies_why.empty();
    const std::size_t sets = known ? view_->sets.size() : 0;
    int earned = 0, total = 0;
    for (std::size_t i = 0; i < sets; ++i)
        earned += view_->sets[i].earned, total += view_->sets[i].total;
    const auto part_of = [](int has, int all) { return all > 0 ? std::clamp(static_cast<float>(has) / static_cast<float>(all), 0.0f, 1.0f) : 0.0f; };
    const float part = part_of(earned, total), cx = b.x + 150.0f, cy = b.y + 172.0f;

    if (on)
        list.glow(b, 16.0f, 34.0f, kGold.with_alpha(0.30f + 0.10f * std::sin(time * 2.2f)));
    list.rounded_rect(b, 16.0f, kPage);
    list.gradient_rect(b, 16.0f, grey(on ? 0x4a370e : 0x33270d), grey(on ? 0x1d170b : 0x14120d));
    list.push_clip(b.inset(2.0f));
    list.glow({cx - 40.0f, cy - 40.0f, 80.0f, 80.0f}, 40.0f, 110.0f, kGold.with_alpha(0.26f));
    const float sheen = b.x - 200.0f + std::fmod(time, 6.0f) * 420.0f; // light passing over it, every six seconds
    list.rotated_rect({sheen, b.y - 100.0f, 70.0f, 500.0f}, 0.0f, 0.4f, kWhite.with_alpha(0.05f));
    list.rotated_rect({sheen + 90.0f, b.y - 100.0f, 16.0f, 500.0f}, 0.0f, 0.4f, kWhite.with_alpha(0.05f));
    list.pop_clip();
    list.bordered_rect(b, 16.0f, kGold.with_alpha(0.0f), 2.0f, kGold.with_alpha(on ? 1.0f : 0.55f));
    if (on)
        focus_ring(list, b, 16.0f);
    ui::text(list, fonts_.semibold, "Troféus", b.x + 30.0f, b.y + 48.0f, 27.0f, kInk);
    chevron(list, b.x + b.w - 38.0f, b.y + 39.0f, 1.0f, on ? kInk : kGold);
    if (sets > 0)
        ui::text(list, fonts_.regular, count_of(static_cast<long long>(sets), " jogo", " jogos"), b.x + b.w - 58.0f, b.y + 48.0f, 23.0f, kGoldLight, gfx::Align::right);

    // The ring and the cup.
    list.ring(cx, cy, 94.0f, 9.0f, kGold.with_alpha(0.2f));
    if (part > 0.0f)
        list.arc(cx, cy, 94.0f, 9.0f, 0.0f, 6.28318f * part, kGold);
    list.ring(cx - 30.0f, cy - 22.0f, 18.0f, 6.0f, kGold);
    list.ring(cx + 30.0f, cy - 22.0f, 18.0f, 6.0f, kGold);
    list.gradient_rect({cx - 30.0f, cy - 44.0f, 60.0f, 64.0f}, 30.0f, kGoldLight, kGoldDark);
    list.gradient_rect({cx - 30.0f, cy - 44.0f, 60.0f, 30.0f}, 2.0f, kGoldLight, gfx::mix(kGoldLight, kGoldDark, 30.0f / 64.0f)); // (its straight half)
    list.rounded_rect({cx - 35.0f, cy - 49.0f, 70.0f, 9.0f}, 4.5f, kGoldLight);
    list.rounded_rect({cx - 23.0f, cy - 34.0f, 6.0f, 28.0f}, 3.0f, kWhite.with_alpha(0.5f));
    list.star(cx + 2.0f, cy - 15.0f, 15.0f, grey(0x6b4a10));
    list.gradient_rect({cx - 6.0f, cy + 17.0f, 12.0f, 18.0f}, 0.0f, kGoldDark, kGold);
    list.rounded_rect({cx - 19.0f, cy + 32.0f, 38.0f, 9.0f}, 3.0f, kGold);
    list.gradient_rect({cx - 28.0f, cy + 40.0f, 56.0f, 11.0f}, 3.0f, kGoldLight, kGold);
    static constexpr float kSparks[][3] = {{-62.0f, -34.0f, 7.0f}, {60.0f, -48.0f, 6.0f}, {64.0f, 14.0f, 8.0f}, {-56.0f, 30.0f, 5.0f}, {4.0f, -68.0f, 5.0f}};
    for (int i = 0; i < 5; ++i)
        list.star(cx + kSparks[i][0], cy + kSparks[i][1], kSparks[i][2], kGoldLight.with_alpha(std::max(0.0f, std::sin(time * 1.6f + 1.9f * static_cast<float>(i)))));

    const float x = b.x + 282.0f, width = b.w - 312.0f;
    if (sets == 0)
    {
        const bool looking = !known && asked_ == who_ && view_->sets_of != who_;
        ui::text(list, fonts_.semibold, known ? "Nenhum ainda" : looking ? "Procurando…" : "Suas conquistas", x, b.y + 142.0f, 32.0f, kInk);
        ui::paragraph(list, fonts_.regular, known ? "Um jogo aparece aqui depois de aberto neste perfil." : "Veja os troféus de cada jogo e desbloqueie os que faltam.", x, b.y + 182.0f,
                      23.0f, width, 32.0f, kSoft, 3);
        return;
    }
    const float after = x + ui::text(list, fonts_.semibold, std::to_string(earned), x, b.y + 128.0f, 58.0f, kInk) + 14.0f;
    ui::text(list, fonts_.regular, total > 0 ? "de " + std::to_string(total) : earned == 1 ? "troféu" : "troféus", after, b.y + 128.0f, 26.0f, kSoft);
    if (total > 0)
        ui::text(list, fonts_.semibold, std::to_string(static_cast<int>(part * 100.0f)) + "% desbloqueado", x, b.y + 166.0f, 23.0f, kGold);
    constexpr float kArt = 62.0f;
    for (std::size_t i = 0; i < sets && i < kSets; ++i) // each with how much of it is done
    {
        const manager::TrophySet &s = view_->sets[i];
        const gfx::Rect at{x + (kArt + 17.0f) * static_cast<float>(i), b.y + 190.0f, kArt, kArt};
        list.rounded_rect(at, 10.0f, kPill);
        if (!picture(list, manager::icon_path(who_, s, -1), at, 10.0f))
            ui::text(list, fonts_.semibold, first_letter(s.name), at.cx(), at.cy() + 9.0f, 26.0f, kSoft, gfx::Align::center);
        list.rounded_rect({at.x, at.y + kArt + 9.0f, kArt, 5.0f}, 2.5f, kGold.with_alpha(0.22f));
        if (const float done = part_of(s.earned, s.total); done > 0.0f)
            list.rounded_rect({at.x, at.y + kArt + 9.0f, std::max(5.0f, kArt * done), 5.0f}, 2.5f, kGold);
    }
}

void Screen::draw_profile(gfx::DrawList &list, const manager::User &u, float time) const
{
    // Their picture, faint, behind it all.
    if (const gfx::Artwork art = pictures_.get(id_of(face_path(u))); art.status == gfx::ArtworkStatus::ready)
    {
        const gfx::Rect all{0.0f, 0.0f, 1920.0f, 1080.0f};
        list.image(art.texture, all, ui::cover_uv(gfx::kFullUv, art.aspect, all), kWhite.with_alpha(0.2f));
        list.gradient_rect(all, 0.0f, kPage.with_alpha(0.35f), kPage);
        list.gradient_rect_h(all, 0.0f, kPage.with_alpha(0.0f), kPage.with_alpha(0.8f));
    }
    back(list, fonts_, "Perfis");

    // Who it is.
    constexpr float kMiddle = 300.0f, kFace = 380.0f;
    int frames = 1;
    for (const manager::Photo &p : view_->photos)
        if (p.id == u.photo)
            frames = p.frames;
    face(list, u, kMiddle, 400.0f, kFace);
    list.ring(kMiddle, 400.0f, kFace / 2.0f + 14.0f, 3.0f, kInk.with_alpha(0.35f));
    const float size = std::min(56.0f, 56.0f * 480.0f / std::max(1.0f, fonts_.semibold.measure(u.name, 56.0f) + (u.icon ? 66.0f : 0.0f)));
    name(list, u, u.icon, kMiddle, 684.0f, size, true);
    if (!u.before.empty())
        ui::text(list, fonts_.regular, "Antes: " + u.before, kMiddle, 728.0f, 24.0f, kQuiet, gfx::Align::center);
    std::vector<const char *> tags;
    if (!u.photo.empty())
        tags.push_back(frames > 1 ? "Foto animada" : "Foto trocada");
    if (!u.before.empty())
        tags.push_back("Nome trocado");
    if (u.icon)
        tags.push_back(kIconNames[u.icon]);
    if (tags.empty())
        tags.push_back("Original do PS5");
    // Two to a line.
    for (std::size_t i = 0; i < tags.size(); i += 2)
    {
        constexpr float kPad = 20.0f, kGap = 12.0f;
        const std::size_t end = std::min(i + 2, tags.size());
        float width = -kGap;
        for (std::size_t k = i; k < end; ++k)
            width += fonts_.regular.measure(tags[k], 22.0f) + 2.0f * kPad + kGap;
        float x = kMiddle - width / 2.0f;
        for (std::size_t k = i; k < end; ++k)
        {
            const gfx::Rect at{x, (u.before.empty() ? 724.0f : 758.0f) + 27.0f * static_cast<float>(i), fonts_.regular.measure(tags[k], 22.0f) + 2.0f * kPad, 44.0f};
            list.bordered_rect(at, 22.0f, kPill.with_alpha(0.8f), 1.0f, kEdge);
            ui::text(list, fonts_.regular, tags[k], at.cx(), at.cy() + 8.0f, 22.0f, kInk, gfx::Align::center);
            x += at.w + kGap;
        }
    }

    // The photo, and the newest others there are to choose from.
    const std::size_t photos = view_->photos.size();
    card(list, kPhoto, "Foto", photos == 0 ? "Enviar do celular" : std::to_string(photos) + (photos == 1 ? " foto" : " fotos"));
    const gfx::Rect &p = kCards[kPhoto];
    face(list, u, p.x + 130.0f, p.y + 196.0f, 196.0f);
    float x = p.x + 256.0f;
    int shown = 0;
    for (std::size_t i = 0; i < photos && i < 4 && shown < 3; ++i)
    {
        if (view_->photos[i].id == u.photo)
            continue;
        const gfx::Rect at{x + 109.0f * static_cast<float>(shown++), p.y + 147.0f, 98.0f, 98.0f};
        const gfx::Artwork art = pictures_.get(id_of(small(view_->photos[i].id)));
        list.rounded_rect(at, 14.0f, kPill);
        if (art.status == gfx::ArtworkStatus::ready)
            list.image(art.texture, at, ui::cover_uv(gfx::kFullUv, art.aspect, at), kWhite, 14.0f);
    }
    if (shown == 0)
        ui::paragraph(list, fonts_.regular, "Use uma foto sua. GIF e PNG animado se mexem.", x, p.y + 186.0f, 24.0f, p.w - 290.0f, 34.0f, kSoft, 3);

    card(list, kName, "Nome", u.before.empty() ? "Original" : "Trocado");
    const gfx::Rect &n = kCards[kName];
    ui::text(list, fonts_.semibold, fit(fonts_, u.name, 38.0f, n.w - 90.0f), n.x + 30.0f, n.y + 112.0f, 38.0f, kInk);

    card(list, kIcon, "Ícone após o nome", kIconNames[u.icon]);
    const gfx::Rect &c = kCards[kIcon];
    for (int i = 0; i < 2; ++i) // the two there are; the one in use is lit
    {
        const float cx = c.x + 56.0f + 78.0f * static_cast<float>(i), cy = c.y + 104.0f;
        list.push_opacity(i == u.icon ? 1.0f : 0.35f);
        if (i == u.icon)
            list.ring(cx, cy, 31.0f, 2.0f, kInk);
        if (i == 0)
        {
            list.ring(cx, cy, 18.0f, 3.0f, kSoft);
            list.line(cx - 12.0f, cy + 12.0f, cx + 12.0f, cy - 12.0f, 3.0f, kSoft);
        }
        else
            list.image(verified_, {cx - 20.0f, cy - 20.0f, 40.0f, 40.0f}, gfx::kFullUv, kWhite);
        list.pop_opacity();
    }

    // The games played last.
    const bool known = view_->saves_of == who_;
    const bool none = known && view_->games.empty(); // then what the others have is shown
    const int games = none ? tiles() : known ? static_cast<int>(view_->games.size()) : 0;
    card(list, kSaves, "Saves", games == 0 ? "" : none ? "Copiar de outro perfil" : games_of(view_->games));
    const gfx::Rect &s = kCards[kSaves];
    constexpr float kArt = 171.0f, kStep = kArt + 19.0f;
    if (games == 0)
        ui::text(list, fonts_.regular, known ? "Este perfil ainda não tem saves" : "Procurando os saves…", s.cx(), s.cy() + 28.0f, 25.0f, kSoft, gfx::Align::center);
    for (int i = 0; i < std::min(games, kCovers); ++i)
    {
        const gfx::Rect at{s.x + 30.0f + kStep * static_cast<float>(i), s.y + 94.0f, kArt, kArt};
        cover(list, *tile(i), at);
        if (const manager::User *from = user(tile(i)->owner))
        {
            list.rounded_rect(at, 14.0f, kPage.with_alpha(0.45f));
            list.circle(at.x + kArt - 36.0f, at.y + kArt - 36.0f, 29.0f, kPanel);
            face(list, *from, at.x + kArt - 36.0f, at.y + kArt - 36.0f, 50.0f);
        }
    }
    if (games > kCovers) // the last cover stands for the rest
    {
        const gfx::Rect at{s.x + 30.0f + kStep * static_cast<float>(kCovers - 1), s.y + 94.0f, kArt, kArt};
        list.rounded_rect(at, 14.0f, kPage.with_alpha(0.72f));
        ui::text(list, fonts_.semibold, "+" + std::to_string(games - kCovers + 1), at.cx(), at.cy() + 14.0f, 40.0f, kInk, gfx::Align::center);
    }
    else if (games == 1) // room for words about it
    {
        const float left = s.x + 30.0f + kStep + 5.0f, width = s.x + s.w - 30.0f - left;
        const manager::User *from = user(tile(0)->owner);
        ui::text(list, fonts_.regular, from != nullptr ? "Save de " + from->name : "Último jogo", left, s.y + 146.0f, 22.0f, kQuiet);
        ui::text(list, fonts_.semibold, fit(fonts_, tile(0)->name, 30.0f, width), left, s.y + 186.0f, 30.0f, kInk);
        ui::text(list, fonts_.regular, "Salvo " + age_of(tile(0)->age), left, s.y + 222.0f, 23.0f, kSoft);
    }

    draw_trophy_card(list, time);
    card(list, kBackup, "Backup no USB", "");
    card(list, kOriginal, "Voltar ao original", "", !original(u));
}

void Screen::draw_photos(gfx::DrawList &list, const manager::User &u, float time) const
{
    const std::size_t count = view_->photos.size();
    back(list, fonts_, u.name);
    title(list, fonts_, "Escolha a foto", count == 0 ? "" : std::to_string(count) + (count == 1 ? " foto" : " fotos"));
    ui::Canvas canvas{list, fonts_, 0, time};
    grid_.draw(canvas);
}

void Screen::draw_phone(gfx::DrawList &list) const
{
    back(list, fonts_, "Escolha a foto");
    title(list, fonts_, "Enviar do celular");
    const std::string address = view_->address.empty() ? "O PS5 está sem rede" : view_->address;
    const char *const steps[] = {"Conecte o celular ao mesmo Wi-Fi do PS5.", "Aponte a câmera para o código, ou digite no navegador:",
                                 "Escolha a foto. Ela aparece aqui na TV sozinha."};
    float y = 346.0f;
    for (int i = 0; i < 3; ++i, y += 92.0f)
    {
        ui::text(list, fonts_.semibold, std::to_string(i + 1), kLeft, y, 30.0f, kQuiet);
        ui::text(list, fonts_.regular, steps[i], kLeft + 56.0f, y, 30.0f, kInk);
        if (i != 1)
            continue;
        const gfx::Rect box{kLeft + 56.0f, y + 38.0f, fonts_.semibold.measure(address, 60.0f) + 72.0f, 124.0f};
        list.bordered_rect(box, 12.0f, kPanel, 2.0f, kLine);
        ui::text(list, fonts_.semibold, address, box.x + 36.0f, box.cy() + 21.0f, 60.0f, kInk);
        y += 154.0f;
    }
    if (!view_->address.empty())
        qr_code(list, view_->address, 1350.0f, 300.0f, 500.0f);
    ui::text(list, fonts_.regular, "Esperando uma foto…", kLeft + 56.0f, y + 24.0f, 26.0f, kSoft);
    ui::text(list, fonts_.regular, "GIF e PNG animado se mexem. Um computador na mesma rede também serve.", kLeft + 56.0f, y + 66.0f, 24.0f, kQuiet);
}

void Screen::draw_name(gfx::DrawList &list, const manager::User &u, float time) const
{
    back(list, fonts_, u.name);
    title(list, fonts_, "Nome do usuário");
    const gfx::Rect field{kLeft, 256.0f, kRight - kLeft, 104.0f};
    list.bordered_rect(field, 12.0f, kPanel, 2.0f, kInk);
    const float end = field.x + 34.0f + ui::text(list, fonts_.semibold, typed_, field.x + 34.0f, field.cy() + 16.0f, 46.0f, kInk);
    if (static_cast<int>(time * 2.0f) % 2 == 0)
        list.rounded_rect({end + 6.0f, field.cy() - 26.0f, 3.0f, 52.0f}, 1.5f, kInk);
    ui::text(list, fonts_.regular, std::to_string(typed_.size()) + " de " + std::to_string(kMostName), field.x + field.w - 34.0f, field.cy() + 9.0f, 25.0f,
             kQuiet, gfx::Align::right);
    ui::text(list, fonts_.regular, "Muda só o nome neste PS5, não o ID da PSN. Letras com acento contam como 2.", kLeft, 400.0f, 23.0f, kQuiet);
    ui::Canvas canvas{list, fonts_, 0, time};
    keyboard_.draw(canvas);
}

void Screen::draw_icons(gfx::DrawList &list, const manager::User &u) const
{
    back(list, fonts_, u.name);
    title(list, fonts_, "Ícone após o nome");
    const gfx::Rect show{kLeft, 268.0f, kRight - kLeft, 190.0f}; // the one the controller is on, tried at once
    list.rounded_rect(show, 14.0f, kPanel);
    face(list, u, show.x + 116.0f, show.cy(), 128.0f);
    name(list, u, focus_, show.x + 212.0f, show.cy() + 20.0f, 56.0f);
    ui::text(list, fonts_.regular, "Prévia", show.x + show.w - 40.0f, show.cy() + 9.0f, 25.0f, kQuiet, gfx::Align::right);
    for (int i = 0; i < 2; ++i)
    {
        const float width = (kRight - kLeft - 30.0f) / 2.0f;
        const gfx::Rect box{kLeft + static_cast<float>(i) * (width + 30.0f), 496.0f, width, 250.0f};
        list.bordered_rect(box, 12.0f, kPage, 2.0f, kLine);
        const float cx = box.cx(), cy = box.y + 100.0f;
        if (i == 0)
        {
            list.ring(cx, cy, 38.0f, 4.0f, kQuiet);
            list.line(cx - 25.0f, cy + 25.0f, cx + 25.0f, cy - 25.0f, 4.0f, kQuiet);
        }
        else
            list.image(verified_, {cx - 46.0f, cy - 46.0f, 92.0f, 92.0f}, gfx::kFullUv, kWhite);
        const std::string label = std::string(kIconNames[i]) + (i == u.icon ? "  ·  em uso" : "");
        ui::text(list, fonts_.regular, label, cx, box.y + box.h - 36.0f, 26.0f, i == focus_ ? kInk : kSoft, gfx::Align::center);
        if (i == focus_)
            focus_ring(list, box, 12.0f);
    }
    ui::paragraph(list, fonts_.regular,
                  "Só muda o visual, neste PS5, e só neste perfil. O ícone aparece ao lado do nome na troca de usuário.",
                  kLeft, 808.0f, 24.0f, kRight - kLeft, 36.0f, kQuiet, 2);
}

void Screen::cover(gfx::DrawList &list, const manager::Game &g, const gfx::Rect &box) const
{
    const gfx::Artwork art = pictures_.get(id_of(cover_path(g)));
    list.rounded_rect(box, 14.0f, kPill);
    if (art.status == gfx::ArtworkStatus::ready)
        list.image(art.texture, box, ui::cover_uv(gfx::kFullUv, art.aspect, box), kWhite, 14.0f);
    else
        ui::text(list, fonts_.semibold, first_letter(g.name), box.cx(), box.cy() + box.w * 0.12f, box.w * 0.34f, kSoft, gfx::Align::center);
    const gfx::Rect at{box.x + 14.0f, box.y + 14.0f, 62.0f, 34.0f};
    list.rounded_rect(at, 17.0f, kPage.with_alpha(0.75f));
    ui::text(list, fonts_.semibold, g.ps4 ? "PS4" : "PS5", at.cx(), at.cy() + 6.5f, 18.0f, kInk, gfx::Align::center);
}

void Screen::draw_saves(gfx::DrawList &list, const manager::User &u, float time) const
{
    const bool known = view_->saves_of == who_;
    const std::size_t count = known ? view_->games.size() : 0;
    back(list, fonts_, u.name);
    title(list, fonts_, "Saves", count > 0 ? count_of(static_cast<long long>(count), " jogo", " jogos") : tiles() > 0 ? "nenhum neste perfil ainda" : "");
    if (const manager::Game *g = tile(games_.focus()); g != nullptr && user(g->owner) != nullptr) // what the button does: from whom, to whom
    {
        const manager::User &from = *user(g->owner);
        face(list, from, kRight - 122.0f, 212.0f, 52.0f);
        chevron(list, kRight - 78.0f, 212.0f, 1.0f, g->ps4 ? kQuiet : kInk);
        face(list, u, kRight - 26.0f, 212.0f, 52.0f);
        ui::text(list, fonts_.regular, g->ps4 ? "Jogo de PS4: " + u.name + " precisa salvar uma vez nele antes" : "Copiar save de " + from.name + " para " + u.name, kRight - 168.0f, 221.0f,
                 26.0f, g->ps4 ? kSoft : kInk, gfx::Align::right);
    }
    if (tiles() == 0)
    {
        ui::text(list, fonts_.semibold, known ? "Este perfil ainda não tem saves" : "Procurando os saves…", 960.0f, 560.0f, 36.0f, kInk, gfx::Align::center);
        return;
    }
    ui::Canvas canvas{list, fonts_, 0, time};
    games_.draw(canvas);
}

void Screen::draw_game(gfx::DrawList &list, const manager::User &u, const manager::Game &g) const
{
    constexpr float kArt = 520.0f, kX = kLeft + kArt + 72.0f;
    back(list, fonts_, "Saves de " + u.name);
    cover(list, g, {kLeft, 212.0f, kArt, kArt});
    float y = ui::paragraph(list, fonts_.semibold, g.name, kX, 262.0f, 46.0f, kRight - kX, 58.0f, kInk, 2);
    ui::text(list, fonts_.regular, saves_of(g.parts) + "  ·  " + size_of(g.kib) + "  ·  salvo " + age_of(g.age), kX, y += 4.0f, 26.0f, kSoft);
    y += 56.0f;
    for (std::size_t i = 0; i < g.items.size() && i < 4; ++i, y += 38.0f)
        ui::text(list, fonts_.regular, fit(fonts_, g.items[i], 24.0f, kRight - kX), kX, y, 24.0f, kQuiet);
    const char *const labels[] = {"Copiar para outro perfil", "Fazer backup no USB", "Voltar ao save de antes"};
    const bool can[] = {view_->users.size() > 1, true, g.undo};
    for (int i = 0; i < 3; ++i)
    {
        const gfx::Rect row{kX, 566.0f + 88.0f * static_cast<float>(i), 760.0f, 78.0f};
        const bool on = i == focus_;
        list.push_opacity(can[i] ? 1.0f : 0.5f);
        list.rounded_rect(row, 10.0f, on ? kInk : kPanel);
        ui::text(list, on ? fonts_.semibold : fonts_.regular, labels[i], row.x + 26.0f, row.cy() + 9.0f, 26.0f, on ? kOnInk : kInk);
        chevron(list, row.x + row.w - 34.0f, row.cy(), 1.0f, on ? kOnInk : kQuiet);
        list.pop_opacity();
    }
    if (focus_ > 0)
        ui::paragraph(list, fonts_.regular,
                      focus_ == 1 ? "Guarda este save no USB conectado ao PS5. Para restaurar, abra Backup no USB no perfil."
                      : g.undo    ? "Desfaz a última cópia que este perfil recebeu neste jogo."
                                  : "Só dá para usar depois que este perfil recebe uma cópia.",
                      kX, 868.0f,
                      24.0f, kRight - kX, 34.0f, kQuiet, 2);
}

// A list of `count`, as many as fit around the one in focus.
void Screen::rows(gfx::DrawList &list, int count, float width, const std::function<void(int, const gfx::Rect &, bool)> &row) const
{
    const int first = std::clamp(focus_ - kRows / 2, 0, std::max(0, count - kRows));
    for (int i = first; i < std::min(count, first + kRows); ++i)
    {
        const gfx::Rect box{kLeft, 268.0f + 104.0f * static_cast<float>(i - first), width, 94.0f};
        list.rounded_rect(box, 12.0f, i == focus_ ? kInk : kPanel);
        row(i, box, i == focus_);
    }
    if (count > kRows) // where in the list it is
    {
        const float whole = 104.0f * kRows - 10.0f, part = whole / static_cast<float>(count);
        list.rounded_rect({kLeft + width + 14.0f, 268.0f + part * static_cast<float>(first), 5.0f, part * kRows}, 2.5f, kEdge);
    }
}

void Screen::words(gfx::DrawList &list, const gfx::Rect &row, bool on, float left, const std::string &main, const std::string &under, const std::string &right, const gfx::Color *tone) const
{
    const float end = row.x + row.w - 32.0f, room = end - row.x - left - (right.empty() ? 0.0f : fonts_.regular.measure(right, 24.0f) + 32.0f);
    ui::text(list, on ? fonts_.semibold : fonts_.regular, fit(fonts_, main, 28.0f, room * 0.96f), row.x + left, row.cy() + (under.empty() ? 10.0f : -5.0f), 28.0f, on ? kOnInk : kInk);
    ui::text(list, fonts_.regular, fit(fonts_, under, 22.0f, room), row.x + left, row.cy() + 28.0f, 22.0f, on ? kOnInk.with_alpha(0.7f) : kQuiet);
    ui::text(list, fonts_.regular, right, end, row.cy() + 9.0f, 24.0f, tone != nullptr ? *tone : on ? kOnInk.with_alpha(0.7f) : kSoft, gfx::Align::right);
}

bool Screen::picture(gfx::DrawList &list, const std::string &path, const gfx::Rect &box, float radius, float alpha) const
{
    const gfx::Artwork art = pictures_.get(id_of(path));
    if (art.status != gfx::ArtworkStatus::ready)
        return false;
    list.image(art.texture, box, ui::cover_uv(gfx::kFullUv, art.aspect, box), kWhite.with_alpha(alpha), radius);
    return true;
}

void Screen::grade(gfx::DrawList &list, int kind, float cx, float cy, float size, float alpha) const
{
    const gfx::Artwork art = pictures_.get(id_of(manager::grade_path(kind)));
    if (art.status != gfx::ArtworkStatus::ready) // (or this console has none)
        return void(list.circle(cx, cy, size * 0.3f, kGrades[kind - 1].with_alpha(alpha)));
    const float w = size * std::min(1.0f, art.aspect), h = size / std::max(1.0f, art.aspect);
    list.image(art.texture, {cx - w / 2.0f, cy - h / 2.0f, w, h}, gfx::kFullUv, kWhite.with_alpha(alpha));
}

void Screen::draw_set(gfx::DrawList &list, const manager::TrophySet &s) const
{
    constexpr float kX = kLeft + kBeside + 54.0f, kWide = kRight - kX;
    const std::string path = manager::icon_path(who_, s, -1);
    const bool wide = pictures_.get(id_of(path)).aspect > 1.3f; // (PS4 games' are)
    const gfx::Rect box = wide ? gfx::Rect{kX, 268.0f, kWide, kWide * 0.5625f} : gfx::Rect{kX, 268.0f, 400.0f, 400.0f};
    list.rounded_rect(box, 14.0f, kPill);
    if (!picture(list, path, box, 14.0f))
        ui::text(list, fonts_.semibold, first_letter(s.name), box.cx(), box.cy() + 46.0f, 130.0f, kSoft, gfx::Align::center);

    float y = box.y + box.h + 62.0f;
    const float part = s.total > 0 ? std::clamp(static_cast<float>(s.earned) / static_cast<float>(s.total), 0.0f, 1.0f) : 0.0f;
    ui::text(list, fonts_.semibold, std::to_string(static_cast<int>(part * 100.0f)) + "%", kX, y, 44.0f, s.earned > 0 ? kDone : kSoft);
    ui::text(list, fonts_.regular, std::to_string(s.earned) + " de " + std::to_string(s.total) + (s.earned == 1 ? " desbloqueado" : " desbloqueados"), kRight, y - 4.0f, 24.0f, kSoft, gfx::Align::right);
    list.rounded_rect({kX, y + 22.0f, kWide, 12.0f}, 6.0f, kPill);
    if (part > 0.0f)
        list.rounded_rect({kX, y + 22.0f, std::max(12.0f, kWide * part), 12.0f}, 6.0f, kDone);
    if (page_ != Page::trophies || view_->trophies_of != s.id)
        return;
    y += 86.0f;
    for (int grade = 0; grade < 4; ++grade)
    {
        int has = 0, all = 0;
        for (const manager::Trophy &t : view_->trophies)
            if (std::clamp(t.grade, 1, 4) - 1 == grade)
                ++all, has += t.earned ? 1 : 0;
        const float x = kX + kWide / 4.0f * static_cast<float>(grade);
        this->grade(list, grade + 1, x + 22.0f, y - 8.0f, 44.0f);
        ui::text(list, fonts_.regular, std::to_string(has) + "/" + std::to_string(all), x + 52.0f, y, 24.0f, has > 0 ? kInk : kQuiet);
    }
}

void Screen::draw_receiver(gfx::DrawList &list, const manager::User &u) const
{
    const auto people = others();
    const manager::Game *g = all_ ? nullptr : game();
    back(list, fonts_, g == nullptr ? "Saves de " + u.name : g->name);
    title(list, fonts_, g == nullptr ? "Copiar todos os saves para qual perfil?" : "Copiar para qual perfil?");
    rows(list, static_cast<int>(people.size()), 1100.0f,
         [&](int i, const gfx::Rect &row, bool on)
         {
             const manager::User &to = *people[static_cast<std::size_t>(i)];
             face(list, to, row.x + 58.0f, row.cy(), 66.0f);
             const bool has = g != nullptr && std::find(g->others.begin(), g->others.end(), to.id) != g->others.end();
             words(list, row, on, 112.0f, to.name, "", g == nullptr ? games_of(given(to.id)) : has ? "Já tem save deste jogo" : "Ainda não tem save");
         });
    if (g != nullptr)
        cover(list, *g, {1340.0f, 268.0f, 420.0f, 420.0f});
}

void Screen::draw_backups(gfx::DrawList &list, const manager::User &u) const
{
    back(list, fonts_, u.name);
    title(list, fonts_, "Backup no USB", view_->usb ? size_of(view_->usb_free) + " livres" : "");
    if (!view_->usb)
    {
        ui::text(list, fonts_.semibold, view_->usb_known ? "Conecte um USB ao PS5" : "Procurando o USB…", 960.0f, 530.0f, 38.0f, kInk, gfx::Align::center);
        if (view_->usb_known)
            ui::text(list, fonts_.regular, "Pen drive ou HD em exFAT ou FAT32. Ele aparece aqui sozinho.", 960.0f, 584.0f, 26.0f, kSoft, gfx::Align::center);
        return;
    }
    const auto all = backups();
    const bool known = view_->saves_of == who_;
    rows(list, static_cast<int>(all.size()) + 1, 1240.0f,
         [&](int i, const gfx::Rect &row, bool on)
         {
             if (i == 0)
                 return words(list, row, on, 32.0f, "Fazer backup agora", "Foto, nome, ícone e saves de " + u.name, known ? games_of(view_->games) : "Procurando os saves…");
             const manager::Backup &b = *all[static_cast<std::size_t>(i - 1)];
             words(list, row, on, 32.0f, "Backup de " + b.owner + ", " + age_of(b.age), b.look ? "Perfil inteiro" : b.games.empty() ? "" : b.games[0].name, games_of(b.games));
         });
    ui::paragraph(list, fonts_.regular, "Os backups ficam na pasta VeyraManager do USB. Abra um para restaurar.", 1350.0f, 300.0f, 24.0f, kRight - 1350.0f, 36.0f, kQuiet, 4);
}

void Screen::draw_restore(gfx::DrawList &list, const manager::Backup &b) const
{
    back(list, fonts_, "Backup no USB");
    title(list, fonts_, "Backup de " + b.owner, age_of(b.age));
    rows(list, static_cast<int>(b.games.size()) + 1, 1240.0f,
         [&](int i, const gfx::Rect &row, bool on)
         {
             if (i == 0)
                 return words(list, row, on, 32.0f, "Restaurar tudo", b.look ? "Foto, nome, ícone e todos os saves" : "Todos os saves deste backup", games_of(b.games));
             const manager::Game &g = b.games[static_cast<std::size_t>(i - 1)];
             const gfx::Rect at{row.x + 14.0f, row.y + 11.0f, 72.0f, 72.0f};
             const gfx::Artwork art = pictures_.get(id_of(cover_path(g)));
             list.rounded_rect(at, 8.0f, kPill);
             if (art.status == gfx::ArtworkStatus::ready)
                 list.image(art.texture, at, ui::cover_uv(gfx::kFullUv, art.aspect, at), kWhite, 8.0f);
             words(list, row, on, 108.0f, g.name, g.ps4 ? "PS4" : "PS5", saves_of(g.parts) + "  ·  " + size_of(g.kib));
         });
}

void Screen::draw_sets(gfx::DrawList &list, const manager::User &u) const
{
    const bool known = view_->sets_of == who_;
    const auto &sets = view_->sets;
    back(list, fonts_, u.name);
    title(list, fonts_, "Troféus", known && !sets.empty() ? count_of(static_cast<long long>(sets.size()), " jogo", " jogos") : "");
    if (!known || sets.empty())
    {
        const bool trouble = known && !view_->trophies_why.empty();
        ui::text(list, fonts_.semibold, !known ? "Procurando os troféus…" : trouble ? "Não consegui abrir os troféus" : "Este perfil ainda não tem troféus", 960.0f, 530.0f, 38.0f, kInk,
                 gfx::Align::center);
        ui::paragraph(list, fonts_.regular, !known ? "" : trouble ? view_->trophies_why : "Um jogo só aparece aqui depois de aberto uma vez neste perfil.", 960.0f, 584.0f, 26.0f, 1200.0f,
                      38.0f, kSoft, 3, gfx::Align::center);
        return;
    }
    if (focus_ < static_cast<int>(sets.size()))
        draw_set(list, sets[static_cast<std::size_t>(focus_)]);
    rows(list, static_cast<int>(sets.size()), kBeside,
         [&](int i, const gfx::Rect &row, bool on)
         {
             const manager::TrophySet &s = sets[static_cast<std::size_t>(i)];
             const gfx::Rect at{row.x + 14.0f, row.cy() - 35.0f, 70.0f, 70.0f};
             if (!picture(list, manager::icon_path(who_, s, -1), at, 8.0f))
                 list.rounded_rect(at, 8.0f, kEdge);
             words(list, row, on, 108.0f, s.name.empty() ? s.id : s.name, s.ps5 ? "PS5" : "PS4", std::to_string(s.earned) + " de " + std::to_string(s.total));
         });
}

void Screen::draw_trophies(gfx::DrawList &list, const manager::TrophySet &s) const
{
    static constexpr const char *kNames[] = {"Platina", "Ouro", "Prata", "Bronze"};
    const bool known = view_->trophies_of == set_;
    back(list, fonts_, "Troféus");
    title(list, fonts_, s.name.empty() ? s.id : fit(fonts_, s.name, 40.0f, 1300.0f), std::to_string(s.earned) + " de " + std::to_string(s.total));
    if (!known || view_->trophies.empty())
        return void(ui::paragraph(list, fonts_.regular, !known ? "Procurando os troféus…" : !view_->trophies_why.empty() ? view_->trophies_why : "Este jogo não tem troféus.", 960.0f,
                                  560.0f, 30.0f, 1200.0f, 42.0f, kSoft, 3, gfx::Align::center));
    draw_set(list, s);
    rows(list, static_cast<int>(view_->trophies.size()), kBeside,
         [&](int i, const gfx::Rect &row, bool on)
         {
             const manager::Trophy &t = view_->trophies[static_cast<std::size_t>(i)];
             const int grade = std::clamp(t.grade, 1, 4) - 1;
             const gfx::Color done = on ? kDoneOnInk : kDone;
             if (t.earned && !on)
                 list.bordered_rect(row, 12.0f, kDonePanel, 2.0f, kDone.with_alpha(0.45f));
             const gfx::Rect at{row.x + 14.0f, row.cy() - 35.0f, 70.0f, 70.0f};
             if (!picture(list, manager::icon_path(who_, s, t.id), at, 8.0f, t.earned ? 1.0f : 0.3f))
                 this->grade(list, grade + 1, at.cx(), at.cy(), 62.0f, t.earned ? 1.0f : 0.35f);
             if (!t.earned && !on)
                 list.push_opacity(0.6f);
             const bool drawn = pictures_.get(id_of(manager::grade_path(grade + 1))).status == gfx::ArtworkStatus::ready; // (else its kind in words)
             words(list, {row.x, row.y, row.w - 108.0f, row.h}, on, 108.0f, t.name, t.about,
                   std::string(t.hidden ? "Oculto  ·  " : "") + (drawn ? "" : std::string(kNames[grade]) + "  ·  ") + (t.earned ? "Desbloqueado" : "Bloqueado"), t.earned ? &done : nullptr);
             this->grade(list, grade + 1, row.x + row.w - 104.0f, row.cy(), 44.0f);
             const float x = row.x + row.w - 50.0f, y = row.cy();
             if (t.earned) // a tick, else an empty ring
             {
                 list.circle(x, y, 20.0f, done);
                 list.line(x - 9.0f, y + 0.5f, x - 2.5f, y + 7.5f, 4.5f, on ? kWhite : kOnInk);
                 list.line(x - 2.5f, y + 7.5f, x + 9.5f, y - 6.5f, 4.5f, on ? kWhite : kOnInk);
             }
             else
                 list.ring(x, y, 18.0f, 2.5f, on ? kOnInk.with_alpha(0.35f) : kQuiet);
             if (!t.earned && !on)
                 list.pop_opacity();
         });
}

void Screen::draw_question(gfx::DrawList &list, const manager::User &u) const
{
    const manager::Game *g = game();
    const bool removing = question_ == Question::remove;
    std::string head = "Voltar ao original em " + u.name + "?", label = "Voltar ao original",
                text = "A foto, o nome e o ícone deste perfil voltam a ser os de antes. Suas fotos continuam guardadas aqui.";
    if (removing)
    {
        head = "Apagar esta foto?";
        text = "Ela sai do PS5. Os perfis que usam esta foto voltam para a original.";
        label = "Apagar";
    }
    else if (question_ == Question::undo)
    {
        head = "Voltar ao save de antes?";
        text = "O que " + u.name + " jogou neste jogo depois da cópia é perdido.";
        label = "Voltar";
    }
    else if (question_ == Question::restore && backup() != nullptr)
    {
        const manager::Backup &b = *backup();
        const bool all = chosen_ < 0 || chosen_ >= static_cast<int>(b.games.size());
        head = all ? "Restaurar o backup em " + u.name + "?" : "Restaurar " + fit(fonts_, b.games[static_cast<std::size_t>(chosen_)].name, 36.0f, 440.0f) + "?";
        text = all ? std::string(b.look ? "A foto, o nome, o ícone e os saves" : "Os saves") + " deste perfil são trocados pelos do backup. Os saves de hoje ficam guardados, e dá para voltar neles depois."
                   : "O save que " + u.name + " tem neste jogo é trocado pelo do backup. Ele fica guardado, e dá para voltar nele depois.";
        label = "Restaurar";
    }
    else if (question_ == Question::unlock && set() != nullptr)
    {
        std::string which = set()->name;
        for (const manager::Trophy &t : view_->trophies)
            if (t.id == chosen_)
                which = t.name;
        head = std::string(chosen_ < 0 ? "Desbloquear todos de " : "Desbloquear ") + fit(fonts_, which, 36.0f, 400.0f) + "?";
        text = "Não dá para desfazer pelo app. Se este PS5 entrar na PSN depois, o troféu vai para a sua conta com a data de agora, e a Sony pode banir a conta ou o PS5.";
        label = "Desbloquear";
    }
    else if (question_ == Question::copy && all_)
    {
        const auto going = given(to_);
        const std::size_t left = view_->games.size() - going.size();
        for (const manager::User *to : others())
            if (to->id == to_)
            {
                head = "Copiar " + count_of(static_cast<long long>(going.size()), " jogo", " jogos") + " para " + to->name + "?";
                text = "Os saves que " + to->name + " tem nesses jogos são trocados. Eles ficam guardados, e dá para voltar em cada um depois.";
                if (left > 0)
                    text += " " + count_of(static_cast<long long>(left), " jogo de PS4 fica", " jogos de PS4 ficam") + " de fora: " + to->name + " precisa salvar uma vez no jogo antes.";
            }
        label = "Copiar";
    }
    else if (question_ == Question::copy && g != nullptr)
        for (const manager::User *to : others())
            if (to->id == to_)
            {
                const bool has = std::find(g->others.begin(), g->others.end(), to_) != g->others.end();
                head = "Copiar o save de " + u.name + " para " + to->name + "?";
                text = has ? "O save que " + to->name + " tem neste jogo é trocado. Ele fica guardado, e dá para voltar nele depois."
                           : to->name + " ainda não tem save deste jogo e passa a ter este.";
                label = "Copiar";
            }
    constexpr float kWidth = 1000.0f, kPad = 52.0f, kPicture = 176.0f, kHeight = 420.0f;
    const gfx::Rect box{960.0f - kWidth / 2.0f, 540.0f - kHeight / 2.0f, kWidth, kHeight};
    list.rounded_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f, kPage.with_alpha(0.78f));
    list.bordered_rect(box, 14.0f, kPanel, 2.0f, kLine);
    manager::User shown = u;
    if (removing)
        shown.photo = about_;
    if (g != nullptr && ((question_ == Question::copy && !all_) || question_ == Question::undo))
        cover(list, *g, {box.x + kPad, box.y + kPad, kPicture, kPicture});
    else
        face(list, shown, box.x + kPad + kPicture / 2.0f, box.y + kPad + kPicture / 2.0f, kPicture);
    const float x = box.x + kPad + kPicture + 40.0f, width = box.x + kWidth - kPad - x;
    const float y = ui::paragraph(list, fonts_.semibold, head, x, box.y + 84.0f,
                                  36.0f, width, 46.0f, kInk, 2);
    ui::paragraph(list, fonts_.regular,
                  text,
                  x, y + 8.0f, 25.0f, width, 35.0f, kSoft, 5);
    const float under = box.y + kHeight - kPad - 68.0f;
    action(list, fonts_, {x, under, 300.0f, 68.0f}, ui::Button::cross, label.c_str(), true);
    action(list, fonts_, {x + 316.0f, under, 240.0f, 68.0f}, ui::Button::circle, "Cancelar", false);
}

void Screen::draw_notice(gfx::DrawList &list) const
{
    const std::string &said = view_->busy.empty() ? view_->notice : view_->busy;
    if ((notice_left_ <= 0.0f && view_->busy.empty()) || page_ == Page::name) // (it would cover the keys)
        return;
    constexpr float kSize = 25.0f, kPad = 28.0f;
    const auto words = ui::paragraph_lines(fonts_.regular, said, kSize, 1200.0f, 2);
    const float height = 44.0f + 32.0f * static_cast<float>(words.lines.size());
    const gfx::Rect box{kLeft, 1006.0f - height, ui::measure_paragraph(fonts_.regular, words, kSize, 32.0f).width + 2.0f * kPad, height};
    list.bordered_rect(box, 12.0f, kPanel, 2.0f, kEdge);
    ui::paragraph(list, fonts_.regular, words, box.x + kPad, box.y + 47.0f, kSize, 32.0f, view_->trouble && view_->busy.empty() ? kTrouble : kInk);
}

void Screen::draw_hints(gfx::DrawList &list) const
{
    using ui::Button;
    std::vector<ui::Hint> row;
    if (question_ != Question::none)
        row = {{Button::cross, "Confirmar"}, {Button::circle, "Cancelar"}};
    else if (page_ == Page::profiles)
    {
        if (!view_->users.empty())
            row = {{Button::cross, "Abrir"}};
    }
    else if (page_ == Page::phone || (page_ == Page::saves && games_.count() == 0) || (page_ == Page::backups && !view_->usb) ||
             (page_ == Page::sets && (view_->sets_of != who_ || view_->sets.empty())) ||
             (page_ == Page::trophies && (view_->trophies_of != set_ || view_->trophies.empty())))
        row = {{Button::circle, "Voltar"}};
    else if (page_ == Page::name)
        row = {{Button::cross, "Digitar"}, {Button::options, "Salvar"}, {Button::circle, "Cancelar"}};
    else if (page_ == Page::photos && photo() != nullptr)
        row = {{Button::cross, "Usar"}, {Button::square, "Apagar"}, {Button::circle, "Voltar"}};
    else if (const manager::Game *g = tile(games_.focus()); page_ == Page::saves && g != nullptr && g->owner != 0)
    {
        if (!g->ps4)
            row = {{Button::cross, "Copiar para este perfil"}};
        if (!view_->games.empty())
            row.push_back({Button::square, "Copiar todos"});
        row.push_back({Button::circle, "Voltar"});
    }
    else if (page_ == Page::saves && view_->users.size() > 1)
        row = {{Button::cross, "Abrir"}, {Button::square, "Copiar todos"}, {Button::circle, "Voltar"}};
    else if (page_ == Page::trophies)
        row = {{Button::cross, "Desbloquear"}, {Button::square, "Desbloquear todos"}, {Button::circle, "Voltar"}};
    else if (page_ == Page::profile && view_->users.size() > 1)
        row = {{Button::l1, "Trocar de perfil", Button::r1}, {Button::cross, "Abrir"}, {Button::circle, "Voltar"}};
    else
        row = {{Button::cross, page_ == Page::icons ? "Usar" : page_ == Page::receiver ? "Copiar" : page_ == Page::restore ? "Restaurar" : "Abrir"}, {Button::circle, "Voltar"}};
    ui::HintLayout layout;
    layout.cy = 1040.0f;
    layout.size = 28.0f;
    layout.text_size = 23.0f;
    layout.item_gap = 32.0f;
    if (!row.empty())
        ui::draw_hints(list, fonts_, {kPill, kPill, kInk, kSoft, false}, row.data(), static_cast<int>(row.size()), kRight, true, layout);
}

} // namespace screen
