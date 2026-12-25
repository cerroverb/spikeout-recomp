// Logging in with Discord (docs/friends-lobby.md), the browser's part: Discord sends the player's browser here, the
// player's number is read and its token given up, and the browser goes on to the game on the same computer with a ticket.
//
// Only the connection that asked can use that ticket, and only the computer the browser runs on is told it: a login
// link sent to someone else logs nobody in, and a ticket pushed at a game from elsewhere does nothing.
//
// DISCORD_APP: the application's number (wrangler.jsonc; public). DISCORD_SECRET: its secret, if it is to be used
// (`npx wrangler secret put DISCORD_SECRET`): not needed, the exchange is protected by PKCE.

const TIMEOUT = 10000;
const AGENT = "DiscordBot (https://github.com/tastyrepublic/spikeout-recomp, 1)"; // (the form Discord asks for)

export const discordAt = (env) => (env.FRIENDS_TEST && env.DISCORD_URL) || "https://discord.com";
export const discordBackAt = (origin) => `${origin}/v1/friends/discord`;

// The page a login starts at. (prompt=consent: the browser may be another person's; Discord says there whose it is.)
export async function discordPage(env, origin, state, verifier) {
	const sum = new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(verifier)));
	const challenge = btoa(String.fromCharCode(...sum)).replaceAll("+", "-").replaceAll("/", "_").replaceAll("=", "");
	return `${discordAt(env)}/oauth2/authorize?` + new URLSearchParams({ client_id: env.DISCORD_APP, response_type: "code", scope: "identify", redirect_uri: discordBackAt(origin),
		state, prompt: "consent", code_challenge: challenge, code_challenge_method: "S256" }).toString().replaceAll("+", "%20");
}

const quiet = { "Cache-Control": "no-store", "Referrer-Policy": "no-referrer" };
const ended = () => new Response("This login has ended. Go back to the game and start it again.\n", { status: 400, headers: { "Content-Type": "text/plain; charset=utf-8", ...quiet } });
const to = (back, what) => new Response(null, { status: 302, headers: { Location: `${back}?${new URLSearchParams(what)}`, ...quiet } });

// GET /v1/friends/discord?code=...&state=... (no code: the player said no)
export async function discordBack(request, env, url) {
	const state = url.searchParams.get("state") || "", code = url.searchParams.get("code") || "", from = url.searchParams.get("iss");
	if (request.method !== "GET" || !/^[0-9a-f]{64}$/.test(state)) return ended();
	const it = env.FRIENDS.getByName("friends"), login = await it.discordCame(state);
	if (!login) return ended();
	if (!code) return to(login.back, { no: "cancelled" });
	if (from && from !== "https://discord.com") return to(login.back, { no: "fault" });
	try {
		const ticket = await it.discordIs(state, await whose(env, code, login.verifier, discordBackAt(login.origin)));
		return ticket ? to(login.back, { ticket }) : to(login.back, { no: "ended" });
	} catch (e) {
		console.error(`discord: ${e.message}`); // (never a code or a token)
		return to(login.back, { no: "fault" });
	}
}

async function whose(env, code, verifier, redirect_uri) {
	const at = discordAt(env), who = { client_id: env.DISCORD_APP, ...(env.DISCORD_SECRET ? { client_secret: env.DISCORD_SECRET } : {}) };
	const post = (path, form) => fetch(at + path, { method: "POST", headers: { "Content-Type": "application/x-www-form-urlencoded", "User-Agent": AGENT },
		body: new URLSearchParams({ ...form, ...who }).toString(), signal: AbortSignal.timeout(TIMEOUT) });
	const got = await post("/api/oauth2/token", { grant_type: "authorization_code", code, redirect_uri, code_verifier: verifier });
	if (!got.ok) throw new Error(`the token: ${got.status}`);
	const token = (await got.json()).access_token;
	if (typeof token !== "string" || !token) throw new Error("no token");
	let id;
	try {
		const me = await fetch(at + "/api/v10/users/@me", { headers: { Authorization: `Bearer ${token}`, "User-Agent": AGENT }, signal: AbortSignal.timeout(TIMEOUT) });
		if (!me.ok) throw new Error(`the player: ${me.status}`);
		id = (await me.json()).id;
	} finally { // (given up whatever came of it; one that can't be ends by itself)
		const given = await post("/api/oauth2/token/revoke", { token, token_type_hint: "access_token" }).catch(() => null);
		if (!given || !given.ok) console.warn(`discord: a token not given up: ${given ? given.status : "no answer"}`);
	}
	if (typeof id !== "string" || !/^\d{5,25}$/.test(id)) throw new Error("no number");
	return id;
}
