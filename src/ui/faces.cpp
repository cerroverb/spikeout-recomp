#include "ui/faces.hpp"

#include "runtime/real3d.hpp"
#include "runtime/rom.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <span>
#include <stdexcept>

namespace ui {
namespace {

struct Pixel {
    uint8_t r = 0, g = 0, b = 0, a = 0;
};
struct Picture {
    int w = 0, h = 0;
    std::vector<Pixel> px{};
    Picture() = default;
    Picture(int width, int height, Pixel p = {}) : w(width), h(height), px(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), p) {}
    Pixel& at(int x, int y) { return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)]; }
    const Pixel& at(int x, int y) const { return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)]; }
};

Picture cut(const Picture& p, int x0, int y0, int w, int h) {
    Picture o(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (x0 + x >= 0 && y0 + y >= 0 && x0 + x < p.w && y0 + y < p.h) o.at(x, y) = p.at(x0 + x, y0 + y);
    return o;
}

// The part with something in it (`light`: only what is bright, not a dark edge or shadow): x, y, right, bottom.
std::array<int, 4> bounds(const Picture& p, bool light) {
    std::array<int, 4> b{p.w, p.h, -1, -1};
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const Pixel& q = p.at(x, y);
            if (!q.a || (light && std::max({q.r, q.g, q.b}) <= 90)) continue;
            b = {std::min(b[0], x), std::min(b[1], y), std::max(b[2], x), std::max(b[3], y)};
        }
    if (b[2] < 0) throw std::runtime_error("an empty picture");
    return b;
}
Picture trimmed(const Picture& p) {
    const auto b = bounds(p, false);
    return cut(p, b[0], b[1], b[2] - b[0] + 1, b[3] - b[1] + 1);
}

// ---- The game's own numbered 2D pictures ----

// The program ROM and one bank of the banked one, by the addresses the game's code uses.
class Program {
public:
    explicit Program(const m3::RomSet& roms) : fixed_(roms.region(m3::RomRegionId::Crom)), banked_(roms.region(m3::RomRegionId::BankedCrom)) {}
    uint8_t byte(uint32_t a) const {
        const bool fixed = a >= 0xFF800000;
        const std::vector<uint8_t>& rom = fixed ? fixed_ : banked_;
        const std::size_t at = fixed ? a - 0xFF800000 : std::size_t{a - 0xFF000000} + kBank;
        if (a < 0xFF000000 || at >= rom.size()) throw std::runtime_error("outside the ROM");
        return rom[at];
    }
    uint32_t half(uint32_t a) const { return uint32_t{byte(a)} << 8 | byte(a + 1); }
    uint32_t word(uint32_t a) const { return half(a) << 16 | half(a + 2); }

private:
    static constexpr std::size_t kBank = 13 * std::size_t{0x800000}; // (the bank with the pictures' tiles)
    const std::vector<uint8_t>&fixed_, &banked_;
};

// Packed tiles: runs of one byte or of different ones, a byte new or one of the last eight used (the latest first).
std::vector<uint8_t> unpacked(const Program& rom, uint32_t from, std::size_t size) {
    std::size_t at = 0;
    auto bits = [&](int n) {
        uint32_t v = 0;
        for (; n--; ++at) v = v << 1 | (uint32_t{rom.byte(from + static_cast<uint32_t>(at / 8))} >> (7 - at % 8) & 1);
        return v;
    };
    std::vector<uint8_t> last{0, 1, 2, 3, 4, 5, 6, 7}, out;
    auto one = [&] {
        const bool fresh = bits(1);
        const uint32_t v = bits(fresh ? 8 : 3);
        const uint8_t value = fresh ? static_cast<uint8_t>(v) : last[v];
        last.erase(last.begin() + (fresh ? 7 : static_cast<int>(v)));
        last.insert(last.begin(), value);
        return value;
    };
    while (out.size() < size) {
        const uint32_t c = bits(4);
        if (c & 8) out.insert(out.end(), (c & 7) + 1, one());
        else
            for (uint32_t k = 0; k <= c; ++k) out.push_back(one());
    }
    out.resize(size);
    return out;
}

