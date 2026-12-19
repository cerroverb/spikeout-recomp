// Back to the room after losing it (tools/room_return.hpp): the lobby asked, the room joined again, or listed as ours.
// Shared by the window and gamerun.
#pragma once

#include "net/lobby.hpp"
#include "net/session.hpp"
#include "netplay.hpp"
#include "room_return.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace tools {

// The lobby, asked over a connection of its own.
struct RoomAsker {
    uint64_t build = 0, session = 0;
    std::string name, code, url;
    std::unique_ptr<net::LobbyClient> lobby; // (the last ask's: for the join, or to list the room on)
    bool relay = false;
    std::string country;

    // (an answer waited for in short steps: a player going on alone isn't held by it)
    std::optional<net::Json> answer(const std::string& type, int ms, const RoomReturn::Stop& stop) {
        const auto until = RoomReturn::Clock::now() + std::chrono::milliseconds(ms);
        while (!stop && RoomReturn::Clock::now() < until && !lobby->failed())
            if (auto m = lobby->wait_for(type, 100)) return m;
        return std::nullopt;
    }
    RoomReturn::Ask operator()(const RoomReturn::Stop& stop) {
        using Ask = RoomReturn::Ask;
        lobby = std::make_unique<net::LobbyClient>();
        lobby->connect(hex64(build), name, url);
        const auto welcome = answer("welcome", 10000, stop);
        if (!welcome || (*welcome)["t"].as_string() != "welcome") return Ask::no_lobby;
        relay = (*welcome)["turn"].as_bool(), country = (*welcome)["country"].as_string();
        // (a join with no addresses: only whether the room is there and whose it is; the host hears of nobody)
        net::Json m = net::Json::object();
        m.set("t", "join"), m.set("code", code), m.set("port", 0), m.set("candidates", net::Json::array());
        lobby->send(m);
        const auto room = answer("joining", 10000, stop);
        if (!room) return Ask::no_lobby;
        if ((*room)["t"].as_string() != "joining")
            return (*room)["why"].as_string().find("full") != std::string::npos ? Ask::full : Ask::gone;
        // (the code another game's since: ours is gone)
        return std::strtoull((*room)["session"].as_string().c_str(), nullptr, 16) == session ? Ask::here : Ask::gone;
    }
};

// Into the room found, with a session of its own (made, its cabinet set): until its game has come and can start.
// `started`: a look whether it has (NetPlay::wait_start(0)).
inline RoomReturn::Join join_again(RoomAsker& asker, net::Session& session, const std::function<bool()>& started,
                                   const RoomReturn::Stop& stop, const std::function<void(RoomReturn::Now)>& tell) {
    using Join = RoomReturn::Join;
    using Clock = RoomReturn::Clock;
    session.set_country(asker.country);
    if (!session.listen()) return Join::failed;
    find_addresses(*asker.lobby, session, asker.relay, {});
    if (stop) return Join::failed;
    std::string error;
    if (!lobby_join(*asker.lobby, session, asker.build, asker.code, asker.name, error))
        return error.find("full") != std::string::npos ? Join::full : Join::failed;
    const auto asked = Clock::now();
    auto moved = asked; // (since the game's bytes last came)
    std::size_t had = 0;
    for (; !stop; std::this_thread::sleep_for(std::chrono::milliseconds(20))) {
        const auto now = Clock::now();
        if (started()) return Join::in;
        if (const std::string why = session.refused(); !why.empty()) return why.find("full") != std::string::npos ? Join::full : Join::unanswered;
        if (session.room_closed()) return Join::failed;
        if (!session.greeted()) {
            if (now - asked > std::chrono::seconds(10)) return Join::unanswered;
            if (now - asked > std::chrono::seconds(3)) tell(RoomReturn::Now::not_answering);
            moved = now;
            continue;
        }
        tell(RoomReturn::Now::found);
        if (const std::size_t bytes = session.join_progress().bytes; bytes != had) had = bytes, moved = now;
        if (now - moved > std::chrono::seconds(20)) return Join::failed; // (let in, then nothing: asked again)
    }
    return Join::failed;
}

// The room listed under its code by the machine that hosts it now; a lobby connection gone dead since the join (nothing
// said so, and the room was then on no list: issue 52) made again first.
inline std::optional<std::string> list_again(std::unique_ptr<net::LobbyClient>& lobby, net::Session& session, uint64_t build,
                                             const std::string& name, const std::string& url, uint8_t seats, bool listed,
                                             const std::string& code) {
    if (!lobby->failed())
        if (auto again = lobby_offer(*lobby, session, name, seats, listed, code)) return again;
    std::printf("net: the lobby's connection is gone: another made\n");
    lobby = std::make_unique<net::LobbyClient>();
    if (!lobby_hello(*lobby, build, name, url)) return std::nullopt;
    return lobby_offer(*lobby, session, name, seats, listed, code);
}

} // namespace tools
