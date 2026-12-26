// Veyra Manager - what the app knows and asks for.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "manager/store.hpp"

#include "platform/ps5/system.hpp"
#include "themes/json.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace manager
{
namespace
{

constexpr int kPort = 8097;
constexpr std::size_t kMost = 8u << 20;
#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
constexpr const char *kGone = "O Veyra Manager parou de responder. Envie o VeyraManager.elf de novo.";

std::string about(int user, const Game &game)
{
    return "?usuario=" + std::to_string(user) + "&jogo=" + game.id + (game.ps4 ? "&tipo=ps4" : "&tipo=ps5");
}

std::string about(int user, const TrophySet &set)
{
    return "?usuario=" + std::to_string(user) + "&conjunto=" + set.id + (set.ps5 ? "&tipo=ps5" : "&tipo=ps4");
}

Game read_game(const themes::json::Value &g)
{
    Game game{std::string(g.text("id")), std::string(g.text("nome")), g.flag("ps4", false), g.flag("voltar", false),
              static_cast<int>(g.integer("partes", 0)), g.integer("kib", 0), g.integer("idade", 0), {}, {}, 0};
    if (const auto *others = g.get("em"))
        for (const auto &o : others->items)
            game.others.push_back(static_cast<int>(o.number));
    if (const auto *items = g.get("itens"))
        for (const auto &i : items->items)
            game.items.push_back(i.string);
    return game;
}

} // namespace

std::string cover_path(int user, const Game &game)
{
    return "/api/capa" + about(user, game);
}

std::string icon_path(int user, const TrophySet &set, int trophy)
{
    return "/api/trofeus/icone" + about(user, set) + "&trofeu=" + std::to_string(trophy);
}

std::string grade_path(int grade)
{
    return "/api/trofeus/tipo?trofeu=" + std::to_string(grade);
}

std::optional<Answer> ask(const char *method, const std::string &path)
{
    struct Socket
    {
        int fd;
        ~Socket()
        {
            if (fd >= 0)
                close(fd);
        }
    } const s{socket(AF_INET, SOCK_STREAM, 0)};
    timeval wait{path.starts_with("/api/saves/") || path.starts_with("/api/backup/") ? 1800 : path.starts_with("/api/trofeus") ? 120 : 20, 0}; // (a copy answers when it is done)
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(kPort);
    to.sin_addr.s_addr = htonl(0x7f000001);
    if (s.fd < 0)
        return std::nullopt;
    setsockopt(s.fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(s.fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    const std::string head = std::string(method) + " " + path + " HTTP/1.1\r\nHost: ps5\r\nX-Veyra: 1\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    if (connect(s.fd, reinterpret_cast<const sockaddr *>(&to), sizeof(to)) != 0 ||
        send(s.fd, head.data(), head.size(), kSendFlags) != static_cast<ssize_t>(head.size()))
        return std::nullopt;
    std::string raw, piece(16384, '\0');
    for (ssize_t n; (n = recv(s.fd, piece.data(), piece.size(), 0)) != 0;)
    {
        if (n < 0 || raw.size() > kMost)
            return std::nullopt;
        raw.append(piece.data(), static_cast<std::size_t>(n));
    }
    // "HTTP/1.1 200 ...", and the length the service always says
    const std::size_t end = raw.find("\r\n\r\n"), length = raw.find("\r\nContent-Length: ");
    if (raw.size() < 12 || !raw.starts_with("HTTP/1.1 ") || end == std::string::npos || length > end)
        return std::nullopt;
    std::size_t size = 0;
    for (std::size_t i = length + 18; raw[i] >= '0' && raw[i] <= '9' && size < kMost; ++i)
        size = size * 10 + static_cast<std::size_t>(raw[i] - '0');
    if (raw.size() - end - 4 != size)
        return std::nullopt;
    const int status = (raw[9] - '0') * 100 + (raw[10] - '0') * 10 + raw[11] - '0';
    return Answer{status, raw.substr(end + 4)};
}

bool Store::start()
{
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 512u << 10);
    pthread_t thread;
    const bool made = pthread_create(&thread, &attributes, run, this) == 0;
    if (made)
        pthread_detach(thread);
    pthread_attr_destroy(&attributes);
    return made;
}

std::shared_ptr<const View> Store::view() const
{
    std::lock_guard guard(lock_);
    return view_;
}

void Store::add(Job job)
{
    std::lock_guard guard(lock_);
    jobs_.push_back(std::move(job));
}

void Store::use(int user, const std::string &photo)
{
    add({{{"/api/usar?usuario=" + std::to_string(user) + "&foto=" + photo, ""}}, photo.empty() ? "A foto original voltou." : "Foto escolhida.", "", {}});
}

void Store::icon(int user, const std::string &which)
{
    add({{{"/api/icone?usuario=" + std::to_string(user) + "&icone=" + which, ""}}, "Ícone mudado.", "", {}});
}

void Store::rename(int user, const std::string &name)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string sent;
    for (const char c : name)
        (sent += '%') += {hex[static_cast<unsigned char>(c) >> 4], hex[static_cast<unsigned char>(c) & 15]};
    add({{{"/api/nome?usuario=" + std::to_string(user) + "&nome=" + sent, ""}}, "Nome mudado.", "", {}});
}