Picture numbered(const Program& rom, uint32_t n) {
    const uint32_t head = rom.word(0xFFD00004 + n * 4);
    uint32_t d = rom.word(0xFF000000 + n * 4);
    struct Tiles {
        std::vector<uint32_t> colours;
        std::vector<uint8_t> data;
    };
    const uint32_t sets = rom.half(head + 2), w = rom.half(head + 4), h = rom.half(head + 6);
    if (!sets || sets > 32 || !w || !h || w > 64 || h > 64) throw std::runtime_error("not a picture");
    std::vector<Tiles> all(sets);
    for (Tiles& s : all) {
        uint32_t colours = rom.half(d);
        d += 2;
        colours += colours & 1;
        if (colours > 256) throw std::runtime_error("not a picture");
        for (uint32_t i = 0; i < colours; ++i, d += 2) s.colours.push_back(rom.half(d));
        const uint32_t tiles = rom.half(d);
        d += 2;
        const std::size_t size = std::size_t{tiles & 0x7FFF} * 64;
        if (size > 0x20000) throw std::runtime_error("not a picture");
        if (tiles & 0x8000) {
            const uint32_t length = rom.half(d);
            s.data = unpacked(rom, d + 4, size);
            d += 4 + length;
        } else {
            for (std::size_t i = 0; i < size; ++i) s.data.push_back(rom.byte(d++));
        }
    }
    Picture o(static_cast<int>(w * 8), static_cast<int>(h * 8));
    auto five = [](uint32_t v) { return static_cast<uint8_t>((v & 31) * 255 / 31); };
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const uint32_t e = rom.half(head + 8 + (y * w + x) * 2), tile = (e & 127) * 64;
            if (e >> 7 >= sets) continue;
            const Tiles& s = all[e >> 7];
            for (uint32_t j = 0; j < 64 && tile + j < s.data.size(); ++j) {
                const uint8_t i = s.data[tile + j];
                if (i >= s.colours.size() || (s.colours[i] & 0x8000)) continue;
                const uint32_t c = s.colours[i];
                o.at(static_cast<int>(x * 8 + j % 8), static_cast<int>(y * 8 + j / 8)) = {five(c), five(c >> 5), five(c >> 10), 255};
            }
        }
    return o;
}

// One of the game's drawings in the middle of a coloured tile with a black edge (the middle by its bright part).
Picture tile(const Picture& drawing, std::array<int, 3> top, std::array<int, 3> bottom) {
    Picture o(34, 40);
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) {
            const bool edge = !x || !y || x == o.w - 1 || y == o.h - 1;
            auto c = [&](std::size_t i) { return static_cast<uint8_t>(edge ? 0 : top[i] + (bottom[i] - top[i]) * y / o.h); };
            o.at(x, y) = {c(0), c(1), c(2), 255};
        }
    const auto b = bounds(drawing, true);
    const int ox = static_cast<int>(std::lround((o.w - 1 - b[0] - b[2]) / 2.0)), oy = static_cast<int>(std::lround((o.h - 1 - b[1] - b[3]) / 2.0));
    for (int y = 0; y < drawing.h; ++y)
        for (int x = 0; x < drawing.w; ++x)
            if (drawing.at(x, y).a && x + ox >= 0 && y + oy >= 0 && x + ox < o.w && y + oy < o.h) o.at(x + ox, y + oy) = drawing.at(x, y);
    return o;
}

// ---- The four fighters: their own 3D heads and shoulders, drawn from the front as small as the enemies' faces ----

struct Vec {
    float x = 0, y = 0, z = 0;
};
struct Block { // 128 x 128 texels: where they go in texture RAM, from where in the banked ROM
    uint32_t x, y, rom;
};
struct Fighter {
    std::array<uint32_t, 6> parts; // the nodes of the head, the chest, the arms' tops (left, right), the shoulders (left, right)
    std::vector<Block> blocks;
    float neck, arm;            // the joints, along the chest
    std::array<Vec, 2> shoulder;
    std::array<int, 3> back;    // the colour behind
    float middle, top, bottom;  // what is shown, from the neck
};

