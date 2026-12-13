#include "vin_portal.hpp"
#include "vin_protocol.hpp"
#include "phone_qr.hpp"
#include "ui.hpp"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "lwip/sockets.h"
#include "mbedtls/platform_util.h"
#include <atomic>

namespace dial {
namespace {
constexpr char tag[] = "vin-setup";
extern const char html[] asm("_binary_vin_html_start");
constexpr char marker[] = "@@TOKEN@@";

// All state is owned by the display task except for the single HTTP producer.
// httpd_stop joins that task before its input or pending data can be reused.
struct Session {
    bool initialized = false, started = false;
    esp_netif_t *netif = nullptr;
    httpd_handle_t http = nullptr;
    int dns = -1;
    int64_t pollAt = 0, closeAt = 0;
    char token[33]{}, vin[18]{};
    std::atomic<bool> submitted{false};
    void stop();
    esp_err_t start(PhoneCode &code);
    void serveDns();
};
Session ap;
int64_t ms() {
    return esp_timer_get_time() / 1000;
}

bool localHost(httpd_req_t *req) {
    char host[32]{};
    return httpd_req_get_hdr_value_str(req, "Host", host, sizeof host) == ESP_OK &&
           (!std::strcmp(host, "192.168.4.1") || !std::strcmp(host, "192.168.4.1:80"));
}
void headers(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                       "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                       "form-action 'self'; base-uri 'none'; frame-ancestors 'none'");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
}
esp_err_t form(httpd_req_t *req) {
    headers(req);
    if (!localHost(req) || std::strcmp(req->uri, "/")) {
        // Always serve the form at our address, never at the probe's origin.
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
        return httpd_resp_sendstr(req, "<a href='http://192.168.4.1/'>TeslaDial</a>");
    }
    if (ap.submitted.load())
        return httpd_resp_sendstr(req, "请在圆屏上确认");
    const char *split = std::strstr(html, marker);
    if (!split || httpd_resp_send_chunk(req, html, split - html) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, ap.token) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, split + sizeof marker - 1) != ESP_OK)
        return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t receive(httpd_req_t *req) {
    constexpr char type[] = "application/x-www-form-urlencoded";
    char content[80]{}, body[192]{};
    headers(req);
    if (!localHost(req) || std::strcmp(req->uri, "/vin") || !req->content_len ||
        req->content_len > sizeof body || ap.submitted.load() ||
        httpd_req_get_hdr_value_str(req, "Content-Type", content, sizeof content) != ESP_OK ||
        std::strncmp(type, content, sizeof type - 1) ||
        (content[sizeof type - 1] && content[sizeof type - 1] != ';')) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "请求无效，请重新扫码");
        return ESP_FAIL; // Do not drain an unbounded body.
    }
    const int64_t deadline = ms() + 1800;
    for (size_t n = 0; n < req->content_len;) {
        int len = httpd_req_recv(req, body + n, req->content_len - n);
        if (len <= 0 || ms() > deadline)
            return ESP_FAIL;
        n += size_t(len);
    }
    if (!portal::parseForm({body, req->content_len}, ap.token, ap.vin)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "<meta name=viewport content='width=device-width,initial-scale=1'>"
                                       "请检查 17 位 VIN 或重新连接。<a href='/'>返回录入</a>");
    }
    // Publish once. There are no BLE, NVS, action queue or UI APIs in this handler.
    ap.submitted.store(true);
    return httpd_resp_sendstr(
        req, "<meta name=viewport content='width=device-width,initial-scale=1'>"
             "<body style='background:#edf5f2;color:#124e40;text-align:center;padding:18vh 12px;"
             "font:16px system-ui'><b>TeslaDial</b><h2>已发送到仪表</h2>请在圆屏核对后六位并确认配对。</body>");
}

void Session::serveDns() {
    uint8_t packet[528];
    for (int i = 0; i < 6; ++i) {
        sockaddr_in peer{};
        socklen_t n = sizeof peer;
        int len = recvfrom(dns, packet, 512, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&peer), &n);
        if (len < 0)
            return;
        size_t response = portal::answerDns(packet, size_t(len), sizeof packet);
        if (response)
            sendto(dns, packet, response, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&peer), n);
    }
}

