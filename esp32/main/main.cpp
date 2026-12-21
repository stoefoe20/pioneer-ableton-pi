// SPDX-License-Identifier: GPL-2.0-or-later
#include "net.hpp"
#include <ableton/Link.hpp>
#include "esp_log.h"
#ifndef BRIDGE_ETH_SCANNER
#error "Ethernet-only scanner required"
#endif

static Network net;
static void run(void*) {
    ableton::Link link(120.0);
    while (true) {
        esp_netif_ip_info_t ip{};
        const bool online = net.address(ip);
        if (link.isEnabled() != online) link.enable(online);
        if (online) {
            const auto clock = link.captureAppSessionState();
            ESP_LOGI("link", IPSTR " peers=%u bpm=%.2f phase=%.3f heap=%u", IP2STR(&ip.ip),
                     (unsigned)link.numPeers(), clock.tempo(), clock.phaseAtTime(link.clock().micros(), 4),
                     (unsigned)esp_get_free_heap_size());
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

extern "C" void app_main() {
    net.start();
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(run, "bridge", 16384, nullptr, 5, nullptr, 1)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
