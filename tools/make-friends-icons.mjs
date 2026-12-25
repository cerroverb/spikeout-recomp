// The friends panel's icons (assets/ui/icons.png and icons.rcss's sprites): our own line drawings, white (the menu tints
// each: RmlUi's image-color), and the daily limit's hourglass in its own two colours. Drawn by a browser with no window:
//
//   node tools/make-friends-icons.mjs [BROWSER]     (Edge or Chrome; run in the repository's folder)
import { execFileSync } from "node:child_process";
import { mkdtempSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const browser = process.argv[2] || "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe";
const CELL = 64, EDGE = 4, ACROSS = 8; // (each 56 x 56 with 4 px clear round it: shown at 20-28 dp, up to 2x that in pixels)

// 24 x 24, lines 2 wide, round ends.
const icons = {
	"people": '<circle cx="9" cy="8" r="3.6"/><path d="M2.5 20c0-4 3-6 6.5-6s6.5 2 6.5 6"/><path d="M16 4.8a3.6 3.6 0 0 1 0 6.4M18 14.3c2.2.8 3.5 2.7 3.5 5.7"/>',
	"check": '<path d="M4 12.5l5.5 5.5L20 6.5"/>',
	"x": '<path d="M5 5l14 14M19 5L5 19"/>',
	"plus": '<path d="M12 5v14M5 12h14"/>',
	"add-player": '<circle cx="9" cy="8" r="3.6"/><path d="M2.5 20c0-4 3-6 6.5-6s6.5 2 6.5 6"/><path d="M19 8v6M16 11h6"/>',
	"tag": '<path d="M3.5 12V3.5H12l8.5 8.5-8.5 8.5zM7.8 7.8v.01"/>',
	"unfriend": '<circle cx="9.5" cy="8" r="3.8"/><path d="M2.5 20.5c0-4 3-6.5 7-6.5 1.5 0 2.8.3 3.9.9"/><path d="M16.5 15.5l5 5M21.5 15.5l-5 5"/>',
	"ban": '<circle cx="12" cy="12" r="9"/><path d="M5.6 5.6l12.8 12.8"/>',
	"flag": '<path d="M6 21V4M6 4.5h11l-2.5 4 2.5 4H6"/>',
	"face": '<circle cx="12" cy="12" r="9"/><path d="M8.5 14.5c1.8 2.3 5.2 2.3 7 0M9 9.5v.01M15 9.5v.01"/>',
	"pin": '<path d="M12 21s-7-6.2-7-11.2a7 7 0 0 1 14 0C19 14.8 12 21 12 21z"/><circle cx="12" cy="9.8" r="2.4"/>',
	"eye": '<path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/>',
	"eye-off": '<path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/><path d="M4 21L20 3"/>',
	"join": '<path d="M14 4h6v16h-6M3 12h11M10 8l4 4-4 4"/>',
	"user": '<circle cx="12" cy="8" r="4"/><path d="M4.5 20.5c0-4.2 3.2-6.5 7.5-6.5s7.5 2.3 7.5 6.5"/>',
	"out": '<path d="M10 4H4.5v16H10M9.5 12h11M16.5 8l4 4-4 4"/>',
	"device-x": '<path d="M3 5h18v10.5H3zM8.5 20h7M9.7 7.9l4.6 4.7M14.3 7.9l-4.6 4.7"/>',
	"devices": '<path d="M14 15.5H2.5V4.5H18V8M6.5 19.5h5"/><rect x="15" y="10.5" width="6.5" height="10" rx="1.2"/>',
	"trash": '<path d="M4 6.5h16M9 6V3.5h6V6M6 6.5l1 14h10l1-14M10 10.5v6M14 10.5v6"/>',
	"user-plus": '<circle cx="9.5" cy="8" r="3.8"/><path d="M2.5 20.5c0-4 3-6.5 7-6.5 1.5 0 2.8.3 3.9.9"/><path d="M19 14.5v6.5M15.750 17.750h6.5"/>',
	"key": '<circle cx="7.5" cy="15.5" r="4.5"/><path d="M10.7 12.3L20 3M16 7l3.5 3.5"/>',
	"keyboard": '<rect x="2" y="6" width="20" height="12.5" rx="2"/><path d="M6 10v.01M10 10v.01M14 10v.01M18 10v.01M8.5 14.5h7"/>',
	"copy": '<rect x="9" y="9" width="11" height="11" rx="2"/><path d="M5 15H4V4h11v1"/>',
	"save": '<path d="M12 3v12M7 10l5 5 5-5M4 21h16"/>',
	"back": '<path d="M19.5 12h-15M10 6l-6 6 6 6"/>',
	"warn": '<path d="M12 3L2 20h20zM12 10v4M12 17v.01"/>',
	"del": '<path d="M8 5h13v14H8l-6-7zM12 9.5l5 5M17 9.5l-5 5"/>',
};
const hourglass = [
	"ooooooooooo",
	".o.......o.",
	".o.......o.",
	".oyyyyyyyo.",
	"..oyyyyyo..",
	"...oyyyo...",
	"....oyo....",
	"...o.y.o...",
	"..o..y..o..",
	".o..yyy..o.",
	".o.yyyyy.o.",
	".oyyyyyyyo.",
	"ooooooooooo",
];

const names = [...Object.keys(icons), "hourglass"];
const at = (i) => [(i % ACROSS) * CELL + EDGE, Math.floor(i / ACROSS) * CELL + EDGE];
const size = CELL - 2 * EDGE, rows = Math.ceil(names.length / ACROSS);
let svg = "";
names.forEach((name, i) => {
	const [x, y] = at(i);
	if (name !== "hourglass") {
		svg += `<svg x="${x}" y="${y}" width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${icons[name]}</svg>`;
		return;
	}
	const px = 4, left = x + (size - 11 * px) / 2, top = y + (size - 13 * px) / 2;
	hourglass.forEach((row, r) => [...row].forEach((c, k) => {
		if (c !== ".") svg += `<rect x="${left + k * px}" y="${top + r * px}" width="${px}" height="${px}" fill="${c === "y" ? "#ffd34a" : "#ff9a3c"}"/>`;
	}));
});
const w = ACROSS * CELL, h = rows * CELL;
const folder = mkdtempSync(join(tmpdir(), "spikeout-icons-")), page = join(folder, "icons.html");
writeFileSync(page, `<!doctype html><style>html,body{margin:0;background:transparent}svg{display:block}</style><svg width="${w}" height="${h}">${svg}</svg>`);
execFileSync(browser, ["--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1", "--default-background-color=00000000", `--user-data-dir=${join(folder, "profile")}`,
	`--window-size=${w},${h}`, `--screenshot=${resolve("assets/ui/icons.png")}`, "file:///" + page.replaceAll("\\", "/")], { stdio: "ignore", timeout: 60000 });
writeFileSync("assets/ui/icons.rcss", "/* Made by tools/make-friends-icons.mjs: <img sprite=\"icon-people\"/>, tinted by image-color. */\n@spritesheet icons {\n\tsrc: icons.png;\n" +
	names.map((n, i) => `\ticon-${n}: ${at(i)[0]}px ${at(i)[1]}px ${size}px ${size}px;\n`).join("") + "}\n");
console.log(names.length, "icons", w, "x", h);
