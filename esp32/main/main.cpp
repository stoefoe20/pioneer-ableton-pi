// SPDX-License-Identifier: GPL-2.0-or-later
#include "panel.hpp"
#include <ableton/Link.hpp>
#include "esp_log.h"
#include "esp_system.h"
#include "lwip/sockets.h"
#include <unistd.h>
#include <net/if.h>
#include <cerrno>

#if !defined(BRIDGE_ETH_SCANNER) || !defined(BRIDGE_LINK_DISCOVERY)
#error "Run esp32/prepare.py and use the Ethernet scanner and Link discovery headers"
#endif

static Network net;

struct Transport final : dj::Output {
    int fd[3] = {-1,-1,-1};
    uint32_t mask = 0;
    void stop() {
        for (auto& f : fd) {
            if (f >= 0) close(f);
            f = -1;
        }
    }

    bool start(uint32_t netmask) {
        mask = netmask;
        struct ifreq iface{};
        if (esp_netif_get_netif_impl_name(net.eth, iface.ifr_name) != ESP_OK) return false;
        int one = 1;
        for (unsigned i=0; i<3; ++i) {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(dj::discovery + i);
            int f = fd[i] = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (f < 0 || setsockopt(f, SOL_SOCKET, SO_BINDTODEVICE, &iface, sizeof(iface)) ||
                setsockopt(f, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one)) ||
                bind(f, (sockaddr*)&addr, sizeof(addr))) {
                ESP_LOGE("dj", "Ethernet UDP setup failed: %d", errno);
                stop();
                return false;
            }
        }
        return true;
    }

    void poll(dj::Bridge& bridge, dj::Time now) {
        fd_set readset;
        FD_ZERO(&readset);
        int high = 0;
        for (int f : fd) { FD_SET(f, &readset); if (f > high) high = f; }
        timeval timeout{};
        if (select(high+1, &readset, nullptr, nullptr, &timeout) <= 0) return;
        uint8_t bytes[640];
        for (unsigned i=0; i<3; ++i) {
            if (!FD_ISSET(fd[i], &readset)) continue;
            sockaddr_in from{};
            socklen_t len = sizeof(from);
            int n = recvfrom(fd[i], bytes, sizeof(bytes), MSG_DONTWAIT, (sockaddr*)&from, &len);
            const uint32_t src = from.sin_addr.s_addr;
            if (n > 0 && ((src ^ bridge.local) & mask) == 0)
                bridge.receive(*this, now, src, dj::discovery+i, bytes, n);
        }
    }

    bool send(uint32_t address, uint16_t port, const dj::Packet& p) override {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(port);
        to.sin_addr.s_addr = address;
        return sendto(fd[2], p.data, p.size, MSG_DONTWAIT, (sockaddr*)&to, sizeof(to)) == (int)p.size;
    }
};

static void apply(dj::Bridge& b, dj::Time now) {
    Command cmd{};
    while (nextCommand(cmd)) {
        switch (cmd.type) {
        case Command::Settings:
            b.opts.latency = cmd.latency;
            break;
        case Command::Sync:
            if (b.ready && b.role.own && !(b.fresh(now) && b.sync)) {
                b.syncRequests = 0;
                b.syncAt = now;
            }
            break;
        case Command::Request:
            if (b.ready && b.role.failed)
                b.role.request(now);
            break;
        }
    }
}

