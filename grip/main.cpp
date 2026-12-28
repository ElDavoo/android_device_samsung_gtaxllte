/*
 * SPDX-FileCopyrightText: 2026 Davide Palma
 * SPDX-License-Identifier: Apache-2.0
 *
 * Lowers the transmit power while the tablet is held at an antenna. See README.md.
 *
 *   gtaxllte-gripd         the service
 *   gtaxllte-gripd dump    print what the two sensors measure, once a second
 */
#define LOG_TAG "gripd"

#include <dirent.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <log/log.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <climits>
#include <cstdio>
#include <cstring>
#include <string>

#include "sx9306.h"
#include "txpower.h"

namespace {

// The radio service tells the modem what this property says
constexpr char kModemProperty[] = "vendor.radio.grip";
// How often to look anyway, while the tablet is awake
constexpr int kPollMs = 2000;

class I2cBus : public grip::Bus {
  public:
    I2cBus(const char* controller, uint8_t address) : controller_(controller), address_(address) {}

    bool write(uint8_t reg, uint8_t value) override {
        uint8_t data[2] = {reg, value};
        i2c_msg msg{address_, 0, sizeof(data), data};
        return transfer(&msg, 1);
    }

    bool read(uint8_t reg, uint8_t* value) override {
        i2c_msg msgs[2] = {{address_, 0, 1, &reg}, {address_, I2C_M_RD, 1, value}};
        return transfer(msgs, 2);
    }

    void sleepMs(int ms) override { usleep(ms * 1000); }

  private:
    // The number in /dev/i2c-N depends on which buses the kernel enables, the
    // controller's address does not
    int openBus() {
        DIR* dir = opendir("/sys/bus/i2c/devices");
        if (dir == nullptr) return -1;
        int fd = -1;
        while (dirent* entry = readdir(dir)) {
            if (strncmp(entry->d_name, "i2c-", 4) != 0) continue;
            const std::string link = std::string("/sys/bus/i2c/devices/") + entry->d_name;
            char target[PATH_MAX];
            const ssize_t n = readlink(link.c_str(), target, sizeof(target) - 1);
            if (n <= 0) continue;
            target[n] = '\0';
            if (strstr(target, controller_) == nullptr) continue;
            fd = open((std::string("/dev/") + entry->d_name).c_str(), O_RDWR | O_CLOEXEC);
            break;
        }
        closedir(dir);
        return fd;
    }

    bool transfer(i2c_msg* msgs, uint32_t count) {
        if (fd_ < 0) fd_ = openBus();
        if (fd_ < 0) return false;
        i2c_rdwr_ioctl_data data{msgs, count};
        return ioctl(fd_, I2C_RDWR, &data) == static_cast<int>(count);
    }

    const char* controller_;
    uint16_t address_;
    int fd_ = -1;
};

// An input device by its name
int openInput(const char* name) {
    DIR* dir = opendir("/dev/input");
    if (dir == nullptr) return -1;
    int found = -1;
    while (dirent* entry = readdir(dir)) {
        if (strncmp(entry->d_name, "event", 5) != 0) continue;
        const std::string path = std::string("/dev/input/") + entry->d_name;
        const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        char got[80] = {};
        if (ioctl(fd, EVIOCGNAME(sizeof(got) - 1), got) >= 0 && strcmp(got, name) == 0) {
            found = fd;
            break;
        }
        close(fd);
    }
    closedir(dir);
    return found;
}

// Reads away what is waiting, and says whether the cover was just closed
bool drain(int fd) {
    bool closed = false;
    input_event event;
    while (read(fd, &event, sizeof(event)) == sizeof(event)) {
        if (event.type == EV_SW && event.code == SW_LID && event.value == 1) closed = true;
    }
    return closed;
}

// Which chargers are there, as one string: it changes when a cable comes or goes
std::string chargers() {
    std::string out;
    DIR* dir = opendir("/sys/class/power_supply");
    if (dir == nullptr) return out;
    while (dirent* entry = readdir(dir)) {
        const std::string path =
                std::string("/sys/class/power_supply/") + entry->d_name + "/online";
        const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        char value = '0';
        if (read(fd, &value, 1) == 1) out += std::string(entry->d_name) + value;
        close(fd);
    }
    closedir(dir);
    return out;
}

int dump(grip::Sensor& mobile, grip::Sensor& wifi) {
    for (;;) {
        for (grip::Sensor* s : {&mobile, &wifi}) {
            int16_t useful = 0;
            int16_t average = 0;
            uint16_t offset = 0;
            bool near = false;
            const char* name = s == &mobile ? "mobile" : "wifi";
            if (s->chip().measure(&useful, &average, &offset) && s->chip().read(&near)) {
                printf("%-6s %s useful %6d average %6d offset %5u  ", name,
                       near ? "near" : "far ", useful, average, offset);
            } else {
                printf("%-6s not readable  ", name);
            }
        }
        printf("\n");
        fflush(stdout);
        sleep(1);
    }
}

}  // namespace

