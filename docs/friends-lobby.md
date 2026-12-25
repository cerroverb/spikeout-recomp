# The friends list: the lobby's part

Step A of the friends list. The lobby keeps accounts, friends and who is online; the game's side (the client, the panel in
the menu) is not written yet. Code: `lobby/src/friends.js` (its messages are listed at the top), `lobby/src/names.js`.

A Durable Object of its own, `Friends`, beside the rooms' `Lobby`: its own database, connections (`/v1/friends`) and daily
limit. A fault or a full day there never stops anyone hosting or joining. Games themselves never touch it.

## What it keeps

Accounts (name, a picture's number, country unless hidden, friend code, three switches, last seen), a hash of each device's
key, a hash of the recovery code, friends and nicknames, requests, blocks, reports, and counts for the limits (by account, or
by a hash of the address). Never: email, the keys or codes themselves, addresses. Who is online is not stored, only when an
account was last seen. Deleting an account removes every row that names it (Cloudflare can still restore the database as it
was up to 30 days before).

## Rules

- A device makes a random key and is logged in by it. Another device: the recovery code (16 characters, told once). Ten wrong
  ones from an address: a wait; no limit for everyone together, which one person could use up to keep all others out.
- Friend code: 8 characters. A request ends after 30 days; at most 20 waiting, 200 friends.
- A decline or a block is never told: the request stays among the sender's. Sent again, it shows the other nothing until the
  30 days are over. A player who blocked someone is still found by their code. Unblocked, their requests are seen again.
- Two who asked each other are friends at once.
- Hidden ("Show me as online" off): offline for friends, last seen when it was hidden, and no message at all for what the
  player does after.
- Several devices: online once; the game started last is shown; a change goes to every device at once.
- A device not heard from for 90 s is gone (it sends "ping" every 30 s, which Cloudflare doesn't charge).

## Names

12 wide (a Chinese or Japanese letter counts two), capitals, only the letters of the game's letter pages. The filter is a
short list, seen through dots, repeated letters, numbers for letters, wide letters and katakana. Rooms use the filter too, but
only for games that can tell their player why (`names: true` in `hello`; the owner's choice, 2026-12-25): a refused Player
name is shown to others as PLAYER, and `welcome` says `name_ok: false`. Older games keep their names as they are; players
of different versions can't share a room, so those names go away as people update.

## Cost (measured here, 2026-12-25)

One start of the game with 20 friends and four stages played: 1.25 requests, 159 rows read, 5 rows written (2 of those 5
counted ahead, for safety). The friends' own daily limit (40,000 requests, 2,000,000 read, 50,000 written) is reached at
about 10,000 starts a day; Cloudflare's free plan gives the whole lobby 100,000, 5,000,000 and 100,000. While anyone is
connected there is also one look a minute for devices gone: at most 1,440 requests and 1,440 writes a day. Past the limit
everyone is told until when (midnight UTC) and the rooms go on.

A connection must be closed on the lobby's side too when a player leaves: without it, waking after 360 players had come and
gone took 6 s in wrangler dev, 10 ms with it.

## The owner's

With the ADMIN_TOKEN, under `/v1/admin/friends`: today's use; `?off=1` turns the friends off for everyone (`off=0` on again);
`/reports?after=ID`; `/name?id=ID` puts a player's name back to PLAYER.

## Tests

`npm test` in `lobby/` (all on this machine): `friends.test.js`, `friends-limit.test.js`, `names.test.js`, and the rooms' own.
Not tried: the real Cloudflare (nothing deployed), a real sleep of its object, thousands connected at once.
Not written: logging in with Discord (step F), invites, joining and watching a friend's game.