const std::array<Fighter, 4> kFighters{{
    // White
    {{0x42F44, 0x43052, 0x43106, 0x43110, 0x42FB2, 0x42FC6},
     {{0, 128, 0x39B53A4}, {128, 128, 0x39CA8E4}, {256, 0, 0x39D5384}, {256, 128, 0x39DFE24}, {512, 0, 0x39FFE04}, {512, 128, 0x3A0A8A4}},
     .400f, .320f, {{{.367f, 0, -.197f}, {.333f, 0, .202f}}}, {40, 70, 190}, .003f, .322f, .010f},
    // Spike
    {{0x40AF0, 0x40C30, 0x40D20, 0x40D2A, 0x40BCC, 0x40BE0},
     {{0, 0, 0x3800004}, {0, 128, 0x380AAA4}, {128, 0, 0x3815544}, {128, 128, 0x381FFE4}, {256, 0, 0x382AA84}, {256, 128, 0x3835524}, {512, 128, 0x385FFA4}},
     .400f, .320f, {{{.350f, .002f, -.200f}, {.315f, -.019f, .201f}}}, {240, 200, 20}, 0, .265f, .006f},
    // Linda
    {{0x42A08, 0x42A80, 0x42AEE, 0x42AF8, 0x42A4E, 0x42A58},
     {{0, 128, 0x3C9FB64}, {128, 0, 0x3CAA604}, {256, 0, 0x3CBFB44}, {256, 128, 0x3CCA5E4}, {384, 0, 0x3CD5084}, {384, 128, 0x3CDFB24}},
     .260f, .180f, {{{.211f, 0, -.140f}, {.210f, -.001f, .140f}}}, {150, 30, 130}, 0, .262f, .004f},
    // Tenshin
    {{0x42C88, 0x42D28, 0x42D96, 0x42DA0, 0x42CE2, 0x42CEC},
     {{0, 128, 0x3DDFA24}, {128, 0, 0x3DEA4C4}, {128, 128, 0x3DF4F64}, {384, 0, 0x3E14F44}, {384, 128, 0x3E1F9E4}, {512, 0, 0x3E2A484}, {512, 128, 0x3E34F24}},
     .410f, .320f, {{{.361f, -.025f, -.155f}, {.360f, -.068f, .143f}}}, {20, 120, 70}, 0, .260f, .002f},
}};

struct Corner {
    Vec p;
    float u = 0, v = 0;
};
struct Polygon {
    std::array<Corner, 4> corner{};
    int corners = 0;
    std::array<float, 3> colour{};
    bool textured = false, holes = false;
    int format = 0;
    uint32_t tx = 0, ty = 0, tw = 32, th = 32;
};

class Models {
public:
    explicit Models(const m3::RomSet& roms) : banked_(roms.region(m3::RomRegionId::BankedCrom)), mem_(roms.region(m3::RomRegionId::Vrom)) {}

    // The textures as the game sends them (without their smaller levels).
    void textures(const std::vector<Block>& blocks) {
        std::vector<uint16_t> data(128 * 128);
        for (const Block& b : blocks) {
            if (std::size_t{b.rom} + data.size() * 2 > banked_.size()) throw std::runtime_error("outside the ROM");
            for (std::size_t i = 0; i < data.size(); ++i) {
                const std::size_t at = b.rom + (i ^ 1) * 2;
                data[i] = static_cast<uint16_t>(banked_[at] << 8 | banked_[at + 1]);
            }
            mem_.upload_texture(b.x / 32 | (b.y / 32) << 7 | 2u << 14 | 2u << 17 | 1u << 23 | 1u << 24, data);
        }
    }

    // A part's polygons, from its node (the culling RAM's part the game copies from the banked ROM).
    std::vector<Polygon> part(uint32_t node) {
        std::vector<Polygon> out;
        walk(node, {}, 0, out);
        if (out.empty()) throw std::runtime_error("no model there");
        return out;
    }

