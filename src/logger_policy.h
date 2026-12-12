#pragma once
#include <cstdint>

namespace logger {
constexpr unsigned intervals[] = {5, 10, 30, 60};
constexpr unsigned savedInterval(unsigned value) {
    if (value == 1 || value == 2) return 5;
    for (auto i : intervals) if (value == i) return i;
    return 10;
}

constexpr bool freshUtc(uint32_t age) { return age < 2000; }

struct KeyActivity {
    uint64_t previous = 0;
    bool update(uint64_t down) {
        const bool pressed = (down & ~previous) != 0;
        previous = down;
        return pressed;
    }
};
}
