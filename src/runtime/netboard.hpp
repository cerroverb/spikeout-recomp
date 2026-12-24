// Network board (the cabinet link), simulated at a high level.
//
// Adapted from Supermodel's Src/Network/SimNetBoard.cpp and the network
// board cases of Src/Model3/Model3.cpp:
//   Copyright 2011-2020 Bart Trzynadlowski, Nik Henson, Ian Curtis,
//   Harry Tuttle, and Spindizzi. GPL-3.0-or-later.
//
// Every Spikeout cabinet has one, even when it plays alone: a lone cabinet
// is a ring of one, its link output fed back to its input. The board's own
// 68000 isn't emulated; instead, once a frame, run_frame() does what its
// firmware does for "type one" games (Spikeout, Daytona 2, Scud Race, ...):
// a start-up handshake through two status registers, then each frame it
// sends this cabinet's segment of comm RAM around the ring and swaps the
// comm RAM banks.
//
// Memory layout follows Supermodel's exactly, as stored on its
// little-endian host, so the byte-order quirks of the 16-bit board on the
// 32-bit bus come out the same:
//   0xC0000000  comm RAM, 64 KB, two banks (the CPU sees one, the board
//               fills the other)
//   0xC0010000  I/O registers, 16-bit, index (addr & 0x1FF) / 2:
//               0x00 IRQ 2 acknowledge flags, 0x88/0x8A status 0/1,
//               0xC0 run control (0 resets and stops, anything else runs)
//   0xC0020000  net RAM, 64 KB of 16-bit words, one per 32-bit CPU word
#pragma once

#include "runtime/watched_memory.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace m3 {

class State;

// The ring's second pass (CommBoard, CommBoardOptions::ring_second_pass): a packet of the emulation's own, not the
// firmware's, starting with these 8 bytes, then the hop from the master (1 byte), the data frame's receive offset,
// receive size and a node's part (2 bytes each, little-endian), the ring's cabinets (1 byte, 0 not known yet), the
// master's logic count in its part of the exchange (4 bytes, little-endian; CommBoardOptions::count_matched), then the
// stream as the sender passes it on.
inline constexpr uint8_t kRingPassMagic[8] = {'M', '3', 'R', 'I', 'N', 'G', 'P', '3'};
inline constexpr std::size_t kRingPassHeader = 20;
inline constexpr std::size_t kRingPassNodes = 15, kRingPassCount = 16;
inline bool ring_pass(const uint8_t* data, std::size_t size) {
    if (size < kRingPassHeader) return false;
    for (std::size_t i = 0; i < 8; ++i)
        if (data[i] != kRingPassMagic[i]) return false;
    return true;
}
inline bool ring_pass(const std::vector<uint8_t>& p) { return ring_pass(p.data(), p.size()); }

// A cut-through ring's relay (CommBoardOptions::cut_through): the rest of a node's data frame after its own part, a
// part at a time: these 8 bytes, the offset in the sender's stream (4 bytes, little-endian), then the bytes. (A node's
// own part, the stream's start, goes as a plain packet.)
inline constexpr uint8_t kStreamMagic[8] = {'M', '3', 'R', 'I', 'N', 'G', 'S', '1'};
inline constexpr std::size_t kStreamHeader = 12;
inline bool stream_relay(const uint8_t* data, std::size_t size) {
    if (size < kStreamHeader) return false;
    for (std::size_t i = 0; i < 8; ++i)
        if (data[i] != kStreamMagic[i]) return false;
    return true;
}
inline bool stream_relay(const std::vector<uint8_t>& p) { return stream_relay(p.data(), p.size()); }
// Either: a packet of the emulation's own, not a node's data frame as the firmware sent it (tools skip these).
inline bool link_extra(const std::vector<uint8_t>& p) { return ring_pass(p) || stream_relay(p); }

// A simulated board's part of a frame's meeting (NetLink::meet): what it is doing, and its segment of comm RAM.
struct SimMeeting {
    static constexpr uint8_t kStopped = 0xFF;
    uint8_t phase = kStopped; // SimNetBoard::State, or kStopped (its run register 0)
    bool master = false;
    std::vector<uint8_t> segment; // (Ready only)
};

// Who runs a cabinet's frame ends at the meetings (one board a PC, tools::remote::Cabinets): its own thread; `leads`: its
// own, which makes other cabinets too and comes for them; `made`: another's (its own thread idle).
enum class LinkRunner : uint8_t { own, leads, made };

