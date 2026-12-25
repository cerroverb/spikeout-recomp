# The simulated network board for network play

Network play (every PC runs every cabinet) runs the real network board: its 68000 and its firmware (`m3::CommBoard`).
Arcade link already uses Supermodel's simulated one (`m3::SimNetBoard`, src/runtime/netboard.cpp). This page is about
using the simulated one in network play too: what was compared, what was found, and what is still to build.

Nothing here changes the game for players yet.

## Why

- Less work for each cabinet: about 0.5 ms of its ~2.8 ms of logic a frame (two cabinets, 1,490 frames of a fight, no
  2D or sound, seven rounds back to back on an i7-8700K: median 17%, rounds 6-38%).
- Simpler timing: one exchange at each frame's end. The real board's packets arrive while the frame runs, so its
  cabinets have to meet every few lines, and going back means putting packets on their way back too.

## How it was compared

`gamerun --netboard compare` (tools/net_compare.hpp): the game runs on the real board, and a simulated one beside it
gets the same writes and the same frame ends, linked to the other cabinets' simulated ones. Every read the game makes is
compared. It is one game, so the two can't drift apart. The other cabinets' parts are compared as the game uses them:
the header, the player's state, the record it takes, the area state, and whether it would wait for a late cabinet.
The first 8 frames after a saved state is handed over aren't judged.

`tools/sim-compare.ps1` does this for every recorded game and makes a table.

`gamerun --netboard sim --ram-hashes B@FRAME FILE` is the direct proof: the same game played on each board, and the
cabinet's main RAM compared page by page, every frame.

## Results

Run on 2026-12-22/23. 92 of the 158 recorded games were run (8 with two cabinets, 9 with three, 75 with four); mostly
the shorter ones, as the rest were left out on the owner's word.

