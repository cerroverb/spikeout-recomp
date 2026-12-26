// The soft left edge of the friends panel's shade (assets/ui/softedge.png, friends.rcss): from clear to the shade's own
// colour along a curve, as a straight ramp shows a line at each end. node tools/make-soft-edge.mjs
import { writeFileSync } from "node:fs";
import { crc32, deflateSync } from "node:zlib";

const WIDE = 256, COLOUR = [0x10, 0x04, 0x04], MOST = 0xf2;
const row = [0]; // (the line's filter: none)
for (let x = 0; x < WIDE; x++) {
	const t = x / (WIDE - 1);
	row.push(...COLOUR, Math.round(MOST * t * t * t * (t * (6 * t - 15) + 10)));
}
const part = (name, data) => {
	const body = Buffer.concat([Buffer.from(name), data]), out = Buffer.alloc(body.length + 8);
	out.writeUInt32BE(data.length, 0), body.copy(out, 4), out.writeUInt32BE(crc32(body), body.length + 4);
	return out;
};
const head = Buffer.alloc(13);
head.writeUInt32BE(WIDE, 0), head.writeUInt32BE(1, 4), head.set([8, 6, 0, 0, 0], 8); // (8 bits, with alpha)
writeFileSync("assets/ui/softedge.png", Buffer.concat([Buffer.from("\x89PNG\r\n\x1a\n", "latin1"), part("IHDR", head), part("IDAT", deflateSync(Buffer.from(row))), part("IEND", Buffer.alloc(0))]));
