/*
 * SPDX-FileCopyrightText: 2026 Davide Palma
 * SPDX-License-Identifier: Apache-2.0
 *
 * The Wi-Fi transmit power limit, over nl80211.
 */
#pragma once

#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace grip {

// While the Wi-Fi sensor is near: the vendor's table for this tablet (grippower.info: 14:11)
constexpr int kLimit2gMbm = 1400;
constexpr int kLimit5gMbm = 1100;

// The limit for a radio with interfaces on these frequencies, in MHz. 0 stands for an
// interface that is on no channel
inline int limitFor(const std::vector<uint32_t>& frequencies) {
    bool only2g = false;
    for (uint32_t f : frequencies) {
        if (f >= 4000) return kLimit5gMbm;
        if (f != 0) only2g = true;
    }
    return only2g ? kLimit2gMbm : kLimit5gMbm;
}

class Nl80211 {
  public:
    ~Nl80211() {
        if (fd_ >= 0) close(fd_);
    }

    bool open() {
        if (fd_ >= 0) return true;
        fd_ = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
        if (fd_ < 0) return false;
        timeval timeout{2, 0};
        setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

        Message m(GENL_ID_CTRL, CTRL_CMD_GETFAMILY, NLM_F_ACK);
        m.put(CTRL_ATTR_FAMILY_NAME, "nl80211", sizeof("nl80211"));
        transact(m, [this](const Attributes& a) {
            auto it = a.find(CTRL_ATTR_FAMILY_ID);
            if (it != a.end() && it->second.size() >= 2) memcpy(&family_, it->second.data(), 2);
        });
        if (family_ == 0) {
            close(fd_);
            fd_ = -1;
        }
        return fd_ >= 0;
    }

    // Every radio that has an interface, with the frequencies its interfaces are on
    bool radios(std::map<uint32_t, std::vector<uint32_t>>* out) {
        if (!open()) return false;
        Message m(family_, NL80211_CMD_GET_INTERFACE, NLM_F_DUMP);
        return transact(m, [out](const Attributes& a) {
            auto wiphy = a.find(NL80211_ATTR_WIPHY);
            if (wiphy == a.end()) return;
            auto freq = a.find(NL80211_ATTR_WIPHY_FREQ);
            (*out)[number(wiphy->second)].push_back(freq == a.end() ? 0 : number(freq->second));
        });
    }

    // mbm < 0 takes the limit away
    bool limit(uint32_t wiphy, int mbm) {
        if (!open()) return false;
        Message m(family_, NL80211_CMD_SET_WIPHY, NLM_F_ACK);
        m.put32(NL80211_ATTR_WIPHY, wiphy);
        m.put32(NL80211_ATTR_WIPHY_TX_POWER_SETTING,
                mbm < 0 ? NL80211_TX_POWER_AUTOMATIC : NL80211_TX_POWER_LIMITED);
        if (mbm >= 0) m.put32(NL80211_ATTR_WIPHY_TX_POWER_LEVEL, mbm);
        return transact(m, [](const Attributes&) {});
    }

  private:
    using Attributes = std::map<uint16_t, std::vector<uint8_t>>;

    static uint32_t number(const std::vector<uint8_t>& v) {
        uint32_t n = 0;
        memcpy(&n, v.data(), v.size() < 4 ? v.size() : 4);
        return n;
    }

    struct Message {
        std::vector<uint8_t> data;

        Message(uint16_t type, uint8_t command, uint16_t flags)
            : data(NLMSG_HDRLEN + GENL_HDRLEN, 0) {
            auto* n = reinterpret_cast<nlmsghdr*>(data.data());
            n->nlmsg_type = type;
            n->nlmsg_flags = NLM_F_REQUEST | flags;
            auto* g = reinterpret_cast<genlmsghdr*>(data.data() + NLMSG_HDRLEN);
            g->cmd = command;
            g->version = 1;
        }

        void put(uint16_t type, const void* value, size_t size) {
            nlattr a{static_cast<uint16_t>(NLA_HDRLEN + size), type};
            const size_t at = data.size();
            data.resize(at + NLA_ALIGN(a.nla_len), 0);
            memcpy(&data[at], &a, sizeof(a));
            memcpy(&data[at + NLA_HDRLEN], value, size);
        }

        void put32(uint16_t type, uint32_t value) { put(type, &value, sizeof(value)); }
    };

    template <class F>
    bool transact(Message& m, F&& each) {
        auto* head = reinterpret_cast<nlmsghdr*>(m.data.data());
        head->nlmsg_len = m.data.size();
        head->nlmsg_seq = ++sequence_;
        if (send(fd_, m.data.data(), m.data.size(), 0) < 0) return false;

        alignas(nlmsghdr) uint8_t buffer[16384];
        for (;;) {
            ssize_t got = recv(fd_, buffer, sizeof(buffer), 0);
            if (got <= 0) return false;
            // NLMSG_OK and NLMSG_NEXT compare signed with unsigned
            for (size_t at = 0; at + NLMSG_HDRLEN <= static_cast<size_t>(got);) {
                const auto* n = reinterpret_cast<const nlmsghdr*>(buffer + at);
                if (n->nlmsg_len < NLMSG_HDRLEN || n->nlmsg_len > static_cast<size_t>(got) - at) {
                    break;
                }
                at += NLMSG_ALIGN(n->nlmsg_len);
                if (n->nlmsg_seq != sequence_) continue;
                if (n->nlmsg_type == NLMSG_DONE) return true;
                if (n->nlmsg_type == NLMSG_ERROR) {
                    const auto* e = reinterpret_cast<const uint8_t*>(n) + NLMSG_HDRLEN;
                    int error = -1;
                    if (n->nlmsg_len >= NLMSG_HDRLEN + sizeof(error)) memcpy(&error, e, sizeof(error));
                    return error == 0;
                }
                each(parse(n));
            }
        }
    }

    static Attributes parse(const nlmsghdr* n) {
        Attributes out;
        const uint8_t* p = reinterpret_cast<const uint8_t*>(n) + NLMSG_HDRLEN + GENL_HDRLEN;
        const uint8_t* end = reinterpret_cast<const uint8_t*>(n) + n->nlmsg_len;
        while (p + NLA_HDRLEN <= end) {
            nlattr a;
            memcpy(&a, p, sizeof(a));
            if (a.nla_len < NLA_HDRLEN || p + a.nla_len > end) break;
            out[a.nla_type & NLA_TYPE_MASK].assign(p + NLA_HDRLEN, p + a.nla_len);
            p += NLA_ALIGN(a.nla_len);
        }
        return out;
    }

    int fd_ = -1;
    uint16_t family_ = 0;
    uint32_t sequence_ = 0;
};

}  // namespace grip
