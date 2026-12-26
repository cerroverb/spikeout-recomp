// The friends list (src/friends.js), run on this machine and driven as the game's devices would: `npm test`.
import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { lobby, newKey, sleep } from "./lib/friends-dev.js";

const GONE = 4000, SWEEP = 500; // (90 s and 60 s live)
let it;
before(async () => (it = await lobby(8794, 9341, { FRIENDS_CREATES: "1000", FRIENDS_GONE: GONE, FRIENDS_SWEEP: SWEEP })));
after(() => it.stop());

// A player with a new account: its device, with `me` and `id`.
const pings = new Set();
setInterval(() => { for (const d of pings) d.closed() ? pings.delete(d) : d.send("ping"); }, 1000).unref();
async function person(name, pic = 1) {
	const d = await it.device();
	pings.add(d);
	const s = await d.do({ t: "create", key: d.key, name, pic });
	assert.equal(s.t, "state", JSON.stringify(s));
	return Object.assign(d, { me: s.me, id: s.me.id, first: s });
}
async function again(key) { // (the same device, or a new connection of it)
	const d = await it.device(key);
	pings.add(d);
	const s = await d.do({ t: "login", key });
	return Object.assign(d, { state: s, me: s.me, id: s.me && s.me.id });
}
async function second(p) { // another device of p's account, by its recovery code
	const { code } = await p.do({ t: "recovery" }), d = await it.device();
	pings.add(d);
	const s = await d.do({ t: "enter", key: d.key, code });
	assert.equal(s.t, "state", JSON.stringify(s));
	await p.next("me", (m) => m.me.devices > 1), await d.next("me");
	return Object.assign(d, { state: s, me: s.me, id: s.me.id, code });
}
async function friends(a, b) {
	assert.equal((await a.do({ t: "ask", code: b.me.code })).t, "ok");
	await b.next("request");
	assert.equal((await b.do({ t: "accept", id: a.id })).t, "ok");
	await a.next("friend"), await b.next("friend"), await a.next("sent");
	a.clear(), b.clear();
}
const why = async (d, m) => { const r = await d.do(m); return r.t === "error" ? r.why : r.t; };

test("an account made with a name and a picture; the same device logs in again", async () => {
	const d = await it.device();
	assert.equal(await why(d, { t: "set", name: "X" }), "login");
	assert.equal(await why(d, { t: "login", key: d.key }), "key");
	assert.equal(await why(d, { t: "login", key: "short" }), "message");
	assert.equal(await why(d, { t: "create", key: d.key, name: "" }), "name");
	assert.equal(await why(d, { t: "create", key: d.key, name: "F.U.C.K" }), "name");
	const s = await d.do({ t: "create", key: d.key, name: " don ", pic: 7 });
	assert.equal(s.me.name, "DON"), assert.equal(s.me.pic, 7), assert.match(s.me.code, /^[A-HJ-NP-Z2-9]{8}$/);
	assert.deepEqual([s.me.online, s.me.join, s.me.show_country, s.me.devices, s.me.recovery, s.me.discord], [true, true, true, 1, false, false]);
	assert.deepEqual([s.friends, s.requests, s.sent], [[], [], []]);
	assert.equal(await why(d, { t: "create", key: newKey(), name: "TWO" }), "message"); // (one account a connection)
	await d.close();
	const e = await again(d.key);
	assert.deepEqual(e.me, s.me);
	const f = await it.device();
	assert.equal(await why(f, { t: "create", key: d.key, name: "TWO" }), "have");
	const kept = JSON.stringify(await it.tables());
	assert.ok(!kept.includes(d.key), "only the key's hash is kept"), assert.ok(!kept.includes("127.0.0.1") && !kept.includes("::1"), "no address kept");
});

