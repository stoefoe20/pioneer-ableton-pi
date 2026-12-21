// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#define BRIDGE_ETH_SCANNER 1
#include <ableton/discovery/AsioTypes.hpp>
#include <vector>
#include <arpa/inet.h>
#include "esp_netif.h"

// The stock scanner includes the AP. Link must see only the DJ network.
namespace ableton::platforms::esp32 {
struct ScanIpIfAddrs {
    std::vector<discovery::IpAddress> operator()() const {
        auto* eth = esp_netif_get_handle_from_ifkey("ETH_DEF");
        esp_netif_ip_info_t ip{};
        if (!eth || !esp_netif_is_netif_up(eth) ||
            esp_netif_get_ip_info(eth, &ip) != ESP_OK || !ip.ip.addr) return {};
        return {::asio::ip::address_v4(ntohl(ip.ip.addr))};
    }
};
}
