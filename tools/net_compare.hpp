// gamerun --netboard compare: what the game reads from the real network board (m3::CommBoard) against what the simulated
// one (m3::SimNetBoard) would have shown it, frame by frame (docs/sim-board.md). The game runs on the real board; a
// simulated board beside it is given the same writes and its frames' ends, linked to the other boards' simulated ones,
// and answers each of the game's reads too. One game, so nothing drifts apart: every difference is the boards' own.
//
// What the game does with the link each frame (its link step): every other node's part is copied whole; the header
// (its first 0x100 bytes: the logic count at +0x1C, the player's state in the word at +0x04) is taken as it came; the
// record (4 kept, 0x200 bytes each from +0x100, by count & 3) is taken for this cabinet's own count less 2; a node
// whose header's count is more than 2 behind makes the cabinet wait; the last 0x300 bytes are the area's state, taken
// by a joining cabinet. So those are compared apart: a record of another count that differs is nothing the game sees.
#pragma once

#include "runtime/commboard.hpp"
#include "runtime/netboard.hpp"
#include "runtime/state.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tools {

class ComparedNetBoard : public m3::NetBoardDevice {
public:
    // `port`: this board's end of the simulated boards' own ring (its receive waits). `frame`: the frame being run.
    // `active`: the game's word of the nodes in its game (bit 31 the first).
    ComparedNetBoard(std::unique_ptr<m3::CommBoard> real, std::function<std::unique_ptr<m3::NetLink>()> port, std::size_t index,
                     std::size_t boards, std::function<uint64_t()> frame, std::function<uint32_t()> active)
        : real_(std::move(real)), port_(std::move(port)), index_(index), boards_(boards), frame_(std::move(frame)),
          active_(std::move(active)) {}

    uint8_t read8(uint32_t a) override { return static_cast<uint8_t>(read(a, 1, real_->read8(a))); }
    uint16_t read16(uint32_t a) override { return static_cast<uint16_t>(read(a, 2, real_->read16(a))); }
    uint32_t read32(uint32_t a) override { return read(a, 4, real_->read32(a)); }
    void write8(uint32_t a, uint8_t v) override { wrote(a, 1, v), real_->write8(a, v); if (on_) sim_->write8(a, v); }
    void write16(uint32_t a, uint16_t v) override { wrote(a, 2, v), real_->write16(a, v); if (on_) sim_->write16(a, v); }
    void write32(uint32_t a, uint32_t v) override { wrote(a, 4, v), real_->write32(a, v); if (on_) sim_->write32(a, v); }
    void sync(uint64_t t) override { real_->sync(t); }
    std::string describe() const override { return real_->describe(); }
    void state(m3::State& s) override { real_->state(s); }

    void end_frame() override {
        judge();
        real_->end_frame();
        if (on_) {
            sim_->end_frame();
            ++since_;
            if (sim_->state() != m3::SimNetBoard::State::Ready) {
                on_ = false;
                std::printf("net compare: board %zu frame %llu: the simulated link ended (%s)\n", index_, now(), sim_->describe().c_str());
            }
        } else if (!sim_ && frame_() % 64 == 0) {
            attach(); // (a game from power-on: every board at one frame, once the real link is up)
        }
    }

    // The simulated board from the real one's state, if its link is up (a loaded state: before the first frame).
    void attach() {
        if ((real_->io(0x8A) & 0xFF00) != 0x2000) return;
        std::vector<uint8_t> host(0x10000), other(0x10000);
        real_->bank_view(true, host.data());
        real_->bank_view(false, other.data());
        sim_ = std::make_unique<m3::SimNetBoard>(port_());
        sim_->take_over(real_->ram().data(), host.data(), other.data(), static_cast<uint8_t>(boards_), static_cast<uint8_t>(index_));
        on_ = true, since_ = 0;
        std::printf("net compare: board %zu: the simulated board beside the real one from frame %llu\n", index_, now());
    }