test("a friend code: who it is, the request, accepted: friends on both sides", async () => {
	const a = await person("ANN", 3), b = await person("BO", 4);
	for (const [code, no] of [["ZZZZZZZZ", "code"], ["", "code"], [undefined, "code"], ["O0I1AAAA", "code"], [a.me.code, "own"]]) assert.equal(await why(a, { t: "find", code }), no);
	const typedAs = (b.me.code.slice(0, 4) + "-" + b.me.code.slice(4)).toLowerCase();
	assert.deepEqual(await a.do({ t: "find", code: typedAs }), { t: "found", code: b.me.code, name: "BO", pic: 4 }); // (nothing else of them)
	assert.equal(await why(a, { t: "ask", code: typedAs }), "ok");
	assert.deepEqual(await a.next("sent"), { t: "sent", id: b.id, name: "BO", pic: 4, ago: 0 });
	assert.deepEqual(await b.next("request"), { t: "request", id: a.id, name: "ANN", pic: 3, ago: 0 }); // (not whether they are online)
	assert.equal(await why(a, { t: "ask", code: b.me.code }), "asked"), assert.equal(await why(a, { t: "find", code: b.me.code }), "asked");
	assert.equal(await why(a, { t: "accept", id: b.id }), "who"); // (the asker can't accept for them)
	assert.equal(await why(b, { t: "accept", id: a.id }), "ok");
	const f = await a.next("friend");
	assert.deepEqual([f.id, f.name, f.online, f.fresh, f.tail, f.kind, f.join], [b.id, "BO", true, true, b.me.code.slice(-4), "", true]);
	assert.equal((await a.next("nosent")).id, b.id), assert.equal((await b.next("norequest")).id, a.id), assert.equal((await b.next("friend")).id, a.id);
	assert.equal(await why(a, { t: "find", code: b.me.code }), "friend");
	assert.ok(!("code" in f), "a friend's whole code isn't told");
	await a.close();
	const off = await b.next("friend");
	assert.equal(off.online, false), assert.ok(off.ago <= 1);
	const c = await again(a.key);
	assert.equal(c.state.friends.length, 1), assert.equal(c.state.friends[0].fresh, false);
	assert.equal((await b.next("friend")).online, true);
});

test("accepted while the asker is away: told once, at its next start", async () => {
	const a = await person("ANN"), b = await person("BO");
	await a.do({ t: "ask", code: b.me.code }), await b.next("request");
	await a.close();
	await b.do({ t: "accept", id: a.id });
	const f = await b.next("friend");
	assert.equal(f.online, false), assert.ok(f.ago >= 0 && f.ago < 5);
	const c = await again(a.key);
	assert.deepEqual([c.state.friends[0].fresh, c.state.sent], [true, []]);
	await c.close();
	assert.equal((await again(a.key)).state.friends[0].fresh, false);
});

test("two who asked each other are friends at once", async () => {
	const a = await person("ANN"), b = await person("BO");
	await a.do({ t: "ask", code: b.me.code }), await b.next("request");
	assert.equal(await why(b, { t: "ask", code: a.me.code }), "ok");
	await a.next("friend"), await b.next("friend");
	const t = await it.tables();
	assert.equal(t.requests.filter((r) => [a.id, b.id].includes(r.sender)).length, 0);
});