void Store::remove(const std::string &photo)
{
    add({{{"/api/apagar?foto=" + photo, ""}}, "Foto apagada.", "", {}});
}

void Store::saves(int user)
{
    add({{}, "", "", [this, user] { list(user); }});
}

void Store::copy(int from, const manager::User &to, const std::vector<Game> &games)
{
    Job job{{}, games.size() == 1 ? "Save copiado para " + to.name + "." : std::to_string(games.size()) + " jogos copiados para " + to.name + ".",
            "Copiando para " + to.name, [this] { list(view()->saves_of); }}; // (from the giver's page, or from the receiver's)
    for (const Game &g : games)
        job.steps.push_back({"/api/saves/copiar" + about(to.id, g) + "&de=" + std::to_string(from), games.size() == 1 ? "" : g.name});
    add(std::move(job));
}

void Store::undo(int user, const Game &game)
{
    add({{{"/api/saves/voltar" + about(user, game), ""}}, "O save de antes voltou.", "Voltando ao save de antes", [this, user] { list(user); }});
}

void Store::usb()
{
    add({{}, "", "", [this] { list_usb(); }});
}

void Store::watch(bool drive)
{
    watching_ = drive;
}

void Store::backup(int user, const std::vector<Game> &games, bool look)
{
    Job job{{{"/api/backup/novo?usuario=" + std::to_string(user) + (look ? "&perfil=1" : ""), ""}}, // (its answer says which backup the others go to)
            look ? "Backup pronto no USB." : "Save guardado no USB.", "Fazendo backup", [this] { list_usb(); }};
    for (const Game &g : games)
        job.steps.push_back({"/api/backup/guardar" + about(user, g), look ? g.name : ""});
    add(std::move(job));
}

void Store::restore(int user, const Backup &from, const std::vector<Game> &games, bool look)
{
    Job job{{}, "Backup restaurado.", "Restaurando", [this, user] { list(user); }};
    for (const Game &g : games)
        job.steps.push_back({"/api/backup/restaurar" + about(user, g) + "&backup=" + from.id, look || games.size() > 1 ? g.name : ""});
    if (look)
        job.steps.push_back({"/api/backup/perfil?usuario=" + std::to_string(user) + "&backup=" + from.id, "Foto, nome e ícone"});
    add(std::move(job));
}

void Store::sets(int user)
{
    add({{}, "", "", [this, user] { list_sets(user); }});
}

void Store::trophies(int user, const TrophySet &set)
{
    add({{}, "", "", [this, user, set] { list_trophies(user, set); }});
}

void Store::unlock(int user, const TrophySet &set, int trophy, const std::string &name)
{
    add({{{"/api/trofeus/liberar" + about(user, set) + "&trofeu=" + std::to_string(trophy), ""}},
         trophy < 0 ? "Todos os troféus de " + set.name + " foram desbloqueados." : "Troféu desbloqueado: " + name + ".", "Desbloqueando",
         [this, user, set] { list_trophies(user, set); }});
}

void Store::change(const std::function<void(View &)> &how)
{
    std::lock_guard guard(lock_);
    View next = *view_;
    how(next);
    view_ = std::make_shared<const View>(std::move(next));
}