    // A texel: its colour and whether it is there, 0-255 each.
    std::array<float, 4> texel(const Polygon& p, int x, int y) const {
        const uint32_t t = mem_.texel(p.tx + (static_cast<uint32_t>(x) & (p.tw - 1)), p.ty + (static_cast<uint32_t>(y) & (p.th - 1)));
        if (p.format == 7) return {float((t >> 12 & 15) * 17), float((t >> 8 & 15) * 17), float((t >> 4 & 15) * 17), float((t & 15) * 17)};
        return {float((t >> 10 & 31) * 255 / 31), float((t >> 5 & 31) * 255 / 31), float((t & 31) * 255 / 31), t & 0x8000 ? 0.0f : 255.0f};
    }

private:
    uint32_t culling(uint32_t a) const {
        const std::size_t at = 0x8CB070 + std::size_t{a} * 4;
        if (at + 4 > banked_.size()) throw std::runtime_error("outside the ROM");
        return uint32_t{banked_[at]} | uint32_t{banked_[at + 1]} << 8 | uint32_t{banked_[at + 2]} << 16 | uint32_t{banked_[at + 3]} << 24;
    }

    void walk(uint32_t a, Vec at, int depth, std::vector<Polygon>& out) {
        for (int guard = 0; guard < 64; ++guard) {
            const uint32_t flags = culling(a), child = culling(a + 7), next = culling(a + 8) & 0x1FFFFFF;
            if (!(flags & 3) || depth > 4) return;
            Vec here = at;
            if (flags & 0x10) {
                auto number = [&](uint32_t w) {
                    float f;
                    const uint32_t v = culling(a + w);
                    std::memcpy(&f, &v, 4);
                    return f;
                };
                here = {at.x + number(4), at.y + number(5), at.z + number(6)};
            }
            const uint32_t kind = child >> 24 & 5;
            if (kind == 0 && (child & 0xFFFFFF)) walk(child & 0xFFFFFF, here, depth + 1, out);
            else if (kind == 1) model(child & 0xFFFFFF, here, out);
            if (depth == 0 || !next || (next & 0x1000000)) return;
            a = next;
        }
    }

    // As m3::Real3dSceneBuilder::decode_model, in the model's own space, every side kept.
    void model(uint32_t a, Vec offset, std::vector<Polygon>& out) {
        std::array<Corner, 4> before{};
        for (int count = 0; count < 4096; ++count) {
            std::array<uint32_t, 7> h;
            for (uint32_t i = 0; i < 7; ++i) h[i] = mem_.model(a + i);
            if (!h[6]) return;
            Polygon p;
            p.corners = (h[0] & 0x40) ? 4 : 3;
            const float scale = (h[1] & 0x40) ? 1.0f : 0.125f;
            std::size_t n = 0;
            for (std::size_t i = 0; i < 4; ++i)
                if ((h[0] >> i & 1) && n < 4) p.corner[n++] = before[i];
            a += 7;
            for (; n < static_cast<std::size_t>(p.corners); ++n, a += 4) {
                auto place = [&](uint32_t i) { return static_cast<float>(static_cast<int32_t>(mem_.model(a + i)) >> 8) / 2048.0f; };
                const uint32_t uv = mem_.model(a + 3);
                // (the texture's place as the polygon gives it, in eighths or whole texels: shared corners keep theirs)
                p.corner[n] = {{place(0) + offset.x, place(1) + offset.y, place(2) + offset.z}, static_cast<float>(uv >> 16), static_cast<float>(uv & 0xFFFF)};
            }
            before = p.corner;
            const bool last = h[1] & 4;
            if ((h[0] & 0x300) != 0x300) { // (not one the game drops)
                p.colour = {float(h[4] >> 24) / 255, float(h[4] >> 16 & 255) / 255, float(h[4] >> 8 & 255) / 255};
                p.textured = h[6] & 0x400;
                p.format = static_cast<int>(h[6] >> 7 & 7);
                p.holes = p.format == 7 || (h[6] & 0x80000000u);
                auto size = [](uint32_t s) { return 32u << (s >= 6 ? 0 : s); };
                p.tw = size(h[3] >> 3 & 7), p.th = size(h[3] & 7);
                p.tx = 32 * ((h[4] & 31) << 1 | (h[5] >> 7 & 1)), p.ty = 32 * (h[5] & 31);
                for (Corner& c : p.corner) c.u *= scale, c.v *= scale;
                out.push_back(p);
            }
            if (last) return;
        }
    }