test("a decline is never told, whatever the sender does, for 30 days", async () => {
	const a = await person("ANN"), b = await person("BO"), other = await person("CY");
	await a.do({ t: "ask", code: b.me.code }), await b.next("request"), await a.next("sent");
	await a.do({ t: "ask", code: other.me.code }), await a.next("sent"); // (one that simply waits: must look the same)
	assert.equal(await why(b, { t: "decline", id: a.id }), "ok");
	assert.equal((await b.next("norequest")).id, a.id);
	await a.none("nosent"), await a.none("friend"), await a.none("me");
	assert.equal(await why(a, { t: "find", code: b.me.code }), "asked");
	await a.close();
	let c = await again(a.key);
	const [x, y] = [b.id, other.id].map((id) => ({ ...c.state.sent.find((s) => s.id === id), id: 0, name: 0 }));
	assert.deepEqual(Object.keys(x), Object.keys(y)), assert.equal(c.state.sent.length, 2);
	// cancelled and sent again: as any other to the sender, nothing for them
	assert.equal(await why(c, { t: "cancel", id: b.id }), "ok"), assert.equal((await c.next("nosent")).id, b.id);
	assert.equal((await c.do({ t: "find", code: b.me.code })).t, "found");
	b.clear();
	assert.equal(await why(c, { t: "ask", code: b.me.code }), "ok"), assert.equal((await c.next("sent")).ago, 0);
	await b.none("request"), await b.none("norequest");
	await b.close();
	let d = await again(b.key);
	assert.deepEqual(d.state.requests, []), assert.equal(await why(d, { t: "accept", id: a.id }), "who");
	await it.admin("/age?days=31", "POST"); // (everything over: both start anew)
	assert.deepEqual((await again(a.key)).state.sent, []);
	assert.equal(await why(c, { t: "ask", code: b.me.code }), "ok");
	assert.equal((await d.next("request")).id, a.id);
});

test("a request cancelled goes on both sides; it ends by itself after 30 days", async () => {
	const a = await person("ANN"), b = await person("BO");
	await a.do({ t: "ask", code: b.me.code }), await b.next("request");
	await a.do({ t: "cancel", id: b.id });
	assert.equal((await b.next("norequest")).id, a.id);
	assert.equal(await why(b, { t: "accept", id: a.id }), "who");
	await a.do({ t: "ask", code: b.me.code }), await b.next("request");
	await it.admin("/age?days=29", "POST");
	assert.equal((await again(b.key)).state.requests.length, 1);
	await it.admin("/age?days=2", "POST");
	assert.deepEqual((await again(b.key)).state.requests, []), assert.deepEqual((await again(a.key)).state.sent, []);
	assert.equal(await why(b, { t: "accept", id: a.id }), "who");
});

test("blocked: gone from both lists, still found, still asked, and never told", async () => {
	const a = await person("ANN"), b = await person("BO"), stranger = await person("CY");
	await friends(a, b);
	assert.equal(await why(b, { t: "block", id: stranger.id }), "who"); // (nobody they have nothing to do with)
	assert.equal(await why(b, { t: "block", id: a.id }), "ok");
	assert.equal((await a.next("unfriend")).id, b.id), assert.equal((await b.next("unfriend")).id, a.id); // (as Remove friend)
	assert.deepEqual((await b.do({ t: "blocked" })).players, [{ id: a.id, name: "ANN", pic: 1 }]);
	assert.equal((await a.do({ t: "find", code: b.me.code })).name, "BO");
	assert.equal(await why(a, { t: "ask", code: b.me.code }), "ok"), assert.equal((await a.next("sent")).id, b.id);
	await b.none("request");
	assert.deepEqual((await again(b.key)).state.requests, []);
	assert.equal(await why(b, { t: "ask", code: a.me.code }), "blocked"); // (they know: they did it)
	b.clear(), a.clear();
	await a.close(), await sleep(200);
	await b.none("friend");
	assert.equal(await why(b, { t: "unblock", id: a.id }), "ok");
	assert.deepEqual((await b.do({ t: "blocked" })).players, []);
	assert.equal((await b.next("request")).id, a.id); // (what waited is seen now: the sender couldn't send it again)
	assert.deepEqual((await again(b.key)).state.requests.map((r) => r.id), [a.id]);
	assert.equal(await why(b, { t: "ask", code: a.me.code }), "ok"); // (each asked the other)
	assert.equal((await b.next("friend")).id, a.id);
});

