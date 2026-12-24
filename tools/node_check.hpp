// One board a PC's check (2026-11-06): the packets a machine makes for the other cabinets (side runs, tools::remote)
// against the real ones. Each machine sends its own board's part of each link packet it sends (its node, the first
// 0x900 bytes of a data frame: the sender's record block) to the others (net::Session::send_node); a machine making
// another board's packets compares its made node with that board's real one, packet by packet (the ring numbers each
// link's packets alike on every machine while they are in step), and counts what differs, byte by byte: what the side
// runs don't make as the real cabinet does. Step 1 of the real-block check (docs/netplay.md): it only tells.
//
// Packed: a byte (0: whole, 1: XORed with the sender's node sent before it), that one's number (8 bytes), then
// net::compress of the 0x900 bytes; whole
// every kWholeEvery packets, so a machine that came later (or missed the start) has a base.
#pragma once

#include "net/compress.hpp"
#include "net/session.hpp"
#include "runtime/netboard.hpp"
#include "self_spoken.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <span>
#include <map>
#include <optional>
#include <set>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace tools {

class NodeCheck {
public:
    static constexpr std::size_t kNodeBytes = 0x900;
    static constexpr uint64_t kWholeEvery = 8, kKept = 600;
    // (a spoken seat's real packets kept until used, up to this many behind its newest: a machine catching
    // up runs frames far behind the room, and with kKept alone their packets were gone by then: each waited for 2 s and
    // guessed after all, 10 s of a step aside's catch-up stood still, net-cases g22jo, 2026-12-05)
    // (sized for the longest catch-up run: a watcher further behind than tools::net_frame::CatchUp::kFreshBehind (10 s)
    // past where it started asks for a fresh state instead; 15 s at up to 8 packets a frame, about 16 MB a seat at most, held
    // only while that far behind. One older still: gone, guessed at once, patch)
    static constexpr uint64_t kSpokenKept = 15 * 60 * 8;
    using Node = std::array<uint8_t, kNodeBytes>;

    // The game's boards, this machine's own (its seat), and whether it makes other boards' packets (one board here:
    // compares; else it only sends its own).
    void set(std::size_t boards, std::size_t local) {
        std::lock_guard guard(lock_);
        boards_ = boards, local_ = local;
    }
    // The simulated network board (docs/sim-board.md): one packet a cabinet a frame, its number the frame's end; the
    // real board's link has several (a sync frame, the data, its passes), numbered as they come.
    void set_one_a_frame(bool on) {
        std::lock_guard guard(lock_);
        one_a_frame_ = on;
    }
    void set_making(bool making) {
        std::lock_guard guard(lock_);
        making_ = making;
    }
    void set_session(net::Session* session) { session_ = session; }
    void set_sending(std::function<void(uint64_t, std::vector<uint8_t>)> send) { send_ = std::move(send); } // (tests: in place of a session)
    // A seat taken by a player joining in progress, from `frame` (Session's taken): before it the cabinet isn't that
    // player's, its machine still catching up, the nodes it sends meanwhile not the room's (made ones then not counted).
    void seat_taken(std::size_t seat, uint64_t frame) {
        std::lock_guard guard(lock_);
        seat_from_[seat] = frame;
        ended_.erase(seat); // (a player's machine sends its packets again: seat_ended)
        if (seat == local_) offset_.clear(); // (ours: this machine was catching up, every stream numbered from its state: learned again)
        else offset_.erase(seat); // (its stream from another machine now, maybe numbered otherwise: learned again)
        if (auto& spans = aside_[seat]; !spans.empty() && spans.back().second == UINT64_MAX) spans.back().second = frame;
    }
    // A player stepped aside after `frame` (Session::step_aside): its seat a joiner's from the next frame until it's taken
    // again (seat_taken). Its machine catches up meanwhile, its real nodes of those frames not the room's: as before a seat
    // is taken, the made ones of them not compared (seen 2026-11-27, g22o: seat 2's real packets of frames 6745-6747,
    // stepped aside at 3248 and taken again from 7040, flagged by every other machine).
    void seat_aside(std::size_t seat, uint64_t frame) {
        std::lock_guard guard(lock_);
        aside_[seat].push_back({frame + 1, UINT64_MAX});
        offset_.erase(seat);
        while (aside_[seat].size() > 8) aside_[seat].erase(aside_[seat].begin());
    }
    // A player gone (dropped, or its goodbye: Session's idle), its inputs none from an agreed frame: no packet of its
    // machine's comes any more. Spoken for here, its guesses are what its packets are: their frames settle at once, none is
    // waited for, and one still on its way is not taken in (its frame may be behind a switch by then). Until its seat is
    // taken again. Was: each guess unsettled until 600 packets on (100 frames), so no frame ever settled, its board from its
    // backup never loaded and every machine left stood at the end of rollback's window for good (net-cases g47o), or went
    // 100 frames back at once for a parting's state, 1.1 s (g47lo), 2026-12-19.
    void seat_ended(std::size_t seat) {
        std::lock_guard guard(lock_);
        ended_.insert(seat);
        confirm_all(seat);
        came_.notify_all(); // (a patch waiting for one: let go)
    }
    // And each seat's state now (once a frame): open or a player still joining (its real nodes, of the frames it catches up
    // on, come long after the made ones of them were let go: not counted)
    void seats_joining(std::vector<bool> joining) {
        std::lock_guard guard(lock_);
        joining_ = std::move(joining);
    }
    // A made packet found different from its real one: told (what, the frame it left in), with the check's lock held:
    // quick, and nothing calling back in (tools::NetPlay::problem: a problem bundle queued).
    void set_problem(std::function<void(const std::string& what, uint64_t frame)> fn) {
        std::lock_guard guard(lock_);
        problem_ = std::move(fn);
    }
    // With rollback: this machine's own nodes sent only once their frame is settled here (every seat's inputs in, none
    // guessed): a packet from a frame run on guesses, gone back over later, isn't the one its board finally sends, and
    // taken as real by another it put that one out of step (2026-11-07). A packet's frame: its arrival on the ring (in
    // cycles) over `frame_cycles`.
    void set_settled(std::function<bool(uint64_t frame)> settled, uint64_t frame_cycles) {
        std::lock_guard guard(lock_);
        settled_ = std::move(settled), frame_cycles_ = frame_cycles;
    }
    // Step 3 (one board here, with rollback): a made packet's real one put in as it leaves, if it has come (patch);
    // one come after its made one left, and different: `run_again(frame)` (the frame that packet left in: rollback
    // goes back there; run again, the real one is in by then). `frame_now`: the staying board's frame now.
    void set_correcting(std::function<void(uint64_t frame)> run_again, std::function<uint64_t()> frame_now) {
        std::lock_guard guard(lock_);
        run_again_ = std::move(run_again), frame_now_ = std::move(frame_now);
    }
    // Whether a frame's inputs may be guessed (one_board::Game::may_guess: not in a switch's window). A spoken seat's
    // packet leaving in a frame whose going back would fall in one isn't guessed: its real one waited for (patch). A
    // guess there found wrong asked for a going back across the switch, which no board can do ("a board hasn't kept
    // it", the run stopped): a cabinet handed back as spoken, its first packet guessed, net-cases g21o/g34o, 2026-12-04.
    void set_may_guess(std::function<bool(uint64_t frame)> may_guess) {
        std::lock_guard guard(lock_);
        may_guess_ = std::move(may_guess);
    }

