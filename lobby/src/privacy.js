// The privacy page (GET /privacy), opened from the friends list's login page. Keep it true: what friends.js, discord.js and
// index.js keep is said here.
const CONTACT = "https://github.com/tastyrepublic/spikeout-recomp/issues";
const PAGE = `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Spikeout recomp: privacy</title>
<style>
body { max-width: 42rem; margin: 0 auto; padding: 2rem 1.2rem 4rem; font: 1rem/1.6 system-ui, sans-serif; color: #f3e9e4; background: #160806; }
h1 { font-size: 1.6rem; color: #ff9a3c; } h2 { font-size: 1.1rem; margin-top: 2rem; color: #ff9a3c; } a { color: #ffb060; } li { margin: .3rem 0; }
</style>
</head>
<body>
<h1>Privacy</h1>
<p>Spikeout recomp is a free fan project, not affiliated with SEGA. You can play without an account. There are no ads and no tracking, and nothing is sold.</p>
<h2>If you create an account</h2>
<p>The friends list keeps:</p>
<ul>
<li>your name, the picture you chose, your friend code and your settings</li>
<li>your country, unless you hide it</li>
<li>your friends, the nicknames you gave them, friend requests and blocked players</li>
<li>when you made the account and when you were last online</li>
<li>reports about players: who sent it, about whom, the name and the reason</li>
<li>a fingerprint of each device's key and of your recovery code, never the code itself</li>
</ul>
<p>Friends see your name, picture, country, whether you are online and what you play. You can hide your country and your online status. Players who have your friend code see your name and picture.</p>
<h2>If you log in with Discord</h2>
<p>You log in on Discord's own page, and the game never sees your password. We ask Discord only who you are, and keep only a fingerprint of your Discord account's number, to know you again. Your Discord name and picture come with the answer and are not kept. We don't ask for your email address, friends or servers. Discord is for ages 13 and up (older in some countries).</p>
<h2>Playing online</h2>
<p>Players in one game connect to each other, so their computers see each other's internet address, unless the game goes over the relay. The lobby shows your player name and country in the list of games. Limits against misuse count by a fingerprint of your internet address, kept for about two days at most in the friends list.</p>
<h2>Reports from the game</h2>
<p>Only if you say yes: how a network game ran, the buttons pressed, and problems with their logs. Problem files are locked so that only the project can open them, and are deleted after 90 days at most. You can turn this off in the menu with Send reports.</p>
<h2>Deleting it</h2>
<ul>
<li>Friends &gt; your picture &gt; Account &gt; <b>Delete account</b> removes your account and everything above that belongs to it, at once, on every device. Cloudflare can restore an older copy of the database for up to 30 days.</li>
<li>Account &gt; Discord &gt; <b>Unlink</b> removes only the Discord fingerprint.</li>
</ul>
<h2>Where it is kept</h2>
<p>On Cloudflare, which runs the lobby and the relay. We share it with nobody else.</p>
<h2>Questions</h2>
<p>Ask on the project's <a href="${CONTACT}">GitHub page</a>. It is public, so don't write anything private there.</p>
</body>
</html>
`;
export const privacy = () => new Response(PAGE, { headers: { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "max-age=3600",
	"Content-Security-Policy": "default-src 'none'; style-src 'unsafe-inline'", "X-Content-Type-Options": "nosniff" } });
