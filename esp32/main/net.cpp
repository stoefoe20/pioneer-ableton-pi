// SPDX-License-Identifier: GPL-2.0-or-later
#include "net.hpp"
#include <cstdio>
#include "lwip/inet.h"
#include <cstring>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_eth.h"
#include "esp_eth_mac_spi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

static void loadSecret(nvs_handle_t nvs, const char* name, char (&secret)[33]) {
    size_t n = sizeof(secret);
    const auto rc = nvs_get_str(nvs, name, secret, &n);
    if (rc == ESP_ERR_NVS_NOT_FOUND) {
        uint8_t bytes[16];
        esp_fill_random(bytes, sizeof(bytes));
        for (int i = 0; i < 16; ++i) snprintf(secret + i * 2, 3, "%02x", bytes[i]);
        ESP_ERROR_CHECK(nvs_set_str(nvs, name, secret));
    } else {
        ESP_ERROR_CHECK(rc);
        ESP_ERROR_CHECK(n == sizeof(secret) ? ESP_OK : ESP_ERR_INVALID_SIZE);
    }
}

static void startAP(char (&key)[33]) {
    auto* ap = esp_netif_create_default_wifi_ap();
    esp_netif_ip_info_t info{};
    info.ip.addr = inet_addr("192.168.77.1");
    info.gw = info.ip;
    info.netmask.addr = inet_addr("255.255.255.0");
    ESP_ERROR_CHECK(esp_netif_dhcps_stop(ap));
    ESP_ERROR_CHECK(esp_netif_set_ip_info(ap, &info));
    ESP_ERROR_CHECK(esp_netif_dhcps_start(ap));
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    // Enable the radio entropy source before generating the two independent keys.
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    nvs_handle_t nvs;
    ESP_ERROR_CHECK(nvs_open("linkbridge", NVS_READWRITE, &nvs));
    char password[33]{};
    loadSecret(nvs, "wifi", password);
    loadSecret(nvs, "key", key);
    ESP_ERROR_CHECK(nvs_commit(nvs));
    nvs_close(nvs);
    ESP_ERROR_CHECK(esp_wifi_stop());
    uint8_t id[6];
    ESP_ERROR_CHECK(esp_read_mac(id, ESP_MAC_WIFI_SOFTAP));
    wifi_config_t cfg{};
    snprintf((char*)cfg.ap.ssid, sizeof(cfg.ap.ssid), "LinkBridge-%02X%02X", id[4], id[5]);
    memcpy(cfg.ap.password, password, sizeof(password));
    cfg.ap.channel = 6;
    cfg.ap.max_connection = 2;
    cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    printf("\nWiFi %s\nPassword %s\nPanel http://192.168.77.1/\nCode %s\n",
           cfg.ap.ssid, password, key);
}

void Network::start() {
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    startAP(key);
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    spi_bus_config_t bus{};
    bus.miso_io_num = CONFIG_DJ_MISO;
    bus.mosi_io_num = CONFIG_DJ_MOSI;
    bus.sclk_io_num = CONFIG_DJ_SCLK;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    spi_device_interface_config_t dev{};
    dev.clock_speed_hz = 20 * 1000 * 1000;
    dev.spics_io_num = CONFIG_DJ_CS;
    dev.queue_size = 12;
    eth_w5500_config_t spi = ETH_W5500_DEFAULT_CONFIG(SPI2_HOST, &dev);
    spi.int_gpio_num = CONFIG_DJ_IRQ;
    eth_mac_config_t mc = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t pc = ETH_PHY_DEFAULT_CONFIG();
    pc.phy_addr = 1;
    pc.reset_gpio_num = CONFIG_DJ_RESET;
    auto* m = esp_eth_mac_new_w5500(&spi, &mc);
    auto* p = esp_eth_phy_new_w5500(&pc);
    ESP_ERROR_CHECK(m && p ? ESP_OK : ESP_ERR_NO_MEM);
    esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(m, p);
    esp_eth_handle_t driver{};
    esp_err_t rc = esp_eth_driver_install(&cfg, &driver);
    if (rc != ESP_OK) {
        ESP_LOGE("bridge", "W5500 initialization failed. Check wiring and board selection.");
        return;
    }
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_ETH));
    ESP_ERROR_CHECK(esp_eth_ioctl(driver, ETH_CMD_S_MAC_ADDR, mac));
    esp_netif_config_t ni = ESP_NETIF_DEFAULT_ETH();
    eth = esp_netif_new(&ni);
    ESP_ERROR_CHECK(esp_netif_attach(eth, esp_eth_new_netif_glue(driver)));
    ESP_ERROR_CHECK(esp_eth_start(driver));
}

bool Network::address(esp_netif_ip_info_t& info) const {
    return eth && esp_netif_is_netif_up(eth) &&
           esp_netif_get_ip_info(eth, &info) == ESP_OK && info.ip.addr && info.netmask.addr;
}
