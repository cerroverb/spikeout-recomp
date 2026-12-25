// Logging in with Discord (src/discord.js) against a stand-in for it: `npm test`.
import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { lobby, newKey, sleep } from "./lib/friends-dev.js";
import { browse, fakeDiscord } from "./lib/fake-discord.js";

const APP = "424242", GAME = 45678, PATH = "0123456789abcdef0123456789abcdef";
let it, discord;
before(async () => {
	discord = await fakeDiscord(8802, APP);
	it = await lobby(8801, 9347, { FRIENDS_CREATES: "1000", FRIENDS_GONE: "3000", FRIENDS_SWEEP: "500", DISCORD_APP: APP, DISCORD_URL: discord.url });
});
after(() => (it?.stop(), discord?.stop()));

const ask = (d) => d.do({ t: "discord", port: GAME, path: PATH });
const as = async (d, who) => { // (the whole way in a browser: what it brings the game)
	const { t, url, why } = await ask(d);
	assert.equal(t, "discord", why), discord.who = who;
	return (await browse(url, GAME)).params;
};
const person = async (name) => {
	const d = await it.device(), s = await d.do({ t: "create", key: d.key, name, pic: 1 });
	return Object.assign(d, { id: s.me.id, me: s.me });
};
const pinging = (d) => setInterval(() => d.closed() || d.send("ping"), 500).unref();
const why = async (d, m) => { const r = await d.do(m); return r.t === "error" ? r.why : r.t; };

test("linked, then logged in with on another device; only a hash of the number kept, the token given up", async () => {
	const a = await person("ANN"), who = "111111111111111111";
	const first = await ask(a), page = new URL(first.url);
	assert.deepEqual([page.searchParams.get("client_id"), page.searchParams.get("prompt"), page.searchParams.get("redirect_uri")], [APP, "consent", "http://127.0.0.1:8801/v1/friends/discord"]);
	const got = await as(a, who);
	assert.match(got.ticket, /^[0-9a-f]{64}$/);
	assert.equal(await why(a, { t: "ticket", ticket: got.ticket }), "ok");
	assert.equal((await a.next("me")).me.discord, true);
	assert.equal(await why(a, { t: "ticket", ticket: got.ticket }), "ended"); // (once)
	assert.equal(discord.tokens.size, 0);
	const kept = JSON.stringify(await it.tables());
	for (const no of [who, "secretname", got.ticket]) assert.ok(!kept.includes(no), no);

	const b = await it.device(), t = await as(b, who), s = await b.do({ t: "ticket", key: b.key, ticket: t.ticket });
	assert.deepEqual([s.t, s.me.id, s.me.devices, s.me.discord], ["state", a.id, 2, true]);
	assert.equal((await a.next("me", (m) => m.me.devices === 2)).me.name, "ANN");
	await b.close();
	const c = await it.device(b.key);
	assert.equal((await c.do({ t: "login", key: b.key })).me.id, a.id);
	// (a way in: this device may be forgotten; unlinked, no more)
	assert.equal(await why(a, { t: "unlink" }), "ok"), assert.equal((await a.next("me")).me.discord, false);
	assert.equal(await why(a, { t: "forget" }), "nologin");
	assert.equal(await why(c, { t: "ticket", ticket: (await as(c, who)).ticket }), "ok");
	assert.equal(await why(c, { t: "delete" }), "ok");
	assert.equal((await it.tables()).logins.filter((l) => l.account === a.id).length, 0);
});

test("nobody's Discord: an account made with it over the same connection, however long that takes", async () => {
	const who = "222222222222222222", d = await it.device();
	pinging(d);
	const { ticket } = await as(d, who);
	assert.equal(await why(d, { t: "ticket", key: d.key, ticket }), "none");
	await sleep(4500); // (longer than a connection without an account may stay otherwise)
	assert.equal(await why(d, { t: "create", key: d.key, name: "SEGA", pic: 1, discord: true }), "name"); // (still there after a refusal)
	const s = await d.do({ t: "create", key: d.key, name: "BO", pic: 1, discord: true });
	assert.deepEqual([s.t, s.me.discord], ["state", true]);
	const e = await it.device(), t = await as(e, who);
	assert.equal((await e.do({ t: "ticket", key: e.key, ticket: t.ticket })).me.id, s.me.id);
	// (discord: true from one that never logged in there: an account without)
	const f = await it.device(), g = await f.do({ t: "create", key: f.key, name: "CY", pic: 1, discord: true });
	assert.equal(g.me.discord, false);
});