// What the board sends its segments over: the next cabinet in the ring,
// receiving from the previous one.
class NetLink {
public:
    virtual ~NetLink() = default;
    virtual void send(const uint8_t* data, std::size_t size) = 0;
    // The next packet from the previous cabinet; empty if the link broke.
    virtual std::vector<uint8_t> receive() = 0;
    // The packet receive() would give now, left in place (none: nullptr).
    virtual const std::vector<uint8_t>* peek() = 0;
    // True when this cabinet is linked to itself (a ring of one).
    virtual bool loopback() const = 0;
    // The board's time in main board cycles, set before each send() and
    // receive(): a link between boards in one process (LinkRing) delivers
    // a packet once the receiver has reached the time it was sent.
    virtual void set_time(uint64_t /*main_cycles*/) {}
    // Direct connect's transport (net::DirectRoom, docs/direct-connect.md): every other cabinet's own segment of this
    // frame in one exchange, by_distance[d - 1] the one d places before this cabinet on the ring; the simulated board
    // fills its table from them as its ring passes would have (the same data, the same frame). false from gather: the
    // link broke.
    virtual bool gathers() const { return false; }
    // Network play's simulated boards, all in one process (LinkRing::set_meets, docs/sim-board.md): every cabinet comes
    // here once at each frame's end, whatever its board is doing. meeting(): this one's part, to fill; come() hands it
    // in; meet() waits until all have come and gives every cabinet's part by its place on the ring (nullptr: its run has
    // ended), good until this cabinet's next meet(); empty: the game is stopping. Two steps, as one thread can run
    // several cabinets (one board a PC): it comes for all of them, then meets for each.
    virtual bool meets() const { return false; }
    virtual SimMeeting& meeting() { static thread_local SimMeeting none; return none; }
    virtual void come() {}
    // Waits until every cabinet with a thread of its own has come to the meeting this one has come to (not the `made`
    // ones, one becoming so meanwhile included).
    virtual void wait_for_rest() {}
    virtual void run_by(LinkRunner) {}
    virtual const std::vector<const SimMeeting*>& meet() { static const std::vector<const SimMeeting*> none; return none; }
    virtual std::size_t place() const { return 0; }
    virtual bool gather(const uint8_t* /*own*/, std::size_t /*size*/, std::vector<std::vector<uint8_t>>& /*by_distance*/) {
        return false;
    }
    // Save states (runtime/state.hpp): packets on their way (a LinkRing's
    // port: its counts, the packets being in the ring's part).
    virtual void state(State& s);
};

// A lone cabinet: everything sent comes straight back.
class LoopbackLink : public NetLink {
public:
    void send(const uint8_t* data, std::size_t size) override { queue_.emplace_back(data, data + size); }
    std::vector<uint8_t> receive() override;
    const std::vector<uint8_t>* peek() override { return queue_.empty() ? nullptr : &queue_.front(); }
    bool loopback() const override { return true; }
    void state(State& s) override;

private:
    std::deque<std::vector<uint8_t>> queue_;
};