esp_err_t Session::start(PhoneCode &code) {
    // lwIP and the default event loop are process-wide singletons, created lazily.
    static bool network = false;
    if (!network) {
        if (esp_netif_init() != ESP_OK)
            return ESP_FAIL;
        esp_err_t loop = esp_event_loop_create_default();
        if (loop != ESP_OK && loop != ESP_ERR_INVALID_STATE)
            return loop;
        network = true;
    }
    esp_netif_config_t config = ESP_NETIF_DEFAULT_WIFI_AP();
    netif = esp_netif_new(&config);
    if (!netif)
        return ESP_ERR_NO_MEM;
    if (esp_netif_attach_wifi_ap(netif) != ESP_OK || esp_wifi_set_default_wifi_ap_handlers() != ESP_OK)
        return ESP_FAIL;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;
    init.static_rx_buf_num = 6;
    init.dynamic_rx_buf_num = 12;
    init.dynamic_tx_buf_num = 12;
    esp_err_t rc = esp_wifi_init(&init);
    if (rc != ESP_OK)
        return rc;
    initialized = true;
    if ((rc = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
        (rc = esp_wifi_set_mode(WIFI_MODE_AP)) != ESP_OK)
        return rc;

    wifi_config_t cfg{};
    auto &wifi = cfg.ap;
    auto *ssid = reinterpret_cast<char *>(wifi.ssid);
    auto *psk = reinterpret_cast<char *>(wifi.password);
    wifi.ssid_len = std::snprintf(ssid, sizeof wifi.ssid, "TeslaDial-%06X", unsigned(esp_random() & 0xffffff));
    uint8_t random[32];
    esp_fill_random(random, sizeof random);
    constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    static_assert(sizeof alphabet == 33);
    for (int i = 0; i < 16; ++i) {
        psk[i] = alphabet[random[i] & 31];
        std::snprintf(token + i * 2, 3, "%02x", unsigned(random[16 + i]));
    }
    mbedtls_platform_zeroize(random, sizeof random);
    wifi.max_connection = 1;
    wifi.authmode = WIFI_AUTH_WPA2_PSK;
    wifi.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    wifi.channel = 6;
    rc = portal::encodeWifi(ssid, psk, code) ? esp_wifi_set_config(WIFI_IF_AP, &cfg) : ESP_FAIL;
    mbedtls_platform_zeroize(&cfg, sizeof cfg);
    if (rc != ESP_OK || (rc = esp_wifi_start()) != ESP_OK)
        return rc;
    started = true;
    dns = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(53);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (dns < 0 || bind(dns, reinterpret_cast<sockaddr *>(&address), sizeof address))
        return ESP_FAIL;
    httpd_config_t server = HTTPD_DEFAULT_CONFIG();
    server.max_open_sockets = 4;
    server.stack_size = 5120;
    server.lru_purge_enable = true;
    server.recv_wait_timeout = server.send_wait_timeout = 1;
    server.uri_match_fn = httpd_uri_match_wildcard;
    if ((rc = httpd_start(&http, &server)) != ESP_OK)
        return rc;
    httpd_uri_t uri{};
    uri.uri = "/vin";
    uri.method = HTTP_POST;
    uri.handler = receive;
    if ((rc = httpd_register_uri_handler(http, &uri)) != ESP_OK)
        return rc;
    uri.uri = "/*";
    uri.method = HTTP_GET;
    uri.handler = form;
    return httpd_register_uri_handler(http, &uri);
}
void Session::stop() {
    if (http) {
        httpd_stop(http);
        http = nullptr;
    }
    if (dns >= 0) {
        close(dns);
        dns = -1;
    }
    if (started)
        esp_wifi_stop();
    if (initialized)
        esp_wifi_deinit();
    if (netif)
        esp_netif_destroy_default_wifi(netif);
    netif = nullptr;
    initialized = started = false;
    pollAt = closeAt = 0;
    submitted.store(false);
    mbedtls_platform_zeroize(token, sizeof token);
    mbedtls_platform_zeroize(vin, sizeof vin);
    ESP_LOGW(tag, "Hotspot closed");
}
} // namespace

void pollPhone(Ui &ui) {
    if (!ui.wantsPhone()) {
        if (ap.started)
            ap.stop();
        return;
    }
    if (!ap.started) {
        pauseHalo();
        PhoneCode code;
        esp_err_t status = ap.start(code);
        if (status != ESP_OK) {
            ESP_LOGE(tag, "Setup unavailable (%s)", esp_err_to_name(status));
            ap.stop();
            ui.phoneFailed();
            return;
        }
        ui.phoneReady(code);
        ESP_LOGW(tag, "Temporary VIN hotspot ready");
    }
    ap.serveDns();
    auto now = ms();
    if (ap.submitted.load()) {
        if (!ap.closeAt) {
            ui.phoneReceived();
            ap.closeAt = now + 850; // let the phone receive the last HTTP response
        }
        if (now >= ap.closeAt) {
            ui.offerVin(ap.vin);
            ap.stop();
        }
    } else if (now >= ap.pollAt) {
        wifi_sta_list_t clients{};
        if (esp_wifi_ap_get_sta_list(&clients) == ESP_OK)
            ui.phoneConnected(clients.num != 0);
        ap.pollAt = now + 250;
    }
}
} // namespace dial
