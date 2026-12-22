// SPDX-License-Identifier: GPL-2.0-or-later
#include "panel.hpp"
#include "esp_http_server.h"
#include "esp_system.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "lwip/sockets.h"
#include "cJSON.h"
#include <memory>
#include <cstdio>
#include <cstring>
#include "assets.inc"

static QueueHandle_t commands, snapshots;
static const Network* network;
void report(const Snapshot& snapshot) { xQueueOverwrite(snapshots, &snapshot); }
bool nextCommand(Command& cmd) { return xQueueReceive(commands, &cmd, 0) == pdTRUE; }

static esp_err_t onlyAP(httpd_handle_t, int fd) {
    sockaddr_storage local{}, peer{};
    socklen_t len = sizeof(local);
    if (getsockname(fd, (sockaddr*)&local, &len)) return ESP_FAIL;
    len = sizeof(peer);
    if (getpeername(fd, (sockaddr*)&peer, &len)) return ESP_FAIL;
    auto ipv4 = [](const sockaddr_storage& a) -> uint32_t {
        if (a.ss_family == AF_INET) return ((const sockaddr_in*)&a)->sin_addr.s_addr;
#if CONFIG_LWIP_IPV6
        if (a.ss_family == AF_INET6) {
            const auto& ip = ((const sockaddr_in6*)&a)->sin6_addr;
            if (IN6_IS_ADDR_V4MAPPED(&ip)) {
                uint32_t v4;
                memcpy(&v4, ip.s6_addr+12, 4);
                return v4;
            }
        }
#endif
        return 0;
    };
    return ipv4(local) == inet_addr("192.168.77.1") &&
           (ntohl(ipv4(peer)) >> 8) == 0xc0a84d ? ESP_OK : ESP_FAIL;
}

static bool authorized(httpd_req_t* r) {
    char bearer[40]{};
    if (httpd_req_get_hdr_value_str(r, "Authorization", bearer, sizeof(bearer)) != ESP_OK ||
        strlen(bearer) != 39 || memcmp(bearer, "Bearer ", 7)) return false;
    unsigned diff = 0;
    for (int i = 0; i < 32; ++i) diff |= bearer[7+i] ^ network->key[i];
    return diff == 0;
}

static bool parse(const cJSON* root, Command& cmd) {
    if (!cJSON_IsObject(root) || !root->child) return false;
    int fields = 0;
    const cJSON* item;
    cJSON_ArrayForEach(item, root) {
        if (++fields > 2) return false;
    }
    const auto get = [root](const char* name){ return cJSON_GetObjectItemCaseSensitive(root, name); };
    if (auto* mode = get("mode"), *latency = get("latency"); mode || latency) {
        if (fields != int(mode != nullptr) + int(latency != nullptr)) return false;
        cmd.type = Command::Settings;
        if (mode) {
            if (!cJSON_IsString(mode)) return false;
            if (!strcmp(mode->valuestring, "bar")) cmd.value = 1;
            else if (!strcmp(mode->valuestring, "beat")) cmd.value = 0;
            else return false;
        }
        if (latency) {
            if (!cJSON_IsNumber(latency) || latency->valuedouble != latency->valueint ||
                latency->valueint < 0 || latency->valueint > 500) return false;
            cmd.latency = latency->valueint;
        }
    } else if (fields == 1 && cJSON_IsBool(get("master_lock"))) {
        cmd.type = Command::Lock;
        cmd.value = cJSON_IsTrue(get("master_lock"));
    } else if (fields == 1 && cJSON_IsTrue(get("reclaim"))) {
        cmd.type = Command::Request;
    } else if (fields == 2 && cJSON_IsBool(get("sync")) && cJSON_IsNumber(get("player")) &&
               get("player")->valuedouble == dj::target) {
        cmd.type = Command::Sync;
        cmd.value = cJSON_IsTrue(get("sync"));
    } else return false;
    return true;
}

