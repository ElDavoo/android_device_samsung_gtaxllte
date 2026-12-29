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
#include <linux/iio/events.h>
#include <linux/iio/types.h>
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

#include "txpower.h"

namespace {

// The radio service tells the modem what this property says
constexpr char kModemProperty[] = "vendor.radio.grip";
// How often to look anyway, while the tablet is awake
constexpr int kPollMs = 2000;
// The vendor's threshold for both sensors of the SM-T585
constexpr char kThreshold[] = "160";
// The vendor's scan period of 90 ms
constexpr char kScanRate[] = "11.111111";
// The electrode is on the third of the four inputs, CS2
constexpr char kEnable[] = "events/in_proximity2_thresh_either_en";
constexpr char kThresholdFile[] = "events/in_proximity_thresh_either_value";

bool writeFile(const std::string& path, const char* value) {
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const ssize_t n = static_cast<ssize_t>(strlen(value));
    const bool ok = write(fd, value, n) == n;
    close(fd);
    return ok;
}

std::string readLine(const std::string& path) {
    char buffer[64] = {};
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return "";
    const ssize_t n = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);
    std::string line(buffer, n > 0 ? n : 0);
    while (!line.empty() && line.back() == '\n') line.pop_back();
    return line;
}

// One sensor, through the kernel's SX9500 driver. A sensor that is not there or cannot
// be set up counts as near: the transmitters then stay at the lower power.
class Sensor {
  public:
    // The I2C controller's address: it does not depend on the numbers of the buses
    explicit Sensor(const char* controller) : controller_(controller) {}

    // Sets the sensor up if it is not yet: what is there now becomes "nothing near"
    bool start() {
        if (events_ >= 0) return true;
        const std::string dir = find();
        if (dir.empty()) return false;
        const std::string sys = "/sys/bus/iio/devices/" + dir + "/";
        writeFile(sys + kEnable, "0");
        writeFile(sys + "sampling_frequency", kScanRate);
        if (!writeFile(sys + kThresholdFile, kThreshold) || !writeFile(sys + kEnable, "1")) {
            return false;
        }
        const int device = open(("/dev/" + dir).c_str(), O_RDONLY | O_CLOEXEC);
        if (device < 0) return false;
        int events = -1;
        const int result = ioctl(device, IIO_GET_EVENT_FD_IOCTL, &events);
        close(device);
        if (result < 0 || events < 0) return false;
        fcntl(events, F_SETFL, O_NONBLOCK);
        events_ = events;
        sys_ = sys;
        near_ = false;
        return true;
    }

    // Takes the events that are waiting
    void read() {
        iio_event_data event;
        while (events_ >= 0 && ::read(events_, &event, sizeof(event)) == sizeof(event)) {
            // The driver calls "falling" what comes nearer
            near_ = IIO_EVENT_CODE_EXTRACT_DIR(event.id) == IIO_EV_DIR_FALLING;
        }
    }

    // After something that moves the baseline, as a charger or the cover does: the chip
    // compensates when a channel is switched on. Not while near, or a hand that is there
    // would become part of the baseline
    void compensate() {
        if (events_ < 0 || near_) return;
        writeFile(sys_ + kEnable, "0");
        writeFile(sys_ + kEnable, "1");
    }

    // The measurement, for looking at it. Changes nothing, so it can run beside the service
    std::string raw() const {
        const std::string dir = find();
        return dir.empty() ? "" : readLine("/sys/bus/iio/devices/" + dir + "/in_proximity2_raw");
    }

    bool near() const { return events_ < 0 || near_; }
    bool failed() const { return events_ < 0; }
    int fd() const { return events_; }

  private:
    // "iio:deviceN" of the sensor behind our controller
    std::string find() const {
        const std::string base = "/sys/bus/iio/devices/";
        DIR* dir = opendir(base.c_str());
        if (dir == nullptr) return "";
        std::string found;
        while (dirent* entry = readdir(dir)) {
            if (strncmp(entry->d_name, "iio:device", 10) != 0) continue;
            char target[PATH_MAX];
            const ssize_t n = readlink((base + entry->d_name).c_str(), target, sizeof(target) - 1);
            if (n <= 0) continue;
            target[n] = '\0';
            if (strstr(target, controller_) == nullptr ||
                readLine(base + entry->d_name + "/name") != "sx9500") {
                continue;
            }
            found = entry->d_name;
            break;
        }
        closedir(dir);
        return found;
    }

    const char* controller_;
    std::string sys_;
    int events_ = -1;
    bool near_ = true;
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

int dump(const Sensor& mobile, const Sensor& wifi) {
    for (;;) {
        for (const Sensor* s : {&mobile, &wifi}) {
            const char* name = s == &mobile ? "mobile" : "wifi";
            const std::string raw = s->raw();
            printf("%-6s %s  ", name, raw.empty() ? "not readable" : raw.c_str());
        }
        printf("\n");
        fflush(stdout);
        sleep(1);
    }
}

}  // namespace

int main(int argc, char** argv) {
    Sensor mobile("13860000.i2c");
    Sensor wifi("13890000.i2c");

    const int epoll = epoll_create1(EPOLL_CLOEXEC);
    const auto watch = [epoll](int fd) {
        if (fd < 0) return;
        // EPOLLWAKEUP: no suspend again before the change has reached the radios
        epoll_event event{};
        event.events = EPOLLIN | EPOLLWAKEUP;
        event.data.fd = fd;
        epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &event);
    };

    if (argc > 1 && strcmp(argv[1], "dump") == 0) return dump(mobile, wifi);

    const int cover = openInput("GPIO Keys");
    watch(cover);

    grip::Nl80211 nl80211;
    std::string lastChargers = chargers();
    int lastMobile = -1;
    int lastWifi = -1;
    for (;;) {
        for (Sensor* s : {&mobile, &wifi}) {
            if (s->failed() && s->start()) watch(s->fd());
            s->read();
        }
        const bool mobileNear = mobile.near();
        const bool wifiNear = wifi.near();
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
        for (int i = 0; i < n; i++) {
            if (events[i].data.fd == cover) covered |= drain(cover);
        }
        mobile.read();
        wifi.read();

        const std::string nowChargers = chargers();
        if (covered || nowChargers != lastChargers) {
            mobile.compensate();
            wifi.compensate();
            lastChargers = nowChargers;
        }
    }
}
