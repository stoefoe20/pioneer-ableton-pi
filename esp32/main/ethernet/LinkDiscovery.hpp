// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>

namespace bridge_link {
// Link runs on its own task. All addresses below are host-order IPv4 values,
// just like asio::ip::address_v4::to_uint().
inline std::atomic<uint32_t> address{}, netmask{};
inline std::atomic<unsigned> tx{}, rx{}, ignored{}, sendErrors{};

inline void configure(uint32_t local, uint32_t mask) {
    address = 0;
    netmask = mask;
    tx = rx = ignored = sendErrors = 0;
    address = local;
}

inline bool accept(uint32_t local, uint32_t remote) {
    const uint32_t mask = netmask.load();
    if (!local || !mask || local != address || !remote || remote == local) return false;
    if (((local ^ remote) & mask) != 0) {
        ++ignored;
        return false;
    }
    ++rx;
    return true;
}
} // namespace bridge_link