test("a waiting request's sender blocked, or the one it went to: nothing told that a decline wouldn't", async () => {
	const a = await person("ANN"), b = await person("BO"), c = await person("CY");
	await a.do({ t: "ask", code: b.me.code }), await b.next("request"), await a.next("sent");
	await b.do({ t: "block", id: a.id });
	await a.none("nosent"), assert.equal(await why(a, { t: "find", code: b.me.code }), "asked");
	await a.do({ t: "ask", code: c.me.code }), await c.next("request");
	await a.do({ t: "block", id: c.id }); // (the asker blocks: taken back)
	assert.equal((await c.next("norequest")).id, a.id), assert.equal((await a.next("nosent")).id, c.id);
});

test("removed: gone on both sides", async () => {
	const a = await person("ANN"), b = await person("BO");
	await friends(a, b);
	await a.do({ t: "remove", id: b.id });
	assert.equal((await b.next("unfriend")).id, a.id), assert.equal((await a.next("unfriend")).id, b.id);
	assert.deepEqual((await again(b.key)).state.friends, []);
});

test("a nickname: kept for its owner, never told to the friend", async () => {
	const a = await person("SAM"), b = await person("SAM");
	await friends(a, b);
	const a2 = await second(a);
	assert.equal(await why(a, { t: "nick", id: b.id, nick: "cousin sam" }), "ok");
	assert.deepEqual(await a2.next("friend"), { t: "friend", id: b.id, nick: "COUSIN SAM" });
	await b.none("friend"), assert.ok(!JSON.stringify(b.inbox).includes("COUSIN"));
	assert.equal((await again(a.key)).state.friends[0].nick, "COUSIN SAM"), assert.equal((await again(b.key)).state.friends[0].nick, "");
	assert.equal(await why(a, { t: "nick", id: b.id, nick: "" }), "ok"), assert.equal((await again(a.key)).state.friends[0].nick, "");
	assert.equal(await why(a, { t: "nick", id: a.id, nick: "ME" }), "who");
});

test("the profile: name, picture and switches at once on every device and for friends", async () => {
	const a = await person("ANN"), b = await person("BO");
	await friends(a, b);
	const a2 = await second(a);
	a.clear(), b.clear();
	assert.equal(await why(a, { t: "set", name: "アン", pic: 9 }), "ok");
	assert.deepEqual(((x) => [x.name, x.pic])((await a2.next("me")).me), ["アン", 9]);
	assert.deepEqual(((x) => [x.name, x.pic, x.online])(await b.next("friend")), ["アン", 9, true]);
	assert.equal(await why(a, { t: "set", name: "SEGA" }), "name"), assert.equal(await why(a, { t: "set", name: "!!!" }), "name");
	await a.do({ t: "set", join: false }), assert.equal((await b.next("friend")).join, false);
	await a.do({ t: "set", show_country: false });
	assert.equal((await b.next("friend")).country, ""), assert.equal((await it.tables()).accounts.find((x) => x.id === a.id).country, ""); // (not even kept)
	await b.none("friend"), await a.do({ t: "set", join: false }), await b.none("friend"); // (nothing changed: nothing told)
	for (let i = 0; i < 4; i++) assert.equal(await why(a, { t: "set", name: "N" + i }), "ok");
	const r = await a.do({ t: "set", name: "N9" });
	assert.equal(r.why, "wait"), assert.ok(r.wait > 86000 && r.wait <= 86400);
});

test("hidden: offline for friends, last seen when it was hidden and nothing after", async () => {
	const a = await person("ANN"), b = await person("BO");
	await friends(a, b);
	const a2 = await second(a);
	b.clear();
	await a.do({ t: "set", online: false });
	const f = await b.next("friend");
	assert.deepEqual([f.online, f.kind, f.join], [false, "", false]), assert.ok(f.ago <= 1);
	assert.equal((await a2.next("me", (m) => !m.me.online)).me.online, false); // (every device)
	const seen = (await it.tables()).accounts.find((x) => x.id === a.id).seen;
	await a.do({ t: "doing", kind: "room", stage: 3 }), await a.do({ t: "set", join: false }), await b.none("friend");
	await sleep(1100);
	await a.close(), await a2.close();
	const c = await again(a.key);
	await b.none("friend"), assert.equal((await it.tables()).accounts.find((x) => x.id === a.id).seen, seen);
	assert.ok((await again(b.key)).state.friends[0].ago >= 1);
	assert.equal(c.state.friends[0].online, true); // (it still sees them)
	await c.do({ t: "set", online: true }), assert.equal((await b.next("friend")).online, true);
});

