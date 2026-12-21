// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "esp_netif.h"
struct Network {
    esp_netif_t* eth = nullptr;
    uint8_t mac[6]{};
    char key[33]{};
    void start();
    bool address(esp_netif_ip_info_t& info) const;
};