| Check | Result |
|---|---|
| 92 recorded games, side by side: 7.5 million parts read by the game, 3.8 million of them with the cabinets in one game | no difference with the cabinets in one game; 30 games with the two start-up differences below |
| A four-player recorded game played on each board (cabinet 0's RAM) | the same on all 1,752 frames |
| A two-player fight played on each board (both cabinets' RAM) | the same on all 1,490 frames; one frame differs after the other cabinet had stopped |
| The fight with the comparison on and off | the same RAM: the comparison doesn't change the game |

The comparison does find differences when there are any: against the older link models (`--net-cut-through off`, and
the ring model with everything after it off) nearly every frame's header is one exchange apart.

### The differences at start-up

- **Status word 0 (I/O 0x110).** The real board's value moves while the cabinets look for each other; beside it the
  simulated one, already joined to a running game, stays 0. The game reads it only in its start-up check.
- **A part's header from +0xA, once per other cabinet**, at the game's first count, before that cabinet has written
  anything (its count and player state are 0 on both boards).

Neither stops the simulated board: from power-on with 2, 3 and 4 cabinets it gets through the check by itself, each
cabinet with its right number. The start takes a different number of frames than on the real board, so a game
from power-on isn't the same frame for frame, and machines on different boards must not be able to join each other.

## The choice

Supermodel's exchange is enough as it is: it shows the game what our real board does, on the same frame, so there is
nothing to add to its results. Its timing can stay simple.

What it needs for network play is around it, not in it: a link that waits and can be put back (step 2, below), and lost
cabinets, joins and host changes (step 3, below).

## Step 2: every board, with rollback (2026-12-23)

Behind a test switch: `--netboard sim`, in gamerun and the window, for network play with every board on every PC. The
real board stayed the default then (now: "The default", below). One board a PC isn't available with it (gamerun says so; the window runs every board).
Machines on different boards can't join each other: `tools::build_id` already had the kind of board in it.

### The link

`m3::LinkRing::set_meets`, `SimNetBoard::run_met_frame`. Every cabinet comes to one meeting at each frame's end, whatever
its board is doing, leaves its part there (what the board is doing, and its segment), waits for the others, and fills its
table from theirs. The steps and the frame they fall on are those of Supermodel's packets round the ring, with one
difference: a cabinet whose others aren't testing the link yet looks again each frame, where a packet from them would be
waited for within the frame (that would stop the game: they wait for it at the next lines' meeting).

Going back needs nothing of it. Where the boards stop to go back (`tools::Turns`), each has been through the same frames'
ends, so nothing is on its way; loading the ring's part only clears the meeting. A board that has ended its run, or a
game stopping, lets the others go (`Turns::finish`, `Turns::abort`).

Arcade link keeps its own link, the packets waited for (`SPIKEOUT_SIM_BLOCKING=1` in gamerun).

### Proofs

| Check | Result |
|---|---|
| A four-player recorded game and a two-player fight, RAM against the real board's | the same on every frame both cabinets ran |
| Power-on with 2 and 4 cabinets, against the packets' link | the same on every frame (1,879 and 1,878) |
| `--rollback-test` from frame 200, through the link's own check, 2 and 4 cabinets: back 8 frames every 12 | 232 frames run again on each board, 0 differed |
| Fights with 2 and 4 cabinets, back 8 every 12 (`--rollback-force`), against the real board without going back | the same |
| Fights with 2 and 4 cabinets, buttons 6 frames late (`--rollback-sim`), against the real board doing the same | the same |
| `tools/sim-net-tests.ps1`: separate machines, bots, a LAN game; 2 and 4 players 40 ms away with rollback; power-on | every machine the same, every settled frame |
| `tools/net-window-matrix.ps1 -Netboard sim`: two windows 40 ms away | the same |
| Unit test "link ring: simulated boards meeting at each frame's end..." | passes |

"The same" leaves out the frames after a cabinet had stopped at a run's end, and with rollback a run's last frames, still
on guesses.

### Speed

i7-8700K, no 2D or sound, the median of five rounds, the boards by turns. CPU: all cabinets' threads together; time: how
long a frame takes with them side by side.

| A frame | CPU real | CPU simulated | Time real | Time simulated |
|---|---|---|---|---|
| 2 cabinets | 2.80 ms | 2.24 ms (-20%) | 1.67 ms | 1.32 ms (-21%) |
| 2 cabinets, back 8 frames every 12 | 6.69 | 5.76 (-14%) | 4.10 | 3.61 (-12%) |
| 4 cabinets | 9.47 | 7.83 (-17%) | 2.82 | 2.38 (-15%) |
| 4 cabinets, back 8 frames every 12 | 23.91 | 20.99 (-12%) | 7.32 | 6.62 (-10%) |

The cabinets still meet every 8 lines there (48 times a frame), which only the real board needs. Four cabinets on the simulated
one with fewer meetings (gamerun `--slice`, four rounds, the RAM the same with and without going back):

| Meeting every | CPU | Time | Back 8 every 12: CPU | Time |
|---|---|---|---|---|
| 8 lines (now) | 7.76 ms | 2.37 ms | 20.89 ms | 6.54 ms |
| 64 lines | 6.81 | 2.13 | 19.19 | 6.08 |
| 384 lines (once a frame) | 6.53 | 1.75 | 19.24 | 5.63 |

Not changed yet: a wrong guess is only acted on at a meeting, so with one a frame going back can start up to a frame
later. One meeting early in the frame may give both; to be tried in a real network game.

## Step 3: joins, leaves, spectators, host changes, lost rooms (2026-12-23)

Nothing new was needed in the design: a joiner, a spectator or a machine put back in step loads every board's state from
the host, and the simulated board's part of it loads as it is. The boards' backups are for one board a PC only (step 4):
an every-board game never uses them, with either board.

Every test below on `--netboard sim` (the test scripts' new `-Netboard sim`), every board on every PC:

| Tests | Result |
|---|---|
| `tools/net-cases.ps1`: 46 cases (joins, leaves, vanishes, host changes, slow and far players, players out of play, a board failing, dead routes, before the start) | all pass |
| `tools/spectate-tests.ps1`: before, late, migrate, leave, leave-late | the spectator's boards the same as the players' |
| `tools/room-return-tests.ps1`: 13 cases in gamerun, 12 in the window | all pass |
| `tools/net-window-cases.ps1`: 8 cases | all pass |
| `tools/spectate-window-test.ps1`, `tools/net-window-matrix.ps1 -Modes every,every` | right, the same; marked slow (stutters), as on the real board, which had more |
| `tools/sim-net-tests.ps1` again after the fixes | the same |

Two faults found and fixed:

- **Out of step after every reload (gamerun only, g18e).** A machine put back from the host's state runs its boards again on
  the same ring, whose boards were still marked as having left from the run before: none waited for the others, and the
  link broke. `LinkRing::begin`, called by `Turns::set_ring`, starts each run with every board there. The window makes a new
  ring each time. The unit test has it.
- **A slow window never stepped aside (w5).** It waited for Auto to try one board first, which isn't there with the
  simulated board. It waits only where there is a one-board game now; the real board as before.

One case failed once for this PC's sake: g5ve with little memory free, a player's rollback history cut to 107 frames
instead of 210, stood 1.3 s when another vanished. It passed with the memory free.

## Step 4: one board a PC (2026-12-23)

One board a PC (docs/netplay.md): each PC runs its own cabinet's board whole and makes the others by side runs of the
game's own code, their network boards run from its board's thread. The same `--netboard sim` switch.

### What changed

- **A meeting in two steps.** One thread plays several cabinets, so it can't wait at one's meeting before it has come to the
  others'. Each hands its part in (`NetLink::come`), then takes the others' in (`meet`): `end_frame()` does both for a board
  on its own thread; for one run by the staying board (`LinkRunner::leads`, `made`) the second is `finish_frame()`, once all have come.
- **One packet a cabinet a frame**, its number the frame's end, told in the real board's byte order: the check of made
  packets against real ones (`NodeCheck`) and the packets put in for a cabinet out of the team work as they are.
- **Backups.** What each board took in at a meeting is kept as one packet (`LinkRing::on_table`); a gone player's board is run
  on from its backup on a simulated board fed from those (`backup::ReplayMeetings`).
- **No lead.** The master ran a count ahead of the slaves on the real link's old form; here every cabinet's part is of one frame.

### Known faults of one board: packet timing, or the switches

| Kind | Faults | With the simulated board |
|---|---|---|
| Packet timing: several packets a frame, their numbers apart between machines, a header a frame late, lost frames guessed | made packets differing (node check), "the boards saved different frames" after counts went apart, packets unsent and sent again after going back | the cause is gone: one exchange a frame, nothing on its way between frames |
| The switches between side runs and whole, and what holds a frame unsettled | the freeze after a gone player (g47), late shadows held or waited for (g39, g40, h3), pauses at a slow player's return (g37, g42) | the same code, so still to be fixed there; a mistake stops the game where it is made, not seconds later |

### Faults found and fixed (the first four in code both boards use; the rest came with the simulated board here)

- **A meeting passed twice.** A shadow whose first try found no state for its count passed the frame's last meeting again, a
  meeting ahead of the others from then on. The real board ran on so. (`onepc-tests` master-auto2)
- **A switch at a frame's end.** A cabinet handed back just past the frame's end, or made whole there, while the staying board had
  still to end that frame: ended twice for it, or never. Proved with `ONEBOARD_LATE_END_US=3000`: `ONEBOARD_NO_END_WAIT=1`
  stands still at the first hand-back, without it the case passes (`Game::after_end`, net-cases g17o). On the real board the same
  race ran on unseen; whether it caused any known fault there is not proved.
- **The freeze after a player out of the team had gone**, from the paused work (its four causes: `NodeCheck::seat_ended`,
  `Game::want_at`, `run_on`, `wait_final`), with its tests g47, g47l, g47f and `tests/test_node_check.cpp`.
- **A final packet come before its cabinet was spoken for** was put in and then counted as a guess, its final one never to come
  again: no frame settled from there on, so no state loaded and no hash sent (pauses of about 1 s, g1o, g15o; a unit test).
- **The staying board waited for the others with the module's lock held**, which a cabinet about to stop needs (new with the
  meetings): it waits before (`NetBoardDevice::wait_for_rest`).
- **A packet's frame taken one too late.** The simulated board's packet leaves as its frame ends, and its time read as the next
  frame's: a machine sent its final packet only once that next frame was settled. One waiting for it at this frame's end
  couldn't give its buttons for the next: 2 s for each packet, 4 s in all, g2o; 2 s, g47o (`NodeCheck::frame_of`, `frame_here`).
- **The check of made packets pairing neighbours.** It learned a stream's numbering from the first pair alike, and two
  neighbouring packets can be alike while nothing moves: 1,977 false differences in g41o, 284 in g40o. By number alone here.

### Proofs

| Check | Result |
|---|---|
| `tools/onepc-tests.ps1 -Netboard sim`: 17 runs, each staying board's RAM against every cabinet whole, 2 and 4 cabinets | the same on every frame |
| The same suite on the real board with these changes | the same, but the three using the saved camera recording, out of date (a build from before differs at the same frame) |
| `net-cases -Modes o -Netboard sim`: every one-board case | no hash differs in any; all pass but g23o, g24o, g36o, g39o (made packets only, below) and g40o (passed, then in its last run a pause of 612 ms: a late shadow, below) |
| `spectate-tests` (7), `spectate-window-test -Mode oneboard` | every frame the same; the window's watched, single slow frames only |
| `net-window-cases` (8), `room-return-tests -Modes o` (23) | all pass |
| `net-window-matrix` one,one,one / every,one / auto x4 | the same; 54.4 / 55.6 / 55.0 frames a second |
| The real board with these changes: g13o, g2o, g1o, g15o, g40o, g47o | pass; g17o, g39o, g41o made packets only |
| The real board: g47fo | FAILED: a pause of 1,920 ms at the player's going (its last packet waited for 2 s); passes on the simulated board |

### Speed against the real board

Three windows on one PC, one board each, 40 then 110 ms away (`net-window-matrix -Modes one,one,one`, 7,000 frames):

| Build | Frames a second (host) |
|---|---|
| Simulated board | 54.4, 54.4, 54.5 |
| Real board, these changes | 35.0, 35.0 |
| Real board, the commit before this work (e7c097a) | 44.7, 35.0 |

Most of the game runs alike. The real board falls to about 8 frames a second from around frame 6,000 (5,500 to 6,500 in the 44.7 run, to
the end in the others): 120 ms a frame, about the far player's distance, so most likely a frame waiting for a packet each time;
the cause was not looked for. It is there in the released code. One set-up, not a measure of the board's cost alone.

### After step 4: the faults left in one board, found and fixed (2026-12-23)

All in code both boards share, so in the released game too. Only the simulated board was tested with them so far.

- **"Made packets differing now and then" were never made wrong.** Every packet recorded on every machine (`NODE_DUMP`, g24o, 4,400
  frames): once settled, the made ones and the real ones the same in every byte. What was wrong was the real one as it was sent:
  - *Unpacked wrong.* A real packet is sent as its difference from the one sent before, named by its number, each datagram
    twice. A cabinet out of the team sends each packet twice over (as it leaves, then its final one), so one could be the
    difference from an earlier version of its own number: its second copy was then put on itself, and it and those after it were
    wrong until the next whole one, on every machine the same. For a cabinet spoken for those are the packets the game takes in:
    this could put machines out of step. Now only from the last *final* packet, named by its bytes (`NodeCheck::pack`; a
    unit test, failing on the old way). The datagram means something else: protocol 23.
  - *Sent as final too soon.* A machine that went back a second time while still catching up from the first forgot how far it had
    been: the frames past the second were taken as run again already, their old packets sent as final, and they were drawn and heard
    a second time (`rollback::Linked`, `catch_to_`, `quiet_through`).
- **A cabinet's state come late, every board going back to its frame at once** (659 ms at an 81-frame-late state, internet case
  mixed-host1; its machine was 10 ms away, its state took 1.4 s to send). For a cabinet spoken for, the frames played meanwhile
  are right, so nothing needs running again: the late cabinet alone is run on from its state on its own thread and joined to the
  game a little ahead (`Game::run_on_late`, from 15 frames late on). Proved with every state held 40 frames late
  (`ONEBOARD_LATE_TEST=40`): g21o, g22jo, g27o, g34o, g23o, g28o pass, 3 or 4 frames run again in place of 40.
  `ONEBOARD_NO_RUN_ON=1`: the old way. A cabinet made by side runs still goes back (what it made may be wrong): 5 frames on average
  in the local cases.

g23o, g24o, g36o, g39o with all of it: 7 runs, no packet differing.

Then the internet cases (two Codespaces and this PC, `oneboard-rb`, `mixed`, `mixed-host1`): the same on every machine, no hash
check and no made packet differing. The longest gap in mixed-host1 659 -> 187 ms (the states were less late the second time too).

The whole one-board suite (53 cases) left two, both faults of the shared code again (2026-12-24):

- **g47o: the room held about 3 s as a player vanished.** Before a cabinet is handed back to side runs nothing may be guessed until
  its frame is settled. A player vanishing just then settles nothing: its packet was waited for 2 s, then its buttons until the drop.
  Now a hand-back is neither begun nor kept waiting while a player's machine is quiet (150 ms unheard): its window is let go, the
  game guesses on as in any vanish, and it is begun anew later (`Game::may_guess`, `opened_`; the waits ask again:
  `InputTable::wait_unless_quiet`, `NodeCheck::patch`). Only one not asked for yet: nothing has been switched, so going back is safe.
  One already asked for, or a shadow just loaded, keeps its window (a few frames): a player vanishing in those can still hold the room.
  `ONEBOARD_QUIET_SWITCH_OLD=1`: the old way.
- **g20o: four made packets with one button byte 00 for the real 30.** A made cabinet's buttons were asked for in two steps, "is it here?" then
  "is it still to come?". Set by the network's thread between the two, the answer was neither: no buttons held, not marked a guess, so
  never put right. Now one question under one lock (`InputTable::get` with `coming`). A packet come while the check asked whether to
  guess had the same gap (`NodeCheck::patch`). Unit tests show both gaps with the old code; that g20o's own byte came from the first
  is inferred from its signs (no buttons, one count, nothing gone back for), not caught in the act.

Neither changes what is sent, so the protocol stays 23. The waits' change is off without rollback, and every board whole has no
hand-backs: there nothing is let go.

Repeated with both, one board: g47o and g20o three times each, then g47lo, g47fo, g23lo, g23ho, g16o, g17o, g3o, g26o-g29o, g22jo once: all
18 runs pass, no packet differing. A vanish fell in a hand-back's window again in g47o's second run and in g47fo: its packet was waited for
151 and 154 ms, in place of 2,004. g20o's fault was rare, so its three clean runs don't prove much; the unit test does.

### Step 5: what the full test found (2026-12-24)

- **leave3 and vanish3: the machines a count apart for good** (three players, one board a PC; one leaves, another joins). Twenty seconds after
  a shadow was handed back, the staying board took a frame of a made cabinet for lost that its real cabinet never lost: a count's work of
  3.72 M cycles, its real cost 1.58 M. The rule (over 4/5 of a frame: lost) was right, the work was not: bytes a cabinet keeps for itself
  were missing from the made cabinet's own (`remote::kCabinetOwn`):
  - `0x11CC80-0x11CE80`, the 2D task's entry in the task list: the bar over its own player's enemy, its screens' message script. The made
    cabinet drew this board's bar; the pictures of its own fell out of its picture list unused and had to be unpacked again.
  - `0x1061AE`, how its own player went down (1 knocked out, 0 out of time). A side run set it, then lost it at its end: the made cabinet showed
    the time-up message where its real one showed the knocked-out one, unpacking its pictures at another count.

  With both, over 1,050 counts the made cabinet's long counts and its two lost frames are the real one's. In code both boards share, so in the
  released game too: only the timing kept the real board's suite from showing it. Every board whole is not affected.
  Found with `OWN_2D_LOG=LO-HI` (those bytes of the real board and of the made one, by count) and `--watch-write`'s cycle and call stack. A long
  step its real cabinet doesn't have: look for a byte missing from the own list first.
- **onepc-tests master-auto2 stood still for good on the real board.** Only with the boards taking turns (gamerun without `--parallel`, no real
  game): the wait for the staying board's frame end added with step 4 (`Game::after_end`) kept the turn the other needed. The turn is given
  away meanwhile now. Whether a hand-back falls there depends on the start state: the older one never did.
- **onepc-tests passed over cases in silence**: the four-player ones without their state, and it broke off at a run with no frames. Both count as
  failures now. The older `cam3.rec` (a recording of the camera made by an older build) gave three false differences: record it anew after
  a change that moves the game.

**A far player's cabinets handed back in the middle of an area's start (net-cases g23o).** On the simulated board the far
player's machine parted from the others 3-4 frames after its hand-back, in every run (three recovered, two did not); the
hash check said nothing (one board a PC compares no shared game there), only the made-packet check. The packets
(NODE_DUMP): in an area's start every cabinet's records stop, the game's mode 7 already, and all start again together at
one count, from zeros; the cabinets handed back four counts before never saw it here. Two causes, both the rule's
(rules_each), on either board: the 300 calm frames were a count of the rule's calls, and a frame rollback ran again was
counted again, so the machine going back most was there first (7373-7385, the others 7432-7494; the real board's far
machine 7391-7396, just past the start: passed by luck); and nothing asked whether the records ran. Now the calm is by the
frame's number, and a hand-back waits until this board's records have run 30 frames.

**The dropout (the internet case "stall"), 2026-12-24.** 1.5 s of nothing from a player, then its inputs: the host goes back
and runs 76-85 frames again at once. On this PC, two runs each: 173 and 193 ms on the simulated board (2.1-2.3 ms a frame),
263 and 330 ms on the real one (3.3-4.3). The Codespace host on the real board: 494 ms. Spreading it over several frames:
not needed here; the internet case on both boards decides.

**The dropout over the internet, 2026-12-25.** The host's longest gap was 392, then 499 ms (the case's limit: 300), as on the real
board (494). Everyone stayed in step. The owner's decision: 0.3.0 is released without a change here; a later update takes it up.

**Two shadows' states, the later frame's come first (room-return-tests h3o).** A shadow whose state came in time was loaded while another
board's, of an earlier frame, was still to come; that one then went back past it. Now it waits as a late one does
(`earlier_pending`). `ONEBOARD_EARLIER_OLD=1`: as before; `ONEBOARD_LATE_TEST_SEAT=S` makes the case.

**One board and a far player: 52.3 fps for good (net-window-matrix `-Modes every,one`, 110 ms away).** Before a hand-back no guesses are
made until nothing guessed can still be gone back for. That asked for the inputs of the frame now, which over a distance come just in time
and never before: the hand-back was never made, and the far player's machine, a little ahead, slowed for it. An old fault, the same on
the real board. Now it asks only for the frames up to 3 past the one the window began at (`window_settled`, `kGuessedPast`), and a
window begun but not used is let go when the calm ends. `ONEBOARD_SWITCH_NOW_OLD=1`: as before. Measured, no packet differing in any:

| | Average fps | Slow seconds | Handed back at frame |
|---|---|---|---|
| Now | 57.35 / 57.53 | 2 / 1 | 4749 |
| Before | 55.87 / 56.03 | 38 / 35 | 6597 |

With the one-board player as host: 56.8 / 56.9, and about 2 s at 28 fps where the test raises the distance at once. Not looked into.

**The internet cases, 2026-12-25** (this PC and two Codespaces, before the change above): 11 of 12 pass, all but the dropout; no hash and no
made packet differing in any. The relay case got no answer from the relay on this PC in one run and passed the next: cause not known.

**The real board, set aside until after 0.3.0** (the owner's decision). Its short suites pass; of the one-board net-cases 46 of 48 run passed. Failed: g17o
(another player takes a left seat: the joiner's link count stops for good, a real fault) and g36o (54.98 / 54.89 fps, limit 55).

**The last run, 2026-12-25, with all of the above in:** the unit tests, onepc-tests, onepc-net-tests (and `-LeaverFirst`), spectate-tests, the
one-board room-return-tests and all 53 one-board net-cases pass.

### The default (2026-12-25)

Network play runs on the simulated board, in the window and gamerun, with no switch (protocol 23: everyone must update). `--netboard real`: the real
one, for tests; the two can't join each other.

- **A game played alone stays on the real board.** Every save made so far holds that board's state, and would not load otherwise; nothing in it changed
  (855 frames from power-on and 442 from an old save, the same RAM each frame).
- **gamerun with `--load-state` or `--net-replay`** takes the board from the file: a recording made on the simulated board runs on it, the
  players' older ones on the real one.
- The network test scripts' `-Netboard` is `sim` now; `-Netboard real` for the real one.

**The internet with the default, 2026-12-25** (UK, India and this PC, no switch): relay, two, vanish, oneboard-rb, mixed, mixed-host1 and oneboard all
in step, no made packet differing on any machine; the longest gap 283 ms. The morning's `oneboard` had run on the real board (the case doesn't take
`NET_EXTRA`). Without rollback, a test's setting only, that case runs at 39-42 fps on either board: every frame waits for a player 135 ms away;
its longest stop 283 ms, against 1,243 on the real one.

## Left

- After 0.3.0: the dropout's catch-up; the real board's remaining tests, g17o first.
- The meetings' number (above). In the window, time waited at a frame's end counts as the board's own work.

The real board stays, selectable, as the reference.