    // The safety net for cabinets in play (NODE_CORRECT=1): their made packets put right too. Off: only spoken seats'.
    void set_correct_all(bool on) {
        std::lock_guard guard(lock_);
        correct_all_ = on;
    }
    // Step 5, option 3 (docs/slow-players.md, tools/self_spoken.hpp): seat `seat`'s cabinet out of the team, made here by
    // nothing (no side runs, no board): each of its packets its real node if come, else a guess (its last real one,
    // moved on); a real one come later that differs in what the others' code reads: back to the frame that packet left in.
    void set_spoken(std::size_t seat, bool on) {
        std::lock_guard guard(lock_);
        // (told every frame: only as it changes is it spoken for anew, or not, its packets waited for again (patch). Every
        // frame, a silent machine's packets were waited for 2 s again at each, not once: 3.1 s in a switch's window as a
        // player vanished, net-cases g47fo, 2026-12-19)
        if (on != (spoken_.count(seat) != 0)) silent_.erase(seat);
        if (on) spoken_.insert(seat);
        else if (spoken_.erase(seat)) {
            used_.erase(seat), spoken_used_.erase(seat);
            confirm_all(seat);
        }
    }
    // The one board's set-up gone (a game started again from the host's state, the window's game restarted): everything
    // it gave here, which points into it, let go (its corrections, its board's frame, the settling's table), and the
    // seats spoken for and their guesses with it. Kept, the next packet called into the board gone: a crash, net-cases
    // g18o, 2026-11-27. The next set-up sets them again (tools::net_frame::set_up_one_board).
    void one_board_gone() {
        std::lock_guard guard(lock_);
        for (const std::size_t seat : spoken_) confirm_all(seat);
        run_again_ = nullptr, frame_now_ = nullptr, on_guess_ = nullptr, on_confirm_ = nullptr, buttons_ = nullptr;
        may_guess_ = nullptr;
        came_.notify_all(); // (a patch waiting: let go)
        spoken_.clear(), used_.clear(), guess_frame_.clear(), last_made_frame_.clear();
        silent_.clear();
        offset_.clear();
        back_to_ = ~0ull;
    }
    // A spoken seat's guessed packets told to the frames' settling (InputTable::packet_guessed / packet_confirmed): a
    // frame with one not yet confirmed is not settled (no switch on it, no hash sent from it).
    // A seat's buttons at a frame as its cabinet's record has them (+0x04: the held word, tools::remote::held_word), as far as
    // its inputs have come here: a spoken seat's guessed idle records (guess).
    void set_buttons(std::function<std::optional<uint32_t>(std::size_t seat, uint64_t frame)> fn) {
        std::lock_guard guard(lock_);
        buttons_ = std::move(fn);
    }
    void set_guess_settling(std::function<void(uint64_t)> guessed, std::function<void(uint64_t)> confirmed) {
        std::lock_guard guard(lock_);
        on_guess_ = std::move(guessed), on_confirm_ = std::move(confirmed);
    }
    bool spoken(std::size_t seat) const {
        std::lock_guard guard(lock_);
        return spoken_.count(seat) != 0;
    }
    bool any_spoken() const {
        std::lock_guard guard(lock_);
        return !spoken_.empty();
    }
    // Whether seat `seat`'s real nodes are coming (one in the last `within` packets' numbers: a spoken seat needs them).
    bool hearing(std::size_t seat, uint64_t seq_now, uint64_t within) const {
        std::lock_guard guard(lock_);
        const auto b = base_.find(seat);
        return b != base_.end() && b->second.have && b->second.seq + within >= seq_now;
    }
    // Our own cabinet out of the team: our nodes sent as they leave, not once their frame settles (a round trip later):
    // the others take them in for ours. A frame run again that changes one sends it again (received: "sent again").
    void set_send_now(bool on) {
        std::lock_guard guard(lock_);
        send_now_ = on;
    }
    // Each board's RAM at its frame's end (tools::net_frame::Hashes): our own board's, whether its cabinet is out of its
    // team and sync (its game over on): its packets then sent at once, with rollback (the others speak for it with them).
    // (marked provisional: a frame run again may change one; the final one still sent once its frame settles)
    void own_frame(std::size_t index, std::span<const uint8_t> ram, bool rollback, uint64_t frame) {
        static const bool no_speak = std::getenv("ONEBOARD_NO_SPEAK") != nullptr;
        std::lock_guard guard(lock_);
        if (index != local_ || !boards_) return;
        // (out as the others have it: a joining back only we have taken is out to them, self_spoken::out_to_others)
        const bool now = rollback && !no_speak && self_spoken::out_to_others(ram, static_cast<uint32_t>(local_));
        if (std::getenv("SPEAK_DEBUG") && ram.size() > self_spoken::kSyncFlag + 4) { // (tests: our board's team and sync as they change)
            static uint64_t last = ~0ull;
            const uint64_t masks = uint64_t{self_spoken::be32(ram, self_spoken::kTeamMask)} << 32 | self_spoken::be32(ram, self_spoken::kSyncFlag);
            if (masks != last) std::printf("node check: our board's team %08x sync %08x at frame %llu\n", unsigned(masks >> 32), unsigned(masks), (unsigned long long)frame);
            last = masks;
        }
        if (now != send_now_ && std::getenv("SPEAK_DEBUG")) { // (tests: when our packets go at once, or once settled)
            std::printf("node check: our packets sent %s from frame %llu (team %08x, sync %08x)\n", now ? "at once (out of the team)" : "once settled (in the team)",
                        (unsigned long long)frame, self_spoken::be32(ram, self_spoken::kTeamMask), self_spoken::be32(ram, self_spoken::kSyncFlag));
            std::fflush(stdout);
        }
        send_now_ = now;
    }
    // The newest packet number seen leaving from seat `seat` (its made network board's link).
    uint64_t last_seq(std::size_t seat) const {
        std::lock_guard guard(lock_);
        const auto it = last_seq_.find(seat);
        return it == last_seq_.end() ? 0 : it->second;
    }

    // The ring's on_patch: a packet board `from` sends (number `seq` on its link), before it leaves.
    void patch(std::size_t from, uint64_t seq, std::vector<uint8_t>& data) {
        if (data.size() < kNodeBytes || m3::link_extra(data)) return;
        std::unique_lock guard(lock_);
        if (!run_again_ || from == local_) return;
        last_seq_[from] = std::max(last_seq_[from], seq);
        const bool spoken = spoken_.count(from) != 0;
        if (!spoken && !correct_all_) return;
        const auto find_real = [&]() -> const Node* {
            const auto off = offset_.find(from); // (the real one of this number: compare's numbering)
            const uint64_t real_seq = off == offset_.end() ? seq : seq + static_cast<uint64_t>(off->second);
            if (const auto s = real_.find(from); s != real_.end())
                if (const auto r = s->second.find(real_seq); r != s->second.end()) return &r->second;
            if (spoken) // (a provisional one come before the seat was spoken for)
                if (const auto s = provisional_.find(from); s != provisional_.end())
                    if (const auto r = s->second.find(seq); r != s->second.end()) return &r->second;
            return nullptr;
        };
        const Node* real = find_real();
        // (its real one's number; whether it is gone: older than the oldest kept, so trimmed (trim drops only those kKept
        // behind the newest, more than any reordering on the way): never coming, not waited for)
        bool gone = false;
        if (spoken) { // (this one's turn come: the real ones before it no longer needed, trim_real)
            const auto off = offset_.find(from);
            const uint64_t real_seq = off == offset_.end() ? seq : seq + static_cast<uint64_t>(off->second);
            uint64_t& used = spoken_used_[from];
            used = std::max(used, real_seq);
            if (const auto k = real_.find(from); !real && k != real_.end() && !k->second.empty()) gone = real_seq < k->second.begin()->first;
        }
        // (in a switch's window: its real one waited for, set_may_guess. Not a seat whose wait ran out (silent_) until one
        // of its own comes: its machine not sending (the rules then want the cabinet whole: "its packets not coming"),
        // each packet waited for the whole time again, ~2 s a frame: the room stood 78 s, net-cases g11o-p4, 2026-12-05)
        if (!real && spoken && !gone && may_guess_ && frame_now_ && !silent_.count(from) && !ended_.count(from)) {
            const auto may_guess = may_guess_;
            const uint64_t now = frame_here();
            guard.unlock(); // (Game::may_guess takes the game's lock: never under this one)
            bool guess_ok = now == 0 || may_guess(now - 1); // (a wrong one goes back to the frame before: NodeCheck::departed)
            guard.lock();
            real = find_real(); // (come while the lock was let go: put in. Guessed over, it was never compared with the guess: not put right)
            if (!guess_ok && !real) {
                const auto t0 = std::chrono::steady_clock::now();
                const auto until = t0 + std::chrono::milliseconds(kSpokenWaitMs);
                // (and asked again now and then: a player gone quiet, a switch not begun yet is let go and it is guessed after all.
                // Waited for the whole time, 2 s, the room with it: a player vanishing as a hand-back waited for its frame to settle,
                // net-cases g47o, 2026-12-24)
                while (!(real = find_real()) && run_again_ && spoken_.count(from) && !ended_.count(from) && !guess_ok && std::chrono::steady_clock::now() < until) {
                    came_.wait_for(guard, std::chrono::milliseconds(20));
                    guard.unlock();
                    guess_ok = may_guess(now - 1);
                    guard.lock();
                }
                ++spoken_waits_;
                const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                spoken_wait_s_ += waited;
                if (waited > 0.1) { // (every stall said, with where: the owner's rule, 2026-11-11)
                    const auto s = real_.find(from);
                    std::printf("node check: seat %zu's packet %llu waited for %.0f ms at frame %llu (%s; its newest here %llu)\n",
                                from + 1, (unsigned long long)seq, waited * 1000, (unsigned long long)now,
                                real ? "came" : "never came, guessed", s == real_.end() || s->second.empty() ? 0ull : (unsigned long long)s->second.rbegin()->first);
                    std::fflush(stdout);
                }
                if (!real && !guess_ok) ++spoken_waits_out_, silent_.insert(from); // (its machine silent: guessed after all, and on)
                if (!run_again_) return; // (the one board's set-up gone meanwhile)
            }
        }
        if (real) {
            if (!std::equal(real->begin(), real->end(), data.begin())) ++patched_;
            std::copy(real->begin(), real->end(), data.begin());
            if (spoken) used_[from][seq] = *real, trim(used_[from], seq);
            return;
        }
        if (!spoken) return;
        Node g;
        if (!guess(from, seq, g)) return; // (none heard yet: as its network board has it)
        std::copy(g.begin(), g.end(), data.begin());
        used_[from][seq] = g;
        trim(used_[from], seq);
        ++guesses_;
    }

