// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "wire.hpp"

namespace dj {
using Time = int64_t; // monotonic microseconds
struct Output {
    virtual bool send(uint32_t address, uint16_t port, const Packet& packet) = 0;
};

struct Options {
    bool bar = true;
    bool lock = true;
    int latency = 20;
};

struct Clock {
    unsigned peers;
    double bpm;
    double position;  // Link beat at now + output compensation
    bool valid() const {
        return peers && bpm >= 20 && bpm <= 300 && std::isfinite(position) && std::abs(position) < 1e12;
    }
};

struct Grid {
    bool armed = false;
    int64_t lastIndex = 0;
    Time lastPulse = -10000000;
    uint32_t count = 0;
    int within = 1;

    bool advance(Time now, const Clock& c, bool bar) {
        const auto index = int64_t(std::floor(c.position));
        const int phase = int((index % 4 + 4) % 4) + 1;
        if (!armed) {
            armed = true;
            lastIndex = index;
            within = bar ? phase : 1;
            count = within;
            return false; // wait for a real boundary, even if enabled mid-beat
        }
        if (index == lastIndex) return false;
        const bool forward = index > lastIndex;
        lastIndex = index;
        const double period = 60000000.0 / c.bpm;
        if (!forward || (c.position - double(index))*period > 25000 ||
            now-lastPulse < period*0.55) return false;
        lastPulse = now;
        within = bar ? phase : within % 4 + 1;
        count += 1 + (within + 3 - int(count % 4)) % 4;
        return true;
    }
};

struct Role {
    bool own = false, remote = false, manual = false, failed = false;
    int tries = 0;
    Time due = 0, yieldUntil = 0;
    uint32_t serial = 0;
    void resetRetry() { tries = 0; due = 0; failed = manual = false; }
    void request(Time now) { resetRetry(); manual = true; due = now; }

    void observe(Time now, bool master, uint8_t successor, uint32_t counter) {
        if (counter > serial) serial = counter;
        remote = master;
        if (!master) return;
        if (successor == player && (tries || own)) {
            own = true;
            remote = false;
            yieldUntil = 0;
            resetRetry();
        } else if (own) {
            own = false;
            ++serial;
            yieldUntil = 0;
            resetRetry();
            due = now + 600000;
        }
    }

    bool tick(Time now, bool lock) {
        if (now >= yieldUntil) yieldUntil = 0;
        if (own || failed || (!lock && !manual)) return false;
        if (!due) due = now + 600000;
        if (now < due) return false;
        if (!remote) {
            own = true;
            resetRetry();
            return false;
        }
        if (tries == 3) { failed = true; manual = false; return false; }
        ++tries;
        due = now + 1500000;
        return true;
    }
    const char* phase(bool lock) const {
        if (own) return "held";
        if (failed) return "failed";
        if (tries) return "requesting";
        return manual || lock ? "settling" : "free";
    }
};

struct Bridge {
    Options opts;
    Grid grid;
    Role role;
    uint32_t local = 0, broadcast = 0, deck = 0, seq = 0;
    uint8_t mac[6]{};
    Time lastSeen = 0, lastBeat = -3000000, lastStatus = -3000000;
    Time startAt = 0, announceAt = 0, statusAt = 0;
    unsigned stage = 0;
    bool conflict = false, ready = false, sync = false;
    int deckBeat = 0;
    double deckTempo = 0;
    unsigned sent = 0, errors = 0;

    void stop() {
        ready = false;
        announceAt = statusAt = 0;
        stage = 0;
        role = {};
        grid = {};
    }

    void connect(Time now, uint32_t ip, uint32_t mask, const uint8_t* addr) {
        const Options current = opts;
        *this = Bridge{};
        opts = current;
        local = ip;
        broadcast = ip | ~mask;
        memcpy(mac, addr, 6);
        startAt = now + 3500000;
    }

    void emit(Output& out, uint32_t to, uint16_t port, const Packet& p) {
        if (!out.send(to, port, p)) ++errors;
        else if (p.data[10] == 0x28) ++sent;
    }

    void receive(Output& out, Time now, uint32_t src, uint16_t port, const uint8_t* d, size_t n) {
        if (!local || !src || src == local || src == broadcast || !header(d, n)) return;
        const auto type = d[10];
        if (port == discovery) {
            if (read16(d+34) > n) return;
            if ((type == 6 && n >= 54 && d[36] == player) ||
                (type == 2 && n >= 50 && d[46] == player) ||
                (type == 4 && n >= 38 && d[36] == player) ||
                (type == 8 && n >= 41 && d[36] == player)) {
                conflict = true;
                stop();
                return;
            }
            if (type != 6 || n < 54 || d[36] != target || memcmp(d+12, "DJS-1000", 8) ||
                memcmp(d+44, &src, 4)) return;
            if (deck && deck != src) { conflict = true; stop(); return; }
            deck = src;
            lastSeen = now;
            return;
        }
        if (port == updates && type == 0x0a && n >= 0xa7 && d[33] == player) {
            conflict = true;
            stop();
            return;
        }
        if (src != deck || d[33] != target || read16(d+34) > n-36) return;
        if (port == updates && type == 0x0a && n >= 0xa7) {
            lastStatus = now;
            sync = d[0x89] & 0x10;
            role.observe(now, d[0x89] & 0x20, d[0x9f], read32(d+0x84));
            if (d[0x9f] == player) statusAt = now;
        } else if (port == beats && type == 0x28 && n >= 96 && d[92] >= 1 && d[92] <= 4) {
            lastBeat = now;
            deckBeat = d[92];
            deckTempo = read16(d+90) * (read32(d+84) / 1048576.0) / 100.0;
        } else if (ready && port == beats && type == 0x26 && n == 40 &&
                   d[39] == target && role.own) {
            // Complete the normal physical handoff first, even with lock enabled.
            emit(out, deck, beats, control(0x27, 1));
            role.yieldUntil = now + 1500000;
            statusAt = now;
        }
    }

    bool fresh(Time now) const { return deck && now-lastStatus < 1500000; }

    void tick(Output& out, Time now, const Clock& c) {
        if (deck && now-lastSeen >= 5000000) {
            deck = 0;
            lastStatus = lastBeat = -3000000;
            stop();
        }
        if (!local || conflict || !deck || !c.valid() || now < startAt) {
            if (stage) stop();
            return;
        }
        if (now >= announceAt) {
            emit(out, broadcast, discovery, announce(stage, mac, local));
            announceAt = now + (stage < 12 ? 300000 : 1500000);
            if (stage < 13) ++stage;
        }
        if (stage < 13) return;
        if (!fresh(now)) {
            ready = false;
            role = {};
            grid = {};
            // The DJS may need a status packet before sending its own.
        } else {
            ready = true;
            if (role.tick(now, opts.lock)) emit(out, deck, beats, control(0x26));
            if (grid.advance(now, c, opts.bar) && role.own)
                emit(out, broadcast, beats, beat(c.bpm, grid.within));
        }
        if (now >= statusAt) {
            emit(out, deck, updates, status(c.bpm, grid.within, grid.count, ++seq,
                                          role.serial, role.own, role.yieldUntil != 0));
            statusAt = now + 200000;
        }
    }
};
} // namespace dj
