#include "net/browser_back.hpp"

#include "net/random.hpp"

#include <algorithm>
#include <string_view>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace net {

namespace {

#ifdef _WIN32
using socket_t = SOCKET;
using length_t = int;
void start() {
    static const bool started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    (void)started;
}
void close_fd(intptr_t fd) { closesocket(static_cast<SOCKET>(fd)); }
bool later() { return WSAGetLastError() == WSAEWOULDBLOCK; }
void no_waiting(socket_t s) {
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
}
constexpr int kSend = 0;
#else
using socket_t = int;
using length_t = socklen_t;
void start() {}
void close_fd(intptr_t fd) { ::close(static_cast<int>(fd)); }
bool later() { return errno == EAGAIN || errno == EWOULDBLOCK; }
void no_waiting(socket_t s) {
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    fcntl(s, F_SETFD, FD_CLOEXEC);
}
#ifdef MSG_NOSIGNAL
constexpr int kSend = MSG_NOSIGNAL;
#else
constexpr int kSend = 0;
#endif
#endif

constexpr std::size_t kMost = 8192;  // (a browser's request)
constexpr std::size_t kVisits = 16;  // (browsers open some connections ahead and say nothing on them)
constexpr auto kStay = std::chrono::seconds(20);

std::string page(bool found, bool done) {
    const std::string body =
        !found ? "Not found"
               : "<!doctype html><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width\"><title>Spikeout</title>"
                 "<body style=\"margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center;background:#160806;color:#f3e9e4;"
                 "font:1.2rem/1.6 system-ui,sans-serif;text-align:center\"><div><h1 style=\"color:#ff9a3c;margin:0\">" +
                     std::string(done ? "Done" : "Not logged in") + "</h1>Go back to the game. You can close this page.</div>";
    return std::string(found ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\nConnection: close\r\n\r\n" + body;
}

} // namespace

std::optional<std::map<std::string, std::string>> brought(const std::string& request, const std::string& path) {
    const std::string start = "GET /" + path + "?";
    if (path.empty() || !request.starts_with(start)) return std::nullopt;
    const auto end = request.find(' ', start.size());
    if (end == std::string::npos) return std::nullopt;
    std::string_view rest = std::string_view(request).substr(start.size(), end - start.size());
    std::map<std::string, std::string> all;
    while (!rest.empty()) {
        const std::string_view one = rest.substr(0, rest.find('&'));
        rest.remove_prefix(std::min(one.size() + 1, rest.size()));
        const auto is = one.find('=');
        if (is == std::string_view::npos) return std::nullopt;
        for (const char c : one)
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '=')) return std::nullopt;
        all[std::string(one.substr(0, is))] = std::string(one.substr(is + 1));
    }
    if (all.empty()) return std::nullopt;
    return all;
}

bool BrowserBack::open() {
    close();
    start();
    uint8_t bytes[16];
    if (!random_bytes(bytes, sizeof bytes)) return false;
    path_.clear();
    for (const uint8_t b : bytes) path_ += "0123456789abcdef"[b >> 4], path_ += "0123456789abcdef"[b & 15];
    const socket_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (static_cast<intptr_t>(s) == -1) return false;
    no_waiting(s);
#ifdef _WIN32
    const BOOL alone = TRUE; // (no other program on the same port)
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&alone), sizeof alone);
#endif
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    length_t size = sizeof at;
    if (bind(s, reinterpret_cast<const sockaddr*>(&at), size) != 0 || listen(s, 8) != 0 || getsockname(s, reinterpret_cast<sockaddr*>(&at), &size) != 0) {
        close_fd(static_cast<intptr_t>(s));
        return false;
    }
    listener_ = static_cast<intptr_t>(s), port_ = ntohs(at.sin_port);
    return true;
}

void BrowserBack::close() {
    for (const Visit& v : visits_) close_fd(v.fd);
    visits_.clear();
    if (listener_ != -1) close_fd(listener_);
    listener_ = -1, port_ = 0;
}

std::optional<std::map<std::string, std::string>> BrowserBack::poll() {
    if (!is_open()) return std::nullopt;
    const auto now = std::chrono::steady_clock::now();
    for (;;) {
        const socket_t s = accept(static_cast<socket_t>(listener_), nullptr, nullptr);
        if (static_cast<intptr_t>(s) == -1) break;
        no_waiting(s);
#if !defined(_WIN32) && defined(SO_NOSIGPIPE)
        const int on = 1;
        setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
        if (visits_.size() >= kVisits) close_fd(visits_.front().fd), visits_.erase(visits_.begin());
        visits_.push_back({static_cast<intptr_t>(s), "", now});
    }
    std::optional<std::map<std::string, std::string>> got;
    std::erase_if(visits_, [&](Visit& v) {
        char part[2048];
        bool over = now - v.at > kStay;
        for (;;) {
            const auto n = recv(static_cast<socket_t>(v.fd), part, sizeof part, 0);
            if (n > 0) {
                v.text.append(part, static_cast<std::size_t>(n));
                if (v.text.size() <= kMost) continue;
            } else if (n < 0 && later()) break;
            over = true;
            break;
        }
        const auto end = v.text.find("\r\n\r\n");
        if (end != std::string::npos) {
            const auto b = brought(v.text, path_);
            const std::string p = page(b.has_value(), b && !b->contains("no"));
            (void)send(static_cast<socket_t>(v.fd), p.data(), static_cast<int>(p.size()), kSend); // (small: the system takes it whole)
            if (b && !got) got = b;
            over = true;
        }
        if (over) {
#ifdef _WIN32
            shutdown(static_cast<socket_t>(v.fd), SD_SEND);
#else
            shutdown(static_cast<socket_t>(v.fd), SHUT_WR);
#endif
            close_fd(v.fd);
        }
        return over;
    });
    return got;
}

} // namespace net
