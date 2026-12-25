// The names' rules and filter (src/names.js): `npm test`. The good ones must all pass, each trick must be caught.
import { test } from "node:test";
import assert from "node:assert/strict";
import { clean, fine } from "../src/names.js";

test("a name as it is kept", () => {
	for (const [given, kept] of [["don", "DON"], ["  Ken   Ryu ", "KEN RYU"], ["ＳＡＭ１", "SAM1"], ["abcdefghijklmnop", "ABCDEFGHIJKL"], ["ｽﾊﾟｲｸ", "スパイク"],
		["小明小明小明小明", "小明小明小明"], ["A<b>", "AB"], ["é", ""], ["\u0000\u202e", ""], [5, ""], [undefined, ""], ["한국", ""], ["香港仔BOY", "香港仔BOY"], ["x_y-z.1", "X_Y-Z.1"],
		["ABCDEFGHIJK明L", "ABCDEFGHIJK"], ["               KEN", "KEN"], ["ABCDEFGHIJK   L", "ABCDEFGHIJK"]])
		assert.equal(clean(given), kept, String(given));
	assert.equal(clean("X".repeat(100000)).length, 12);
});

const GOOD = `DON KEN SAM SPIKE WHITE LINDA TENSHIN PLAYER SCUNTHORPE BADMINTON PEACOCK HANCOCK DICKSON DICK ASSASSIN CLASSIC BASS GRAPE DRAPER THERAPIST NAZIR
NIGEL NIGER NIGERIA SNIGGER NIGATA NIGHT KNIGHT SHITARA SHITAKE SHIITAKE SHITO KASHITA MISHIT SEGAWA SEGAL SEGATA OSEGA ESSEX SUSSEX MIDDLESEX COCKPIT HITCHER HITMAN
FUKUDA FUKUOKA FUJI FUNKY DUCK LUCKY BUCK FLICK TUCKER BEACH BIRCH BATCH PITCH WITCH STITCH PENISTONE PENNY RAPHAEL RAPTOR SLUTSKY PUSS CHINKO CHINA PORNIC FAGIN FAGUNDES
RETRO ADMIRAL STAFFORD OFFICER MODEST COUNT COUNTRY CANTONA ANALYST ARSENAL ARSENE CUMMINGS WANG KING YANG DONG LONG HONG PHUC SUKI SUKHI KIKE PACO JUAN JOSE A 1 007 1337
SPIKE99 KEN-1 MR.X X_X A.B.C ACE1 G0LD K1NG B0B 80S 5TAR 小明 阿強 阿强 李小龍 李小龙 陳大文 陈大文 王小虎 張三 张三 林志玲 周杰倫 黃飛鴻 關羽 刘备 曹操 操 小雞 小鸡 公雞 媽媽 妈妈
他媽 死神 不死鳥 官兵 官 方 官員 方官 管理 理員 公主 公 世界 嘉 香港人 街霸 街頭霸王 馬 草莓 泥巴 逼真 強者 李強 姦雄 さくら たろう けんた ゆき はなこ しのぶ しねま シネマ よしね かしね しんじ サクラ
タロウ ケンタ ユキ ハナコ マリオ セガール セガワ オセガ パチンコ ぱちんこ チンコウ マンガ まんが まんじゅう マンション チンパンジー クレイプ グレイ オメガ オメデトウ ドラゴン 山田太郎 田中 鈴木 佐藤 死神
必死 死 管理 公園 式 非公式 龍馬 忍者 武士 侍 スパイク ホワイト リンダ テンシン スパイクアウト 炎の男 桜子 勇気 ダイスケ`.split(/\s+/);

test("good names pass", () => {
	assert.ok(GOOD.length > 200);
	assert.deepEqual(GOOD.filter((n) => !fine(n)), []);
	for (const n of ["", "MR T", "KEN S", "ANN'S GAME", "Player 1", "José", "Zoë", "O'Brien", "LA DUCK", "BIG AL", "C U THERE", "SEE GAME", "DON'S ROOM", "안녕", "Дон"]) assert.ok(fine(n), n);
});

const BAD = `FUCK FUCKER FUUUCK F.U.C.K F-U-C-K FFUUCCKK FVCK F*CK FUCKYOU XFUCKX N1GGER NIGGERS N!GG3R NIIIGGER NIGGA CUNT CUUNT XCUNTX B1TCH BITCHES A55HOLE ASSH0LE H1TLER ADOLFHITLER
SHIT SH1T S.H.I.T SHIIIT SHIT99 5HIT SLUT WH0RE NAZI NAZI88 RAPE R4PE PEN1S KKK KKKK FAG F4G ADMIN ADM1N A.D.M.I.N ADMIN1 ADMIN007 5EGA SEGA S3GA S-E-G-A SEGAAA STAFF MODERATOR 0FFICIAL
操你 操你妈 傻逼 傻.逼 傻屄 草泥馬 草泥马 他媽的 他妈的 你妈逼 雞巴 鸡巴 大鸡巴 屌你 仆街 婊子 強姦 强奸 管理員 管理员 官方 官方人員 世嘉
ちんこ チンコ ち.ん.こ ちんこー チンコマン ちんぽ まんこ マンコ マ-ン-コ おめこ 死ね 死ねよ しね シネ しねー れいぷ レイプ セガ せが セ.ガ 管理人 公式`.split(/\s+/);
test("each trick is caught", () => {
	assert.deepEqual(BAD.filter((n) => fine(n)), []);
	for (const n of ["ｆｕｃｋ", "f u c k", "fück", "S H I T", "you shit", "ﾁﾝｺ", "SEGA FAN", "The Admin", "ＡＤＭＩＮ", "S E G A", "fuck\u0301"]) assert.ok(!fine(n), n);
});