    // The ring's on_departure: every packet sent to board `to` (number `seq` on that link, arriving at `at`), as it leaves.
    void departed(std::size_t to, uint64_t seq, uint64_t at, const std::vector<uint8_t>& data) {
        std::unique_lock guard(lock_);
        if (!boards_) return;
        const std::size_t from = (to + boards_ - 1) % boards_;
        (void)at;
        // (tests: NODE_DUMP=DIR:FROM-TO, every packet numbered FROM-TO as it leaves, each machine's (by its own seat),
        // each board's, kept in memory and written at exit to DIR/m<seat>.bin: per packet the board (1 byte), its number
        // (8), its frame (8), its size (4), its bytes; a run again replaces it, so the last is the settled one)
        if (static const char* spec = std::getenv("NODE_DUMP"); spec) {
            struct Dump {
                std::string dir;
                uint64_t lo = 0, hi = 0;
                std::size_t local = 0;
                std::map<std::pair<std::size_t, uint64_t>, std::pair<uint64_t, std::vector<uint8_t>>> packets;
                ~Dump() {
                    if (packets.empty()) return;
                    if (std::FILE* f = std::fopen((dir + "/m" + std::to_string(local + 1) + ".bin").c_str(), "wb")) {
                        for (const auto& [key, v] : packets) {
                            const uint8_t b = static_cast<uint8_t>(key.first);
                            const uint32_t n = static_cast<uint32_t>(v.second.size());
                            std::fwrite(&b, 1, 1, f), std::fwrite(&key.second, 8, 1, f), std::fwrite(&v.first, 8, 1, f);
                            std::fwrite(&n, 4, 1, f), std::fwrite(v.second.data(), 1, n, f);
                        }
                        std::fclose(f);
                    }
                }
            };
            static Dump dump = [] {
                Dump d;
                const std::string s = std::getenv("NODE_DUMP");
                const auto colon = s.rfind(':');
                unsigned long long a = 0, b = 0;
                if (colon != std::string::npos) std::sscanf(s.c_str() + colon + 1, "%llu-%llu", &a, &b);
                d.dir = s.substr(0, colon), d.lo = a, d.hi = b;
                return d;
            }();
            if (seq >= dump.lo && seq <= dump.hi) {
                dump.local = local_;
                dump.packets[{from, seq}] = {at, data}; // (its arrival, in cycles: frame_cycles_ a frame)
            }
        }
        // (else a small sync frame or the ring's second pass (m3::ring_pass): its hash alone)
        const bool data_frame = data.size() >= kNodeBytes && !m3::link_extra(data);
        const Whole whole_packet{static_cast<uint32_t>(data.size()), hash(data), data_frame};
        if (from == local_) { // (our own board's: to the others, once settled)
            Outgoing& out = outgoing_[seq]; // (a frame run again: its packet anew)
            out.frame = frame_of(at), out.data_frame = data_frame, out.whole = whole_packet;
            if (data_frame) std::copy(data.begin(), data.begin() + kNodeBytes, out.node.begin());
            // (everything up to the newest one whose frame is settled: a frame settled, all before it are; one from
            // before the inputs began is never "settled" itself)
            std::vector<std::pair<uint64_t, std::vector<uint8_t>>> sends;
            // (our cabinet out of the team, or back in it not long: as it leaves too, marked provisional (a frame run
            // again may change it): the others speaking for it take it in; nobody compares it, only the final one sent
            // once settled. Compared, early ones a frame ran again over were false "node" problems, 2026-11-27)
            if (send_now_ && settled_) sends.emplace_back(seq, pack(out, true));
            uint64_t through = 0;
            bool any = !settled_;
            if (settled_)
                for (auto it = outgoing_.rbegin(); it != outgoing_.rend(); ++it)
                    if (settled_(it->second.frame)) {
                        through = it->first, any = true;
                        break;
                    }
            while (any && !outgoing_.empty() && (!settled_ || outgoing_.begin()->first <= through)) {
                const auto [s, o] = *outgoing_.begin();
                outgoing_.erase(outgoing_.begin());
                sends.emplace_back(s, pack(o));
            }
            while (outgoing_.size() > 4096) outgoing_.erase(outgoing_.begin()); // (never settled: none sent)
            guard.unlock();
            for (auto& [s, p] : sends)
                if (send_) send_(s, std::move(p));
                else if (session_) session_->send_node(s, std::move(p));
            return;
        }
        if (!making_) return;
        if (frame_now_) {
            const uint64_t now = one_a_frame_ && frame_cycles_ ? frame_of(at) : frame_now_();
            // (a going back here (rollback, a shadow's state loaded): the packets made in the frames left behind are no
            // packets of this game; the run again makes them anew, and may number them otherwise. Kept, they were paired
            // by count with real ones and counted as made wrong: the false alarms of G24, docs/test-matrix.md, 2026-11-27)
            if (uint64_t& last = last_made_frame_[from]; now < last) {
                forget_made_from(from, now);
                last = now;
            } else last = now;
            made_frame_[from][seq] = now; // (the staying board's frame as it leaves)
        }
        if (spoken_.count(from)) { // (nothing made for it to compare: its packet the real one or a guess, NodeCheck::patch)
            // (what left of it not its final one (a guess, or one sent provisional): its frame not settled until the final
            // one comes; a frame run again: its earlier departure's let go, this one's counted)
            if (const auto old = guess_frame_[from].find(seq); old != guess_frame_[from].end()) confirm(from, old->first);
            if (frame_now_ && used_[from].count(seq) && !final_[from].count(seq) && !ended_.count(from)) { // (a gone player's: final as it is)
                const uint64_t frame = made_frame_[from][seq];
                guess_frame_[from][seq] = frame;
                if (on_guess_) on_guess_(frame);
            }
            while (!guess_frame_[from].empty() && guess_frame_[from].begin()->first + kKept < seq) // (never answered: let go)
                confirm(from, guess_frame_[from].begin()->first);
            trim(made_frame_[from], seq);
            return;
        }
        // (+2: a cabinet a frame ahead made it from its own next frame's inputs, maybe still guessed here then)
        if (frame_cycles_) made_at_[from][seq] = frame_of(at) + 2, trim(made_at_[from], seq > kKept ? seq - kKept : 0); // (kept twice as long: trim_made says the frames of those it drops)
        sweep(); // (those waiting for their frames to settle)
        made_whole_[from][seq] = whole_packet;
        compare_whole(from, seq);
        trim(made_whole_[from], seq);
        if (data_frame) {
            Node node;
            std::copy(data.begin(), data.begin() + kNodeBytes, node.begin());
            made_[from][seq] = node;
            compare(from, seq);
            trim_made(from, seq);
        }
        trim(made_frame_[from], seq);
        go_back(guard);
    }

    // A real node from seat `seat` (Session::Callbacks::node).
    void received(uint8_t seat, uint64_t seq, const std::vector<uint8_t>& packed) {
        if (packed.size() < 21) return;
        {
            std::lock_guard guard(lock_);
            if (ended_.count(seat) && spoken_.count(seat)) return; // (its frames settled without it: seat_ended)
        }
        uint64_t base = 0, whole_hash = 0;
        uint32_t whole_size = 0;
        for (int k = 0; k < 8; ++k) base |= uint64_t{packed[1 + static_cast<std::size_t>(k)]} << (8 * k);
        for (int k = 0; k < 4; ++k) whole_size |= uint32_t{packed[9 + static_cast<std::size_t>(k)]} << (8 * k);
        for (int k = 0; k < 8; ++k) whole_hash |= uint64_t{packed[13 + static_cast<std::size_t>(k)]} << (8 * k);
        // (one sent as it left, before its frame settled (kProvisional): taken in for a seat spoken for here, never compared)
        const bool provisional = (packed[0] & kProvisional) != 0;
        const uint8_t kind = static_cast<uint8_t>(packed[0] & ~kProvisional);
        {
            std::unique_lock guard(lock_);
            if (making_ && !provisional) {
                real_whole_[seat][seq] = Whole{whole_size, whole_hash, kind != 2};
                if (settled_) sweep();
                compare_whole(seat, seq);
                trim(real_whole_[seat], seq);
            }
        }
        if (kind == 2) return; // (a sync frame's: its hash alone)
        const auto unpacked = net::decompress(std::span<const uint8_t>(packed.data() + 21, packed.size() - 21), net::kMaxPacket);
        if (!unpacked || unpacked->size() != kNodeBytes) return;
        const std::vector<uint8_t>& raw = *unpacked;
        std::unique_lock guard(lock_);
        Base& b = base_[seat];
        Node node;
        if (kind == 0) std::copy(raw.begin(), raw.end(), node.begin());
        else {
            const auto from = std::find_if(b.finals.begin(), b.finals.end(), [&](const auto& f) { return f.first == base; });
            if (from == b.finals.end()) return; // (the one it was XORed with not here: the next whole one)
            for (std::size_t i = 0; i < kNodeBytes; ++i) node[i] = static_cast<uint8_t>(raw[i] ^ from->second[i]);
        }
        if (!provisional) {
            const uint64_t h = hash(node);
            if (b.finals.empty() || b.finals.back().first != h) b.finals.emplace_back(h, node);
            while (b.finals.size() > 2 * kWholeEvery) b.finals.pop_front();
        }
        if (!b.newest_have || seq > b.newest_seq) { // (the newest: a guess goes on from it, at its pace)
            if (b.newest_have) b.prev_seq = b.newest_seq, b.prev_frames = node_word(b.newest, 0x00), b.prev_have = true;
            b.newest = node, b.newest_seq = seq, b.newest_have = true;
        }
        b.node = node, b.seq = seq, b.have = true; // (the last come, in order: the next XORed one's base)
        b.recent[b.n++ % 3] = node; // (the newest three, for the header's lasting bytes: fix_header)
        if (!making_) return;
        const bool spoken = spoken_.count(seat) != 0;
        if (provisional && !spoken) { // (kept for a seat that comes to be spoken for: patch)
            provisional_[seat][seq] = node;
            trim(provisional_[seat], seq);
            silent_.erase(seat); // (heard again: waited for again)
            came_.notify_all(); // (patch: a spoken seat's waited for)
            return;
        }
        // (the safety net: a real node sent again, different: its machine went back and ran that frame again (its own
        // board had taken in a made packet of ours that was wrong). The one put in here before was the wrong run's:
        // back to where it left, to put this one in. Else the mistake goes round the ring: each machine's board
        // taking the other's wrong real node in, out of step for good (2026-11-11, NODE_SPOIL)). A spoken seat's too
        // (its machine sends them as made: one of a frame it ran again), when what is read of it differs.
        if (spoken) {
            // A spoken seat's packet, provisional (as it left its machine) or final (its frame settled there). What left
            // here for it (a guess, or an earlier version) differing in what is read: back to the frame it left in, to run
            // it with this one. Only the final one settles that frame (its machine may still run a frame again and send
            // a provisional one anew; the final never changes).
            real_[seat][seq] = node;
            if (!provisional) final_[seat].insert(seq), trim_set(final_[seat], seq);
            silent_.erase(seat); // (heard again: waited for again)
            came_.notify_all(); // (patch: one waited for)
            // (one that left in a frame past the staying board's now: a run gone back over, left behind; its run again puts
            // it in anew (or none, the cabinet whole again). Compared, it asked a going back for nothing, maybe across a
            // switch since: net-cases g2o, 2026-12-04)
            if (const auto f = made_frame_[seat].find(seq); f != made_frame_[seat].end() && frame_now_ && f->second > frame_now_())
                if (const auto u = used_[seat].find(seq); u != used_[seat].end()) used_[seat].erase(u), confirm(seat, seq);
            if (const auto u = used_[seat].find(seq); u != used_[seat].end()) {
                if (read_differs(u->second, node) && run_again_) {
                    ++guesses_wrong_;
                    if (std::getenv("SPEAK_DEBUG") && guesses_wrong_ <= 60) { // (tests: SPEAK_DEBUG=1, the first read word of each wrong one)
                        for (std::size_t i = 0; i + 4 <= kNodeBytes; i += 4)
                            if (node_word(u->second, i) != node_word(node, i) && (i < 0x100 || self_spoken::read_byte((i - 0x100) % 0x200))) {
                                std::printf("speak packet differed: seat %u packet %llu (%s): +%03zx taken %08x, its %08x\n", unsigned{seat},
                                            (unsigned long long)seq, provisional ? "provisional" : "final", i, node_word(u->second, i),
                                            node_word(node, i));
                                break;
                            }
                    }
                    if (const auto f = made_frame_[seat].find(seq); f != made_frame_[seat].end())
                        back_to_ = std::min(back_to_, f->second ? f->second - 1 : 0);
                }
                if (provisional) u->second = node; // (what its run again takes in)
                else used_[seat].erase(u), confirm(seat, seq);
            }
            trim_real(seat, seq);
            go_back(guard);
            return; // (no made one to compare: nothing is made for it)
        }
        if (const auto old = real_[seat].find(seq); old != real_[seat].end() && old->second != node && run_again_ && correct_all_) {
            ++replaced_;
            if (const auto f = made_frame_[seat].find(seq); f != made_frame_[seat].end())
                back_to_ = std::min(back_to_, f->second ? f->second - 1 : 0);
        }
        real_[seat][seq] = node;
        // (only final ones come here: known as final too if its cabinet is spoken for before it is used. Not known, it was put in
        // and counted as a guess, its final one never to come again: no frame settled from there on, net-cases g15o, g1o, 2026-12-23)
        final_[seat].insert(seq), trim_set(final_[seat], seq);
        compare(seat, seq);
        trim_real(seat, seq);
        go_back(guard);
    }

