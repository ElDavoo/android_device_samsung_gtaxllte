/*
 * SPDX-FileCopyrightText: 2026 Davide Palma
 * SPDX-License-Identifier: Apache-2.0
 *
 * The Semtech SX9306 capacitive sensor, as far as a grip sensor needs it.
 * See README.md for where the values come from.
 */
#pragma once

#include <cstdint>

namespace grip {

// What the chip logic needs from the I2C bus
class Bus {
  public:
    virtual ~Bus() = default;
    virtual bool write(uint8_t reg, uint8_t value) = 0;
    virtual bool read(uint8_t reg, uint8_t* value) = 0;
    virtual void sleepMs(int ms) = 0;
};

constexpr uint8_t kRegIrqSource = 0x00;
constexpr uint8_t kRegStatus = 0x01;
constexpr uint8_t kRegIrqEnable = 0x03;
constexpr uint8_t kRegControl0 = 0x06;
constexpr uint8_t kRegSensorSelect = 0x20;
constexpr uint8_t kRegData = 0x21;
constexpr uint8_t kRegReset = 0x7f;

constexpr uint8_t kReset = 0xde;
// Written to the interrupt source register: measure the capacitance that is there now
// and take it as "nothing near"
constexpr uint8_t kCompensate = 0xff;
// Interrupt when the sensor becomes near, and when it becomes far
constexpr uint8_t kIrqNearAndFar = 0x60;

// The electrode is on the third of the four inputs, CS2
constexpr int kChannel = 2;
constexpr uint8_t kStatusNear = 0x10 << kChannel;

struct Register {
    uint8_t reg;
    uint8_t value;
};

// The vendor's setup of both sensors of the SM-T585
constexpr Register kSetup[] = {
        {0x06, 0x24},  // scan period, and CS2 alone enabled
        {0x07, 0x43},  // small range
        {0x08, 0x57},  // gain, frequency, resolution
        {0x09, 0x02},  // raw data filter
        {0x0a, 0x80},  // average threshold
        {0x0b, 0x17},  // average filters
        {0x0c, 0x08},  // proximity threshold
        {0x0d, 0x00},  // hysteresis
        {0x0e, 0x00},
        {0x0f, 0xc0},
        {0x10, 0xaa},
};

class Sx9306 {
  public:
    explicit Sx9306(Bus& bus) : bus_(bus) {}

    // Reset, set up and compensate. Nothing should be holding the tablet at the sensor.
    bool start() {
        if (!bus_.write(kRegReset, kReset)) return false;
        bus_.sleepMs(20);
        uint8_t unused;
        if (!bus_.read(kRegIrqSource, &unused)) return false;
        for (const Register& r : kSetup) {
            if (!bus_.write(r.reg, r.value)) return false;
        }
        bus_.sleepMs(20);
        if (!compensate()) return false;
        bus_.sleepMs(400);
        if (!bus_.read(kRegIrqSource, &unused)) return false;
        return bus_.write(kRegIrqEnable, kIrqNearAndFar);
    }

    bool compensate() { return bus_.write(kRegIrqSource, kCompensate); }

    // Whether the chip has our setup: not after a power loss or a reset, whose values
    // differ in all three registers
    bool isSetUp() {
        uint8_t control0, control2, irq;
        return bus_.read(kSetup[0].reg, &control0) && control0 == kSetup[0].value &&
               bus_.read(kSetup[2].reg, &control2) && control2 == kSetup[2].value &&
               bus_.read(kRegIrqEnable, &irq) && irq == kIrqNearAndFar;
    }

    // Also releases the interrupt line
    bool read(bool* near) {
        uint8_t irq;
        uint8_t status;
        if (!bus_.read(kRegIrqSource, &irq) || !bus_.read(kRegStatus, &status)) return false;
        *near = (status & kStatusNear) != 0;
        return true;
    }

    // For looking at the sensor: the measurement, its running average and the offset
    // the compensation found
    bool measure(int16_t* useful, int16_t* average, uint16_t* offset) {
        uint8_t d[8];
        if (!bus_.write(kRegSensorSelect, kChannel)) return false;
        for (int i = 0; i < 8; i++) {
            if (!bus_.read(kRegData + i, &d[i])) return false;
        }
        *useful = static_cast<int16_t>((d[0] << 8) | d[1]);
        *average = static_cast<int16_t>((d[2] << 8) | d[3]);
        *offset = static_cast<uint16_t>((d[6] << 8) | d[7]);
        return true;
    }

  private:
    Bus& bus_;
};

// One sensor with its chip's faults taken into account. A sensor that cannot be
// read counts as near: the transmitters then stay at the lower power.
class Sensor {
  public:
    explicit Sensor(Bus& bus) : chip_(bus) {}

    // Call after an interrupt and from time to time. Returns whether the sensor is near.
    bool poll() {
        // A chip that is set up already keeps its baseline: a restart of the service
        // while the tablet is held must not take the hand for "nothing near"
        if (!chip_.isSetUp()) started_ = chip_.start();
        else started_ = true;
        bool near = false;
        if (!started_ || !chip_.read(&near)) {
            started_ = false;
            near_ = true;
            failed_ = true;
        } else {
            near_ = near;
            failed_ = false;
        }
        return near_;
    }

    // After something that moves the baseline, as a charger or the cover does. Not while
    // near, or a hand that is there would become part of the baseline
    void compensate() {
        if (started_ && !near_) chip_.compensate();
    }

    bool failed() const { return failed_; }
    Sx9306& chip() { return chip_; }

  private:
    Sx9306 chip_;
    bool started_ = false;
    bool near_ = true;
    bool failed_ = false;
};

}  // namespace grip
