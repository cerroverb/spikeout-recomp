// Makes assets/names/han.txt, the characters a controller can type in a name and how each is typed, from the Unicode
// Character Database's Unihan files (Unicode License V3: assets/names/UNICODE-LICENSE.txt).
//   node tools/han-table.mjs FOLDER_OF_Unihan_*.txt [FONT.ttc]     (the font: every character checked to be in it)
// A line each, the most used first: "[=][tsj]CHARACTER PINYIN,.. CANGJIE KANA,.." ("-": none; KANA after a "*": in Japan's
// own lists; "=": as much used as the line before,
// its simplified or traditional form;
// "t", "s": in traditional or in simplified Chinese only, "j": Japan's own form). Bopomofo and Quick aren't kept: they come from the pinyin and the Cangjie code.
import { readFileSync, readdirSync, writeFileSync } from "node:fs";
const [dir, font] = process.argv.slice(2);
const c = new Map(); // code point -> its fields
for (const f of readdirSync(dir).filter((f) => /^Unihan_.*\.txt$/.test(f)))
	for (const line of readFileSync(`${dir}/${f}`, "utf8").split("\n")) {
		const [u, key, value] = line.split("\t");
		if (!value || u[0] !== "U") continue;
		const at = parseInt(u.slice(2), 16);
		if (!((at >= 0x3400 && at <= 0x4dbf) || (at >= 0x4e00 && at <= 0x9fff))) continue; // (the letters a name may have: src/net/names.hpp)
		(c.get(at) || c.set(at, {}).get(at))[key] = value.trim();
	}
const plain = (s) => s.normalize("NFD").replace(/u\u0308/g, "v").replace(/[\u0300-\u036f]/g, "").toLowerCase();
const others = (v) => (v || "").split(" ").filter(Boolean).map((x) => parseInt(x.slice(2), 16));
const used = (x) => [...(x?.kHanyuPinlu || "").matchAll(/\((\d+)\)/g)].reduce((n, m) => n + +m[1], 0);
const listed = (x) => +(x?.kTGH || "").split(":")[1] || 9999;
// (the counts are of words in books: a name's most used letters, the hundred most common surnames, count as well used too)
const SURNAMES = new Set(Array.from("王李张刘陈杨黄赵吴周徐孙马朱胡郭何林高罗郑梁谢宋唐许韩邓冯曹彭曾肖田董潘袁蔡蒋余于杜叶程魏苏吕丁任卢姚沈钟姜崔谭陆范汪廖石金韦贾夏付方邹熊白孟秦邱侯江尹薛闫段雷龙黎史陶贺毛郝顾龚邵万覃武钱戴严莫孔向常汤", (x) => x.codePointAt(0)));
// (Japan's new forms, 広 for 廣: as much used as the old)
const before = new Map();
for (const [at, x] of c) for (const m of (x.kJinmeiyoKanji || "").matchAll(/:U\+([0-9A-F]+)/g)) before.set(parseInt(m[1], 16), at);
const rows = [];
for (const [at, x] of c) {
	if (!(x.kUnihanCore2020 || x.kTGH || x.kBigFive || x.kGB0 || x.kJis0 || x.kJoyoKanji || x.kJinmeiyoKanji)) continue;
	const pinyin = new Set();
	for (const s of [x.kMandarin, (x.kHanyuPinlu || "").replace(/\(\d+\)/g, ""), (x.kTGHZ2013 || "").replace(/[\d.,]+:/g, ""), (x.kXHC1983 || "").replace(/[\d.,*]+:/g, "")])
		for (const p of (s || "").split(/[ ,]+/)) if (/^[a-z]+$/.test(plain(p)) && /[aeiouv]/.test(plain(p))) pinyin.add(plain(p));
	const regular = x.kJoyoKanji || x.kJinmeiyoKanji; // (Japan's own lists, the letters its names may have)
	const kana = new Set((regular || x.kJis0 ? x.kJapanese || "" : "").split(" ").filter(Boolean).map((k) => k.replace(/[\u30a1-\u30f6]/g, (l) => String.fromCharCode(l.charCodeAt(0) - 0x60))).filter((k) => /^[\u3041-\u3096\u30fc]+$/.test(k)));
	const code = (x.kCangjie || "").split(" ")[0];
	if (!pinyin.size && !kana.size && !code) continue;
	// (a traditional form is as much used as its simplified one)
	const simple = others(x.kSimplifiedVariant).filter((o) => o !== at && c.get(o)), form = simple.length && !x.kTGH ? c.get(simple[0]) : x;
	const usual = x.kJoyoKanji || x.kJinmeiyoKanji || (x.kBigFive && x.kBigFive < "C9");
	const group = simple.length && !x.kTGH ? simple[0] : at;
	const old = c.get(before.get(at)), oldForm = old && c.get(others(old.kSimplifiedVariant)[0]);
	const n = Math.max(used(x), used(form), used(old), used(oldForm)) + (SURNAMES.has(group) ? 1500 : 0), t = Math.min(listed(x), listed(form));
	// (one form of two, and not in the other's standard list: 後 has a simplified form, 后, itself a traditional letter too)
	const japan = (before.has(at) || x.kJoyoKanji) && !x.kTGH && !x.kBigFive;
	const kind = japan ? "j" : simple.length && !x.kTGH ? "t" : others(x.kTraditionalVariant).some((o) => o !== at) && !x.kBigFive ? "s" : "";
	rows.push({ at, kind, group, regular, n, tier: n ? 0 : t <= 3500 ? 1 : t <= 6500 || usual ? 2 : 3, t, pinyin: [...pinyin], code, kana: [...kana], old: simple.length && !x.kTGH ? 1 : 0 });
}
rows.sort((a, b) => a.tier - b.tier || b.n - a.n || a.t - b.t || a.group - b.group || a.old - b.old || a.at - b.at);
const ch = (r) => String.fromCodePoint(r.at);
writeFileSync(new URL("../assets/names/han.txt", import.meta.url),
	rows.map((r, i) => `${i && rows[i - 1].group === r.group ? "=" : ""}${r.kind}${ch(r)} ${r.pinyin.join(",") || "-"} ${r.code || "-"} ${r.kana.length ? (r.regular ? "*" : "") + r.kana.join(",") : "-"}\n`).join(""));