static esp_err_t answer(httpd_req_t* r) {
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "Content-Security-Policy",
                       "default-src 'self'; frame-ancestors 'none'; form-action 'none'");
    httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
    if (r->user_ctx) {
        httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
        auto send = [r](const auto& data, const char* type) {
            httpd_resp_set_type(r, type);
            return httpd_resp_send(r, (const char*)data, sizeof(data));
        };
        if (r->user_ctx == html) return send(html, "text/html; charset=utf-8");
        if (r->user_ctx == style) return send(style, "text/css");
        return send(script, "text/javascript");
    }
    httpd_resp_set_type(r, "application/json");
    auto error = [r](const char* code, const char* msg) {
        httpd_resp_set_status(r, code);
        char buf[192];
        snprintf(buf, sizeof(buf), R"({"error":"%s"})", msg);
        httpd_resp_set_hdr(r, "Connection", "close");
        httpd_resp_sendstr(r, buf);
        return ESP_FAIL;
    };
    if (!authorized(r)) return error("401 Unauthorized", "Controleer je toegangscode.");
    Snapshot s;
    xQueuePeek(snapshots, &s, 0);
    if (r->method == HTTP_POST) {
        char body[161], mime[48]{};
        if (httpd_req_get_hdr_value_str(r, "Content-Type", mime, sizeof(mime)) != ESP_OK ||
            strcmp(mime, "application/json") || !r->content_len || r->content_len >= sizeof(body))
            return error("400 Bad Request", "Ongeldige opdracht.");
        size_t used = 0;
        while (used < r->content_len) {
            int n = httpd_req_recv(r, body+used, r->content_len-used);
            if (n <= 0) return ESP_FAIL;
            used += n;
        }
        body[used] = 0;
        if (strlen(body) != used || strpbrk(body, "[]") || strchr(body, '{') != strrchr(body, '{'))
            return error("400 Bad Request", "Gebruik een enkel JSON-object.");
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(
            cJSON_ParseWithOpts(body, nullptr, true), cJSON_Delete);
        Command cmd{};
        if (!parse(json.get(), cmd)) return error("400 Bad Request", "Ongeldige instelling.");
        if (!s.online || (cmd.type == Command::Sync && !s.fresh) ||
            (cmd.type == Command::Request && strcmp(s.phase, "free") && strcmp(s.phase, "failed")))
            return error("409 Conflict", "Controleer de actuele status.");
        if (!xQueueSend(commands, &cmd, 0)) return error("503 Busy", "Probeer opnieuw.");
        httpd_resp_set_status(r, "202 Accepted");
        return httpd_resp_sendstr(r, R"({"sent":true})");
    }
    char link[96] = "null", player[144]{}, bpm[24] = "null", beat[5] = "null";
    if (s.online) snprintf(link, sizeof(link), R"({"peers":%u,"bpm":%.2f})", s.link.peers, s.link.bpm);
    if (s.beat) {
        snprintf(bpm, sizeof(bpm), "%.2f", s.deckBpm);
        beat[0] = char('0' + s.beat);
        beat[1] = 0;
    }
    if (s.participant) snprintf(player, sizeof(player),
        R"({"id":1,"name":"DJS-1000","sync":%s,"beat":%s,"bpm":%s})",
        !s.fresh ? "null" : s.sync ? "true" : "false", beat, bpm);
    const char* owner = s.owner == dj::player ? "4" : s.owner == dj::target ? "1" : "null";
    char ip[16]{}, buf[1000];
    if (s.ip) inet_ntop(AF_INET, &s.ip, ip, sizeof(ip));
    int n = snprintf(buf, sizeof(buf),
        R"({"obc":%s,"link":%s,"players":[%s],"master":%s,"error":"%s",)"
        R"("master_lock":{"pi":4,"owner":%s,"enabled":%s,"phase":"%s","attempts":%d},)"
        R"("sent":{"mode":"%s","latency":%d},"ip":"%s","linkRx":%u,"linkTx":%u,)"
        R"("tx":%u,"errors":%u,"heap":%u})",
        s.online ? "true" : "false", link, player, owner, s.notice, owner,
        s.opts.lock ? "true" : "false", s.phase, s.attempts, s.opts.bar ? "bar" : "beat",
        s.opts.latency, ip, s.linkRx, s.linkTx, s.sent, s.errors, (unsigned)esp_get_free_heap_size());
    if (n < 0 || n >= (int)sizeof(buf)) return ESP_FAIL;
    return httpd_resp_send(r, buf, n);
}

void startPanel(const Network& net) {
    network = &net;
    commands = xQueueCreate(4, sizeof(Command));
    snapshots = xQueueCreate(1, sizeof(Snapshot));
    ESP_ERROR_CHECK(commands && snapshots ? ESP_OK : ESP_ERR_NO_MEM);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.open_fn = onlyAP;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.stack_size = 7168;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    httpd_handle_t server{};
    ESP_ERROR_CHECK(httpd_start(&server, &config));
    auto route = [server](const char* uri, httpd_method_t method, const void* asset) {
        httpd_uri_t entry{};
        entry.uri = uri;
        entry.method = method;
        entry.handler = answer;
        entry.user_ctx = const_cast<void*>(asset);
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &entry));
    };
    route("/", HTTP_GET, html);
    route("/panel.css", HTTP_GET, style);
    route("/panel.js", HTTP_GET, script);
    route("/api/status", HTTP_GET, nullptr);
    route("/api/control", HTTP_POST, nullptr);
}