std::vector<Game> Store::games(int user)
{
    const auto answer = ask("GET", "/api/saves?usuario=" + std::to_string(user));
    const auto root = answer && answer->status == 200 ? themes::json::parse(answer->body) : std::nullopt;
    std::vector<Game> games;
    if (const auto *all = root ? root->get("jogos") : nullptr)
        for (const auto &g : all->items)
            games.push_back(read_game(g));
    std::sort(games.begin(), games.end(), [](const Game &a, const Game &b) { return a.age < b.age; }); // the last played first
    return games;
}

void Store::list(int user)
{
    std::vector<Game> own = games(user), offers;
    for (const User &u : view()->users)
        if (u.id != user)
            for (Game &g : games(u.id))
                if (std::find(g.others.begin(), g.others.end(), user) == g.others.end())
                {
                    g.owner = u.id;
                    offers.push_back(std::move(g));
                }
    std::stable_sort(offers.begin(), offers.end(), [](const Game &a, const Game &b) { return a.ps4 != b.ps4 ? b.ps4 : a.age < b.age; }); // (PS4 ones can't come yet)
    change(
        [&](View &v)
        {
            v.saves_of = user;
            v.games = std::move(own);
            v.offers = std::move(offers);
        });
}

void Store::list_usb()
{
    const auto answer = ask("GET", "/api/backups");
    const auto root = answer && answer->status == 200 ? themes::json::parse(answer->body) : std::nullopt;
    std::vector<Backup> backups;
    if (const auto *all = root ? root->get("backups") : nullptr)
        for (const auto &b : all->items)
        {
            Backup backup{std::string(b.text("id")), std::string(b.text("nome")), static_cast<int>(b.integer("usuario", 0)), b.integer("idade", 0),
                          b.flag("perfil", false), {}};
            if (const auto *games = b.get("jogos"))
                for (const auto &g : games->items)
                    backup.games.push_back(read_game(g));
            std::sort(backup.games.begin(), backup.games.end(), [](const Game &a, const Game &b) { return a.name < b.name; });
            backups.push_back(std::move(backup));
        }
    change(
        [&](View &v)
        {
            v.usb_known = true;
            v.usb = root && root->flag("usb", false);
            v.usb_free = root ? root->integer("livre", 0) : 0;
            v.backups = std::move(backups);
        });
}

void Store::list_sets(int user)
{
    const auto answer = ask("GET", "/api/trofeus?usuario=" + std::to_string(user));
    const auto root = answer ? themes::json::parse(answer->body) : std::nullopt;
    const auto *all = root && answer->status == 200 ? root->get("conjuntos") : nullptr;
    std::vector<TrophySet> sets;
    if (all != nullptr)
        for (const auto &s : all->items)
            sets.push_back({std::string(s.text("id")), std::string(s.text("nome")), s.flag("ps5", false), static_cast<int>(s.integer("tem", 0)),
                            static_cast<int>(s.integer("total", 0))});
    change(
        [&](View &v)
        {
            v.sets_of = user;
            v.sets = std::move(sets);
            v.trophies_of = ""; // (it may have been another user's)
            v.trophies_why = all != nullptr ? "" : root ? root->text("erro") : kGone;
        });
}

void Store::list_trophies(int user, const TrophySet &set)
{
    const auto answer = ask("GET", "/api/trofeus/lista" + about(user, set));
    const auto root = answer ? themes::json::parse(answer->body) : std::nullopt;
    const auto *all = root && answer->status == 200 ? root->get("trofeus") : nullptr;
    std::vector<Trophy> trophies;
    int earned = 0;
    if (all != nullptr)
        for (const auto &t : all->items)
        {
            trophies.push_back({static_cast<int>(t.integer("id", 0)), static_cast<int>(t.integer("grau", 4)), std::string(t.text("nome")),
                                std::string(t.text("texto")), t.flag("tem", false), t.flag("oculto", false)});
            earned += trophies.back().earned ? 1 : 0;
        }
    change(
        [&](View &v)
        {
            v.trophies_of = set.id;
            v.trophies = std::move(trophies);
            v.trophies_why = all != nullptr ? "" : root ? root->text("erro") : kGone;
            for (TrophySet &s : v.sets)
                if (all != nullptr && v.sets_of == user && s.id == set.id && s.ps5 == set.ps5)
                {
                    s.earned = earned;
                    s.total = static_cast<int>(v.trophies.size());
                }
        });
}

