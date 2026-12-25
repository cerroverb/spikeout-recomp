// The players' pictures (docs/friends-lobby.md, "The pictures"): made at start from the player's own ROM set, never
// shipped. A player's picture is only a number, 0 the question mark.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace m3 {
struct RomSet;
}

namespace ui {

inline constexpr int kFaces = 35;

// All of them on one sheet, a BMP the menu loads as "faces.bmp", and its RCSS: the sprites face-N, face-N-off (grey: a
// friend who is offline), face-N-round and -round-off (a small circle), face-N-large (a large one).
struct Faces {
    std::vector<uint8_t> bmp;
    std::string rcss;
};

// Empty (the menu's own question mark for everyone) for a ROM set that doesn't hold them where the game does.
Faces make_faces(const m3::RomSet& roms);

} // namespace ui
