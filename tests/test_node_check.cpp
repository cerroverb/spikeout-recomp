// One board a PC: the packets of a cabinet spoken for by its machine (tools/node_check.hpp) once its player has gone
// (net-cases g47o, 2026-12-19).
#include "test.hpp"

#include "../tools/node_check.hpp"

#include <chrono>
#include <cstdint>
#include <set>
#include <vector>

namespace {
using tools::NodeCheck;

// A real node as its machine sends it, whole (NodeCheck::pack).
std::vector<uint8_t> whole(uint8_t fill) {
    std::vector<uint8_t> out(21);
    const auto packed = net::compress(std::vector<uint8_t>(NodeCheck::kNodeBytes, fill));
    out.insert(out.end(), packed.begin(), packed.end());
    return out;
}

// Seat 2 (index 1) of three spoken for on machine 1, its frames with a guess not settled counted.
struct Spoken {
    NodeCheck check;
    std::multiset<uint64_t> unsettled;
    uint64_t frame = 100;
    bool may_guess = true;
    int backs = 0;
    Spoken() {
        check.set(3, 0);
        check.set_making(true);
        check.set_correcting([this](uint64_t) { ++backs; }, [this] { return frame; });
        check.set_may_guess([this](uint64_t) { return may_guess; });
        check.set_guess_settling([this](uint64_t f) { unsettled.insert(f); }, [this](uint64_t f) { unsettled.erase(unsettled.find(f)); });
        check.set_spoken(1, true);
    }
    uint8_t leaves(uint64_t seq) { // (a packet of its link: what it carries as it leaves)
        std::vector<uint8_t> data(NodeCheck::kNodeBytes + 16, 0);
        check.patch(1, seq, data);
        check.departed(2, seq, 0, data);
        return data[0x80];
    }
};
} // namespace

TEST_CASE("node check: a gone player's guessed packets settle at once, and later ones never hold a frame") {
    Spoken s;
    s.check.received(1, 600, whole(7));
    CHECK_EQ(s.leaves(600), 7);
    CHECK(s.unsettled.empty());
    s.frame = 101;
    s.leaves(606);
    CHECK_EQ(s.unsettled.size(), 1u); // (guessed: its real one may come)
    s.check.seat_ended(1);
    CHECK(s.unsettled.empty());
    s.frame = 102;
    CHECK_EQ(s.leaves(612), 7); // (its last real one moved on)
    CHECK(s.unsettled.empty());
    // (one still on its way: not taken in, nothing gone back for)
    s.check.received(1, 606, whole(9));
    CHECK_EQ(s.backs, 0);
    s.frame = 103;
    CHECK_EQ(s.leaves(618), 7);
}

TEST_CASE("node check: a gone player's packet isn't waited for where none may be guessed") {
    Spoken s;
    s.check.received(1, 600, whole(7));
    s.check.seat_ended(1);
    s.may_guess = false;
    const auto t0 = std::chrono::steady_clock::now();
    s.leaves(606);
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1000)); // (2 s waited for otherwise)
}

TEST_CASE("node check: its seat taken again, its packets are guessed and put right as anyone's") {
    Spoken s;
    s.check.received(1, 600, whole(7));
    s.check.seat_ended(1);
    s.check.seat_taken(1, 101);
    s.frame = 102;
    s.leaves(612);
    CHECK_EQ(s.unsettled.size(), 1u);
    s.check.received(1, 612, whole(9));
    CHECK(s.unsettled.empty());
    CHECK_EQ(s.backs, 1);
}

TEST_CASE("node check: a silent machine's packets are waited for once, not again each frame it is said to be spoken for") {
    Spoken s;
    s.check.received(1, 600, whole(7));
    s.may_guess = false;
    s.leaves(606); // (waited for in full: never came, guessed)
    const auto t0 = std::chrono::steady_clock::now();
    for (uint64_t k = 1; k <= 3; ++k) {
        s.frame += 1;
        s.check.set_spoken(1, true); // (as the rules say it, once a frame)
        s.leaves(606 + 6 * k);
    }
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1000));
}