static void publish(const dj::Bridge& b, dj::Time now, dj::Clock c, int linkBeat, bool connected) {
    Snapshot s;
    s.link = c;
    s.opts = b.opts;
    s.ip = b.local;
    s.online = b.local != 0;
    s.participant = b.deck != 0;
    s.fresh = !b.conflict && b.fresh(now);
    s.linkBeat = linkBeat;
    s.transmitting = b.transmitting(now, c);
    s.statusRx = b.statusRx;
    s.beatRx = b.beatRx;
    s.sync = b.sync;
    s.sent = b.sent;
    s.errors = b.errors;
    s.linkRx = bridge_link::rx.load();
    s.linkTx = bridge_link::tx.load();
    if (b.ready) {
        s.owner = b.role.own ? dj::player : b.role.remote && s.fresh ? dj::target : 0;
        s.phase = b.role.phase();
        s.attempts = b.role.tries;
    }
    if (!b.conflict && now-b.lastBeat < 1800000 && b.beatTempo)
        s.deckBpm = b.beatTempo;
    else if (s.fresh) s.deckBpm = b.statusTempo;
    if (!net.eth) s.notice = "W5500 niet gevonden. Controleer het bord en de bedrading.";
    else if (!connected) s.notice = "Wachten op de ethernetkabel en een IPv4-adres.";
    else if (!s.online) s.notice = "Kan de DJ-poorten niet openen. Controleer de seriële monitor.";
    else if (b.conflict) s.notice = "Nummerconflict. Controleer speler 1 en 4, stop de Pi en verbind ethernet opnieuw.";
    else if (!c.peers && !s.linkTx && bridge_link::sendErrors.load())
        s.notice = "Versturen van Link-berichten mislukt. Controleer de seriële monitor.";
    else if (!c.peers && !s.linkTx) s.notice = "Wachten op de eerste Link-uitzending.";
    else if (!c.peers && !s.linkRx && bridge_link::ignored.load())
        s.notice = "Link-berichten van een ander subnet. Controleer de IP-adressen van de spelers.";
    else if (!c.peers && !s.linkRx)
        s.notice = "Nog geen Link-berichten ontvangen. Controleer Link op de Denons en de ethernetverbinding.";
    else if (!c.peers) s.notice = "Link-berichten ontvangen. Wachten op een gedeeld tempo.";
    else if (!c.valid()) s.notice = "Link-tempo buiten bereik. Kies 20 tot 300 BPM.";
    else if (!s.participant) s.notice = "Wachten op de DJS-1000 als speler 1.";
    else if (b.stage < 13) s.notice = "De ESP32 meldt zich aan als speler 4…";
    else if (s.errors) s.notice = "Een of meer UDP-pakketten konden niet worden verzonden.";
    report(s);
}

static void run(void*) {
    ableton::Link link(120.0);
    dj::Bridge bridge;
    Transport io;
    dj::Time netAt = 0, reportAt = 0, logAt = 0;
    bool connected = false;
    while (true) {
        auto now = esp_timer_get_time();
        if (now >= netAt) {
            netAt = now + 250000;
            esp_netif_ip_info_t ip{};
            connected = net.address(ip);
            if (bridge.local && (!connected || ip.ip.addr != bridge.local || ip.netmask.addr != io.mask)) {
                link.enable(false);
                bridge_link::configure(0, 0);
                io.stop();
                bridge.connect(now, 0, 0, net.mac);
            }
            if (connected && !bridge.local && io.start(ip.netmask.addr)) {
                bridge.connect(now, ip.ip.addr, ip.netmask.addr, net.mac);
                bridge_link::configure(ntohl(ip.ip.addr), ntohl(ip.netmask.addr));
                link.enable(true);
                ESP_LOGI("bridge", "Ethernet " IPSTR " mask=" IPSTR " Link 224.76.78.75:20808",
                         IP2STR(&ip.ip), IP2STR(&ip.netmask));
            }
        }
        dj::Clock c{};
        int linkBeat = 0;
        if (bridge.local) {
            io.poll(bridge, now);
            apply(bridge, now);
            auto state = link.captureAudioSessionState();
            auto t = link.clock().micros();
            now = t.count();
            c = {(unsigned)link.numPeers(), state.tempo(),
                 state.beatAtTime(t + std::chrono::milliseconds(bridge.opts.latency), 4.)};
            bridge.tick(io, now, c);
            // Show the session itself, without the output lead time.
            if (now >= reportAt && c.valid()) {
                const double position = state.beatAtTime(t, 4.);
                if (std::isfinite(position) && std::abs(position) < 1e12)
                    linkBeat = dj::barBeat(int64_t(std::floor(position)));
            }
        }
        if (now >= reportAt) {
            publish(bridge, now, c, linkBeat, connected);
            reportAt = now + 80000;
        }
        if (now >= logAt) {
            ESP_LOGI("bridge", "peers=%u bpm=%.2f linkTx=%u linkRx=%u offSubnet=%u linkErrors=%u "
                     "djs=%d udp50002=%u statusRx=%u statusTx=%u lenDiff=%u beatRx=%u sync=%d "
                     "master=%d beats=%u errors=%u minHeap=%u stack=%u",
                     c.peers, c.peers ? c.bpm : 0.0, bridge_link::tx.load(), bridge_link::rx.load(),
                     bridge_link::ignored.load(), bridge_link::sendErrors.load(),
                     int(bridge.deck != 0), bridge.updatesRx, bridge.statusRx, bridge.statusTx,
                     bridge.lengthDiff,
                     bridge.beatRx, bridge.fresh(now) ? int(bridge.sync) : -1,
                     (int)bridge.role.own, bridge.sent, bridge.errors,
                     (unsigned)esp_get_minimum_free_heap_size(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
            logAt = now + 5000000;
        }
        vTaskDelay(bridge.local ? 1 : pdMS_TO_TICKS(40));
    }
}

extern "C" void app_main() {
    net.start();
    startPanel(net);
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(run, "bridge", 16384, nullptr, 5, nullptr, 1)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
