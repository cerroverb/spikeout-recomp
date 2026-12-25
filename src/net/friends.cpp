#include "net/friends.hpp"

#include "net/random.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <system_error>
#include <utility>

namespace net {

namespace {

using Clock = std::chrono::steady_clock;
using Seconds = std::chrono::duration<double>;

constexpr int kPoll = 100;         // ms: how late a message sent or come may be (no game waits for one)
constexpr double kQuiet = 75;      // s with nothing heard, pings (30 s) included: the connection is dead
constexpr double kFirst = 25;      // s for the connection and the first answer
constexpr double kAnswer = 20;     // s for any other answer
constexpr double kSteady = 60;     // s connected before the waits between tries start from the shortest again
constexpr double kLongest = 900;   // s between tries at most
constexpr double kHurry = 10;      // s between tries asked for by the player
constexpr std::size_t kMost = 1000; // (friends or requests taken in: the lobby's own limits are far below)

std::string friends_url(std::string url) {
    if (url.empty()) {
        const char* test = std::getenv("SPIKEOUT_TEST_LOBBY");
        url = test && *test ? test : kLobbyUrl;
    }
    if (const std::string end = "/lobby"; url.ends_with(end)) url.replace(url.size() - end.size(), end.size(), "/friends");
    return url;
}

std::filesystem::path path_of(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

template <class List>
auto by_id(List& list, const std::string& id) {
    return std::find_if(list.begin(), list.end(), [&](const auto& x) { return x.id == id; });
}
template <class List>
bool drop(List& list, const std::string& id) {
    const auto it = by_id(list, id);
    if (it == list.end()) return false;
    list.erase(it);
    return true;
}

int whole(const Json& j, int from, int to) { return static_cast<int>(std::clamp(j.as_number(from), static_cast<double>(from), static_cast<double>(to))); }
bool has(const Json& j) { return j.kind() != Json::Kind::Null; }
Clock::time_point before(Clock::time_point now, const Json& ago) {
    return now - std::chrono::seconds(whole(ago, 0, 1'000'000'000));
}

FriendsList::Request request_of(const Json& j, Clock::time_point now) {
    return {j["id"].as_string(), j["name"].as_string(), whole(j["pic"], 0, 255), before(now, j["ago"])};
}
void put(std::vector<FriendsList::Request>& list, FriendsList::Request r) { // (the newest first, as the lobby lists them)
    if (r.id.empty()) return;
    drop(list, r.id);
    if (list.size() < kMost) list.insert(list.begin(), std::move(r));
}
// Only what a message holds is changed.
void take(FriendsList::Friend& f, const Json& j, Clock::time_point now) {
    if (has(j["name"])) f.name = j["name"].as_string();
    if (has(j["nick"])) f.nick = j["nick"].as_string();
    if (has(j["tail"])) f.tail = j["tail"].as_string();
    if (has(j["country"])) f.country = j["country"].as_string();
    if (has(j["pic"])) f.pic = whole(j["pic"], 0, 255);
    if (has(j["kind"])) f.kind = j["kind"].as_string();
    if (has(j["stage"])) f.stage = whole(j["stage"], 0, 15);
    if (has(j["join"])) f.join = j["join"].as_bool();
    if (has(j["online"])) f.online = j["online"].as_bool();
    if (has(j["ago"])) f.seen_known = j["ago"].as_number(-1) >= 0, f.seen = before(now, j["ago"]);
}
FriendsList::Me me_of(const Json& j) {
    FriendsList::Me me;
    me.id = j["id"].as_string(), me.name = j["name"].as_string(), me.code = j["code"].as_string(), me.country = j["country"].as_string();
    me.pic = whole(j["pic"], 0, 255), me.devices = whole(j["devices"], 0, 1000);
    me.show_country = j["show_country"].as_bool(), me.online = j["online"].as_bool(), me.join = j["join"].as_bool();
    me.recovery = j["recovery"].as_bool(), me.discord = j["discord"].as_bool(), me.renamed = j["renamed"].as_bool();
    return me;
}

} // namespace

// ---- What the lobby has said so far ----

bool FriendsList::apply(const Json& m, Clock::time_point now, std::vector<Notice>& notices) {
    const std::string& t = m["t"].as_string();
    const std::string& id = m["id"].as_string();
    if (t == "state") {
        me = me_of(m["me"]);
        friends.clear(), requests.clear(), sent.clear();
        for (const Json& j : m["friends"].items()) {
            if (friends.size() >= kMost || j["id"].as_string().empty()) continue;
            Friend f;
            f.id = j["id"].as_string();
            take(f, j, now);
            if (j["fresh"].as_bool()) notices.push_back({Notice::Kind::new_friend, f.id, f.name}); // (accepted while away)
            friends.push_back(std::move(f));
        }
        for (const auto& [name, list] : {std::pair{"requests", &requests}, std::pair{"sent", &sent}})
            for (const Json& j : m[name].items())
                if (list->size() < kMost && !j["id"].as_string().empty()) list->push_back(request_of(j, now));
        return true;
    }
    if (t == "me") return me = me_of(m["me"]), true;
    if (id.empty()) return false;
    if (t == "friend") {
        auto it = by_id(friends, id);
        if (it == friends.end()) {
            if (!has(m["since"]) || friends.size() >= kMost) return false; // (of someone removed a moment ago)
            // (told only of a request of our own accepted: accepting one, the player knows)
            if (by_id(sent, id) != sent.end()) notices.push_back({Notice::Kind::new_friend, id, m["name"].as_string()});
            drop(requests, id), drop(sent, id);
            friends.emplace_back().id = id;
            it = std::prev(friends.end());
        }
        take(*it, m, now);
        return true;
    }
    if (t == "unfriend") return drop(friends, id);
    if (t == "request") {
        if (by_id(requests, id) == requests.end()) notices.push_back({Notice::Kind::request, id, m["name"].as_string()});
        return put(requests, request_of(m, now)), true;
    }
    if (t == "sent") return put(sent, request_of(m, now)), true;
    if (t == "norequest") return drop(requests, id);
    if (t == "nosent") return drop(sent, id);
    return false;
}

// ---- The key file ----

FriendsClient::Key FriendsClient::read_key() const {
    Key k;
    bool other = false;
    {
        std::ifstream in(path_of(options_.key_file), std::ios::binary);
        std::string mark;
        if (!in) return k;
        in >> mark >> k.hex >> k.pending;
        other = mark != "spikeout-account-1" || k.hex.size() != 64 || k.hex.find_first_not_of("0123456789abcdef") != std::string::npos ||
                (!k.pending.empty() && k.pending != "create" && k.pending != "enter");
    }
    if (!other) return k;
    std::error_code ignored; // (damaged: set aside, never written over)
    std::filesystem::rename(path_of(options_.key_file), path_of(options_.key_file + ".old"), ignored);
    return {};
}

// Whole or not at all: written beside it and renamed.
bool FriendsClient::write_key(const Key& k) {
    const auto path = path_of(options_.key_file), part = path_of(options_.key_file + ".part");
    std::error_code e;
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        std::filesystem::permissions(part, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, e); // (nobody else's to read)
        out << "spikeout-account-1 " << k.hex << " " << k.pending << "\n";
        if (!out.flush()) return false;
    }
    std::filesystem::rename(part, path, e);
    return !e;
}

void FriendsClient::drop_key(bool keep) {
    std::error_code ignored;
    if (keep) std::filesystem::rename(path_of(options_.key_file), path_of(options_.key_file + ".old"), ignored);
    else std::filesystem::remove(path_of(options_.key_file), ignored);
    key_ = {};
}

// A new key, kept before it is used: an account made whose answer is lost is found again by it.
bool FriendsClient::new_key(const std::string& pending) {
    uint8_t bytes[32];
    Key k{"", pending};
    if (!random_bytes(bytes, sizeof bytes)) return false;
    for (const uint8_t b : bytes) k.hex += "0123456789abcdef"[b >> 4], k.hex += "0123456789abcdef"[b & 15];
    if (!write_key(k)) return false;
    key_ = std::move(k);
    return true;
}

// The accounts logged out here: a line each, "KEY ID PICTURE NAME" (the name last: it may have spaces).
void FriendsClient::read_saved() {
    std::ifstream in(path_of(options_.key_file + ".saved"), std::ios::binary);
    std::string line;
    if (!std::getline(in, line) || line != "spikeout-saved-1") return;
    while (saved_.size() < 20 && std::getline(in, line)) {
        std::istringstream words(line);
        Kept k;
        if (!(words >> k.hex >> k.who.id >> k.who.pic) || k.hex.size() != 64) continue;
        std::getline(words >> std::ws, k.who.name);
        saved_.push_back(std::move(k));
    }
    for (const Kept& k : saved_) view_.saved.push_back(k.who);
}

bool FriendsClient::write_saved(const std::vector<Kept>& all) {
    const auto path = path_of(options_.key_file + ".saved"), part = path_of(options_.key_file + ".saved.part");
    std::error_code e;
    if (all.empty()) {
        std::filesystem::remove(path, e);
    } else {
        {
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            std::filesystem::permissions(part, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, e);
            out << "spikeout-saved-1\n";
            for (const Kept& k : all) out << k.hex << " " << k.who.id << " " << k.who.pic << " " << k.who.name << "\n";
            if (!out.flush()) return false;
        }
        std::filesystem::rename(part, path, e);
    }
    if (e) return false;
    saved_ = all;
    view_.saved.clear();
    for (const Kept& k : saved_) view_.saved.push_back(k.who);
    return true;
}

// ---- Asked by the game ----

FriendsClient::FriendsClient(Options options) : options_(std::move(options)) {
    key_ = read_key();
    read_saved();
    if (!key_.hex.empty()) view_.state = State::connecting;
    thread_ = std::thread([this] { run(); });
}

FriendsClient::~FriendsClient() {
    {
        std::lock_guard guard(lock_);
        stop_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

FriendsClient::View FriendsClient::view() const {
    std::lock_guard guard(lock_);
    View v = view_;
    v.version = version_;
    return v;
}

std::optional<FriendsClient::Answer> FriendsClient::next_answer() {
    std::lock_guard guard(lock_);
    if (answers_.empty()) return std::nullopt;
    Answer a = std::move(answers_.front());
    answers_.pop_front();
    return a;
}

std::optional<FriendsList::Notice> FriendsClient::next_notice() {
    std::lock_guard guard(lock_);
    if (notices_.empty()) return std::nullopt;
    FriendsList::Notice n = std::move(notices_.front());
    notices_.pop_front();
    return n;
}

void FriendsClient::create(const std::string& name, int pic) {
    std::lock_guard guard(lock_);
    if (entry_ || view_.state != State::no_account) return answer({.to = "create", .why = "have"});
    entry_ = Entry{"create", name, "", pic};
    wake_.notify_all();
}

void FriendsClient::enter(const std::string& recovery_code) {
    std::lock_guard guard(lock_);
    if (entry_ || view_.state != State::no_account) return answer({.to = "enter", .why = "have"});
    entry_ = Entry{"enter", "", recovery_code, 0};
    wake_.notify_all();
}

void FriendsClient::leave() {
    std::lock_guard guard(lock_);
    const auto& me = view_.list.me;
    if (view_.state == State::no_account || key_.hex.empty() || !view_.known) return answer({.to = "leave", .why = "connection"}); // (whose it is isn't known)
    std::vector<Kept> all{{key_.hex, {me.id, me.name, me.pic}}};
    for (const Kept& k : saved_)
        if (k.who.id != me.id) all.push_back(k);
    if (!write_saved(all)) return answer({.to = "leave", .why = "file"});
    give_up_asked();
    link_.reset(); // (its connection sees it is no longer the one, and ends)
    log_out("", false);
    answer({.to = "leave"});
    wake_.notify_all();
}

void FriendsClient::back(const std::string& id) {
    std::lock_guard guard(lock_);
    if (entry_ || view_.state != State::no_account) return answer({.to = "back", .why = "have"});
    std::vector<Kept> rest;
    Key k;
    for (const Kept& s : saved_)
        if (s.who.id == id && k.hex.empty()) k.hex = s.hex;
        else rest.push_back(s);
    if (k.hex.empty()) return answer({.to = "back", .why = "who"});
    if (!write_key(k)) return answer({.to = "back", .why = "file"}); // (the key file first: never in neither)
    key_ = std::move(k);
    write_saved(rest);
    view_.logged_out.clear();
    changed(State::connecting);
    answer({.to = "back"});
    wake_.notify_all();
}

void FriendsClient::try_now() {
    std::lock_guard guard(lock_);
    if (view_.state == State::waiting) hurry_ = true, wake_.notify_all();
}

void FriendsClient::act(const std::string& what, Json m) {
    std::lock_guard guard(lock_);
    if (view_.state != State::online || !link_) return answer({.to = what, .why = "connection"});
    m.set("t", what);
    asked_.push_back({what, Clock::now()});
    link_->send(m);
}

void FriendsClient::act(const std::string& what, const std::string& field, const std::string& value) {
    Json m = Json::object();
    m.set(field, value);
    act(what, std::move(m));
}

void FriendsClient::nick(const std::string& id, const std::string& name) {
    Json m = Json::object();
    m.set("id", id), m.set("nick", name);
    act("nick", std::move(m));
}

void FriendsClient::report(const std::string& id, int why, bool block) {
    Json m = Json::object();
    m.set("id", id), m.set("why", why), m.set("block", block);
    act("report", std::move(m));
}

void FriendsClient::doing(const std::string& kind, int stage) {
    std::lock_guard guard(lock_);
    if (kind == kind_ && stage == stage_) return;
    kind_ = kind, stage_ = stage;
    if (view_.state == State::online && link_) send_doing();
}

void FriendsClient::send_doing() {
    Json m = Json::object();
    m.set("t", "doing"), m.set("kind", kind_), m.set("stage", stage_);
    link_->send(m);
}

// ---- The connection's thread ----

void FriendsClient::answer(Answer a) {
    answers_.push_back(std::move(a));
    ++version_;
}

void FriendsClient::changed(State s) {
    view_.state = s;
    ++version_;
}

void FriendsClient::give_up_asked() {
    for (Asked& a : asked_) answer({.to = std::move(a.to), .why = "connection"});
    asked_.clear();
}

void FriendsClient::log_out(const std::string& why, bool keep) {
    drop_key(keep);
    view_.list = {}, view_.known = false, view_.logged_out = why;
    notices_.clear();
    changed(State::no_account);
}

Seconds FriendsClient::pause(double from, double to) {
    static thread_local std::mt19937 rng(std::random_device{}());
    return Seconds(std::uniform_real_distribution<double>(from, to)(rng) * options_.wait_scale);
}

void FriendsClient::run() {
    if (!available()) return;
    for (;;) {
        {
            std::unique_lock guard(lock_);
            // (no_account with a key: made, its answer lost; asked again with the next create or enter, or the next start)
            wake_.wait(guard, [&] { return stop_ || entry_ || view_.state != State::no_account; });
            if (stop_) return;
        }
        const auto started = Clock::now();
        const Seconds wait = connection();
        std::unique_lock guard(lock_);
        const auto until = Clock::now() + std::chrono::duration_cast<Clock::duration>(wait);
        const auto soonest = started + std::chrono::duration_cast<Clock::duration>(Seconds(kHurry * options_.wait_scale));
        while (!stop_ && view_.state != State::no_account && Clock::now() < until && !(hurry_ && Clock::now() >= soonest))
            wake_.wait_until(guard, hurry_ ? std::min(until, soonest) : until);
        hurry_ = false;
        if (stop_) return;
    }
}

Seconds FriendsClient::connection() {
    const auto link = std::make_shared<LobbyClient>();
    Json first = Json::object();
    {
        std::lock_guard guard(lock_);
        first.set("t", entry_ ? entry_->kind : "login");
        if (entry_) {
            // (a key whose account may be made, the answer lost, asked with again: "have" says it was)
            made_before_ = false;
            if (key_.hex.empty() && !new_key(entry_->kind)) return answer({.to = entry_->kind, .why = "file"}), entry_.reset(), Seconds(0);
            if (entry_->kind == "create") first.set("name", entry_->name), first.set("pic", entry_->pic);
            else first.set("code", entry_->code);
        } else changed(State::connecting);
        first.set("key", key_.hex);
        link_ = link;
    }
    link->open(friends_url(options_.url), first.dump(), kPoll);

    const auto started = Clock::now();
    std::optional<Clock::time_point> online;
    for (;;) {
        if (const auto m = link->next(kPoll)) {
            if (!message(*m, link)) break;
        } else if (link->failed()) break;
        std::lock_guard guard(lock_);
        const auto now = Clock::now();
        if (stop_ || link_ != link) break;
        if (view_.state == State::online && !online) online = now;
        if (!online ? now - started > Seconds(kFirst) : !link->heard_since(now - std::chrono::duration_cast<Clock::duration>(Seconds(kQuiet)))) break;
        if (!asked_.empty() && now - asked_.front().at > Seconds(kAnswer)) break;
    }

    std::lock_guard guard(lock_);
    if (link_ != link) return Seconds(0); // (logged out meanwhile: what is asked now is the next connection's)
    link_.reset();
    give_up_asked();
    if (entry_) { // (not connected, or cut before the answer: the key kept, see run)
        const auto refused = link->refused();
        answer({.to = entry_->kind, .why = refused.said == "off" ? "off" : refused.said == "rest" ? "rest" : "connection", .wait = refused.retry_after});
        entry_.reset();
        return Seconds(0);
    }
    if (view_.state == State::no_account || stop_) return Seconds(0);

    // The next try: when the lobby says, else after a wait longer each time. Never all players at one moment.
    const auto refused = link->refused();
    if (refused.said == "rest" || refused.said == "off") {
        view_.again = Clock::now() + std::chrono::seconds(std::clamp(refused.retry_after, 60, 86400));
        changed(refused.said == "rest" ? State::resting : State::turned_off);
    }
    if (view_.state == State::resting || view_.state == State::turned_off) {
        failures_ = 0;
        return Seconds(view_.again - Clock::now()) * options_.wait_scale + pause(0, 600);
    }
    if (online && Clock::now() - *online > Seconds(kSteady)) failures_ = 0;
    const double longer = static_cast<double>(1 << std::min(failures_++, 6));
    Seconds wait = pause(std::min(5 * longer, kLongest / 2), std::min(60 * longer, kLongest));
    if (refused.retry_after > 0) wait += Seconds(std::min(refused.retry_after, 86400)) * options_.wait_scale; // (too many from this address)
    view_.again = Clock::now() + std::chrono::duration_cast<Clock::duration>(wait);
    changed(State::waiting);
    return wait;
}

// One message. False: this connection is over.
bool FriendsClient::message(const Json& m, const std::shared_ptr<LobbyClient>& link) {
    std::lock_guard guard(lock_);
    if (link_ != link) return false;
    const auto now = Clock::now();
    const std::string& t = m["t"].as_string();
    const std::string& why = m["why"].as_string();

    if (t == "rest" || t == "off") {
        // (the lobby's midnight by this computer's clock, which may be wrong: the next try is told how long)
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::system_clock::now().time_since_epoch()).count();
        view_.again = now + std::chrono::seconds(t == "off" ? 3600 : static_cast<int>(std::clamp((m["until"].as_number(0) - ms) / 1000, 60.0, 86400.0)));
        if (view_.state != State::no_account) changed(t == "off" ? State::turned_off : State::resting);
        return false;
    }
    if (t == "out") return log_out(why.empty() ? "others" : why, true), false;

    if (view_.state != State::online) { // getting in
        if (t == "state") {
            key_.pending.clear();
            write_key(key_); // (a failure: still marked, and the next start finds the account all the same)
            std::vector<FriendsList::Notice> notices;
            view_.list.apply(m, now, notices);
            notices_.insert(notices_.end(), notices.begin(), notices.end());
            view_.known = true, view_.logged_out.clear();
            if (std::vector<Kept> rest = saved_; std::erase_if(rest, [&](const Kept& k) { return k.who.id == view_.list.me.id; })) write_saved(rest); // (in again another way)
            if (entry_) {
                if (entry_->kind == "create" && made_before_) { // (with the name and picture chosen this time)
                    Json set = Json::object();
                    set.set("t", "set"), set.set("name", entry_->name), set.set("pic", entry_->pic);
                    link_->send(set);
                }
                answer({.to = entry_->kind});
                entry_.reset();
            }
            changed(State::online);
            if (!kind_.empty()) send_doing();
            return true;
        }
        if (t != "error") return true;
        if (!entry_) {
            if (why != "key") return false; // (tried again later)
            const bool never_made = !key_.pending.empty();
            return log_out(never_made ? "" : "key", !never_made), false;
        }
        if (why == "have") { // this key has an account: made, or entered, by a try whose answer was lost
            Json again = Json::object();
            if (made_before_ = key_.pending == entry_->kind; made_before_) again.set("t", "login");
            else {
                key_ = {};
                if (!new_key(entry_->kind)) return answer({.to = entry_->kind, .why = "file"}), entry_.reset(), false;
                again.set("t", entry_->kind), again.set("name", entry_->name), again.set("pic", entry_->pic), again.set("code", entry_->code);
            }
            again.set("key", key_.hex);
            return link_->send(again), true;
        }
        if (why != "fault" && why != "message") drop_key(false); // (nothing was made with it)
        answer({.to = entry_->kind, .why = why, .wait = whole(m["wait"], 0, 1'000'000)});
        entry_.reset();
        return false;
    }

    const bool own = t == "found" || t == "recovery" || t == "blocked";
    if (own || t == "ok" || t == "error") {
        const std::string to = t == "found" ? "find" : own ? t : m["to"].as_string();
        const auto a = std::find_if(asked_.begin(), asked_.end(), [&](const Asked& x) { return to.empty() || x.to == to; });
        if (a == asked_.end()) return why != "login"; // ("doing", which nobody waits for)
        Answer done{.to = a->to, .why = t == "error" ? why : "", .wait = whole(m["wait"], 0, 1'000'000)};
        done.code = m["code"].as_string(), done.name = m["name"].as_string(), done.pic = whole(m["pic"], 0, 255);
        for (const Json& p : m["players"].items())
            if (done.players.size() < kMost) done.players.push_back(request_of(p, now));
        asked_.erase(a);
        const bool gone = t == "ok" && (to == "forget" || to == "delete");
        answer(std::move(done));
        if (gone) return log_out("", false), false;
        return why != "login";
    }

    std::vector<FriendsList::Notice> notices;
    if (view_.list.apply(m, now, notices)) ++version_;
    notices_.insert(notices_.end(), notices.begin(), notices.end());
    return true;
}

} // namespace net