test("two devices: online once, last seen from the last one, the game started last shown", async () => {
	const a = await person("ANN"), b = await person("BO");
	await friends(a, b);
	const a2 = await second(a);
	await b.none("friend"); // (already online)
	assert.equal(a2.state.friends.length, 1), assert.equal(a2.me.devices, 2);
	await a.do({ t: "doing", kind: "alone", stage: 2 });
	assert.deepEqual(((x) => [x.kind, x.stage])(await b.next("friend")), ["alone", 2]);
	await sleep(20), await a2.do({ t: "doing", kind: "room", stage: 5 });
	assert.deepEqual(((x) => [x.kind, x.stage])(await b.next("friend")), ["room", 5]);
	await a.do({ t: "doing", kind: "alone", stage: 3 }); // (the older game going on: still the newer one)
	assert.deepEqual(((x) => [x.kind, x.stage])(await b.next("friend")), ["room", 5]);
	await a2.close();
	assert.deepEqual(((x) => [x.online, x.kind, x.stage])(await b.next("friend")), [true, "alone", 3]);
	await a.do({ t: "doing", kind: "" }), assert.equal((await b.next("friend")).kind, "");
	await a.close(), assert.equal((await b.next("friend")).online, false);
	const c = await person("CY");
	await friends(b, c); // (asked on every device, gone from the others once answered)
	const b2 = await second(b), d = await person("DI");
	await d.do({ t: "ask", code: b.me.code });
	await b.next("request"), await b2.next("request");
	await b2.do({ t: "accept", id: d.id }), assert.equal((await b.next("norequest")).id, d.id), assert.equal((await b.next("friend")).id, d.id);
});

test("log out other devices; remove this one, never the only way in", async () => {
	const a = await person("ANN");
	assert.equal(await why(a, { t: "forget" }), "nologin");
	const a2 = await second(a), a3 = await it.device();
	await a3.do({ t: "enter", key: a3.key, code: a2.code });
	assert.equal(await why(a, { t: "others" }), "ok");
	assert.equal((await a2.next("out")).why, "others"), assert.equal((await a3.next("out")).why, "others");
	await a2.over();
	assert.equal(await why(await it.device(), { t: "login", key: a2.key }), "key");
	assert.equal((await a.next("me", (m) => m.me.devices === 1)).me.recovery, true);
	assert.equal(await why(a, { t: "forget" }), "ok"), await a.over();
	assert.equal(await why(await it.device(), { t: "login", key: a.key }), "key");
	const back = await it.device();
	assert.equal((await back.do({ t: "enter", key: back.key, code: a2.code.toLowerCase().replace(/(.{4})/g, "$1 ") })).me.id, a.id);
});

test("a new recovery code stops the old one; neither is kept", async () => {
	const a = await person("ANN");
	const one = (await a.do({ t: "recovery" })).code, two = (await a.do({ t: "recovery" })).code;
	assert.match(two, /^[A-HJ-NP-Z2-9]{16}$/), assert.notEqual(one, two);
	const d = await it.device();
	assert.equal(await why(d, { t: "enter", key: d.key, code: one }), "code");
	assert.equal((await d.do({ t: "enter", key: d.key, code: two })).t, "state");
	const kept = JSON.stringify(await it.tables());
	assert.ok(!kept.includes(one) && !kept.includes(two));
});