test("another's Discord isn't taken over; a new one replaces the old", async () => {
	const a = await person("DI"), b = await person("ED"), one = "333333333333333333", two = "444444444444444444";
	assert.equal(await why(a, { t: "ticket", ticket: (await as(a, one)).ticket }), "ok");
	assert.equal(await why(b, { t: "ticket", ticket: (await as(b, one)).ticket }), "taken");
	assert.equal(await why(a, { t: "ticket", ticket: (await as(a, two)).ticket }), "ok");
	assert.equal(await why(b, { t: "ticket", ticket: (await as(b, one)).ticket }), "ok");
	assert.equal((await it.tables()).logins.filter((l) => l.account === a.id).length, 1);
});

test("a ticket is only its own connection's: one pushed at another game does nothing, nor does a used link", async () => {
	const victim = await person("FAY"), thief = await it.device(), who = "555555555555555555";
	await victim.do({ t: "ticket", ticket: (await as(victim, who)).ticket });
	// the thief's login link, opened by the victim: the ticket goes to the victim's computer, and is no use there or here without it
	const { url } = await ask(thief);
	discord.who = who;
	const went = await browse(url, GAME);
	assert.ok(went.to.startsWith(`http://127.0.0.1:${GAME}/${PATH}?ticket=`));
	assert.equal(await why(victim, { t: "ticket", ticket: went.params.ticket }), "ended");
	assert.equal(await why(thief, { t: "ticket", key: thief.key, ticket: "0".repeat(64) }), "ended");
	assert.equal(await why(thief, { t: "login", key: thief.key }), "key");
	assert.equal((await browse(url, GAME)).status, 400); // (the link again)
	assert.equal((await browse(`http://127.0.0.1:8801/v1/friends/discord?code=x&state=${"a".repeat(64)}`, GAME)).status, 400);
	// (asked again: the link before is over)
	const old = await ask(thief), now = await ask(thief);
	assert.equal((await browse(old.url, GAME)).status, 400), assert.ok((await browse(now.url, GAME)).params.ticket);
});

test("said no, Discord not working, what isn't asked for properly; the connection gone", async () => {
	const a = await person("GUS");
	assert.deepEqual(await as(a, ""), { no: "cancelled" });
	for (const path of ["/api/oauth2/token", "/api/v10/users/@me"]) discord.broken = path, assert.deepEqual(await as(a, "666666666666666666"), { no: "fault" });
	assert.equal(discord.tokens.size, 0);
	discord.broken = "/api/oauth2/token/revoke"; // (it ends by itself)
	assert.ok((await as(a, "666666666666666666")).ticket);
	discord.broken = "";
	for (const no of [{ port: 80 }, { port: "45678" }, { port: 70000 }, { path: "x@evil.example/" }, { path: undefined }])
		assert.equal(await why(a, { t: "discord", port: GAME, path: PATH, ...no }), "message", JSON.stringify(no));
	const b = await it.device(), { url } = await ask(b);
	await b.close();
	discord.who = "777777777777777777";
	assert.equal((await browse(url, GAME)).status, 400);
});

test("no application set: refused; the privacy page", async () => {
	const none = await lobby(8803, 9348, { DISCORD_APP: "" });
	try {
		assert.equal(await why(await none.device(), { t: "discord", port: GAME, path: PATH }), "later");
		const r = await fetch("http://127.0.0.1:8803/privacy", { redirect: "manual" });
		assert.equal(r.status, 302), assert.match(r.headers.get("Location"), /^https:\/\/github\.com\/.*\/PRIVACY\.md$/);
	} finally { none.stop(); }
});
