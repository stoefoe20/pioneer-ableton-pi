// SPDX-License-Identifier: GPL-2.0-or-later
#include "net.hpp"
#include <cstdio>
#include "lwip/inet.h"
#include <cstring>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_eth.h"
#include "esp_eth_mac_spi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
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

// Test the SPI path before creating the driver's background RX task. VERSIONR
// is read-only and must be 0x04 even when there is no cable or DHCP server.
static esp_err_t probeW5500(spi_device_interface_config_t dev) {
    constexpr auto cs = static_cast<gpio_num_t>(CONFIG_DJ_CS);
    ESP_RETURN_ON_ERROR(gpio_reset_pin(cs), "bridge", "W5500 CS GPIO");
    ESP_RETURN_ON_ERROR(gpio_set_level(cs, 1), "bridge", "W5500 CS");
    ESP_RETURN_ON_ERROR(gpio_set_direction(cs, GPIO_MODE_OUTPUT), "bridge", "W5500 CS GPIO");
#if CONFIG_DJ_RESET >= 0
    // W5500 datasheet §5.5.1: RSTn low >= 500 us, PLL lock <= 1 ms.
    constexpr auto rst = static_cast<gpio_num_t>(CONFIG_DJ_RESET);
    ESP_RETURN_ON_ERROR(gpio_reset_pin(rst), "bridge", "W5500 RST GPIO");
    ESP_RETURN_ON_ERROR(gpio_set_level(rst, 0), "bridge", "W5500 RST");
    ESP_RETURN_ON_ERROR(gpio_set_direction(rst, GPIO_MODE_OUTPUT), "bridge", "W5500 RST GPIO");
    vTaskDelay(pdMS_TO_TICKS(5) + 1);
    ESP_RETURN_ON_ERROR(gpio_set_level(rst, 1), "bridge", "W5500 release RST");
#endif
    vTaskDelay(pdMS_TO_TICKS(20) + 1);

    // Match the IDF driver's 16-bit address and 8-bit control phase (VDM).
    dev.command_bits = 16;
    dev.address_bits = 8;
    spi_device_handle_t handle{};
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &dev, &handle), "bridge", "W5500 SPI device");
    esp_err_t rc = ESP_OK;
    for (int i = 0; i < 8; ++i) {
        spi_transaction_t t{};
        t.cmd = 0x0039;  // VERSIONR
        t.addr = 0;      // common register block, read
        t.flags = SPI_TRANS_USE_RXDATA;
        t.length = 8;
        rc = spi_device_polling_transmit(handle, &t);
        if (rc != ESP_OK) break;
        if (t.rx_data[0] != 0x04) {
            ESP_LOGE("bridge", "W5500 VERSIONR=0x%02x (expected 0x04, read %d/8)",
                     (unsigned)t.rx_data[0], i + 1);
            rc = ESP_ERR_INVALID_VERSION;
            break;
        }
    }
    ESP_RETURN_ON_ERROR(spi_bus_remove_device(handle), "bridge", "W5500 SPI release");
    if (rc == ESP_OK) ESP_LOGI("bridge", "W5500 VERSIONR=0x04 (8/8), SPI OK");
    return rc;
}

static void onEthernet(void*, esp_event_base_t, int32_t event, void*) {
    if (event == ETHERNET_EVENT_CONNECTED) ESP_LOGI("bridge", "Ethernet link up, waiting for IPv4");
    if (event == ETHERNET_EVENT_DISCONNECTED) ESP_LOGI("bridge", "Ethernet link down");
}

void Network::start() {
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    startAP(key);
    ESP_LOGI("bridge", "W5500 %s SPI=%d MHz MISO=%d MOSI=%d SCLK=%d CS=%d RST=%d INT=%d",
             CONFIG_IDF_TARGET, CONFIG_DJ_SPI_MHZ, CONFIG_DJ_MISO, CONFIG_DJ_MOSI,
             CONFIG_DJ_SCLK, CONFIG_DJ_CS, CONFIG_DJ_RESET, CONFIG_DJ_IRQ);
    spi_bus_config_t bus{};
    bus.miso_io_num = CONFIG_DJ_MISO;
    bus.mosi_io_num = CONFIG_DJ_MOSI;
    bus.sclk_io_num = CONFIG_DJ_SCLK;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    esp_err_t rc = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (rc != ESP_OK) {
        ESP_LOGE("bridge", "W5500 SPI bus setup failed (%s). Check GPIOs.", esp_err_to_name(rc));
        return;
    }
    spi_device_interface_config_t dev{};
    dev.clock_speed_hz = CONFIG_DJ_SPI_MHZ * 1000 * 1000;
    dev.spics_io_num = CONFIG_DJ_CS;
    dev.queue_size = 12;
    rc = probeW5500(dev);
    if (rc != ESP_OK) {
        ESP_LOGE("bridge", "W5500 SPI check failed (%s). Check power, GND, SPI pins and RST. Wi-Fi stays on.",
                 esp_err_to_name(rc));
        spi_bus_free(SPI2_HOST);
        return;
    }
    eth_w5500_config_t spi = ETH_W5500_DEFAULT_CONFIG(SPI2_HOST, &dev);
    spi.int_gpio_num = CONFIG_DJ_IRQ;
    if (spi.int_gpio_num < 0) {
        spi.poll_period_ms = 5;
        ESP_LOGI("bridge", "W5500 polling every 5 ms (no INT)");
    } else {
        ESP_ERROR_CHECK(gpio_install_isr_service(0));
    }
    eth_mac_config_t mc = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t pc = ETH_PHY_DEFAULT_CONFIG();
    pc.phy_addr = 1;
    pc.reset_gpio_num = -1; // already reset before the SPI test
    auto* m = esp_eth_mac_new_w5500(&spi, &mc);
    auto* p = esp_eth_phy_new_w5500(&pc);
    esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(m, p);
    esp_eth_handle_t driver{};
    rc = m && p ? esp_eth_driver_install(&cfg, &driver) : ESP_ERR_NO_MEM;
    if (rc != ESP_OK) {
        // The MAC owns an RX task from construction, even if installation fails.
        // Detach its ISR before destroying the MAC and releasing its SPI device.
        if (spi.int_gpio_num >= 0) gpio_isr_handler_remove(static_cast<gpio_num_t>(spi.int_gpio_num));
        if (m) m->del(m);
        if (p) p->del(p);
        spi_bus_free(SPI2_HOST);
        ESP_LOGE("bridge", "W5500 driver install failed (%s). Ethernet stopped. Wi-Fi stays on.",
                 esp_err_to_name(rc));
        return;
    }
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_ETH));
    ESP_ERROR_CHECK(esp_eth_ioctl(driver, ETH_CMD_S_MAC_ADDR, mac));
    esp_netif_config_t ni = ESP_NETIF_DEFAULT_ETH();
    eth = esp_netif_new(&ni);
    ESP_ERROR_CHECK(esp_netif_attach(eth, esp_eth_new_netif_glue(driver)));
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, onEthernet, nullptr));
    ESP_ERROR_CHECK(esp_eth_start(driver));
    ESP_LOGI("bridge", "W5500 driver started");
}

bool Network::address(esp_netif_ip_info_t& info) const {
    return eth && esp_netif_is_netif_up(eth) &&
           esp_netif_get_ip_info(eth, &info) == ESP_OK && info.ip.addr && info.netmask.addr;
}