// Cabinets linked in one process: board i sends to board i + 1, the last
// to board 0. Each packet carries the time it was sent and arrives once
// the receiver's time reaches it (plus `latency`). Not thread-safe: the
// boards take turns (gamerun --boards hands the turn round every few
// lines), so a board can be up to a turn late to see a packet sent by a
// board that ran after it, never early.
//
// Deferred (boards running at once): what a board sends waits in its own
// outbox until exchange(), called with every board stopped (between two
// slices), moves it on, in board order. With `latency` at least a slice,
// nothing sent in a slice could have arrived in it anyway: the same every
// run, whichever thread ran first. Each port then touches only its own
// outbox and inbox while the boards run.
//
// Save states: each board saves itself at its own point (the first block it
// can resume at after a frame ends), so the boards' points differ a little,
// and the packets on their way have to be cut between them. Every packet
// on a link is numbered. A board's state (its port's part) records how
// many it had sent and taken in; the ring's part (cut_state, once every
// board has saved, with all of them stopped) keeps the packets the sender
// had sent by its point that the receiver hadn't taken in by its own. If
// the receiver had already taken in packets the sender sends after its
// point, the receiver drops that many when they come again.
class LinkRing {
public:
    explicit LinkRing(std::size_t boards);
    std::size_t boards() const { return state_->inbox.size(); }
    // Board i's end of the ring (each taken once).
    std::unique_ptr<NetLink> port(std::size_t i);
    void set_latency(uint64_t main_cycles) { state_->latency = main_cycles; }
    void set_deferred(bool on) { state_->deferred = on; }
    void exchange();
    uint64_t delivered() const;
    // Debug aid: called for each packet sent (board, its time, the data).
    void on_send(std::function<void(std::size_t, uint64_t, const std::vector<uint8_t>&)> fn) {
        state_->on_send = std::move(fn);
    }
    // And each taken in (board, the packet's number, the time it could arrive, the receiver's time).
    void on_receive(std::function<void(std::size_t, uint64_t, uint64_t, uint64_t)> fn) { state_->on_receive = std::move(fn); }
    // Every packet sent, deferred or not (the receiving board, the packet's number on its link, the time it can
    // arrive, the data): one board a PC keeps those to each other board since its last backup (tools::backup).
    void on_departure(std::function<void(std::size_t, uint64_t, uint64_t, const std::vector<uint8_t>&)> fn) {
        state_->on_departure = std::move(fn);
    }
    // Every packet as it is sent, before on_departure (the sending board, the packet's number on its link, the data,
    // changeable): one board a PC puts a made packet's real one in, once it has come (tools::NodeCheck::patch).
    void on_patch(std::function<void(std::size_t, uint64_t, std::vector<uint8_t>&)> fn) { state_->on_patch = std::move(fn); }
    // Where the boards meet (set_meets) a cabinet has one packet a frame, its segment, numbered by its frames' ends:
    // on_patch and on_departure get it as it comes, its bytes in the order the real board sends them (a node's). And
    // what each cabinet took in at a meeting, every other's part (pack_meeting), numbered the same (the receiving board,
    // the number, its time, the data): what a board run on alone from its backup needs (tools::backup).
    void on_table(std::function<void(std::size_t, uint64_t, uint64_t, const std::vector<uint8_t>&)> fn) { state_->on_table = std::move(fn); }
    static std::vector<uint8_t> pack_meeting(const std::vector<const SimMeeting*>& all, std::size_t me);
    // (into `all`, by place, `me` left as it is; false: not such a packet)
    static bool unpack_meeting(const std::vector<uint8_t>& data, std::vector<SimMeeting>& all, std::vector<bool>& there);

    // The simulated boards' link in network play: a meeting at each frame's end (NetLink::meet) in place of packets.
    // Every board runs on its own thread, all at once, meeting (tools::Turns) at the same lines of each frame: so at a
    // meeting there every board has been through the same frames' ends and nothing is on its way. A state's ring part
    // then needs nothing of it, and going back only clears it (cut_state). Set before the ports are made.
    void set_meets(bool on) { state_->meets = on; }
    bool meets() const { return state_->meets; }
    // A new run of the boards on this ring (tools::Turns::set_ring, before their threads start): every one here again. Kept
    // from the run before, "left" let each go on without the others and broke the link: a machine put back from the
    // host's state was out of step for good (net-cases g18e, gamerun, 2026-12-23; the window makes a new ring).
    void begin();
    // A board's run ended (the others no longer wait for it), or the whole game stopping (every meet() returns).
    void leave(std::size_t i);
    void close();
    // Time spent waiting in meet(), ms, by board.
    double meet_wait_ms(std::size_t i) const { return state_->waited[i]; }

    // Save states: true once every board's state has been saved since the
    // last cut_state (a cut is under way while some have).
    bool cut_complete() const;
    // The ring's part of a state of all its boards: saving, once
    // cut_complete() (and ends the cut); loading, before the boards run.
    // Every board stopped.
    void cut_state(m3::State& s);