void *Store::run(void *self)
{
    auto *store = static_cast<Store *>(self);
    for (unsigned idle = 0;;)
    {
        std::optional<Job> job;
        {
            std::lock_guard guard(store->lock_);
            if (!store->jobs_.empty())
            {
                job = std::move(store->jobs_.front());
                store->jobs_.erase(store->jobs_.begin());
            }
        }
        if (job)
        {
            store->work(*job);
            continue;
        }
        if (idle % 40 == 0 && store->watching_ && !store->view()->usb)
            store->list_usb();
        if (idle++ % 20 == 0) // once a second
            store->refresh();
        hui::sys::sleep_us(50000);
    }
}

void Store::work(const Job &job)
{
    if (job.steps.empty())
        return job.then();
    std::string backup, text, first; // first: what went wrong first
    std::size_t bad = 0, games = 0, at = 0;
    bool stopped = false;
    for (const Step &step : job.steps)
        games += step.what.empty() ? 0 : 1;
    for (std::size_t i = 0; i < job.steps.size() && !stopped; ++i)
    {
        const Step &step = job.steps[i];
        at += step.what.empty() ? 0 : 1;
        if (!job.busy.empty())
            change(
                [&](View &v)
                {
                    v.busy = job.busy + (step.what.empty() ? "" : ": " + step.what + ", " + std::to_string(at) + " de " + std::to_string(games)) +
                             "… Não feche o app nem desligue o PS5.";
                });
        const auto answer = ask("POST", step.path + (backup.empty() ? "" : "&backup=" + backup));
        const auto said = answer ? themes::json::parse(answer->body) : std::nullopt;
        if (answer && answer->status == 200)
        {
            if (said && !said->text("id").empty())
                backup = said->text("id");
            if (said && !said->text("aviso").empty())
                text = said->text("aviso");
            continue;
        }
        std::string why(said ? said->text("erro") : std::string_view());
        if (why.empty())
            why = kGone;
        stopped = !answer || step.what.empty(); // (the rest can't work either)
        if (stopped)
            first = why;
        else if (bad++ == 0)
            first = step.what + ": " + why;
    }
    if (stopped)
        text = first;
    else if (bad > 0)
        text = std::to_string(games - bad) + " de " + std::to_string(games) + " deram certo. " + first +
               (bad > 1 ? " Mais " + std::to_string(bad - 1) + (bad == 2 ? " também não deu." : " também não deram.") : "");
    else if (text.empty())
        text = job.done;
    if (job.then)
        job.then();
    refresh(std::move(text), stopped || bad > 0);
}

void Store::refresh(std::string notice, bool trouble)
{
    View next = *view(); // (only this thread changes it)
    next.loading = next.service = false;
    next.state = 0;
    next.text = next.address = next.busy = "";
    next.users.clear();
    next.photos.clear();
    const auto answer = ask("GET", "/api/estado");
    const auto root = answer && answer->status == 200 ? themes::json::parse(answer->body) : std::nullopt;
    const auto *users = root ? root->get("usuarios") : nullptr, *photos = root ? root->get("fotos") : nullptr;
    if (users != nullptr && photos != nullptr)
    {
        next.service = true;
        next.state = static_cast<int>(root->integer("estado", 0));
        next.text = root->text("texto");
        next.address = root->text("endereco");
        for (const auto &u : users->items)
            next.users.push_back({static_cast<int>(u.integer("id", 0)), std::string(u.text("nome")), std::string(u.text("foto")), std::string(u.text("antes")),
                                  u.flag("icone", false)});
        for (const auto &p : photos->items)
            next.photos.push_back({std::string(p.text("id")), static_cast<int>(p.integer("quadros", 1))});
    }
    if (!notice.empty())
    {
        ++next.notices;
        next.notice = std::move(notice);
        next.trouble = trouble;
    }
    std::lock_guard guard(lock_);
    view_ = std::make_shared<const View>(std::move(next));
}

} // namespace manager
