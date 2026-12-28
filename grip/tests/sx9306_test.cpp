/*
 * SPDX-FileCopyrightText: 2026 Davide Palma
 * SPDX-License-Identifier: Apache-2.0
 *
 * The chip logic and the Wi-Fi limit against a made-up chip:
 *   c++ -std=c++17 -I.. sx9306_test.cpp -o /tmp/sx9306_test && /tmp/sx9306_test
 */
#include <cassert>
#include <cstdio>
#include <cstring>

#include "sx9306.h"
#include "txpower.h"

namespace {

struct FakeChip : grip::Bus {
    uint8_t reg[256] = {};
    bool dead = false;
    bool hand = false;
    bool baselineHasHand = false;
    int resets = 0;
    int compensations = 0;

    bool write(uint8_t r, uint8_t v) override {
        if (dead) return false;
        if (r == grip::kRegReset && v == grip::kReset) {
            memset(reg, 0, sizeof(reg));
            resets++;
        } else if (r == grip::kRegIrqSource) {
            if (v == grip::kCompensate) {
                baselineHasHand = hand;
                compensations++;
            }
        } else {
            reg[r] = v;
        }
        return true;
    }

    bool read(uint8_t r, uint8_t* v) override {
        if (dead) return false;
        *v = reg[r];
        if (r == grip::kRegStatus) *v = hand && !baselineHasHand ? grip::kStatusNear : 0;
        return true;
    }

    void sleepMs(int) override {}
};

}  // namespace

int main() {
    {
        FakeChip chip;
        grip::Sensor sensor(chip);
        assert(!sensor.poll());
        assert(chip.resets == 1 && chip.reg[0x06] == 0x24 && chip.reg[0x0c] == 8);
        assert(chip.reg[grip::kRegIrqEnable] == grip::kIrqNearAndFar);
        chip.hand = true;
        assert(sensor.poll());
        // Not while near
        sensor.compensate();
        assert(sensor.poll() && chip.compensations == 1);

        // A restart of the service must not reset a chip that is set up
        grip::Sensor again(chip);
        assert(again.poll() && chip.resets == 1);

        chip.hand = false;
        assert(!sensor.poll());
        sensor.compensate();
        assert(chip.compensations == 2);

        // Lost its registers: set up again
        memset(chip.reg, 0, sizeof(chip.reg));
        assert(!sensor.poll() && chip.resets == 2);

        // Not readable counts as near, and it comes back
        chip.dead = true;
        assert(sensor.poll() && sensor.failed());
        chip.dead = false;
        assert(!sensor.poll() && !sensor.failed());
    }
    assert(grip::limitFor({}) == grip::kLimit5gMbm);
    assert(grip::limitFor({0}) == grip::kLimit5gMbm);
    assert(grip::limitFor({2412}) == grip::kLimit2gMbm);
    assert(grip::limitFor({2412, 0}) == grip::kLimit2gMbm);
    assert(grip::limitFor({2412, 5180}) == grip::kLimit5gMbm);
    puts("ok");
    return 0;
}