console.log(`${rows.length} characters (${["t", "s", "j"].map((k) => k + " " + rows.filter((r) => r.kind === k).length).join(", ")}); with pinyin ${rows.filter((r) => r.pinyin.length).length}, Cangjie ${rows.filter((r) => r.code).length}, kana ${rows.filter((r) => r.kana.length).length}`);

if (font) {
	const b = readFileSync(font), u16 = (o) => b.readUInt16BE(o), u32 = (o) => b.readUInt32BE(o);
	for (let i = 0; i < u32(8); ++i) {
		const at = u32(12 + 4 * i), tables = {};
		for (let t = 0; t < u16(at + 4); ++t) tables[b.toString("latin1", at + 12 + 16 * t, at + 16 + 16 * t)] = u32(at + 20 + 16 * t);
		let name = "";
		for (let n = tables.name + 6, k = 0; k < u16(tables.name + 2); ++k, n += 12)
			if (u16(n) === 3 && u16(n + 6) === 4) name ||= Buffer.from(b.subarray(tables.name + u16(tables.name + 4) + u16(n + 10), tables.name + u16(tables.name + 4) + u16(n + 10) + u16(n + 8))).swap16().toString("utf16le");
		const has = new Set();
		for (let e = tables.cmap + 4, k = 0; k < u16(tables.cmap + 2); ++k, e += 8) {
			const s = tables.cmap + u32(e + 4);
			if (u16(s) === 12) for (let g = 0; g < u32(s + 12); ++g) for (let p = u32(s + 16 + 12 * g); p <= u32(s + 20 + 12 * g); ++p) has.add(p);
		}
		const need = [...rows.map((r) => r.at), ...Array.from("々〇ー゛゜›"), ...Array.from({ length: 86 }, (_, k) => 0x3041 + k), ...Array.from({ length: 90 }, (_, k) => 0x30a1 + k), ...Array.from({ length: 37 }, (_, k) => 0x3105 + k)].map((x) => (typeof x === "string" ? x.codePointAt(0) : x));
		const all = []; for (let p = 0x3400; p <= 0x9fff; ++p) if ((p < 0x4dc0 || p >= 0x4e00) && !has.has(p)) all.push(p);
		console.log(`face ${i}: ${name}; missing of ours: ${need.filter((p) => !has.has(p)).map((p) => String.fromCodePoint(p)).join("") || "none"}; of every letter a name may have: ${all.length}${all.length && all.length < 60 ? " " + all.map((p) => p.toString(16)).join(" ") : ""}`);
	}
}
