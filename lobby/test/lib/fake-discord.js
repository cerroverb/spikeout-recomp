// A stand-in for Discord's login, run here for the tests: its page says yes at once, as whoever `who` names ("" says no).
import { createHash, randomBytes } from "node:crypto";
import { createServer } from "node:http";

export async function fakeDiscord(port, app) {
	const codes = new Map(), tokens = new Map(), it = { who: "100000000000000001", broken: "", log: [], tokens };
	const server = createServer(async (q, r) => {
		const url = new URL(q.url, `http://127.0.0.1:${port}`), p = url.searchParams;
		let body = "";
		for await (const c of q) body += c;
		const say = (status, j) => (r.writeHead(status, { "Content-Type": "application/json" }), r.end(JSON.stringify(j)));
		it.log.push(url.pathname);
		if (it.broken === url.pathname) return say(500, {});
		if (url.pathname === "/oauth2/authorize") {
			if (p.get("client_id") !== app || p.get("response_type") !== "code" || p.get("scope") !== "identify" || p.get("code_challenge_method") !== "S256") return say(400, { error: "invalid_request" });
			const to = new URL(p.get("redirect_uri")), code = randomBytes(15).toString("hex");
			to.searchParams.set("state", p.get("state"));
			if (it.who) codes.set(code, { who: it.who, challenge: p.get("code_challenge"), back: p.get("redirect_uri") }), to.searchParams.set("code", code), to.searchParams.set("iss", "https://discord.com");
			else to.searchParams.set("error", "access_denied");
			r.writeHead(302, { Location: to.href });
			return r.end();
		}
		const f = new URLSearchParams(body);
		if (url.pathname === "/api/oauth2/token") {
			const c = codes.get(f.get("code"));
			codes.delete(f.get("code"));
			const sum = createHash("sha256").update(f.get("code_verifier") || "").digest("base64url");
			if (!c || f.get("client_id") !== app || f.get("grant_type") !== "authorization_code" || f.get("redirect_uri") !== c.back || sum !== c.challenge) return say(400, { error: "invalid_grant" });
			const token = randomBytes(15).toString("hex");
			tokens.set(token, c.who);
			return say(200, { access_token: token, token_type: "Bearer", scope: "identify" });
		}
		if (url.pathname === "/api/v10/users/@me") {
			const who = tokens.get((q.headers.authorization || "").replace("Bearer ", ""));
			return who ? say(200, { id: who, username: "secretname" }) : say(401, {});
		}
		if (url.pathname === "/api/oauth2/token/revoke") return tokens.delete(f.get("token")), say(200, {});
		say(404, {});
	});
	await new Promise((ok) => server.listen(port, "127.0.0.1", ok));
	return Object.assign(it, { url: `http://127.0.0.1:${port}`, stop: () => (server.closeAllConnections(), server.close()) });
}

// The player's browser: from page to page, up to the game's own address, which is not asked for but told: {to, params}.
export async function browse(url, port) {
	for (let i = 0; i < 6; i++) {
		if (new URL(url).port === String(port)) return { to: url, params: Object.fromEntries(new URL(url).searchParams) };
		const r = await fetch(url, { redirect: "manual" });
		if (!r.headers.get("Location")) return { status: r.status, text: await r.text() };
		url = r.headers.get("Location");
	}
	throw new Error("round and round");
}
