// Random bytes from the system, good enough for keys. False: none to be had.
#pragma once

#include <cstddef>
#include <cstdint>

namespace net {

bool random_bytes(uint8_t* out, std::size_t n);

} // namespace net