    // One board's state alone (one board a PC: a board taken whole from another machine's): the packets board `i`
    // has taken in (saved with its state, there), and loaded here, those since given to it again (here it had
    // them; there they hadn't come yet), or, it having taken more there, as many dropped on arrival. A state taken
    // of one board alone leaves no cut under way (abandon_cut).
    uint64_t taken(std::size_t i) const { return state_->taken[i] + state_->drop[i]; }
    uint64_t sent(std::size_t i) const { return state_->sent[i]; }
    void rewind(std::size_t i, uint64_t taken);
    // And the packets it had sent there: those sent here since (by the module's copy of it, at their times), which
    // it will send again as it catches up: as many of its next sends not sent.
    void unsend(std::size_t i, uint64_t sent);
    void abandon_cut(std::size_t i) {
        state_->saved[i] = 0;
        state_->taken_since[i].clear();
    }

private:
    struct Packet {
        uint64_t at;      // main board cycle it can arrive
        uint64_t seq = 0; // its number on its link
        std::vector<uint8_t> data;
    };
    friend void state_fields(m3::State& s, Packet& p);
    struct State {
        std::vector<std::deque<Packet>> inbox;  // by receiver
        std::vector<std::deque<Packet>> outbox; // by sender (deferred)
        std::vector<uint64_t> delivered;        // by receiver
        std::vector<uint64_t> sent;             // by sender
        std::vector<uint64_t> taken;            // by receiver: delivered or dropped (the next one's number)
        std::vector<uint64_t> drop;             // by receiver: packets to drop on arrival (after a load)
        uint64_t latency = 0;
        bool deferred = false;
        std::function<void(std::size_t, uint64_t, const std::vector<uint8_t>&)> on_send;
        std::function<void(std::size_t, uint64_t, uint64_t, uint64_t)> on_receive;
        std::function<void(std::size_t, uint64_t, uint64_t, const std::vector<uint8_t>&)> on_departure;
        std::function<void(std::size_t, uint64_t, std::vector<uint8_t>&)> on_patch;
        std::function<void(std::size_t, uint64_t, uint64_t, const std::vector<uint8_t>&)> on_table;
        // A cut under way: by board, whether it has saved, its counts then,
        // and (as receiver) the packets it has taken in since.
        std::vector<uint8_t> saved; // (bytes: each board's thread writes its own)
        std::vector<uint64_t> saved_sent, saved_taken, saved_delivered;
        std::vector<std::deque<Packet>> taken_since;
        std::vector<std::deque<Packet>> recent; // by receiver: the last it took in (rewind)
        std::vector<uint64_t> skip;             // by sender: its next sends not sent (unsend)
        void arrive(std::size_t to, Packet p);
        // The meetings: two rounds' parts kept (a board can be one round on while another still reads the last).
        bool meets = false;
        std::mutex meet_lock;
        std::condition_variable met;
        std::vector<std::array<SimMeeting, 2>> parts;     // by board, then its round & 1
        std::unique_ptr<std::atomic<uint64_t>[]> rounds;  // by board: the meetings it has come to
        std::unique_ptr<std::atomic<bool>[]> left;        // by board: its run ended
        std::unique_ptr<std::atomic<LinkRunner>[]> runner; // by board: who runs its frame ends
        std::atomic<bool> closed{false};
        int asleep = 0; // (meet_lock)
        std::vector<double> waited;
    };
    class Port;
    std::shared_ptr<State> state_;
};

// The network board as the main board's bus sees it, whichever way it is
// emulated (SimNetBoard: a behavioral simulation; CommBoard: the board's own
// 68000 running the firmware the game uploads).
class NetBoardDevice {
public:
    virtual ~NetBoardDevice() = default;

    // CPU accesses to 0xC0000000-0xC003FFFF, by width (64-bit ones are two
    // 32-bit ones). Not const: a board with its own CPU catches up first.
    virtual uint8_t read8(uint32_t addr) = 0;
    virtual uint16_t read16(uint32_t addr) = 0;
    virtual uint32_t read32(uint32_t addr) = 0;
    virtual void write8(uint32_t addr, uint8_t data) = 0;
    virtual void write16(uint32_t addr, uint16_t data) = 0;
    virtual void write32(uint32_t addr, uint32_t data) = 0;

    // The main board's time, in its CPU cycles: a board with its own CPU
    // runs up to it. Called before every access and at the end of a frame.
    virtual void sync(uint64_t /*main_cycles*/) {}
    // End of a main board frame (after sync).
    virtual void end_frame() {}
    // One board a PC: who runs this board's frame ends (tools::remote::Cabinets). Not its own thread alone (leads, made):
    // end_frame() then only hands its part in, where the cabinets meet, and finish_frame() takes the others' in, once
    // that thread has ended the frame of every cabinet it runs. Nothing for a board with packets.
    virtual void run_by(LinkRunner) {}
    virtual void finish_frame() {}
    // Between the two, before that thread takes any lock a board on its own thread may need to end its frame.
    virtual void wait_for_rest() {}

    // One line for run reports.
    virtual std::string describe() const = 0;
    // The comm RAM's first `bytes` as the main board reads them (read8 of 0xC0000000 on), at once: false if the board
    // has no faster way than read8 (a side-run worker's copy, tools/remote_cabinet.hpp).
    virtual bool host_comm_view(uint8_t* /*out*/, uint32_t /*bytes*/) { return false; }
    // Save states (runtime/state.hpp); throws for a board that can't be saved.
    virtual void state(State& s);
};

