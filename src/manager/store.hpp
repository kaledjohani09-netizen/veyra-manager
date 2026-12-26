// Veyra Manager - what the app knows and asks for: all of it from the service (servico/servico.c) on this console.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace manager
{

struct User
{
    int id = 0;
    std::string name, photo; // photo: "" for the console's own
    std::string before;      // the name before it was changed here, or ""
    bool icon = false;       // after the name
};

struct Photo
{
    std::string id;
    int frames = 1;
};

struct Game // that a user has saves of
{
    std::string id, name;
    bool ps4 = false, undo = false; // undo: what was there before the last copy is kept
    int parts = 0;
    long long kib = 0, age = 0; // age: seconds since the last save
    std::vector<int> others;    // who else has saves of it
    std::vector<std::string> items;
    int owner = 0; // in `offers`: whose it is
};

struct Backup // on the USB drive
{
    std::string id, owner; // the name they had
    int user = 0;
    long long age = 0;
    bool look = false; // the photo, the name and the icon too
    std::vector<Game> games;
};

struct TrophySet // a game's
{
    std::string id, name;
    bool ps5 = false;
    int earned = 0, total = 0;
};

struct Trophy
{
    int id = 0, grade = 4; // 1 platinum, 2 gold, 3 silver, 4 bronze
    std::string name, about;
    bool earned = false, hidden = false; // hidden: the console doesn't say what it is until it is earned
};

std::string icon_path(int user, const TrophySet &set, int trophy); // its picture, or the game's (-1), for ask()
std::string grade_path(int grade); // the console's own picture of a kind of trophy
std::string cover_path(int user, const Game &game); // the game's picture, else one of that user's saves of it

struct View
{
    bool loading = true, service = false; // it answers
    int state = 0;                        // of the module in the home screen: 0 not yet, 1 on, 2 can't
    std::string text, address;
    std::vector<User> users;
    std::vector<Photo> photos; // newest first
    int saves_of = 0;          // whose `games` are: 0 while none was asked for
    std::vector<Game> games;
    std::vector<Game> offers;            // what the other users have saves of and this one has not
    bool usb_known = false, usb = false; // a drive is connected
    long long usb_free = 0;              // KiB
    std::vector<Backup> backups;         // newest first
    int sets_of = 0;                     // as saves_of
    std::vector<TrophySet> sets;
    std::string trophies_of; // a set's id
    std::vector<Trophy> trophies;
    std::string trophies_why;  // there is no list
    std::string busy;          // what is being done, when it takes long
    std::string notice;
    bool trouble = false;
    unsigned notices = 0;
};

struct Answer
{
    int status = 0;
    std::string body;
};

// One exchange with the service. Empty when it doesn't answer, or when the answer is cut short.
std::optional<Answer> ask(const char *method, const std::string &path);

class Store
{
  public:
    Store() : view_(std::make_shared<const View>()) {}
    bool start(); // the thread that does the work: asks for the state every second, and does what is asked
    std::shared_ptr<const View> view() const;
    void use(int user, const std::string &photo);  // "" goes back to the original
    void icon(int user, const std::string &which); // "" or "verificado"
    void rename(int user, const std::string &name);
    void remove(const std::string &photo);
    void saves(int user);
    void copy(int from, const manager::User &to, const std::vector<Game> &games);
    void undo(int user, const Game &game);
    void usb();             // asks what is on the drive
    void watch(bool drive); // for one, while there is none
    void backup(int user, const std::vector<Game> &games, bool look);
    void restore(int user, const Backup &from, const std::vector<Game> &games, bool look);
    void sets(int user);
    void trophies(int user, const TrophySet &set);
    void unlock(int user, const TrophySet &set, int trophy, const std::string &name); // -1: all of them

  private:
    struct Step
    {
        std::string path, what; // what: the game it is about. The other steps are done even when it fails
    };
    struct Job
    {
        std::vector<Step> steps;
        std::string done;       // what is said when it worked, if the service doesn't say
        std::string busy;       // what is said meanwhile
        std::function<void()> then; // what to ask for after it
    };
    static void *run(void *self);
    void add(Job job);
    void work(const Job &job);
    void change(const std::function<void(View &)> &how);
    std::vector<Game> games(int user);
    void list(int user);
    void list_usb();
    void list_sets(int user);
    void list_trophies(int user, const TrophySet &set);
    void refresh(std::string notice = {}, bool trouble = false);

    mutable std::mutex lock_;
    std::vector<Job> jobs_;
    std::atomic<bool> watching_ = false;
    std::shared_ptr<const View> view_;
};

} // namespace manager
