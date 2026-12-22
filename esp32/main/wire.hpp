// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

// Minimal PRO DJ LINK wire format. See the packet diagrams linked in README.md.
// Only discovery, beat grid, playback status and sync handoff are implemented.
namespace dj {
constexpr uint8_t player = 4;
constexpr uint8_t target = 1;
constexpr uint16_t discovery = 50000, beats = 50001, updates = 50002;
constexpr char magic[] = "Qspt1WmJOL";
inline uint32_t read32(const uint8_t *p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
inline uint16_t read16(const uint8_t *p) { return uint16_t(p[0] << 8 | p[1]); }
inline bool header(const uint8_t* p, size_t n) {
    return n >= 36 && memcmp(p, magic, 10) == 0;
}

struct Packet {
    uint8_t data[0x11c]{};
    size_t size;
    void put16(int i, uint16_t x) {
        data[i] = x >> 8;
        data[i+1] = x;
    }
    void put32(int i, uint32_t x) {
        put16(i, x >> 16);
        put16(i+2, x);
    }
    Packet(uint8_t kind, size_t n, bool startup = false) : size(n) {
        memcpy(data, magic, 10);
        data[10] = kind;
        memcpy(data + (startup ? 12 : 11), "LinkBridge-ESP", 14);
        if (startup) {
            data[32] = 1;
            data[33] = 2;
            put16(34, n);
        } else {
            data[31] = 1;
            data[33] = player;
            put16(34, n - 36);
        }
    }
};

// Three rounds per stage at 300 ms intervals, then periodic presence packets.
inline Packet announce(unsigned step, const uint8_t* mac, uint32_t ip) {
    const unsigned stage = step < 12 ? step / 3 : 4;
    constexpr uint8_t type[] = {10, 0, 2, 4, 6}, len[] = {37, 44, 50, 38, 54};
    Packet p(type[stage], len[stage], true);
    uint8_t* d = p.data;
    const int count = 1 + step % 3;
    switch (stage) {
    case 0:
        d[36] = 1;
        break;
    case 1:
        d[36] = count;
        d[37] = 1;
        memcpy(d+38, mac, 6);
        break;
    case 2:
        memcpy(d+36, &ip, 4);
        memcpy(d+40, mac, 6);
        d[46] = player;
        d[47] = count;
        d[48] = 1;
        d[49] = 2;  // fixed player number
        break;
    case 3:
        d[36] = player;
        d[37] = count;
        break;
    default:
        d[36] = player;
        d[37] = 1;
        memcpy(d+38, mac, 6);
        memcpy(d+44, &ip, 4);
        d[48] = 2;
        d[52] = 1;
        d[53] = 0x64;
    }
    return p;
}

inline Packet control(uint8_t type, uint8_t value = 0) {
    Packet p(type, type == 0x26 ? 40 : 44);
    p.data[39] = player;
    if (p.size == 44) p.data[43] = value;
    return p;
}

inline Packet beat(double tempo, int within) {
    Packet p(0x28, 96);
    const int lengths[] = {1, 2, 5-within, 4, 9-within, 8};
    for (int i=0; i<6; ++i) p.put32(36+4*i, uint32_t(60000 * lengths[i] / tempo));
    memset(p.data+60, 0xff, 24);
    p.put32(84, 0x100000);  // normal pitch
    p.put16(90, uint16_t(std::lround(tempo*100)));
    p.data[92] = within;
    p.data[95] = player;
    return p;
}

inline Packet status(double tempo, int within, uint32_t absolute, uint32_t seq,
                     uint32_t syncCounter, bool master, bool yielding) {
    Packet p(0x0a, 0x11c);
    auto* d = p.data;
    d[0x20] = 4;  // status format
    d[0x24] = d[0x28] = player;
    d[0x27] = d[0x2a] = 1;
    d[0x29] = 3;
    p.put32(0x2c, 1);
    p.put16(0x32, 1);
    d[0x68] = d[0x75] = 1;
    d[0x6a] = d[0x6b] = d[0x6f] = d[0x73] = 4;
    d[0x7b] = 3;
    memcpy(d+0x7c, "0.10", 4);
    p.put32(0x84, syncCounter);
    d[0x89] = master ? 0xe4 : 0xc4;
    d[0x8a] = 0xff;
    d[0x8b] = 0x7a;
    for (int i : {0x8c, 0x98, 0xc0, 0xc4}) p.put32(i, 0x100000);
    d[0x90] = 0x80;
    p.put16(0x92, uint16_t(std::lround(tempo*100)));
    p.put32(0x94, 0x7fffffff);
    d[0x9d] = 9;
    d[0x9e] = master;
    d[0x9f] = yielding ? target : 0xff;
    p.put32(0xa0, absolute);
    p.put16(0xa4, 0x1ff);
    d[0xa6] = within;
    d[0xb6] = 1;
    p.put32(0xc8, seq);
    d[0xcc] = 0x0f;
    d[0xcd] = 1;
    return p;
}
} // namespace dj