    const std::vector<uint8_t>& banked_;
    m3::Real3d mem_;
};

// The fighter standing upright, arms down, seen from the front: x right, y up, z to the eye, from the neck.
std::vector<Polygon> body(Models& models, const Fighter& f) {
    std::vector<Polygon> all;
    auto put = [&](uint32_t node, const std::function<Vec(Vec)>& turn) {
        for (Polygon p : models.part(node)) {
            for (Corner& c : p.corner) c.p = turn(c.p);
            all.push_back(p);
        }
    };
    auto chest = [&](Vec v) { return Vec{-v.z, v.x - f.neck, -v.y}; };
    put(f.parts[0], [](Vec v) { return Vec{v.y, v.z, v.x}; });
    put(f.parts[1], chest);
    const float c = std::cos(0.16f), s = std::sin(0.16f);
    for (std::size_t side = 0; side < 2; ++side) {
        const float g = side ? 1.0f : -1.0f;
        const Vec k = f.shoulder[side];
        put(f.parts[2 + side], [&](Vec v) { return chest({v.x + f.arm, v.y, v.z}); });
        put(f.parts[4 + side], [&](Vec v) { return chest({-c * v.x + s * v.z * g + k.x, -v.y, g * s * v.x + c * v.z + k.z}); });
    }
    return all;
}

// Drawn large, only the textures' own colours (no light), a hair of perspective; then made small.
Picture fighter(Models& models, const Fighter& f, bool round) {
    constexpr int k = 12;
    const float top = f.top + (round ? 0.022f : 0), bottom = f.bottom - (round ? 0.045f : 0);
    const int w = round ? 32 : 24, h = round ? 32 : 30, edge = round ? 0 : 1, W = w * k, H = h * k;
    const float scale = static_cast<float>(H) / (top - bottom), cy = (top + bottom) / 2;
    Picture big(W, H);
    std::vector<float> depth(big.px.size(), -1e9f);
    for (const Polygon& p : body(models, f)) {
        std::array<Vec, 4> on{};
        for (std::size_t i = 0; i < 4; ++i) {
            const Vec v = p.corner[i].p;
            const float near = 3 / (3 - v.z);
            on[i] = {static_cast<float>(W) / 2 + (v.x - f.middle) * scale * near, static_cast<float>(H) / 2 - (v.y - cy) * scale * near, v.z};
        }
        for (std::size_t i = 1; i + 1 < static_cast<std::size_t>(p.corners); ++i) {
            const Vec a = on[0], b = on[i], c = on[i + 1];
            const Corner &ca = p.corner[0], &cb = p.corner[i], &cc = p.corner[i + 1];
            const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            if (area == 0) continue;
            const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x})))), x1 = std::min(W - 1, static_cast<int>(std::max({a.x, b.x, c.x})));
            const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y})))), y1 = std::min(H - 1, static_cast<int>(std::max({a.y, b.y, c.y})));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    const float X = static_cast<float>(x) + .5f, Y = static_cast<float>(y) + .5f;
                    const float wb = ((X - a.x) * (c.y - a.y) - (Y - a.y) * (c.x - a.x)) / area, wc = ((b.x - a.x) * (Y - a.y) - (b.y - a.y) * (X - a.x)) / area, wa = 1 - wb - wc;
                    if (wa < 0 || wb < 0 || wc < 0) continue;
                    const float z = wa * a.z + wb * b.z + wc * c.z;
                    float& nearest = depth[static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)];
                    if (z <= nearest) continue;
                    std::array<float, 4> t{255, 255, 255, 255};
                    if (p.textured) {
                        const float u = wa * ca.u + wb * cb.u + wc * cc.u - .5f, v = wa * ca.v + wb * cb.v + wc * cc.v - .5f;
                        const int iu = static_cast<int>(std::floor(u)), iv = static_cast<int>(std::floor(v));
                        const float fu = u - static_cast<float>(iu), fv = v - static_cast<float>(iv);
                        t = {};
                        for (int q = 0; q < 4; ++q) {
                            const auto s = models.texel(p, iu + (q & 1), iv + (q >> 1));
                            const float part = ((q & 1) ? fu : 1 - fu) * ((q >> 1) ? fv : 1 - fv);
                            for (std::size_t e = 0; e < 4; ++e) t[e] += s[e] * part;
                        }
                    }
                    if (p.holes && t[3] < 128) continue;
                    nearest = z;
                    auto c8 = [&](std::size_t e) { return static_cast<uint8_t>(std::min(255.0f, t[e] * p.colour[e])); };
                    big.at(x, y) = {c8(0), c8(1), c8(2), 255};
                }
        }
    }
    // The seams the game closes with its moving skin: filled from the nearest part beside them, below the neck only.
    for (int y = static_cast<int>((top + .012f) * scale); y < H; ++y)
        for (int x = 0, last = -1; x < W; ++x) {
            if (!big.at(x, y).a) continue;
            for (int i = last + 1; last >= 0 && i < x; ++i) big.at(i, y) = big.at(i - last < x - i ? last : x, y);
            last = x;
        }
    // Small, over the colour behind, a little sharper, five bits a colour as the game's own.
    std::vector<std::array<float, 3>> small(static_cast<std::size_t>(w * h));
    auto mean = [&](int x, int y) -> std::array<float, 3>& {
        return small[static_cast<std::size_t>(std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1))];
    };
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const Pixel& q = big.at(x, y);
            const std::array<int, 3> c = q.a ? std::array<int, 3>{q.r, q.g, q.b} : f.back;
            for (std::size_t e = 0; e < 3; ++e) mean(x / k, y / k)[e] += static_cast<float>(c[e]) / (k * k);
        }
    Picture o(w + 2 * edge, h + 2 * edge, {0, 0, 0, 255});
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto c = [&](std::size_t e) {
                const float v = mean(x, y)[e], beside = (mean(x - 1, y)[e] + mean(x + 1, y)[e] + mean(x, y - 1)[e] + mean(x, y + 1)[e]) / 4;
                return static_cast<uint8_t>(static_cast<int>(std::clamp(v + (v - beside) * .5f, 0.0f, 255.0f)) & 0xF8);
            };
            o.at(x + edge, y + edge) = {c(0), c(1), c(2), 255};
        }
    return o;
}

