// SPDX-License-Identifier: GPL-2.0-or-later
#include <LinkDiscovery.hpp>
#include <cassert>
#include <cstdio>

int main() {
    using namespace bridge_link;
    constexpr uint32_t esp = 0xa9fe08ca; // 169.254.8.202
    constexpr uint32_t deck = 0xa9fe280a; // 169.254.40.10
    configure(esp, 0xffffff00);
    assert(!accept(esp, deck) && ignored == 1); // old /24 assumption
    configure(esp, 0xffff0000);
    assert(accept(esp, deck) && accept(esp, 0xa9fe0801));
    assert(!accept(esp, esp) && !accept(esp, 0));
    assert(!accept(esp, 0xc0a84d02)); // phone on the Wi-Fi network
    assert(!accept(0xc0a84d01, 0xc0a84d02));
    assert(rx == 2 && ignored == 1);
    configure(0, 0);
    assert(!accept(esp, deck) && rx == 0 && ignored == 0);
    configure(0xc0a80111, 0xffffff00);
    assert(!accept(esp, deck)); // stale interface after a lease change
    assert(accept(0xc0a80111, 0xc0a801a2) && !accept(0xc0a80111, 0xc0a80201));
    configure(0x0a000501, 0xfffffe00);
    assert(accept(0x0a000501, 0x0a000410) && !accept(0x0a000501, 0x0a000610));
    puts("PASS: actual Ethernet mask, Wi-Fi exclusion, detach and DHCP change");
}