class SimNetBoard : public NetBoardDevice {
public:
    // Without a link the board is a lone cabinet (loopback).
    explicit SimNetBoard(std::unique_ptr<NetLink> link = nullptr);

    // CPU accesses (Model3.cpp's Read8/16/32 and Write8/16/32).
    uint8_t read8(uint32_t addr) override;
    uint16_t read16(uint32_t addr) override;
    uint32_t read32(uint32_t addr) override;
    void write8(uint32_t addr, uint8_t data) override;
    void write16(uint32_t addr, uint16_t data) override;
    void write32(uint32_t addr, uint32_t data) override;

    void sync(uint64_t main_cycles) override {
        if (link_->meets()) link_->set_time(main_cycles); // (its packet's time: on_departure's)
    }
    void end_frame() override { run_frame(); }
    void run_by(LinkRunner who) override {
        runner_ = who;
        link_->run_by(who);
    }
    void wait_for_rest() override {
        if (link_->meets() && come_) link_->wait_for_rest();
    }
    void finish_frame() override {
        if (link_->meets() && come_) finish_met_frame();
    }
    bool host_comm_view(uint8_t* out, uint32_t bytes) override;
    void state(m3::State& s) override;
    std::string describe() const override;

    // Once a frame, after the main board's frame.
    void run_frame();
    void reset();
    // run_frame() where the cabinets meet (NetLink::meets): the same steps, the same frame. Its part handed in, then the
    // others' taken in (at once, or by finish_frame()).
    void come_to_meeting();
    void finish_met_frame();
    // Taking over a linked game from the real board (gamerun --netboard sim on a state saved with m3::CommBoard):
    // the net RAM the game wrote (the 68000's, big-endian words), the comm RAM banks as the main board reads them
    // (the one it sees and the other), this cabinet's place on the ring; the link Ready, as after Testing. Without
    // the banks (a board not linked yet): the net RAM only, the board at its start, running or not.
    void take_over(const uint8_t* net_ram_68k, const uint8_t* host_bank, const uint8_t* other_bank, uint8_t machines,
                   uint8_t index, bool running = true);

    enum class State : uint8_t { Start, Init, Testing, Ready, Error };
    State state() const { return state_; }
    bool running() const { return running_; }
    uint16_t status0() const { return status0_; }
    uint16_t status1() const { return status1_; }
    // What the game wrote to net RAM byte `byte` (0x400: 0 master / 1 slave,
    // 0x402: total size, 0x404: segment size).
    uint16_t net_ram16(uint32_t byte) const { return le16(&net_ram_[byte & 0xFFFE]); }

private:
    void start_steps(); // (Start and Init, the same with every link)
    void link_ready(uint8_t machines, uint8_t index); // Testing done: the others' number, this one's place
    uint16_t read_io(uint32_t reg) const;
    void write_io(uint32_t reg, uint16_t data);

    // Little-endian 16/32-bit loads and stores, as on Supermodel's host.
    static uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
    static uint32_t le32(const uint8_t* p) { return uint32_t{p[0]} | uint32_t{p[1]} << 8 | uint32_t{p[2]} << 16 | uint32_t{p[3]} << 24; }
    static void put16(uint8_t* p, uint16_t v) {
        p[0] = static_cast<uint8_t>(v);
        p[1] = static_cast<uint8_t>(v >> 8);
    }
    static void put32(uint8_t* p, uint32_t v) {
        for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
    }

    uint8_t* comm() { return buffer_.data() + (commbank_ ? 0x10000 : 0); }          // the board's bank
    const uint8_t* external() const { return buffer_.data() + (commbank_ ? 0 : 0x10000); } // the CPU's bank
    uint8_t* external() { return buffer_.data() + (commbank_ ? 0 : 0x10000); }

    std::unique_ptr<NetLink> link_;
    LinkRunner runner_ = LinkRunner::own; // (not the game's: no part of a state)
    bool come_ = false;                   // (its part handed in, the others' not taken in yet: within a frame's end only)
    WatchedVector<uint8_t> net_ram_;  // 64 KB
    WatchedVector<uint8_t> buffer_;   // 128 KB: two comm RAM banks
    bool commbank_ = false;

    State state_ = State::Start;
    bool running_ = false;
    uint16_t irq2ack_ = 0;
    uint16_t status0_ = 0;
    uint16_t status1_ = 0;
    uint8_t machines_ = 0;
    uint16_t counter_ = 0;
    uint16_t segment_size_ = 0;
};

} // namespace m3
