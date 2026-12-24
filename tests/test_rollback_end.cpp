// Rollback switched off in play (tools/rollback_end.hpp): a player stepping aside, or its cabinet not taken after all,
// with guesses not settled yet (net-cases g38e, 2026-12-13).
#include "test.hpp"

#include "../tools/input_table.hpp"
#include "../tools/rollback_end.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

namespace {
using In = tools::InputTable::Inputs;
const In none{0xFF, 0xFF, 0xFF, 0xFF}, punch{0xFE, 0xFF, 0xFF, 0xFF};
using Step = tools::RollbackEnd::Step;
} // namespace

TEST_CASE("rollback's end: not off while a guess is out, nor while a wrong one is to be gone back for") {
    tools::InputTable t(2);
    for (uint64_t f = 1; f <= 120; ++f) t.set(0, f, none); // (our own, held: all in)
    for (uint64_t f = 1; f <= 100; ++f) t.set(1, f, none);
    const auto settled = [&](uint64_t f) { return t.all_set(f, 2) && t.wrong_from() > f; };
    bool guessed = false;
    for (uint64_t f = 101; f <= 106; ++f) t.guess(1, f, 12, guessed); // (run ahead of the other player to 106)
    CHECK(guessed);

    tools::RollbackEnd end;
    CHECK(!end.ending());
    CHECK(end.may_guess(106));
    CHECK(end.frame_end(106, settled) == Step::none);
    end.begin(106);
    CHECK(end.ending());
    CHECK(end.may_guess(108)); // (another board may be there already)
    CHECK(!end.may_guess(109));
    CHECK(end.frame_end(107, settled) == Step::waiting);
    for (uint64_t f = 101; f <= 103; ++f) t.set(1, f, none);
    t.set(1, 104, punch); // (the guess of 104 wrong, found after the end began)
    for (uint64_t f = 105; f <= 110; ++f) t.set(1, f, none);
    CHECK_EQ(t.wrong_from(), 104u);
    CHECK(end.frame_end(109, settled) == Step::waiting); // (every input in, but not gone back yet)
    t.forget_guesses_after(103);                         // (gone back)
    CHECK(end.frame_end(109, settled) == Step::done);
    CHECK(!end.ending());
    CHECK(end.may_guess(109)); // (on again when rollback is)
    CHECK(end.frame_end(110, settled) == Step::none);
}

TEST_CASE("rollback's end: a guess never settled doesn't hold it for good; begun twice, the first stands") {
    tools::RollbackEnd end;
    end.begin(100);
    end.begin(150);
    CHECK_EQ(end.at(), 103u);
    const auto never = [](uint64_t) { return false; };
    CHECK(end.frame_end(103 + tools::RollbackEnd::kMost - 1, never) == Step::waiting);
    CHECK(end.frame_end(103 + tools::RollbackEnd::kMost, never) == Step::gave_up);
    CHECK(!end.ending());
}

TEST_CASE("input table: a frame let go is never settled, and said so; a held one is") {
    tools::InputTable t(2);
    for (uint64_t f = 10; f <= 100; ++f) t.set(0, f, none), t.set(1, f, none);
    CHECK(!t.let_go(50, 2));
    t.forget_before(0, 60);
    CHECK(t.let_go(50, 2));
    CHECK(!t.all_set(50, 2));
    CHECK(!t.let_go(60, 2));
    CHECK(t.all_set(60, 2));
    CHECK(!t.let_go(101, 2)); // (not in yet: waited for)
    t.hold_from(0, 40, none);
    CHECK(!t.let_go(50, 2)); // (held: known whatever was let go)
}

// One board's made cabinets ask for a button word as it may be coming in (Game's held): asked as get() and next(), one set between
// the two read as none held (net-cases g20o, 2026-12-24). Frames set on one thread, each asked for on another as it comes.
TEST_CASE("input table: inputs asked for as they come in are there or still to come, never neither") {
    constexpr uint64_t kFrames = 200000;
    tools::InputTable table(1);
    std::atomic<uint64_t> asked{0};
    std::thread sets([&] {
        for (uint64_t f = 0; f < kFrames; ++f) {
            while (asked.load(std::memory_order_acquire) < f) {}
            table.set(0, f, {});
        }
    });
    uint64_t neither = 0;
    for (uint64_t f = 0; f < kFrames; ++f) {
        asked.store(f, std::memory_order_release);
        for (;;) {
            bool coming = false;
            const auto in = table.get(0, f, coming);
            if (in) break;
            if (!coming && ++neither) break;
        }
    }
    asked.store(kFrames);
    sets.join();
    CHECK_EQ(neither, uint64_t{0});
    bool coming = true;
    table.forget_before(0, 100);
    CHECK(!table.get(0, 50, coming)); // (let go: none, and none coming)
    CHECK(!coming);
}

TEST_CASE("input table: a wait where none may be guessed ends as a player's machine goes quiet") {
    tools::InputTable table(2);
    table.set(0, 0, {}), table.set(1, 0, {});
    std::thread quiet([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        table.set_quiet(1, true);
    });
    const auto t0 = std::chrono::steady_clock::now();
    CHECK(!table.wait_unless_quiet(1, 1));
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(900));
    quiet.join();
    table.set_quiet(1, false), table.set(1, 1, {});
    CHECK(table.wait_unless_quiet(1, 1).has_value());
}
