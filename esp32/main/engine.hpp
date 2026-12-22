// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "wire.hpp"

namespace dj {
using Time = int64_t; // monotonic microseconds
struct Output {
    virtual bool send(uint32_t address, uint16_t port, const Packet& packet) = 0;
};

struct Options {
    int latency = 20;
};

inline int barBeat(int64_t index) { return int((index % 4 + 4) % 4) + 1; }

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

    bool advance(Time now, const Clock& c) {
        const auto index = int64_t(std::floor(c.position));
        const int phase = barBeat(index);
        if (!armed) {
            armed = true;
            lastIndex = index;
            within = phase;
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
        within = phase;
        count += 1 + (within + 3 - int(count % 4)) % 4;
        return true;
    }
};

struct Role {
    bool own = false, remote = false, failed = false;
    int tries = 0;
    Time due = 0;
    uint32_t serial = 0;
    void resetRetry() { tries = 0; due = 0; failed = false; }
    void request(Time now) { resetRetry(); due = now; }

    void observe(Time now, bool master, uint8_t successor, uint32_t counter) {
        if (counter > serial) serial = counter;
        remote = master;
        if (!master) return;
        if (successor == player && (tries || own)) {
            own = true;
            remote = false;
            resetRetry();
        } else if (own) {
            own = false;
            ++serial;
            resetRetry();
            due = now + 600000;
        }
    }

    bool tick(Time now) {
        if (own) return false;
        if (failed) {
            if (now < due) return false;
            request(now);
        }
        if (!due) due = now + 600000;
        if (now < due) return false;
        if (!remote) {
            own = true;
            resetRetry();
            return false;
        }
        if (tries == 3) { failed = true; due = now + 10000000; return false; }
        ++tries;
        due = now + 1500000;
        return true;
    }
    const char* phase() const {
        if (own) return "held";
        if (failed) return "failed";
        if (tries) return "requesting";
        return "settling";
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
    Time syncAt = 0, lastSent = -5000000;
    int syncRequests = 0;
    unsigned statusRx = 0, statusTx = 0, beatRx = 0, lengthDiff = 0;
    unsigned sent = 0, errors = 0, updatesRx = 0;
    double beatTempo = 0, statusTempo = 0;

    static double tempo(const uint8_t* d, int bpmOffset, int pitchOffset) {
        const auto bpm = read16(d+bpmOffset);
        const auto pitch = read32(d+pitchOffset) & 0xffffff;
        const double value = bpm * (pitch / 1048576.0) / 100.0;
        return bpm != 0xffff && value >= 20 && value <= 300 ? value : 0;
    }

    void stop() {
        ready = false;
        announceAt = statusAt = 0;
        stage = 0;
        lastSent = -5000000;
        role = {};
        syncRequests = 0;
        syncAt = 0;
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
        else if (p.data[10] == 0x0a) ++statusTx;
    }

    void receive(Output&, Time now, uint32_t src, uint16_t port, const uint8_t* d, size_t n) {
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
        if (src != deck || conflict) return;
        if (port == updates) ++updatesRx; // Any DJ LINK type, before status filtering.
        if (d[33] != target) return;
        // Some players count the header too. Never read beyond the UDP datagram.
        const size_t declared = read16(d+34);
        if (declared > n-36 && declared != n) return;
        if (port == updates && type == 0x0a && n >= 0xa7) {
            if (declared != n-36) ++lengthDiff;
            ++statusRx;
            statusTempo = tempo(d, 0x92, 0x8c);
            lastStatus = now;
            sync = d[0x89] & 0x10;
            role.observe(now, d[0x89] & 0x20, d[0x9f], read32(d+0x84));
            if (d[0x9f] == player) statusAt = now;
        } else if (port == beats && type == 0x28 && n >= 96 && d[92] >= 1 && d[92] <= 4) {
            if (declared != n-36) ++lengthDiff;
            ++beatRx;
            lastBeat = now;
            beatTempo = tempo(d, 90, 84);
        }
        // Never grant a MASTER request (0x26). Only Link drives the timeline.
    }

    bool transmitting(Time now, const Clock& c) const {
        return ready && role.own && c.valid() && sent && now-lastSent < 90000000.0/c.bpm;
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
        // A live announcement identifies the DJS. Its status and beat stream
        // are feedback, not clock inputs. Respect an observed competing master.
        ready = true;
        if (role.tick(now)) emit(out, deck, beats, control(0x26));
        if (grid.advance(now, c) && role.own) {
            const unsigned previous = sent;
            emit(out, broadcast, beats, beat(c.bpm, grid.within));
            if (sent != previous) lastSent = now;
        }
        if (now >= statusAt) {
            emit(out, deck, updates, status(c.bpm, grid.within, grid.count, ++seq,
                                          role.serial, role.own, false));
            statusAt = now + 200000;
        }
        if (!role.own || (fresh(now) && sync)) {
            syncRequests = 0;
            syncAt = now + 600000;
        } else if (now >= syncAt && syncRequests < 3) {
            emit(out, deck, beats, control(0x2a, 0x10));
            ++syncRequests;
            syncAt = now + 1500000;
        }
    }
};
} // namespace dj
