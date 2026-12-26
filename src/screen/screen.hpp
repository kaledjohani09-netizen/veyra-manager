// Veyra Manager - what is on the screen, and what the controller does to it.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Profiles, one profile, its picture, its name, the icon after it, its saves, their backups and its trophies. Everything shown comes from manager::Store's view.
// Nothing here touches the console, so the PC draws it too (host/shots.cpp).

#pragma once

#include "core/input.hpp"
#include "gfx/artwork_cache.hpp"
#include "gfx/draw_list.hpp"
#include "manager/store.hpp"
#include "ui/components/grid.hpp"
#include "ui/components/keyboard.hpp"
#include "ui/feedback.hpp"
#include "ui/fonts.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace screen
{

using namespace hui;

const ui::Theme &theme();

class Screen
{
  public:
    struct Pictures // as files: PNG
    {
        std::string logo, verified;
    };
    Screen(const ui::Fonts &fonts, manager::Store &store, const Pictures &pictures, gfx::ArtworkCache::Upload upload,
           gfx::ArtworkCache::Release release);

    void update(const InputFrame &input, float dt, ui::Feedback &feedback);
    void draw(gfx::DrawList &list, float time) const;

  private:
    enum class Page
    {
        profiles,
        profile,
        photos,
        phone,
        name,
        icons,
        saves,
        game,
        receiver,
        backups,
        restore,
        sets,
        trophies,
    };
    enum class Question
    {
        none,
        original,
        remove,
        copy,
        undo,
        restore,
        unlock,
    };

    const manager::User *user() const;
    const manager::User *user(int id) const;
    const manager::Photo *photo() const; // the one the controller is on
    const manager::Game *game() const;   // the open one
    int tiles() const;                       // on the saves' page: the open profile's games, then what the others can give it
    const manager::Game *tile(int i) const;
    bool coming(const manager::Game &g) const; // it is being copied from another profile
    std::string cover_path(const manager::Game &g) const;
    std::vector<const manager::User *> others() const; // who can receive its saves
    std::vector<manager::Game> given(int to) const; // the games to copy to that user
    std::vector<const manager::Backup *> backups() const; // this user's, and those of users that are gone
    const manager::Backup *backup() const; // the open one
    const manager::TrophySet *set() const;
    void go(Page page, int focus);
    void open(int user); // their page
    void press(const InputFrame &input, ui::Feedback &feedback);
    void answer(ui::Feedback &feedback);

    void face(gfx::DrawList &list, const manager::User &u, float cx, float cy, float size) const;
    float name(gfx::DrawList &list, const manager::User &u, bool icon, float x, float baseline, float size, bool middle = false) const;
    void draw_header(gfx::DrawList &list) const;
    void draw_profiles(gfx::DrawList &list, float time) const;
    void draw_profile(gfx::DrawList &list, const manager::User &u, float time) const;
    void draw_trophy_card(gfx::DrawList &list, float time) const;
    void card(gfx::DrawList &list, int index, const char *label, const std::string &value, bool can = true) const;
    void draw_photos(gfx::DrawList &list, const manager::User &u, float time) const;
    void draw_phone(gfx::DrawList &list) const;
    void draw_name(gfx::DrawList &list, const manager::User &u, float time) const;
    void draw_icons(gfx::DrawList &list, const manager::User &u) const;
    void draw_saves(gfx::DrawList &list, const manager::User &u, float time) const;
    void draw_game(gfx::DrawList &list, const manager::User &u, const manager::Game &g) const;
    void draw_receiver(gfx::DrawList &list, const manager::User &u) const;
    void draw_backups(gfx::DrawList &list, const manager::User &u) const;
    void draw_restore(gfx::DrawList &list, const manager::Backup &b) const;
    void draw_sets(gfx::DrawList &list, const manager::User &u) const;
    void grade(gfx::DrawList &list, int kind, float cx, float cy, float size, float alpha = 1.0f) const; // 1 platinum ... 4 bronze
    void draw_trophies(gfx::DrawList &list, const manager::TrophySet &s) const;
    void draw_set(gfx::DrawList &list, const manager::TrophySet &s) const; // beside the list: the game's picture, and how much of it is done
    bool picture(gfx::DrawList &list, const std::string &path, const gfx::Rect &box, float radius, float alpha = 1.0f) const; // false: not here (yet)
    void rows(gfx::DrawList &list, int count, float width, const std::function<void(int, const gfx::Rect &, bool)> &row) const;
    void words(gfx::DrawList &list, const gfx::Rect &row, bool on, float left, const std::string &main, const std::string &under, const std::string &right, const gfx::Color *tone = nullptr) const;
    void cover(gfx::DrawList &list, const manager::Game &g, const gfx::Rect &box) const;
    void draw_question(gfx::DrawList &list, const manager::User &u) const;
    void draw_notice(gfx::DrawList &list) const;
    void draw_hints(gfx::DrawList &list) const;

    const ui::Fonts &fonts_;
    manager::Store &store_;
    std::shared_ptr<const manager::View> view_;
    std::uint32_t logo_ = 0, verified_ = 0;
    gfx::ArtworkCache pictures_;
    ui::GridView grid_; // the photos, after "Enviar do celular"
    ui::GridView games_; // the open profile's saves
    ui::Keyboard keyboard_;
    std::string typed_;
    Page page_ = Page::profiles;
    int focus_ = 0; // what the controller is on, in the pages without a grid
    int who_ = 0;   // the open profile's id
    int asked_ = 0; // whose trophies were asked for, for their card
    Question question_ = Question::none;
    std::string about_; // the photo in question
    std::string game_;  // the open game's id
    bool game_ps4_ = false;
    int to_ = 0; // who receives its saves
    std::string coming_; // the game asked for from another profile, whose, and the notices there were then: the next one says how it went
    int coming_from_ = 0;
    unsigned coming_since_ = 0;
    bool all_ = false; // those of every game, not only of the open one
    std::string backup_, set_; // the open ones' ids
    int chosen_ = 0; // what a question is about: a game's place in the backup, or a trophy's id; -1: all
    float notice_left_ = 0.0f;
    unsigned notice_seen_ = 0;
};

} // namespace screen
