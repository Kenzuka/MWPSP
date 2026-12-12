#pragma once

// Fixed-width aliases shared with the inherited game-data structures. Keep these independent of libctru so the same
// headers can be used by host tools and the PSP runtime.
#include <cstdint>

typedef std::uint8_t u8;
typedef std::uint16_t u16;
typedef std::uint32_t u32;
typedef std::uint64_t u64;
typedef std::int8_t s8;
typedef std::int16_t s16;
typedef std::int32_t s32;
typedef std::int64_t s64;