int main(int argc, char** argv) {
    I2cBus mobileBus("13860000.i2c", 0x28);
    I2cBus wifiBus("13890000.i2c", 0x2b);
    grip::Sensor mobile(mobileBus);
    grip::Sensor wifi(wifiBus);

    if (argc > 1 && strcmp(argv[1], "dump") == 0) return dump(mobile, wifi);

    const int epoll = epoll_create1(EPOLL_CLOEXEC);
    const int inputs[] = {openInput("grip-main"), openInput("grip-wifi")};
    const int cover = openInput("GPIO Keys");
    for (int fd : {inputs[0], inputs[1], cover}) {
        if (fd < 0) continue;
        // EPOLLWAKEUP: no suspend again before the change has reached the radios
        epoll_event event{};
        event.events = EPOLLIN | EPOLLWAKEUP;
        event.data.fd = fd;
        epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &event);
    }
    if (inputs[0] < 0 || inputs[1] < 0) ALOGW("no interrupt lines, looking every %d ms", kPollMs);

    grip::Nl80211 nl80211;
    std::string lastChargers = chargers();
    int lastMobile = -1;
    int lastWifi = -1;
    for (;;) {
        const bool mobileNear = mobile.poll();
        const bool wifiNear = wifi.poll();

        if (mobileNear != lastMobile) {
            ALOGI("mobile antenna: %s%s", mobileNear ? "near" : "far",
                  mobile.failed() ? " (sensor not readable)" : "");
            __system_property_set(kModemProperty, mobileNear ? "1" : "0");
            lastMobile = mobileNear;
        }

        // While near, again each time: interfaces come and go, and change channel. And once
        // at the start: a limit of an earlier run of the service may still be there
        if (wifiNear || lastWifi != 0) {
            std::map<uint32_t, std::vector<uint32_t>> radios;
            if (nl80211.radios(&radios)) {
                for (const auto& [wiphy, frequencies] : radios) {
                    const int mbm = wifiNear ? grip::limitFor(frequencies) : -1;
                    if (!nl80211.limit(wiphy, mbm) && wifiNear != lastWifi) {
                        ALOGE("cannot set the Wi-Fi power limit");
                    }
                }
            }
        }
        if (wifiNear != lastWifi) {
            ALOGI("Wi-Fi antenna: %s%s", wifiNear ? "near" : "far",
                  wifi.failed() ? " (sensor not readable)" : "");
            lastWifi = wifiNear;
        }

        epoll_event events[3];
        const int n = epoll_wait(epoll, events, 3, kPollMs);
        bool covered = false;
        for (int i = 0; i < n; i++) covered |= drain(events[i].data.fd);

        const std::string nowChargers = chargers();
        if (covered || nowChargers != lastChargers) {
            mobile.compensate();
            wifi.compensate();
            lastChargers = nowChargers;
        }
    }
}