test("a device gone without a word is offline after a while; one that only pings stays", async () => {
	const a = await person("ANN"), b = await person("BO"), quiet = await it.device();
	await friends(a, b);
	pings.delete(a);
	const from = Date.now(), f = await b.next("friend", (m) => !m.online);
	assert.ok(Date.now() - from < GONE + 3 * SWEEP + 500), assert.equal(f.id, a.id);
	await quiet.over(); // (one that never logged in: sent away too)
	assert.equal(b.closed(), false);
});

test("reports: the person, the name at that time, once more for the owner to put right", async () => {
	const a = await person("ANN"), b = await person("BO"), c = await person("CY");
	assert.equal(await why(a, { t: "report", id: b.id, why: 0 }), "who"); // (a stranger)
	await friends(a, b), await friends(b, c);
	const before = (await it.admin("/reports")).length;
	assert.equal(await why(a, { t: "report", id: b.id, why: 7 }), "message");
	assert.equal(await why(a, { t: "report", id: b.id, why: 0, block: true }), "ok");
	assert.equal((await a.next("unfriend")).id, b.id), assert.equal((await b.next("unfriend")).id, a.id);
	await b.do({ t: "set", name: "BOB" }), await b.next("me", (m) => m.me.name === "BOB"), await c.next("friend", (m) => m.name === "BOB"); // (each on its own connection, so waited for)
	const all = await it.admin("/reports"), r = all.at(-1);
	assert.equal(all.length, before + 1), assert.deepEqual([r.sender, r.about, r.name, r.name_now, r.why], [a.id, b.id, "BO", "BOB", 0]);
	assert.deepEqual(await it.admin(`/name?id=${b.id}`, "POST"), { done: true });
	assert.deepEqual(((x) => [x.name, x.renamed])((await b.next("me")).me), ["PLAYER", true]), assert.equal((await c.next("friend")).name, "PLAYER");
	await b.do({ t: "set", name: "BOBBY" }), assert.equal((await b.next("me")).me.renamed, false);
	assert.deepEqual(await it.admin("/name?id=nobody", "POST"), { done: false });
	assert.equal((await fetch(`http://127.0.0.1:${it.port}/v1/admin/friends/reports`)).status, 404); // (the owner only)
	assert.equal((await fetch(`http://127.0.0.1:${it.port}/v1/admin/friends?off=1`, { method: "POST" })).status, 404);
});

test("an account deleted leaves nothing in any table, everywhere at once", async () => {
	const a = await person("GONER"), [b, c, d, e, f] = await Promise.all(["BO", "CY", "DI", "ED", "FI"].map((n) => person(n)));
	await friends(a, b);
	const a2 = await second(a);
	await a.do({ t: "nick", id: b.id, nick: "PAL" }), await b.do({ t: "nick", id: a.id, nick: "PAL2" });
	await a.do({ t: "ask", code: c.me.code }), await c.next("request");
	await d.do({ t: "ask", code: a.me.code }), await a.next("request"), await d.next("sent");
	await e.do({ t: "ask", code: a.me.code }), await a.next("request"), await a.do({ t: "block", id: e.id });
	await f.do({ t: "ask", code: a.me.code }), await a.next("request"), await f.do({ t: "block", id: a.id });
	await b.do({ t: "report", id: a.id, why: 1 }), await a.do({ t: "report", id: b.id, why: 1 });
	b.clear();
	const { key } = (await it.tables()).devices.find((x) => x.account === a.id);
	assert.equal(await why(a, { t: "delete" }), "ok"), await a.over();
	assert.equal((await a2.next("out")).why, "deleted"), await a2.over();
	assert.equal((await b.next("unfriend")).id, a.id), assert.equal((await c.next("norequest")).id, a.id), assert.equal((await d.next("nosent")).id, a.id);
	const t = await it.tables(), left = Object.entries(t).filter(([, rows]) => JSON.stringify(rows).match(new RegExp(`${a.id}|GONER|${a.me.code}|${key}`)));
	assert.deepEqual(left.map(([n, rows]) => [n, rows.filter((r) => JSON.stringify(r).includes(a.id))]), []);
	assert.equal(await why(await it.device(), { t: "login", key: a.key }), "key"), assert.equal(await why(b, { t: "find", code: a.me.code }), "code");
	assert.deepEqual((await again(b.key)).state.friends, []);
});

