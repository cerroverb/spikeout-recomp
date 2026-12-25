// Players' names: which letters one may have, how long it may be, and the filter (docs/friends-lobby.md, "Names"). Used for the
// friends' accounts (src/friends.js) and, for the filter only, the Player name of games without an account (src/index.js).

export const NAME_WIDTH = 12; // (a Chinese or Japanese letter counts two)

const wide = (c) => (c.codePointAt(0) > 0x2e7f ? 2 : 1);

// A name as it is kept: capitals, wide letters made plain, only what the game's letter pages have, cut at NAME_WIDTH.
export function clean(name) {
	let out = "", width = 0;
	if (typeof name !== "string") return "";
	for (const c of name.normalize("NFKC").toUpperCase().replace(/\s+/g, " ").trim().slice(0, 64)) {
		if (!/^[A-Z0-9 \-_.\u3005\u3007\u3041-\u3096\u30a1-\u30fa\u30fc\u3400-\u4db5\u4e00-\u9fef]$/.test(c)) continue;
		if (width + wide(c) > NAME_WIDTH) break;
		out += c, width += wide(c);
	}
	return out.replace(/ +/g, " ").trim();
}

// ---- The filter ----
// A short, strict list: names that are fine must pass (test/names.test.js has many). The player is told "Please choose
// another name", never which word.

// Refused wherever they are in a name.
const ANYWHERE = ["FUCK", "NIGGER", "NIGGA", "FAGGOT", "ASSHOLE", "CUNT", "BITCH", "BULLSHIT", "HITLER",
	// Chinese, traditional and simplified (the owner looks these over)
	"操你", "肏", "傻逼", "傻屄", "煞筆", "煞笔", "草泥馬", "草泥马", "他媽的", "他妈的", "媽逼", "妈逼", "雞巴", "鸡巴", "屌你", "仆街", "婊子", "強姦", "强奸",
	"管理員", "管理员", "官方",
	// Japanese (katakana is read as hiragana first)
	"ちんこ", "ちんぽ", "まんこ", "おめこ", "死ね", "強姦", "管理人", "公式"];
// Refused only as a word of their own (SHITARA, GRAPE, NAZIR, BADMINTON, SEGAWA are names or good words).
const ALONE = ["SHIT", "SHITS", "SHITTY", "SHITHEAD", "WHORE", "WHORES", "SLUT", "SLUTS", "PENIS", "PUSSY", "PORN", "NAZI", "NAZIS", "RAPE", "RAPIST", "KKK",
	"CHINK", "FAG", "FAGS", "RETARD", "TRANNY", "ADMIN", "ADMINS", "ADMINISTRATOR", "MODERATOR", "SEGA", "STAFF", "OFFICIAL",
	"しね", "れいぷ", "せが", "世嘉"];
// Good words that hold a bad one: taken out before looking.
const GOOD = ["SCUNTHORPE", "SNIGGER", "ぱちんこ", "ちんこう", "ちんぽう", "まんこう", "非公式"];

// What stands in for a letter: numbers and signs that look like it, a star over a vowel; and any letter again and again.
const LIKE = { A: "A4@*", B: "B8", E: "E3*", I: "I1!|*", L: "L1|", O: "O0*", S: "S5$", T: "T7+", U: "UV*" };
const letters = (word) => [...word].reduce((runs, c) => (runs.length && runs.at(-1)[0] === c ? runs.at(-1)[1]++ : runs.push([c, 1]), runs), [])
	.map(([c, n]) => `[${(LIKE[c] || c).replace(/[|$*+]/g, "\\$&")}]${n > 1 ? `{${n},}` : "+"}`).join("");
const anywhere = new RegExp(ANYWHERE.map(letters).join("|"));
const alone = new RegExp(`^(?:${ALONE.map(letters).join("|")})[0-9ー]*$`);
const good = new RegExp(GOOD.join("|"), "g");

export function fine(name) {
	const plain = String(name).normalize("NFKD").replace(/[\u0300-\u036f]/g, "").normalize("NFC").toUpperCase()
		.replace(/[\u30a1-\u30f6]/g, (c) => String.fromCharCode(c.charCodeAt(0) - 0x60)) // (katakana as hiragana)
		.replace(good, " ");
	const words = plain.split(/[^\p{L}\p{N}@$!|*+]+/u).filter(Boolean);
	const all = words.join("");
	return !anywhere.test(all) && !alone.test(all) && !words.some((w) => alone.test(w));
}