    // Step 2: a record made for seat `seat` (its block words, the record at byte `rec`), its bytes that each cabinet
    // keeps for itself (the enemies' entries' +4 bytes, 0x74884: +0x3F02, +0x3F22, +0x34A0, +0x34FC of each, which a
    // cabinet changes on its own player's hits) and any byte seen to differ, taken from its real records: where the
    // newest three it sent all have the same value (a lasting one; one changing each count is left as made). Off with
    // NODE_FIX=1 (tests; off by default since the made records are exact by themselves, 2026-11-07: on, it made them
    // worse).
    void fix_record(std::size_t seat, std::array<uint32_t, 0x240>& next, uint32_t rec) {
        static const bool off = [] {
            const char* v = std::getenv("NODE_FIX");
            return !(v && v[0] == '1');
        }();
        if (off) return;
        std::lock_guard guard(lock_);
        static int traced = 0; // (tests: NODE_FIX_TRACE=N: the first N records it sees, what it took and why)
        static const int trace = std::getenv("NODE_FIX_TRACE") ? std::atoi(std::getenv("NODE_FIX_TRACE")) : 0;
        const bool say = traced < trace;
        const auto b = base_.find(seat);
        if (b == base_.end() || !b->second.have) {
            if (say) ++traced, std::printf("fix: seat %zu record at +%03x: no real node yet\n", seat, rec);
            return;
        }
        const Node& node = b->second.node;
        // (its four records, newest first, by the count at +0xDC; the node's words are byte-reversed)
        auto word = [&](std::size_t at) {
            return uint32_t(node[at + 3]) << 24 | uint32_t(node[at + 2]) << 16 | uint32_t(node[at + 1]) << 8 | node[at];
        };
        std::array<std::pair<uint32_t, std::size_t>, 4> slots;
        for (std::size_t s = 0; s < 4; ++s) slots[s] = {word(0x100 + 0x200 * s + 0xDC), 0x100 + 0x200 * s};
        std::sort(slots.rbegin(), slots.rend());
        auto byte_of = [&](std::size_t slot_at, uint32_t x) { return node[slot_at + (x / 4) * 4 + (3 - x % 4)]; };
        if (say) { // (enemy 2's +7, the one seen wrong: what the real records say, and the made one)
            ++traced;
            const uint32_t x = 0x14 + 12 * 5 + 7, at = rec + x;
            std::printf("fix: seat %zu record at +%03x (count %u): real node %llu, its counts %u %u %u %u; enemy 2's +7 real %02x %02x %02x, "
                        "made %02x, its flags %08x\n",
                        seat, rec, next[(rec + 0xDC) / 4], (unsigned long long)b->second.seq, slots[0].first, slots[1].first,
                        slots[2].first, slots[3].first, byte_of(slots[0].second, x), byte_of(slots[1].second, x),
                        byte_of(slots[2].second, x), static_cast<uint8_t>(next[at / 4] >> (8 * (3 - at % 4))),
                        next[(rec + 0x14 + 12 * 5) / 4]);
        }
        // (the enemies' entries whole, as the real cabinet has them: each cabinet keeps its own of whether one is there
        // (one comes and goes at a slightly different moment on each) and of its +4 bytes. All zero in the newest three:
        // zero; else its flags word and +4 bytes where those three agree; its +8 sum (moving) left as made)
        auto word_of = [&](std::size_t slot_at, uint32_t x) {
            return uint32_t(byte_of(slot_at, x)) << 24 | uint32_t(byte_of(slot_at, x + 1)) << 16 | uint32_t(byte_of(slot_at, x + 2)) << 8 |
                   byte_of(slot_at, x + 3);
        };
        for (uint32_t k = 4; k < 12; ++k) {
            const uint32_t e = 0x14 + 12 * k;
            bool gone = true, same = true;
            for (int s = 0; s < 3; ++s)
                for (uint32_t i = 0; i < 12; i += 4) gone = gone && word_of(slots[static_cast<std::size_t>(s)].second, e + i) == 0;
            for (int s = 1; s < 3; ++s)
                for (uint32_t i = 0; i < 8; i += 4)
                    same = same && word_of(slots[static_cast<std::size_t>(s)].second, e + i) == word_of(slots[0].second, e + i);
            auto put = [&](uint32_t i, uint32_t v) {
                uint32_t& w = next[(rec + e + i) / 4];
                if (w != v) ++fixed_;
                w = v;
            };
            if (gone) put(0, 0), put(4, 0), put(8, 0);
            else if (same) put(0, word_of(slots[0].second, e)), put(4, word_of(slots[0].second, e + 4));
        }
        for (uint32_t x = 0; x < 0x200; ++x) {
            if (!learned_[x]) continue;
            if (x >= 0x14 + 12 * 4 && x < 0x14 + 12 * 12) continue; // (the enemies': above)
            // (a character's entry: only while it's there (its flags word not zero). A gone one's entry is all zero, as
            // the real cabinet sends it; its bytes from older records, where it still was, made one the real never sent)
            if (x >= 0x14 && x < 0x14 + 12 * 12 && next[(rec + 0x14 + 12 * ((x - 0x14) / 12)) / 4] == 0) continue;
            const uint8_t v = byte_of(slots[0].second, x);
            if (byte_of(slots[1].second, x) != v || byte_of(slots[2].second, x) != v) continue;
            const uint32_t at = rec + x, sh = 8 * (3 - at % 4);
            uint32_t& w = next[at / 4];
            if (static_cast<uint8_t>(w >> sh) != v) ++fixed_;
            w = (w & ~(0xFFu << sh)) | uint32_t{v} << sh;
        }
    }

    // And the block's header (its first 0x100 bytes: the link writes it into the network board from its variables):
    // the bytes seen to differ there, where the newest three real nodes agree, put into the made one as it goes
    // (`put(offset in the node, byte)`).
    template <class Put> void fix_header(std::size_t seat, Put&& put) {
        static const bool off = [] {
            const char* v = std::getenv("NODE_FIX");
            return !(v && v[0] == '1');
        }();
        if (off) return;
        std::lock_guard guard(lock_);
        const auto b = base_.find(seat);
        if (b == base_.end() || b->second.n < 3) return;
        const auto& r = b->second.recent;
        for (std::size_t p = 0; p < 0x100; ++p)
            if (learned_header_[p] && r[0][p] == r[1][p] && r[1][p] == r[2][p]) {
                put(p, r[0][p]);
                ++fixed_;
            }
    }