test("limits: 20 requests waiting, wrong codes, asking one player again and again", async () => {
	const a = await person("ANN"), many = [];
	for (let i = 0; i < 21; i++) many.push(await person("P" + i));
	for (const p of many.slice(0, 20)) assert.equal(await why(a, { t: "ask", code: p.me.code }), "ok");
	assert.equal(await why(a, { t: "ask", code: many[20].me.code }), "full");
	await a.do({ t: "cancel", id: many[0].id }), assert.equal(await why(a, { t: "ask", code: many[20].me.code }), "ok");
	const b = await person("BO"), c = await person("CY");
	for (let i = 0; i < 3; i++) assert.equal(await why(b, { t: "ask", code: c.me.code }), "ok"), await b.do({ t: "cancel", id: c.id });
	assert.equal(await why(b, { t: "ask", code: c.me.code }), "wait");
	for (let i = 0; i < 10; i++) assert.equal(await why(b, { t: "find", code: "ZZZZZZZZ" }), "code");
	const r = await b.do({ t: "find", code: c.me.code });
	assert.equal(r.why, "wait"), assert.ok(r.wait > 800 && r.wait <= 900);
});

test("anything else sent is refused and harms nothing", async () => {
	const a = await person("ANN"), b = await person("BO");
	await friends(a, b);
	for (const m of ["", "nonsense", "[]", "null", "5", '{"t":5}', '{"t":"constructor"}', '{"t":"__proto__"}', '{"t":"toString"}', "x".repeat(5000)]) {
		a.send(m);
		assert.equal((await a.next("error")).why, "message", m.slice(0, 30));
	}
	for (const t of ["nick", "accept", "decline", "cancel", "remove", "block", "unblock", "report"]) for (const id of [undefined, null, 5, {}, [], "'; DROP TABLE accounts;--", a.id])
		assert.notEqual((await a.do({ t, id, why: 0, nick: "X" })).why, "fault", `${t} ${JSON.stringify(id)}`);
	for (const m of [{ name: {} }, { name: 5 }, { pic: "x" }, { pic: -1 }, { pic: 1e9 }, { online: "yes" }, { join: 1 }]) assert.notEqual((await a.do({ t: "set", ...m })).why, "fault");
	for (const m of [{ kind: {}, stage: {} }, { kind: "room", stage: 1e99 }, { kind: "constructor" }]) assert.equal((await a.do({ t: "doing", ...m })).t, "ok");
	const s = (await again(a.key)).state;
	assert.equal(s.friends.length, 1), assert.equal(s.me.name, "ANN");
	assert.equal((await fetch(`http://127.0.0.1:${it.port}/v1/friends`)).status, 426);
	assert.ok(!/friends: \w+: /.test(it.said()), it.said().slice(-2000)); // (no fault logged in any test so far)
});

// Last: these lock this address or everyone out.
test("too many wrong recovery codes: a wait, from that address", async () => {
	const a = await person("ANN"), { code } = await a.do({ t: "recovery" }), d = await it.device();
	let n = 0;
	while ((await why(d, { t: "enter", key: d.key, code: "ZZZZZZZZZZZZZZZZ" })) === "code") n++;
	assert.ok(n >= 9 && n <= 10, String(n));
	const r = await d.do({ t: "enter", key: d.key, code });
	assert.equal(r.why, "wait"), assert.ok(r.wait > 0 && r.wait <= 900);
	assert.equal((await again(a.key)).state.t, "state"); // (a known device isn't touched)
});