    void report() const {
        std::printf("Net compare: board %zu: %llu link reads compared\n", index_, static_cast<unsigned long long>(frames_));
        for (const auto& [what, n] : tally_) std::printf("  board %zu  %-58s %llu\n", index_, what.c_str(), static_cast<unsigned long long>(n));
    }

private:
    static constexpr uint32_t kPart = 0xC00, kFirst = 0xD00, kOwn = 0x100, kCount = 0x1C;
    static constexpr uint64_t kSettle = 8; // (frames after the start not judged: the banks' contents from before it)
    static constexpr std::size_t kSaid = 3; // (each kind of difference said so many times, then only counted)

    unsigned long long now() const { return static_cast<unsigned long long>(frame_()); }
    static uint32_t word(const uint8_t* p) { return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3]; }

    uint32_t read(uint32_t addr, uint32_t bytes, uint32_t v) {
        if (!on_ || since_ < kSettle) return v;
        const uint32_t w = bytes == 4 ? sim_->read32(addr) : bytes == 2 ? sim_->read16(addr) : sim_->read8(addr);
        const uint32_t region = (addr & 0x3FFFF) >> 16, a = addr & 0xFFFF;
        if (region == 0 && a >= kFirst && a + bytes <= kFirst + kPart * boards_) {
            if (!reading_) reading_ = true, count_ = own_count_ + 1; // (raised before the read, written after it)
            for (uint32_t i = 0; i < bytes; ++i) {
                const uint32_t at = a - kFirst + i, shift = 8 * (bytes - 1 - i);
                real_seen_[at] = static_cast<uint8_t>(v >> shift), sim_seen_[at] = static_cast<uint8_t>(w >> shift), seen_[at] = 1;
            }
            return v;
        }
        if (region == 0 && a == 4 && bytes == 2) { // (the exchange counter: its start is the hand-over's,
            // so its steps are compared: the same distance apart as at the last read)
            const uint32_t apart = (v - w) & 0xFFFF;
            if (!stepped_ || apart == apart_) {
                ++tally_["comm RAM 4: the exchange counter steps the same"];
            } else {
                ++tally_["comm RAM 4: the exchange counter's step DIFFERENT"];
                if (++said_["step"] <= kSaid) {
                    std::printf("net compare: board %zu frame %llu: the exchange counter's step: real %04x, simulated %04x, %u apart before\n", index_,
                                now(), v & 0xFFFF, w & 0xFFFF, apart_);
                }
            }
            stepped_ = true, apart_ = apart;
            return v;
        }
        char what[96];
        std::snprintf(what, sizeof what, "%s %05x read, %s", region == 0 ? "comm RAM" : region == 1 ? "I/O" : "net RAM", addr & 0x3FFFF,
                      v == w ? "same" : "DIFFERENT");
        ++tally_[what];
        if (v != w && ++said_[what] <= kSaid) {
            std::printf("net compare: board %zu frame %llu: %s: real %08x, simulated %08x\n", index_, now(), what, v, w);
        }
        return v;
    }

    void wrote(uint32_t addr, uint32_t bytes, uint32_t v) {
        if ((addr & 0x3FFFF) >> 16) {
            if ((addr & 0x3FE00) == 0x10000 && (addr & 0x1FF) / 2 == 0xC0) std::printf("net compare: board %zu frame %llu: the network board's run register written: %08x\n", index_, now(), v);
            return;
        }
        for (uint32_t i = 0; i < bytes; ++i) {
            const uint32_t a = (addr & 0xFFFF) + i;
            if (a < kOwn + kCount || a >= kOwn + kCount + 4) continue;
            const uint32_t shift = 8 * (3 - (a - kOwn - kCount));
            own_count_ = (own_count_ & ~(0xFFu << shift)) | ((v >> (8 * (bytes - 1 - i)) & 0xFF) << shift);
        }
    }

    // Bytes [from, to) of node part `j`: read, and different? The first one that is (-1: none).
    int differs(std::size_t j, uint32_t from, uint32_t to) const {
        for (uint32_t i = from; i < to; ++i)
            if (const std::size_t at = j * kPart + i; seen_[at] && real_seen_[at] != sim_seen_[at]) return static_cast<int>(i);
        return -1;
    }
    void judge() { // (a frame's reads, at its end)
        if (!reading_) return;
        reading_ = false;
        ++frames_;
        const uint32_t active = active_();
        for (std::size_t j = 0; j < boards_; ++j) {
            const uint8_t *r = real_seen_.data() + j * kPart, *s = sim_seen_.data() + j * kPart;
            if (!seen_[j * kPart + kCount]) continue;
            const std::size_t node = (index_ + 2 * boards_ - 1 - j) % boards_; // (the ring: the one before this first)
            const bool in = (active >> (31 - node) & 1) && (active >> (31 - index_) & 1); // (both in one game)
            const std::string who = std::string(in ? "in one game: " : "apart: ");
            auto say = [&](const std::string& what) {
                ++tally_[who + what];
                if (++said_[who + what] > kSaid) return;
                std::printf("net compare: board %zu frame %llu count %u node %zu: %s%s; its count real %u, simulated %u; state real %08x, simulated %08x\n",
                            index_, now(), count_, node, who.c_str(), what.c_str(), word(r + kCount), word(s + kCount), word(r + 4), word(s + 4));
            };
            ++tally_[who + "a node's part read"];
            const int32_t by = static_cast<int32_t>(word(s + kCount) - word(r + kCount));
            if (by) say("header of another exchange, simulated's count " + std::to_string(by < -9 ? -9 : by > 9 ? 9 : by) + " on");
            else if (const int at = differs(j, 0, 0x100); at >= 0) say("header, same count, first at +" + hex(at));
            if (word(r + 4) != word(s + 4)) say("PLAYER STATE");
            const auto waits = [&](const uint8_t* p) { return static_cast<int32_t>(word(p + kCount) - (count_ - 2)) < 0; };
            if (waits(r) != waits(s)) say(waits(s) ? "WAIT RULE: simulated waits, real not" : "WAIT RULE: real waits, simulated not");
            else if (waits(r)) ++tally_[who + "wait rule: both wait"];
            const uint32_t slot = 0x100 + ((count_ - 2) & 3) * 0x200;
            if (!waits(r) && !waits(s))
                if (const int at = differs(j, slot, slot + 0x200); at >= 0) say("RECORD the game takes, first at +" + hex(at - static_cast<int>(slot)));
            if (differs(j, 0x100, 0x900) >= 0) ++tally_[who + "records differ somewhere (most not read by the game)"];
            if (differs(j, 0x900, kPart) >= 0) say("area state, first at +" + hex(differs(j, 0x900, kPart)));
        }
        seen_.fill(0);
    }
    static std::string hex(int v) {
        char b[16];
        std::snprintf(b, sizeof b, "%x", static_cast<unsigned>(v));
        return b;
    }

    std::unique_ptr<m3::CommBoard> real_;
    std::unique_ptr<m3::SimNetBoard> sim_;
    std::function<std::unique_ptr<m3::NetLink>()> port_;
    std::size_t index_, boards_;
    std::function<uint64_t()> frame_;
    std::function<uint32_t()> active_;
    bool on_ = false, reading_ = false;
    uint64_t since_ = 0, frames_ = 0;
    std::map<std::string, std::size_t> said_;
    bool stepped_ = false;
    uint32_t apart_ = 0;
    uint32_t own_count_ = 0, count_ = 0;
    std::array<uint8_t, 4 * kPart> real_seen_{}, sim_seen_{}, seen_{};
    std::map<std::string, uint64_t> tally_;
};

} // namespace tools