TEST_CASE("node check: a final packet come before its cabinet was spoken for holds no frame") {
    Spoken s;
    s.check.set_spoken(1, false); // (still made here)
    s.check.received(1, 600, whole(7)); // (its final one: it never comes again)
    s.check.set_spoken(1, true);
    CHECK_EQ(s.leaves(600), 7);
    CHECK(s.unsettled.empty());
}

// A machine whose cabinet is out of the team sends each packet as it leaves (provisional) and again once its frame settles (final),
// each datagram twice (net::Session::send_node). A packet sent again with its own number was XORed with its first version, and the
// second copy put that on itself again: wrong bytes, final ones too, on every machine (net-cases g24o, 2026-12-23).
TEST_CASE("node check: a packet sent again with its number comes as it was sent, both copies of each datagram") {
    NodeCheck from, to;
    from.set(3, 1);
    uint64_t settled = 0;
    from.set_settled([&](uint64_t frame) { return frame <= settled; }, 1000);
    from.set_send_now(true);
    to.set(3, 0);
    to.set_making(true);
    to.set_correcting([](uint64_t) {}, [] { return uint64_t{100}; });
    to.set_spoken(1, true);
    std::vector<std::pair<uint64_t, std::vector<uint8_t>>> sent;
    from.set_sending([&](uint64_t seq, std::vector<uint8_t> p) { sent.emplace_back(seq, std::move(p)); });
    const auto leaves = [&](uint64_t seq, uint8_t fill) {
        std::vector<uint8_t> data(NodeCheck::kNodeBytes + 16, fill);
        from.departed(2, seq, seq * 1000, data);
    };
    const auto comes = [&](bool lose_one) { // (all of it twice; `lose_one`: neither copy of the first)
        for (std::size_t k = lose_one ? 1 : 0; k < sent.size(); ++k)
            for (int copy = 0; copy < 2; ++copy) to.received(1, sent[k].first, sent[k].second);
        sent.clear();
    };
    const auto taken = [&](uint64_t seq) { // (what it carries as it leaves the receiving machine's copy of that board)
        std::vector<uint8_t> data(NodeCheck::kNodeBytes + 16, 0);
        to.patch(1, seq, data);
        return data[0x80];
    };
    leaves(10, 1), settled = 10, leaves(11, 2);
    comes(false);
    for (uint64_t seq = 12; seq < 40; ++seq) {
        leaves(seq, uint8_t(seq * 3)); // (provisional, on a guess)
        leaves(seq, uint8_t(seq * 5)); // (run again: provisional again, its number the same)
        settled = seq;
        leaves(seq + 1, uint8_t(seq * 7)); // (and final, as the next leaves)
        comes(seq % 5 == 0);
        CHECK_EQ(int(taken(seq)), int(uint8_t(seq * 5)));
    }
}

TEST_CASE("node check: a packet waited for in a switch's window is guessed once guessing is allowed again") {
    Spoken s; // (a player vanished as the window began: let go once it is quiet, one_board::Game::may_guess, net-cases g47o)
    s.check.received(1, 600, whole(7));
    int asked = 0;
    s.check.set_may_guess([&](uint64_t) { return ++asked > 4; });
    const auto t0 = std::chrono::steady_clock::now();
    s.leaves(606);
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1000)); // (2 s otherwise)
    s.check.set_may_guess([&](uint64_t) { return ++asked < 0; });
    s.frame = 101;
    s.check.received(1, 612, whole(9));
    CHECK_EQ(s.leaves(612), 9);
}

TEST_CASE("node check: a real packet come as it is asked whether to guess is put in, not guessed over") {
    Spoken s;
    s.check.received(1, 600, whole(7));
    s.check.set_may_guess([&](uint64_t) {
        s.check.received(1, 606, whole(9)); // (between the look for it and the guess)
        return true;
    });
    CHECK_EQ(s.leaves(606), 9);
    CHECK(s.unsettled.empty());
}