// ---- The sheet ----

Picture larger(const Picture& p, int k) {
    Picture o(p.w * k, p.h * k);
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) o.at(x, y) = p.at(x / k, y / k);
    return o;
}
Picture grey(Picture p) {
    for (Pixel& q : p.px) q.r = q.g = q.b = static_cast<uint8_t>((q.r * 30 + q.g * 59 + q.b * 11) * 3 / 400);
    return p;
}
// The square around the face (`edge`: without its black edge), as a circle of `size` pixels.
Picture circle(const Picture& p, bool edge, int size) {
    const int in = edge ? 2 : 0, side = std::min(p.w, p.h) - 2 * in, x0 = (p.w - side) / 2, y0 = in + (p.h - 2 * in - side) / 5;
    Picture o(size, size);
    const float r = static_cast<float>(size) / 2;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            Pixel q = p.at(x0 + x * side / size, y0 + y * side / size);
            const float d = std::hypot(static_cast<float>(x) + .5f - r, static_cast<float>(y) + .5f - r);
            q.a = static_cast<uint8_t>(static_cast<float>(q.a) * std::clamp(r - d + .5f, 0.0f, 1.0f));
            o.at(x, y) = q;
        }
    return o;
}

std::vector<uint8_t> bmp(const Picture& p) {
    std::vector<uint8_t> o;
    auto put = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) o.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    const uint32_t size = static_cast<uint32_t>(p.px.size() * 4);
    o.reserve(122 + size);
    put(0x4D42, 2), put(122 + size, 4), put(0, 4), put(122, 4);
    put(108, 4), put(static_cast<uint32_t>(p.w), 4), put(static_cast<uint32_t>(-p.h), 4), put(1, 2), put(32, 2), put(3, 4), put(size, 4);
    put(2835, 4), put(2835, 4), put(0, 4), put(0, 4);
    put(0x000000FF, 4), put(0x0000FF00, 4), put(0x00FF0000, 4), put(0xFF000000, 4), put(0x73524742, 4);
    for (int i = 0; i < 12; ++i) put(0, 4);
    for (const Pixel& q : p.px) o.insert(o.end(), {q.r, q.g, q.b, q.a});
    return o;
}