    struct Totals {
        uint64_t compared = 0, differed = 0;
    };
    Totals totals() const {
        std::lock_guard guard(lock_);
        return totals_;
    }
    // The bytes that differed most often (offset in the node: count), for the report.
    std::string report(std::size_t most = 12) const {
        std::lock_guard guard(lock_);
        char buf[512];
        std::snprintf(buf, sizeof buf,
                      "%llu packets compared, %llu differed; %llu bytes of made records taken from real ones; %llu made packets "
                      "sent as their real ones, %llu times gone back for one, %llu real ones sent again changed",
                      (unsigned long long)totals_.compared, (unsigned long long)totals_.differed, (unsigned long long)fixed_,
                      (unsigned long long)patched_, (unsigned long long)backs_, (unsigned long long)replaced_);
        std::string out = buf;
        std::snprintf(buf, sizeof buf, "; whole packets: %llu compared, %llu differed; %llu compared by count (numbered apart); %llu bytes of sums no game reads left out; %llu made with no real one of their count (%llu: none of their number came; %llu: it had another count); %llu of seats no machine sent for; %llu made twice",
                      (unsigned long long)whole_compared_, (unsigned long long)whole_differed_, (unsigned long long)repaired_,
                      (unsigned long long)unread_sums_, (unsigned long long)unpaired_, (unsigned long long)unpaired_none_,
                      (unsigned long long)unpaired_other_, (unsigned long long)unsent_, (unsigned long long)duplicates_);
        out += buf;
        std::snprintf(buf, sizeof buf, "; out of the team (spoken): %llu packets guessed, %llu guessed wrong; %llu made in runs gone back over, not compared",
                      (unsigned long long)guesses_, (unsigned long long)guesses_wrong_, (unsigned long long)forgotten_);
        out += buf;
        std::snprintf(buf, sizeof buf, "; %llu waited for at a switch (%.3f s, %llu never came)", (unsigned long long)spoken_waits_,
                      spoken_wait_s_, (unsigned long long)spoken_waits_out_);
        out += buf;
        std::vector<std::pair<uint64_t, std::size_t>> by;
        for (std::size_t i = 0; i < kNodeBytes; ++i)
            if (counts_[i]) by.emplace_back(counts_[i], i);
        std::sort(by.rbegin(), by.rend());
        if (!by.empty()) out += "; most often:";
        for (std::size_t k = 0; k < by.size() && k < most; ++k) {
            std::snprintf(buf, sizeof buf, " +%03zx (%llu)", by[k].second, (unsigned long long)by[k].first);
            out += buf;
        }
        return out;
    }
    // (tests: NODE_CHECK_LOG=N prints the first N differing packets, bytes and all; else the first 3 of each kind, 20 with
    // detailed logging (SPIKEOUT_NET_DEBUG): 40 such lines filled a player's log, issues #8 and #9; their count is in
    // report(), printed as the game ends)
    static uint64_t log_limit() {
        static const uint64_t n = [] {
            const char* v = std::getenv("NODE_CHECK_LOG");
            return v ? std::strtoull(v, nullptr, 0) : std::getenv("SPIKEOUT_NET_DEBUG") ? uint64_t{20} : uint64_t{3};
        }();
        return n;
    }

private:
    struct Whole { // (a whole packet, data frame or sync frame: its size and a hash of every byte)
        uint32_t size = 0;
        uint64_t hash = 0;
        bool data = false; // (a data frame: compared with its node's partner (compare), not by number)
        bool operator==(const Whole&) const = default;
    };
    static uint64_t hash(std::span<const uint8_t> data) {
        uint64_t h = 0xCBF29CE484222325ull;
        for (uint8_t v : data) h = (h ^ v) * 0x100000001B3ull;
        return h;
    }
    // (with rollback: a made packet compared only once its frame is settled here; one from a run on guesses is sent
    // again when the frame is run again. The lock held)
    bool waits(std::size_t seat, uint64_t seq) {
        if (!settled_) return false;
        const auto f = made_at_[seat].find(seq);
        if (f == made_at_[seat].end() || settled_(f->second)) return false;
        waiting_[seat].insert(seq);
        while (waiting_[seat].size() > kKept) waiting_[seat].erase(waiting_[seat].begin());
        return true;
    }
    void sweep() { // (the lock held)
        if (!settled_) return;
        for (auto& [seat, seqs] : waiting_)
            for (auto it = seqs.begin(); it != seqs.end();) {
                const auto f = made_at_[seat].find(*it);
                if (f != made_at_[seat].end() && !settled_(f->second)) break; // (in order: the rest are later)
                const uint64_t seq = *it;
                it = seqs.erase(it);
                compare_whole(seat, seq);
                compare(seat, seq);
            }
    }
    // The frame a packet leaves in, by its time; and the staying board's frame as one of a cabinet it makes leaves. The
    // simulated board's leave as the frame ends (its time past the end, the staying board's frames counted already): that
    // frame's, not the next one's. Taken for the next one's, a final packet went out only once the next frame was settled, which
    // a machine waiting for it at this one's end couldn't give: the room stood 4 s, net-cases g2o, 2026-12-23.
    uint64_t frame_of(uint64_t at) const {
        const uint64_t frame = frame_cycles_ ? at / frame_cycles_ : 0;
        return one_a_frame_ && frame ? frame - 1 : frame;
    }
    uint64_t frame_here() const {
        const uint64_t frame = frame_now_ ? frame_now_() : 0;
        return one_a_frame_ && frame ? frame - 1 : frame;
    }
    void compare_whole(std::size_t seat, uint64_t seq) { // (the lock held)
        if (waits(seat, seq)) return;
        const auto m = made_whole_[seat].find(seq);
        const auto r = real_whole_[seat].find(seq);
        if (m == made_whole_[seat].end() || r == real_whole_[seat].end()) return;
        if (m->second.data || r->second.data) return; // (a data frame's: with its node, compare)
        ++whole_compared_;
        if (!(m->second == r->second) && ++whole_differed_ <= log_limit())
            std::printf("node check: seat %zu packet %llu: the whole packet differs (%u bytes real, %u made)\n", seat + 1,
                        (unsigned long long)seq, r->second.size, m->second.size);
        made_whole_[seat].erase(m);
    }
    struct Base {
        Node node{};
        uint64_t seq = 0;
        bool have = false;
        std::deque<std::pair<uint64_t, Node>> finals; // (its last final ones, by their bytes' hash: what the next are XORed with)
        Node newest{};           // (the newest come by number (finals come after provisionals): a guess goes on from it)
        uint64_t newest_seq = 0;
        bool newest_have = false;
        uint64_t prev_seq = 0;   // (the one before it: its number and frames counter, a spoken seat's guess's pace)
        uint32_t prev_frames = 0;
        bool prev_have = false;
        std::array<Node, 3> recent{};
        uint64_t n = 0;
    };
    // A byte of a character entry's sum (+8..+11, sync_check_build 0x74808) that no game reads: the one reader is the
    // link's sync check (0x7435C, from 0x74284 only with two option bits of the link's control block set; a sum that
    // differs stops the game there for good), and it compares a character's sums only if either record has it in play
    // (its flags word's bit 0). A character out of play on both keeps its object's leftovers in its sum, each cabinet
    // its own (kSumFields): thousands of "node" problems in every one-board game, the made boards in step all along.
    static bool unread_sum(const Node& a, const Node& b, std::size_t i) {
        if (i < 0x100) return false;
        const std::size_t base = i - (i - 0x100) % 0x200, x = (i - 0x100) % 0x200;
        if (x < 0x14 || x >= 0x14 + 12 * 12 || (x - 0x14) % 12 < 8) return false;
        const std::size_t flags = base + 0x14 + (x - 0x14) / 12 * 12; // (the flags word's low byte: the node's words byte-reversed)
        return ((a[flags] | b[flags]) & 1) == 0;
    }
    // A node's link count (its header's +0x1C; the node's words byte-reversed).
    static uint32_t count_of(const Node& n) {
        return uint32_t(n[0x1C]) | uint32_t(n[0x1D]) << 8 | uint32_t(n[0x1E]) << 16 | uint32_t(n[0x1F]) << 24;
    }
    // (a node's packet as the game numbers it: its link count and its header's first word, a frame counter)
    static uint64_t key_of(const Node& n) {
        return uint64_t{count_of(n)} << 32 | (uint32_t(n[0]) | uint32_t(n[1]) << 8 | uint32_t(n[2]) << 16 | uint32_t(n[3]) << 24);
    }
    // (and with its header's +0x58, the sequence link_header_make bumps for every packet: two packets of one frame and
    // count told apart)
    static uint32_t seq_word(const Node& n) {
        return uint32_t(n[0x58]) | uint32_t(n[0x59]) << 8 | uint32_t(n[0x5A]) << 16 | uint32_t(n[0x5B]) << 24;
    }
    // (the partner in `side` of `node` (number `seq`) by the game's numbers: the one of the same number first, if its
    // numbers agree; then one whose sequence agrees too; then any of its count and frame word. Several packets can carry
    // one frame's numbers (copies of a node), and the first of them found was taken: those of the same number left
    // over, 6,000-12,000 made packets a game never paired, 2026-11-23)
    template <class Skip>
    static std::map<uint64_t, Node>::iterator partner(std::map<uint64_t, Node>& side, const Node& node, uint64_t seq, Skip skip) {
        const uint64_t want = key_of(node);
        if (const auto same = side.find(seq); same != side.end() && !skip(seq) && key_of(same->second) == want) return same;
        auto loose = side.end();
        for (auto it = side.begin(); it != side.end(); ++it) {
            if (skip(it->first) || key_of(it->second) != want) continue;
            if (seq_word(it->second) == seq_word(node)) return it;
            if (loose == side.end()) loose = it;
        }
        return loose;
    }
    // A made node and its real one compared, `seq` either's number (the one just come, or one whose frame settled):
    // paired by the game's numbers (key_of), not the ring's. A machine's packets to a cabinet and this one's to its copy
    // of it can come to be numbered apart (seen after a player joined in progress, the streams 2 packets apart, then 66):
    // compared by number, every byte that moves each frame differed, thousands of "node" problems in a game with every
    // board in step, 2026-11-23; paired only when the numbers disagreed, the made one wanted had been used already (2026-
    // 11-23, issue22.ps1 -OthersOne -JoinerOne: 821 problems, the made one 2 counts ahead). Either side kept until its
    // partner comes (trim: those left over counted, unpaired_); one with the same number and count, but not the same
    // frame word, compared as it is.
    void compare(std::size_t seat, uint64_t seq) { // (the lock held)
        auto& made = made_[seat];
        auto& real = real_[seat];
        auto& done = done_real_[seat];
        auto m = made.end();
        auto r = real.end();
        // (the stream's own numbering first: the made packet numbered s and the real one numbered s + the seat's offset,
        // learned from the first pair alike in every byte. A real cabinet that takes a long frame sends its last block
        // again (its player going out: the game's own pacing, docs/slow-players.md); its made copy, run on side runs,
        // doesn't. Paired by the game's numbers, that repeat matched the made packet of two frames before, alike, and
        // the made ones two counts ahead were never found wrong: no correction, the machines apart for good, g22o,
        // 2026-11-27. Compared by number, they differ, and the real ones are put in)
        if (one_a_frame_) { // (one a frame, numbered by the frames on every machine: by number alone. Paired by the game's
            // numbers, the first pair alike could be a packet and its neighbour (nothing moving yet), the stream then taken as
            // numbered one apart: 1,977 false "node" problems, g41o, 2026-12-23, and a spoken cabinet's packets put in one off)
            const auto ms = made.find(seq);
            const auto rs = real.find(seq);
            if (ms == made.end() || rs == real.end() || done.count(seq)) return;
            m = ms, r = rs;
        } else if (const auto off = offset_.find(seat); off != offset_.end()) {
            const auto ms = made.find(seq);
            const auto rs = real.find(seq + off->second);
            const auto ms2 = made.find(seq - off->second);
            if (ms != made.end() && rs != real.end() && !done.count(rs->first)) m = ms, r = rs;
            else if (const auto rs2 = real.find(seq); ms2 != made.end() && rs2 != real.end() && !done.count(seq)) m = ms2, r = rs2;
        }
        if (m == made.end())
        if (const auto here = real.find(seq); here != real.end() && !done.count(seq)) { // (a real one come: its made one)
            if (const auto it = partner(made, here->second, seq, [](uint64_t) { return false; }); it != made.end()) m = it, r = here;
            if (m == made.end()) // (the same number and count, come before it: compared as it is, whichever came last)
                if (const auto same = made.find(seq); same != made.end() && count_of(same->second) == count_of(here->second))
                    m = same, r = here;
        }
        if (m == made.end())
            if (const auto here = made.find(seq); here != made.end()) { // (a made one: its real one, not yet compared)
                if (const auto it = partner(real, here->second, seq, [&](uint64_t s) { return done.count(s) != 0; }); it != real.end())
                    m = here, r = it;
                if (m == made.end()) // (the same number and count: compared as it is)
                    if (const auto same = real.find(seq);
                        same != real.end() && !done.count(seq) && count_of(same->second) == count_of(here->second))
                        m = here, r = same;
                // (a second copy of a packet made already: the real one of its number compared with the first, its game
                // numbers the same (count, frame word, sequence). Left, it counted as never paired, 2026-11-23)
                if (m == made.end())
                    if (const auto same = real.find(seq); same != real.end() && done.count(seq) && key_of(same->second) == key_of(here->second) &&
                                                            seq_word(same->second) == seq_word(here->second)) {
                        ++duplicates_;
                        made.erase(here);
                        return;
                    }
            }
        if (m == made.end()) return; // (its partner not here yet)
        if (waits(seat, m->first)) return;
        if (const auto at = made_at_[seat].find(m->first); at != made_at_[seat].end() && not_the_rooms(seat, at->second)) {
            ++unsent_; // (made while that seat, or ours, was aside or not yet taken: no real one of the room's to compare it with)
            done.insert(r->first);
            made.erase(m);
            return;
        }
        const uint64_t made_seq = m->first;
        if (made_seq != r->first && repaired_++ == 0)
            std::printf("node check: seat %zu's packets numbered apart (real %llu, made %llu, count %u): paired by count\n", seat + 1,
                        (unsigned long long)r->first, (unsigned long long)made_seq, count_of(r->second));
        done.insert(r->first);
        { // (the whole packets of the two, paired with them)
            auto& made_whole = made_whole_[seat];
            const auto mw = made_whole.find(made_seq);
            const auto rw = real_whole_[seat].find(r->first);
            if (mw != made_whole.end() && rw != real_whole_[seat].end()) {
                ++whole_compared_;
                if (!(mw->second == rw->second) && ++whole_differed_ <= log_limit())
                    std::printf("node check: seat %zu packet %llu: the whole packet differs (%u bytes real, %u made)\n", seat + 1,
                                (unsigned long long)r->first, rw->second.size, mw->second.size);
                made_whole.erase(mw);
            }
        }
        ++totals_.compared;
        std::string bytes;
        std::size_t n = 0;
        for (std::size_t i = 0; i < kNodeBytes; ++i)
            if (m->second[i] != r->second[i]) {
                if (unread_sum(m->second, r->second, i)) {
                    ++unread_sums_;
                    continue;
                }
                ++counts_[i];
                if (i >= 0x100) { // (a record's byte: learned, as a big-endian offset in it)
                    const std::size_t x = (i - 0x100) % 0x200;
                    learned_[(x / 4) * 4 + (3 - x % 4)] = true;
                } else
                    learned_header_[i] = true; // (the header's: as the node has it)
                if (++n <= 12) {
                    char b[32];
                    std::snprintf(b, sizeof b, " +%03zx %02x/%02x", i, r->second[i], m->second[i]);
                    bytes += b;
                }
            }
        if (!n && !one_a_frame_ && !offset_.count(seat)) { // (the stream's numbering learned: the first pair alike in every byte)
            offset_[seat] = static_cast<int64_t>(r->first) - static_cast<int64_t>(made_seq);
            if (offset_[seat] != 0)
                std::printf("node check: seat %zu's real packets numbered %lld from the made ones\n", seat + 1,
                            static_cast<long long>(offset_[seat]));
        }
        if (n && ++totals_.differed <= log_limit()) {
            const auto at = made_at_[seat].find(made_seq); // (the frame it left in, +2)
            std::printf("node check: seat %zu packet %llu (frame %lld): %zu bytes differ (real/made):%s\n", seat + 1,
                        (unsigned long long)made_seq, at == made_at_[seat].end() ? -1ll : static_cast<long long>(at->second) - 2, n,
                        bytes.c_str());
        }
        if (n && problem_) { // (a problem bundle: tools/problem_report.hpp, one a minute at most)
            const auto at = made_at_[seat].find(made_seq);
            const uint64_t frame = at == made_at_[seat].end() || at->second < 2 ? 0 : at->second - 2;
            problem_("seat " + std::to_string(seat + 1) + "'s made packet " + std::to_string(made_seq) + ": " + std::to_string(n) +
                         " bytes differ from its real one (real/made):" + bytes,
                     frame);
        }
        if (n && run_again_ && correct_all_) { // (step 3: back to the frame it left in; the real one kept, put in as it's sent again)
            const auto f = made_frame_[seat].find(made_seq);
            if (f != made_frame_[seat].end()) back_to_ = std::min(back_to_, f->second ? f->second - 1 : 0); // (a frame more: to be sure)
        }
        made.erase(m); // (the real one kept: patch puts it in when this packet is sent again)
    }
    // A node's words (the network board's bytes: each of the game's words low byte first, as header_fix writes them).
    static uint32_t node_word(const Node& n, std::size_t at) {
        return uint32_t{n[at]} | uint32_t{n[at + 1]} << 8 | uint32_t{n[at + 2]} << 16 | uint32_t{n[at + 3]} << 24;
    }
    static void set_node_word(Node& n, std::size_t at, uint32_t v) {
        for (std::size_t k = 0; k < 4; ++k) n[at + k] = static_cast<uint8_t>(v >> (8 * k));
    }
    // (the lock held) A spoken seat's packet `seq` not come yet: its last real one moved on by the frames between (its
    // pace from its last two): its frames (+0x00) and header's number (+0x58) one up a frame. Its game out of the team
    // changes little else; a lost frame, a screen's change: a real one differing, put right then.
    bool guess(std::size_t from, uint64_t seq, Node& out) const {
        const auto b = base_.find(from);
        if (b == base_.end() || !b->second.have || seq <= b->second.seq) return false;
        // (its frames a packet number: from its last two real ones, as numbers run on its link (6 a frame with two
        // cabinets, 2026-11-27); none yet: one a frame every 6)
        const Base& base = b->second;
        uint64_t k = one_a_frame_ ? seq - base.seq : (seq - base.seq) / 6;
        if (!one_a_frame_ && base.prev_have && base.seq > base.prev_seq) {
            const uint64_t frames = static_cast<uint32_t>(node_word(base.node, 0x00) - base.prev_frames), numbers = base.seq - base.prev_seq;
            if (frames && frames < numbers) k = ((seq - base.seq) * frames + numbers / 2) / numbers;
        }
        out = b->second.node;
        if (!k) return true;
        // (its records: out of sync, its link writes none (link_record_make only with sync_flag's bits 0-1, docs:
        // link-study), its counts at +0xDC standing still, 2026-11-27. But a cabinet whose handshake still runs writes its
        // idle record each count (link_record_idle 0x6DB14, the same tail): its slot of its count holds that count. Then
        // each count it moves on, that count's slot: the one before's, its count (+0xDC), its slot (+0xD9) and its
        // buttons (+0x04, as this machine has them: buttons_). Left as they were, 58% of the guesses were wrong, 1,300
        // goings back in 2,200 frames and the room at 26 frames a second, net-cases g28o, 2026-11-28)
        const uint32_t count = node_word(out, 0x1C);
        const auto record = [](uint32_t c) { return static_cast<std::size_t>(0x100 + 0x200 * (c & 3)); };
        const bool writes = node_word(out, record(count) + 0xDC) == count;
        set_node_word(out, 0x00, node_word(out, 0x00) + static_cast<uint32_t>(k));
        set_node_word(out, 0x1C, count + static_cast<uint32_t>(k)); // (its count: one up a frame too)
        set_node_word(out, 0x58, node_word(out, 0x58) + static_cast<uint32_t>(k));
        if (writes)
            for (uint32_t c = count + 1; c <= count + static_cast<uint32_t>(k); ++c) {
                const std::size_t to = record(c), was = record(c - 1);
                std::copy(out.begin() + static_cast<std::ptrdiff_t>(was), out.begin() + static_cast<std::ptrdiff_t>(was + 0x200),
                          out.begin() + static_cast<std::ptrdiff_t>(to));
                set_node_word(out, to + 0xDC, c);
                set_node_word(out, to + 0xD8, (node_word(out, to + 0xD8) & 0xFF00FFFFu) | ((c & 3u) << 16));
                // (its buttons word, 0x100100, is latched by the video interrupt at a frame's end (0x5100, from 0x4878),
                // and the link writes the record at the start of the next frame's pass: a record of frame F holds frame
                // F-1's buttons. Measured too, g28o: F-1 6% of the guesses wrong, F 16%, F+1 24%, F-2 19%)
                if (buttons_ && frame_now_)
                    if (const uint64_t at = frame_here() - (count + k - c); at > 0)
                        if (const auto held = buttons_(from, at - 1)) set_node_word(out, to + 0x04, *held);
            }
        return true;
    }
    // Whether two nodes of a seat out of the team differ in what the others' code reads (tools/self_spoken.hpp): its
    // whole header, and of each record its read words. Word-aligned: the same offsets in a node. (Its count +0x1C too:
    // unread while it is out of sync, but read at the frame its join puts it back in sync (the wait rule, link_frame_sync);
    // a stale one taken there was never put right, and the boards' links parted: real records idle, copies' full,
    // 2026-11-27, net-cases g27o)
    static bool read_differs(const Node& a, const Node& b) {
        for (std::size_t i = 0; i < 0x100; ++i)
            if (a[i] != b[i]) return true;
        for (std::size_t s = 0; s < 4; ++s)
            for (const auto& [lo, hi] : self_spoken::kRead)
                for (std::size_t i = 0x100 + 0x200 * s + lo; i < 0x100 + 0x200 * s + hi; ++i)
                    if (a[i] != b[i]) return true;
        return false;
    }
    // (the lock held) Seat `seat`'s made packets that left in frame `frame` or later dropped, not compared: a run left
    // behind (departed: a going back).
    void forget_made_from(std::size_t seat, uint64_t frame) {
        auto& frames = made_frame_[seat];
        for (auto it = frames.begin(); it != frames.end();) {
            if (it->second < frame) { ++it; continue; }
            const uint64_t seq = it->first;
            made_[seat].erase(seq), made_whole_[seat].erase(seq), made_at_[seat].erase(seq), waiting_[seat].erase(seq);
            used_[seat].erase(seq);
            confirm(seat, seq); // (a run left behind: its guesses with it)
            ++forgotten_;
            it = frames.erase(it);
        }
    }
    // (the lock held) A guessed packet's frame settled as far as its guess goes (InputTable::packet_confirmed).
    void confirm(std::size_t seat, uint64_t seq) {
        auto& frames = guess_frame_[seat];
        const auto it = frames.find(seq);
        if (it == frames.end()) return;
        const uint64_t frame = it->second;
        frames.erase(it);
        if (on_confirm_) on_confirm_(frame);
    }
    void confirm_all(std::size_t seat) {
        auto& frames = guess_frame_[seat];
        while (!frames.empty()) confirm(seat, frames.begin()->first);
    }
    // (the lock held: a going back asked, called with it let go)
    void go_back(std::unique_lock<std::mutex>& guard) {
        if (back_to_ == ~0ull) return;
        const uint64_t frame = std::exchange(back_to_, ~0ull);
        ++backs_;
        const auto run_again = run_again_;
        static const bool say = std::getenv("NODE_CHECK_DEBUG") != nullptr; // (tests: each going back asked)
        if (say) std::printf("node check: back to frame %llu asked (the board at %llu)\n", (unsigned long long)frame,
                             frame_now_ ? (unsigned long long)frame_now_() : 0ull);
        guard.unlock();
        if (run_again) run_again(frame);
    }
    template <class T> static void trim(std::map<uint64_t, T>& kept, uint64_t seq) {
        while (!kept.empty() && kept.begin()->first + kKept < seq) kept.erase(kept.begin());
    }
    static void trim_set(std::set<uint64_t>& kept, uint64_t seq) {
        while (!kept.empty() && *kept.begin() + kKept < seq) kept.erase(kept.begin());
    }
    // (the lock held: made nodes kept until compared, those never paired counted as they go)
    void trim_made(std::size_t seat, uint64_t seq) {
        auto& kept = made_[seat];
        while (!kept.empty() && kept.begin()->first + kKept < seq) {
            const auto& [s, node] = *kept.begin();
            const auto r = real_[seat].find(s);
            const bool none = r == real_[seat].end();
            const auto made_frame = made_at_[seat].find(s);
            const auto from = seat_from_.find(seat);
            const bool before_seat = from != seat_from_.end() && made_frame != made_at_[seat].end() && made_frame->second < from->second + 2;
            const bool joining = seat < joining_.size() && joining_[seat];
            // (and this machine still catching up, or the packet from before its own seat's frame: the real ones of those
            // frames went by before it made them)
            const auto own = seat_from_.find(local_);
            const bool own_before = (local_ < joining_.size() && joining_[local_]) ||
                                    (own != seat_from_.end() && made_frame != made_at_[seat].end() && made_frame->second < own->second + 2);
            if ((none && real_[seat].empty()) || before_seat || own_before || (none && joining) ||
                (made_frame != made_at_[seat].end() && made_aside(seat, made_frame->second))) { // (no machine sending that seat's nodes: an empty seat, or one still
                // joining; or made before its player's seat frame, its machine catching up)
                ++unsent_;
                kept.erase(kept.begin());
                continue;
            }
            ++unpaired_, ++(none ? unpaired_none_ : unpaired_other_);
            if ((none ? unpaired_none_ : unpaired_other_) <= log_limit()) {
                const auto at = made_at_[seat].find(s);
                std::printf("node check: seat %zu's made packet %llu (count %u, frame %lld) never paired: %s\n", seat + 1,
                            (unsigned long long)s, count_of(node), at == made_at_[seat].end() ? -1ll : static_cast<long long>(at->second) - 2,
                            none ? "no real one of its number came"
                                 : ("the real one of its number has count " + std::to_string(count_of(r->second)) +
                                    (done_real_[seat].count(s) ? ", paired with another made one" : ", never compared")).c_str());
                // (and their frame words and sequences, and the made one of the real one's count, if kept: pairs that
                // the game's numbers should have made, what in them differs)
                if (!none) {
                    const auto w = [](const Node& n) { return uint32_t(n[0]) | uint32_t(n[1]) << 8 | uint32_t(n[2]) << 16 | uint32_t(n[3]) << 24; };
                    std::printf("  made: frame word %08x, sequence %08x; real: frame word %08x, sequence %08x", w(node), seq_word(node),
                                w(r->second), seq_word(r->second));
                    for (const auto& [ms, mn] : kept)
                        if (count_of(mn) == count_of(r->second)) {
                            std::printf("; made %llu of its count: frame word %08x, sequence %08x", (unsigned long long)ms, w(mn), seq_word(mn));
                            break;
                        }
                    std::printf("\n");
                }
            }
            kept.erase(kept.begin());
        }
    }
    void trim_real(std::size_t seat, uint64_t seq) {
        if (spoken_.count(seat)) { // (kept until used: kSpokenKept)
            auto& kept = real_[seat];
            const auto u = spoken_used_.find(seat);
            const uint64_t used = u == spoken_used_.end() ? 0 : u->second;
            while (!kept.empty() && kept.begin()->first + kKept < seq && (kept.begin()->first <= used || kept.begin()->first + kSpokenKept < seq))
                kept.erase(kept.begin());
        } else
            trim(real_[seat], seq);
        auto& done = done_real_[seat];
        while (!done.empty() && *done.begin() + 2 * kKept < seq) done.erase(done.begin()); // (twice as long: trim_made asks)
    }

