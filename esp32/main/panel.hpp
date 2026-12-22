// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "engine.hpp"
#include "net.hpp"

struct Snapshot {
    dj::Clock link{};
    dj::Options opts{};
    bool online = false, participant = false, fresh = false, sync = false;
    int owner = 0, attempts = 0, beat = 0;
    double deckBpm = 0;
    uint32_t ip = 0;
    unsigned sent = 0, errors = 0;
    unsigned linkRx = 0, linkTx = 0;
    const char* phase = "waiting";
    const char* notice = "";
};

struct Command {
    enum Type { Settings, Lock, Request, Sync } type;
    int latency = -1;
    int value = -1;
};
void startPanel(const Network& net);
void report(const Snapshot& snapshot);
bool nextCommand(Command& cmd);
