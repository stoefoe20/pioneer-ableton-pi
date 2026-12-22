// SPDX-License-Identifier: GPL-2.0-or-later
// Run in a separate Linux network namespace per peer. This exercises the real
// Link messenger, multicast, unicast replies and session negotiation.
#include <ableton/Link.hpp>
#include <arpa/inet.h>
#include <chrono>
#include <cstdio>
#include <thread>

#ifndef BRIDGE_LINK_DISCOVERY
#error "The test must use the same generated Link header as the firmware"
#endif

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    using namespace std::chrono_literals;
    bridge_link::configure(ntohl(inet_addr(argv[1])), 0xffff0000);
    ableton::Link link(120.0);
    link.enable(true);
    int stable = 0;
    for (int i = 0; i < 150 && stable < 20; ++i) {
        std::this_thread::sleep_for(100ms);
        stable = link.numPeers() == 1 ? stable + 1 : 0;
    }
    const unsigned rx = bridge_link::rx.load(), tx = bridge_link::tx.load();
    printf("%s peers=%zu linkRx=%u linkTx=%u offSubnet=%u\n",
           argv[1], link.numPeers(), rx, tx, bridge_link::ignored.load());
    // Let the other peer observe a stable session before sending goodbye.
    std::this_thread::sleep_for(2s);
    return stable == 20 && rx && tx ? 0 : 1;
}