    mutable std::mutex lock_;
    net::Session* session_ = nullptr;
    std::function<void(uint64_t, std::vector<uint8_t>)> send_; // (tests: set_sending)
    std::size_t boards_ = 0, local_ = 0;
    bool making_ = false, one_a_frame_ = false; // (set_making, set_one_a_frame)
    Node last_sent_{}; // (our last final one, and its bytes' hash: pack)
    uint64_t last_sent_hash_ = 0, since_whole_ = 0;
    bool sent_any_ = false;
    struct Outgoing { // (one of our own packets, waiting for its frame to settle)
        uint64_t frame = 0;
        bool data_frame = false;
        Node node{};
        Whole whole;
    };
    std::map<uint64_t, Outgoing> outgoing_;
    std::function<bool(uint64_t)> settled_;
    uint64_t frame_cycles_ = 0;
    std::map<std::size_t, std::map<uint64_t, uint64_t>> made_at_; // (seat: packet number, the frame it arrives in)
    std::map<std::size_t, std::set<uint64_t>> waiting_;           // (seat: packets compared once their frames settle)
    // (its datagram: [kind 0 whole / 1 XOR with our last final one / 2 hash only, + kProvisional][that one's hash][size][hash][node].
    // Only with a final one, named by its bytes. Was: with the last sent, provisional or final, named by its number, and a number
    // can be sent more than once (a provisional one, then its final one): one XORed with an earlier version of its own number was
    // put on itself again as its second copy came (each is sent twice), its bytes and those after it wrong until the next whole
    // one, on every machine the same: the false "node" problems of g23, g24, g36, g39 (0 to 44 a run), and of a cabinet spoken
    // for, wrong packets taken as its real ones, 2026-12-23)
    static constexpr uint8_t kProvisional = 0x40; // (sent as it left, before its frame settled: set_send_now)
    std::vector<uint8_t> pack(const Outgoing& out, bool provisional = false) { // (the lock held)
        std::vector<uint8_t> head(21), packed;
        uint8_t kind = 2;
        if (out.data_frame) {
            std::vector<uint8_t> raw(kNodeBytes);
            const bool whole = !sent_any_ || (!provisional && ++since_whole_ >= kWholeEvery);
            if (whole && !provisional) since_whole_ = 0;
            for (std::size_t i = 0; i < kNodeBytes; ++i) raw[i] = whole ? out.node[i] : static_cast<uint8_t>(out.node[i] ^ last_sent_[i]);
            const uint64_t base = last_sent_hash_;
            if (!provisional) last_sent_ = out.node, last_sent_hash_ = hash(last_sent_), sent_any_ = true;
            packed = net::compress(raw);
            kind = whole ? 0 : 1;
            for (int k = 0; k < 8; ++k) head[1 + k] = static_cast<uint8_t>(base >> (8 * k));
        }
        head[0] = static_cast<uint8_t>(kind | (provisional ? kProvisional : 0));
        for (int k = 0; k < 4; ++k) head[9 + k] = static_cast<uint8_t>(out.whole.size >> (8 * k));
        for (int k = 0; k < 8; ++k) head[13 + k] = static_cast<uint8_t>(out.whole.hash >> (8 * k));
        packed.insert(packed.begin(), head.begin(), head.end());
        return packed;
    }
    std::map<std::size_t, Base> base_;
    std::map<std::size_t, std::map<uint64_t, Node>> made_, real_;
    std::map<std::size_t, std::map<uint64_t, uint64_t>> made_frame_; // (seat: packet number, the frame it left in)
    std::map<std::size_t, std::map<uint64_t, Whole>> made_whole_, real_whole_;
    uint64_t whole_compared_ = 0, whole_differed_ = 0;
    std::function<void(uint64_t)> run_again_;
    bool correct_all_ = false, send_now_ = false; // (set_correct_all, set_send_now)
    std::set<std::size_t> spoken_;                // (set_spoken)
    std::map<std::size_t, std::map<uint64_t, Node>> used_; // (spoken seats: packet number, what left for it (a guess or a version of its real one))
    std::map<std::size_t, std::map<uint64_t, Node>> provisional_; // (provisional ones come for a seat not spoken for (yet))
    std::map<std::size_t, std::set<uint64_t>> final_; // (spoken seats: the packets whose final one has come)
    std::map<std::size_t, std::map<uint64_t, uint64_t>> guess_frame_; // (spoken seats: a guess that left, its frame: not settled)
    std::function<void(uint64_t)> on_guess_, on_confirm_;             // (set_guess_settling)
    std::map<std::size_t, uint64_t> last_seq_;   // (patch: the newest packet number from each seat)
    uint64_t guesses_ = 0, guesses_wrong_ = 0;
    std::map<std::size_t, uint64_t> last_made_frame_; // (departed: each seat's last made packet's frame, a going back seen)
    uint64_t forgotten_ = 0;                          // (made packets of runs left behind, not compared)
    std::function<void(const std::string&, uint64_t)> problem_;
    std::function<uint64_t()> frame_now_;
    std::function<bool(uint64_t)> may_guess_; // (set_may_guess)
    std::condition_variable came_;           // (a spoken seat's real node come: patch's wait)
    static constexpr int kSpokenWaitMs = 2000; // (its machine silent this long: guessed after all)
    uint64_t spoken_waits_ = 0, spoken_waits_out_ = 0;
    std::map<std::size_t, uint64_t> spoken_used_; // (each spoken seat's newest real packet number taken in: trim_real)
    std::set<std::size_t> ended_;  // (seats whose player has gone: seat_ended)
    std::set<std::size_t> silent_; // (spoken seats whose wait ran out: not waited for again until one of theirs comes)
    double spoken_wait_s_ = 0;
    std::function<std::optional<uint32_t>(std::size_t, uint64_t)> buttons_; // (set_buttons)
    uint64_t back_to_ = ~0ull, backs_ = 0, patched_ = 0, replaced_ = 0;
    uint64_t repaired_ = 0; // (compared by count: numbered apart)
    uint64_t unread_sums_ = 0; // (bytes of sums no game reads: unread_sum)
    uint64_t unpaired_ = 0;    // (made nodes gone with no real one of their numbers: trim_made)
    uint64_t unpaired_none_ = 0, unpaired_other_ = 0; // (of those: no real node of that number at all; one of another count)
    uint64_t unsent_ = 0, duplicates_ = 0; // (made nodes of seats no machine sends for: empty or joining; second copies)
    std::map<std::size_t, uint64_t> seat_from_; // (seat_taken)
    std::map<std::size_t, int64_t> offset_; // (each seat's real packets' numbers less the made ones': compare, learned once)
    std::map<std::size_t, std::vector<std::pair<uint64_t, uint64_t>>> aside_; // (seat_aside: from, until taken again)
    // (the lock held: a made packet of `seat`'s, its frame +2 `at`, from a frame that seat (or this machine's own) was aside)
    bool made_aside(std::size_t seat, uint64_t at) const {
        auto in = [&](std::size_t s) {
            const auto it = aside_.find(s);
            if (it == aside_.end()) return false;
            for (const auto& [from, until] : it->second)
                if (at >= from + 2 && (until == UINT64_MAX || at < until + 2)) return true;
            return false;
        };
        return in(seat) || in(local_);
    }
    // (the lock held: a made packet of `seat`'s, its frame +2 `at`, not the room's to compare: from before that seat was
    // taken (its machine catching up), or before ours was (or ours still joining), or while either was aside. Was told
    // only to trim_made; compared, a joiner's catch-up frames were "node" problems, net-cases g21e, 2026-11-28)
    bool not_the_rooms(std::size_t seat, uint64_t at) const {
        const auto from = seat_from_.find(seat);
        if (from != seat_from_.end() && at < from->second + 2) return true;
        if (local_ < joining_.size() && joining_[local_]) return true;
        if (seat < joining_.size() && joining_[seat]) return true; // (its machine still joining: its nodes its catch-up's)
        const auto own = seat_from_.find(local_);
        if (own != seat_from_.end() && at < own->second + 2) return true;
        return made_aside(seat, at);
    }
    std::vector<bool> joining_; // (seats_joining)
    std::map<std::size_t, std::set<uint64_t>> done_real_; // (seat: the real nodes compared already)
    std::array<uint64_t, kNodeBytes> counts_{};
    Totals totals_;
    // (step 2: the bytes of a record taken from the real ones when lasting; keep_: those known to be each cabinet's own,
    // learned_: those seen to differ (big-endian byte offsets in a record, 0x200 bytes))
    std::array<bool, 0x200> keep_ = [] {
        std::array<bool, 0x200> k{};
        for (uint32_t c = 4; c < 12; ++c)
            for (uint32_t i = 4; i < 8; ++i) k[0x14 + 12 * c + i] = true;
        return k;
    }();
    std::array<bool, 0x200> learned_{};
    std::array<bool, 0x100> learned_header_{};
    uint64_t fixed_ = 0;
};

} // namespace tools
