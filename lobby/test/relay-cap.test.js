// The relay's monthly cap (src/index.js, RELAY_CAP), with Cloudflare's usage figures and its relay played by a server
// here: `npm test`. Limits scaled to 0.8, 0.9 and 0.98 GB (CAP_SCALE), the figure read again after 1 s (USAGE_EVERY).
import { test, before, after, beforeEach } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { join } from "node:path";

const PORT = 8792, FAKE = 8793;
const EVERY = 1000;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let dev, fake;
let gb = 0, broken = false, asked = 0, given = 0, queries = [];
const revoked = new Set();

before(async () => {
	fake = createServer((req, res) => {
		let body = "";
		req.on("data", (c) => (body += c));
		req.on("end", () => {
			const json = (code, o) => (res.writeHead(code, { "Content-Type": "application/json" }), res.end(o ? JSON.stringify(o) : undefined));
			if (req.url === "/graphql") {
				asked++, queries.push(JSON.parse(body));
				if (req.headers.authorization !== "Bearer usage-token") return json(403, {});
				if (broken) return json(200, { data: null, errors: [{ message: "quota" }] });
				const parts = [...JSON.parse(body).query.matchAll(/(\w): callsTurn/g)].map((m) => m[1]);
				const each = parts.map((p) => [p, [{ sum: { egressBytes: (gb * 1e9) / parts.length } }]]);
				return json(200, { data: { viewer: { accounts: [Object.fromEntries(each)] } }, errors: null });
			}
			const r = /^\/turn\/keys\/key\/credentials\/([^/]+)\/revoke$/.exec(req.url);
			if (r) return revoked.add(decodeURIComponent(r[1])), json(204);
			if (req.url === "/turn/keys/key/credentials/generate-ice-servers")
				return json(201, { iceServers: [{ urls: ["stun:x:3478"] }, { urls: ["turn:x:3478?transport=udp"], username: `user/${++given}`, credential: "c" }] });
			json(404, {});
		});
	});
	await new Promise((r) => fake.listen(FAKE, "127.0.0.1", r));
	const vars = { TURN_KEY_ID: "key", TURN_KEY_API_TOKEN: "relay-token", TURN_URL: `http://127.0.0.1:${FAKE}/turn`, USAGE_TOKEN: "usage-token",
		USAGE_ACCOUNT: "acc", USAGE_URL: `http://127.0.0.1:${FAKE}/graphql`, USAGE_EVERY: EVERY, CAP_SCALE: "0.001", ADMIN_TOKEN: "test-admin" };
	dev = spawn("npx", ["wrangler", "dev", "--port", String(PORT), "--inspector-port", "9331", "--ip", "127.0.0.1", ...Object.entries(vars).flatMap(([k, v]) => ["--var", `${k}:${v}`]),
		"--persist-to", join(tmpdir(), `spikeout-relay-test-${Date.now()}`)], { cwd: new URL("..", import.meta.url), shell: true, stdio: ["ignore", "pipe", "pipe"] });
	await new Promise((resolve, reject) => {
		const timer = setTimeout(() => reject(new Error("wrangler dev didn't start")), 60000);
		const look = (c) => /Ready on/.test(c.toString()) && (clearTimeout(timer), resolve());
		dev.stdout.on("data", look), dev.stderr.on("data", look);
	});
});
after(() => {
	fake.close(), fake.closeAllConnections();
	if (process.platform === "win32") spawn("taskkill", ["/pid", String(dev.pid), "/T", "/F"]);
	else dev.kill();
});
beforeEach(async () => {
	broken = false, gb = 0;
	await sleep(EVERY + 100); // (the figure asked for again in each test)
	await ask({ t: "turn" });
});

// One message on a connection of its own: its answer (an error too).
async function ask(m) {
	const ws = new WebSocket(`ws://127.0.0.1:${PORT}/v1/lobby`);
	await new Promise((resolve, reject) => (ws.addEventListener("open", resolve), ws.addEventListener("error", reject)));
	const answer = new Promise((resolve, reject) => {
		const timer = setTimeout(() => reject(new Error(`no answer to ${m.t}`)), 8000);
		ws.addEventListener("message", (e) => (clearTimeout(timer), resolve(JSON.parse(e.data))));
	});
	ws.send(JSON.stringify(m));
	try { return await answer; } finally { ws.close(); }
}
const hello = () => ask({ t: "hello", build: "b", name: "Ann" });
const state = async () => (await fetch(`http://127.0.0.1:${PORT}/v1/admin/relay`, { headers: { Authorization: "Bearer test-admin" } })).json();
const list = async () => ask({ t: "list" });
const back = () => { const d = new Date(); return new Date(Date.UTC(d.getUTCFullYear(), d.getUTCMonth() + (d.getUTCDate() < 26 ? 0 : 1), 26)).toISOString().slice(0, 10); };
const user = (turn) => turn.iceServers.find((s) => s.username).username;