test("turned off by the owner: everyone sent away, rooms untouched, back when turned on", async () => {
	const a = await person("ANN");
	assert.equal((await it.admin("?off=1", "POST")).off, true);
	await a.next("off"), await a.over();
	await assert.rejects(it.device(), /refused/);
	const r = await fetch(`http://127.0.0.1:${it.port}/v1/friends`, { headers: { Upgrade: "websocket" } }).catch(() => null);
	if (r) assert.notEqual(r.status, 101);
	const room = new WebSocket(`ws://127.0.0.1:${it.port}/v1/lobby`);
	await new Promise((ok) => room.addEventListener("open", ok));
	const answer = new Promise((ok) => room.addEventListener("message", (e) => ok(JSON.parse(e.data))));
	room.send(JSON.stringify({ t: "hello", build: "b", name: "Sega", names: true }));
	assert.equal((await answer).name_ok, false), room.close();
	assert.equal((await it.admin("?off=0", "POST")).off, false);
	assert.equal((await again(a.key)).state.me.name, "ANN");
});

test("unblocked: a request sent after it arrives, as from anyone", async () => {
	const a = await person("ANN"), b = await person("BO");
	await friends(a, b);
	await b.do({ t: "block", id: a.id }), await b.do({ t: "unblock", id: a.id });
	assert.equal(await why(a, { t: "ask", code: b.me.code }), "ok");
	assert.equal((await b.next("request")).id, a.id);
	await b.do({ t: "block", id: a.id }), await a.do({ t: "cancel", id: b.id }), await b.do({ t: "unblock", id: a.id }); // (cancelled while blocked)
	b.clear(), await b.none("request");
	assert.equal(await why(a, { t: "ask", code: b.me.code }), "ok");
	assert.equal((await b.next("request")).id, a.id);
});

test("wrong recovery codes from many places never keep another player out", async () => {
	for (let n = 0; n < 51; n++) {
		const d = await it.device(newKey(), `203.0.113.${n}`);
		for (let i = 0; i < 10; i++) await d.do({ t: "enter", key: d.key, code: "ZZZZZZZZZZZZZZZZ" });
		d.ws.close(1000);
	}
	const a = await person("ANN"), { code } = await a.do({ t: "recovery" }), d = await it.device(newKey(), "198.51.100.7");
	assert.equal((await d.do({ t: "enter", key: d.key, code })).t, "state");
});

test("the game open twice on one device, removed in one: the other is logged out too", async () => {
	const a = await person("ANN");
	await a.do({ t: "recovery" });
	const b = await again(a.key);
	assert.equal(await why(a, { t: "forget" }), "ok");
	assert.equal((await b.next("out")).why, "others"), await b.over();
});

test("blocked: never seen while the block lasts, however often it is asked", async () => {
	const a = await person("ANN"), b = await person("BO"), c = await person("CY");
	const unseen = async () => {
		const d = await again(b.key);
		assert.deepEqual(d.state.requests, []);
		for (const p of [a, c]) assert.equal(await why(d, { t: "accept", id: p.id }), "who");
	};
	await friends(a, b), await b.do({ t: "block", id: a.id });
	await a.do({ t: "ask", code: b.me.code }), await c.do({ t: "ask", code: b.me.code }), await b.next("request");
	await it.admin("/age?days=10", "POST"), await b.do({ t: "block", id: c.id }); // (blocked with its request waiting)
	await it.admin("/age?days=10", "POST");
	await a.do({ t: "cancel", id: b.id }), assert.equal(await why(a, { t: "ask", code: b.me.code }), "ok"); // (sent again before the first one's end)
	await it.admin("/age?days=11", "POST"), await unseen();
	assert.equal(await why(c, { t: "ask", code: b.me.code }), "ok"); // (its first one ended by itself)
	await it.admin("/age?days=10", "POST"), await unseen();
	b.clear(), await b.do({ t: "unblock", id: a.id });
	assert.equal((await b.next("request")).id, a.id);
});