Faces sheet(const m3::RomSet& roms) {
    const Program program(roms);
    Models models(roms);
    struct Face {
        Picture whole, round;
        bool edge;
    };
    std::vector<Face> faces;
    auto add = [&](const Picture& p) { faces.push_back({p, p, true}); };
    auto letter = [&](int i) { add(tile(trimmed(cut(numbered(program, 100), i * 32, 0, 32, 32)), {70, 74, 84}, {24, 26, 32})); };
    // (the numbers are what friends' games get: never put one elsewhere, only add after the last)
    add(tile(trimmed(cut(numbered(program, 202), 201, 0, 23, 32)), {40, 70, 190}, {14, 24, 90}));  // 0: the question mark
    add(tile(trimmed(cut(numbered(program, 185), 71, 24, 17, 24)), {150, 20, 120}, {50, 6, 60})); // 1: the lightning
    letter(0), letter(1), letter(2);                                                            // 2-4: the S, B and C buttons
    for (const Fighter& f : kFighters) {                                                        // 5-8: White, Spike, Linda, Tenshin
        models.textures(f.blocks);
        faces.push_back({fighter(models, f, false), fighter(models, f, true), false});
    }
    letter(3); // 9: the J button
    // 10-34: the enemies' small faces (picture, the how manieth in it)
    constexpr std::array<std::array<int, 2>, 25> kEnemies{{{197, 0}, {198, 0}, {199, 3}, {236, 0}, {195, 0}, {198, 3}, {199, 8}, {190, 2}, {197, 3},
                                                           {201, 0}, {194, 4}, {236, 3}, {237, 0}, {189, 0}, {198, 1}, {201, 1}, {190, 5}, {197, 6},
                                                           {236, 7}, {195, 4}, {237, 5}, {193, 0}, {199, 2}, {238, 3}, {236, 1}}};
    for (const auto& [picture, i] : kEnemies) add(trimmed(cut(numbered(program, static_cast<uint32_t>(picture)), i * 32, 0, 32, 32)));

    constexpr int kCell = 84, kLarge = 132, kPerRow = 18;
    Picture all(kFaces * kCell, 4 * kCell + 2 * kLarge);
    Faces out;
    out.rcss = "@spritesheet faces {\n\tsrc: faces.bmp;\n";
    auto place = [&](const Picture& p, int x, int y, const std::string& name) {
        for (int j = 0; j < p.h; ++j)
            for (int i = 0; i < p.w; ++i) all.at(x + i, y + j) = p.at(i, j);
        out.rcss += "\t" + name + ": " + std::to_string(x) + "px " + std::to_string(y) + "px " + std::to_string(p.w) + "px " + std::to_string(p.h) + "px;\n";
    };
    for (int n = 0; n < static_cast<int>(faces.size()); ++n) {
        const Face& f = faces[static_cast<std::size_t>(n)];
        const std::string name = "face-" + std::to_string(n);
        const Picture whole = larger(f.whole, 2), round = circle(f.round, f.edge, 64);
        place(whole, n * kCell, 0, name), place(grey(whole), n * kCell, kCell, name + "-off");
        place(round, n * kCell, 2 * kCell, name + "-round"), place(grey(round), n * kCell, 3 * kCell, name + "-round-off");
        place(circle(f.round, f.edge, 128), n % kPerRow * kLarge, 4 * kCell + n / kPerRow * kLarge, name + "-large");
    }
    out.rcss += "}\n";
    out.bmp = bmp(all);
    return out;
}

} // namespace

Faces make_faces(const m3::RomSet& roms) {
    try {
        return sheet(roms);
    } catch (const std::exception&) {
        return {};
    }
}

} // namespace ui