test("under the cap: a login for everyone, the month's figure asked for once in a while", async () => {
	gb = 0.5;
	await sleep(EVERY + 100);
	const before = asked;
	const all = await Promise.all([ask({ t: "turn" }), ask({ t: "turn" }), ask({ t: "turn", watch: true })]);
	assert.ok(all.every((t) => t.t === "turn" && user(t)));
	assert.equal(asked - before, 1);
	assert.equal((await hello()).turn, true);
	assert.equal((await hello()).relay_back, undefined), assert.equal((await list()).relay_back, undefined);
	const s = await state();
	assert.equal(s.capped, true), assert.equal(s.gb, 0.5), assert.equal(s.guessed, false);
	// (the billing month and no other, from the 26th to today, no day left out or counted twice)
	const q = queries.at(-1), day = new Date().toISOString().slice(0, 10);
	const d = new Date(), start = new Date(Date.UTC(d.getUTCFullYear(), d.getUTCMonth() - (d.getUTCDate() < 26 ? 1 : 0), 26)).toISOString().slice(0, 10);
	assert.equal(q.variables.account, "acc");
	const spans = [...q.query.matchAll(/date_geq: "([\d-]+)", date_leq: "([\d-]+)"/g)].map((m) => [m[1], m[2]]);
	assert.equal(spans[0][0], start), assert.equal(spans.at(-1)[1], day);
	if (spans.length === 2) assert.equal(Date.parse(spans[1][0]) - Date.parse(spans[0][1]), 86400e3);
});

test("past the first: spectators get none, players do", async () => {
	gb = 0.85;
	await sleep(EVERY + 100);
	assert.equal((await ask({ t: "turn" })).t, "turn");
	const no = await ask({ t: "turn", watch: true });
	assert.match(no.why, /kept for players/), assert.equal(no.kept, true), assert.equal(no.relay_back, back());
	assert.equal((await hello()).turn, true), assert.equal((await hello()).relay_back, undefined); // (players aren't told)
});

test("past the second: nobody gets one, those given go on; past the last: taken back", async () => {
	const mine = user(await ask({ t: "turn" }));
	gb = 0.92;
	await sleep(EVERY + 100);
	const no = await ask({ t: "turn" });
	assert.match(no.why, /used up for this month/), assert.equal(no.kept, undefined), assert.equal(no.relay_back, back());
	const h = await hello();
	assert.equal(h.turn, false), assert.equal(h.relay_back, back()), assert.equal((await list()).relay_back, back());
	await sleep(3 * EVERY);
	assert.ok(!revoked.has(mine));
	gb = 0.99; // (nobody asks for a login any more: found by the lobby itself)
	for (let i = 0; i < 100 && !revoked.has(mine); i++) await sleep(100);
	assert.ok(revoked.has(mine));
	for (let i = 0; i < 50 && (await state()).logins; i++) await sleep(100);
	assert.equal((await state()).logins, 0);
});

test("a figure that can't be read: the last one at first, then a guess on top", async () => {
	gb = 0.89;
	await sleep(EVERY + 100);
	assert.equal((await ask({ t: "turn" })).t, "turn");
	broken = true;
	await sleep(EVERY + 100);
	assert.equal((await ask({ t: "turn" })).t, "turn"); // (one missed)
	const start = Date.now();
	let s;
	do s = await state(); while (!s.guessed && Date.now() - start < 6000 && (await sleep(100), true));
	assert.ok(s.guessed && s.gb >= 0.89 && s.read_gb === 0.89 && /quota/.test(s.why), JSON.stringify(s));
	broken = false; // (readable again: the real figure)
	await sleep(EVERY + 100);
	await ask({ t: "turn" });
	assert.equal((await state()).guessed, false);
});
