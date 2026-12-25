// The way back from the player's browser after a login on a web page: a small web server on this computer only
// (127.0.0.1, any free port), open only while a login is on its way. The browser is sent to
// http://127.0.0.1:<port>/<path>?name=value..., is shown a page saying to go back to the game, and what it brought is
// told here. Anything else asked of it gets "not found". Polled, never waiting: no thread of its own.
#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace net {

class BrowserBack {
public:
    BrowserBack() = default;
    ~BrowserBack() { close(); }
    BrowserBack(const BrowserBack&) = delete;
    BrowserBack& operator=(const BrowserBack&) = delete;

    bool open();
    void close();
    bool is_open() const { return listener_ != -1; }
    int port() const { return port_; }
    const std::string& path() const { return path_; } // (32 hex digits, new each time: only who was told it finds it)

    // What the browser brought, once: name -> value.
    std::optional<std::map<std::string, std::string>> poll();

private:
    struct Visit {
        intptr_t fd;
        std::string text;
        std::chrono::steady_clock::time_point at;
    };
    intptr_t listener_ = -1;
    int port_ = 0;
    std::string path_;
    std::vector<Visit> visits_;
};

// "GET /PATH?a=b&c=d HTTP/1.1..." -> {a: b, c: d}, for that path only (tests/test_friends.cpp). Values of letters, digits
// and "-_." only: nothing else is ever sent there.
std::optional<std::map<std::string, std::string>> brought(const std::string& request, const std::string& path);

} // namespace net
